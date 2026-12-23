#include "ui_primitives.h"
#include "lang.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {

namespace {

inline uint32_t rotl32(uint32_t v, int r) { return (v << r) | (v >> (32 - r)); }

// Two independent 32-bit lanes, a word at a time: this runs over every element's properties every
// frame, and a 64-bit multiply per byte is slow in a 32-bit process.
struct Hasher {
    uint32_t a = 0x811C9DC5u, b = 0x84222325u;

    void word(uint32_t v) {
        a = rotl32((a ^ v) * 0x9E3779B1u, 13);
        b = rotl32((b + v) * 0xC2B2AE3Du, 17) ^ 0x27D4EB2Fu;
    }

    void bytes(const void* data, size_t len) {
        const auto* p = static_cast<const uint8_t*>(data);
        uint32_t v;
        for (; len >= 4; len -= 4, p += 4) {
            std::memcpy(&v, p, 4);
            word(v);
        }
        if (len) {
            v = 0;
            std::memcpy(&v, p, len);
            word(v ^ static_cast<uint32_t>(len << 24));
        }
    }

    template <typename T>
    void val(const T& v) {
        if constexpr (sizeof(T) < 4) word(static_cast<uint32_t>(v));
        else bytes(&v, sizeof(T));
    }

    void str(const char* s) {
        if (!s) s = "";
        const size_t len = std::strlen(s);
        word(static_cast<uint32_t>(len));
        bytes(s, len);
    }

    uint64_t value() const {
        auto mix = [](uint32_t h) {
            h ^= h >> 16; h *= 0x85EBCA6Bu;
            h ^= h >> 13; h *= 0xC2B2AE35u;
            return h ^ (h >> 16);
        };
        return (static_cast<uint64_t>(mix(b)) << 32) | mix(a ^ b);
    }
};

// FNV-1a of a name: only for the fixed random pattern of the stains, which must stay as it is.
uint64_t name_seed(const char* s) {
    uint64_t h = 14695981039346656037ULL;
    for (;; ++s) {
        h ^= static_cast<uint8_t>(*s);
        h *= 1099511628211ULL;
        if (!*s) return h;
    }
}

// "<prefix><suffix>" into id, cut to its size (what snprintf("%s.x") did, much cheaper).
template <size_t N>
void part_id(char (&id)[N], const char* prefix, const char* suffix) {
    size_t n = 0;
    while (*prefix && n + 1 < N) id[n++] = *prefix++;
    while (*suffix && n + 1 < N) id[n++] = *suffix++;
    id[n] = '\0';
}

constexpr float kPi = 3.14159265358979323846f;

// Stable 0..1 pseudo-random value for (a, b).
float hash01(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

// The fluid's clock: 60 steps a second.
float vial_time(float time) { return std::floor(time * 60.0f) * (1.0f / 60.0f); }

// The face that has the text's letters. Chinese characters fill their line, so next to the small letters of the
// reading faces they would look too large; and they are never slanted.
void use_face_for(const char* str, const char*& face, int& size_px, int& flags) {
    const char* const wanted = face;
    face = lang::face_for(str, face);
    if (face == wanted || !lang::has_chinese(str)) return;
    if (std::strstr(wanted, "Text") || std::strstr(wanted, "Cormorant")) size_px = std::max(8, static_cast<int>(std::lround(static_cast<float>(size_px) * 0.88f)));
    flags &= ~BLSE_FONT_ITALIC;
}

// Smoothstep of x clamped to 0..1.
float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

} // namespace

bool UiCanvas::has_aa_primitives() const {
    return host_ != nullptr &&
           BLSE_HOST_HAS(host_, hud_cursor_pos) &&
           host_->hud_z != nullptr &&
           host_->hud_ring != nullptr &&
           host_->hud_circle != nullptr;
}

void UiCanvas::invalidate_measure_cache() const {
    for (auto& e : measure_cache_) e.valid = false;
    measure_cache_w_ = 0;
    measure_cache_h_ = 0;
}

void UiCanvas::index_insert(int32_t idx) {
    const size_t mask = index_slots_.size() - 1;
    size_t slot = static_cast<size_t>(elements_[static_cast<size_t>(idx)].id_hash) & mask;
    while (index_slots_[slot] >= 0) slot = (slot + 1) & mask;
    index_slots_[slot] = idx;
}

void UiCanvas::rebuild_index() {
    size_t cap = index_slots_.size();
    if (cap < 256) cap = 256;
    while (elements_.size() * 2 >= cap) cap *= 2;
    index_slots_.assign(cap, -1);
    for (int32_t i = 0; i < static_cast<int32_t>(elements_.size()); ++i) {
        index_insert(i);
    }
}

int32_t UiCanvas::find_element(const char* id, uint64_t id_hash) const {
    if (index_slots_.empty()) return -1;
    const size_t mask = index_slots_.size() - 1;
    size_t slot = static_cast<size_t>(id_hash) & mask;
    while (index_slots_[slot] >= 0) {
        const int32_t idx = index_slots_[slot];
        const ElementEntry& e = elements_[static_cast<size_t>(idx)];
        if (e.id_hash == id_hash && e.id == id) return idx;
        slot = (slot + 1) & mask;
    }
    return -1;
}

void UiCanvas::begin_frame(const UiViewport& vp) {
    if (vp.width != vp_.width || vp.height != vp_.height) {
        invalidate_measure_cache();
    }
    vp_ = vp;
    tx_active_ = false;
    tx_ax_ = tx_ay_ = tx_dx_ = tx_dy_ = 0.0f;
    tx_scale_ = 1.0f;
    ++frame_gen_;
    frame_updates_ = 0;
    lang::trim_cache();
    if (lang_gen_ != lang::generation()) { // every group of elements is drawn anew in the new language
        lang_gen_ = lang::generation();
        for (Group& g : groups_) g.members.clear();
    }
}

void UiCanvas::end_frame() {
    if (!host_ || !host_->hud_remove) return;
    bool removed_any = false;
    for (size_t i = 0; i < elements_.size();) {
        if (elements_[i].last_seen_gen != frame_gen_) {
            host_->hud_remove(host_->context, elements_[i].id.c_str());
            if (i + 1 < elements_.size()) {
                elements_[i] = std::move(elements_.back());
            }
            elements_.pop_back();
            removed_any = true;
        } else {
            ++i;
        }
    }
    if (removed_any) {
        rebuild_index();
        ++structure_gen_;
    }
}

void UiCanvas::clear_all() {
    if (host_ && host_->hud_remove) {
        for (const auto& e : elements_) {
            host_->hud_remove(host_->context, e.id.c_str());
        }
    }
    elements_.clear();
    ++structure_gen_;
    if (!index_slots_.empty()) {
        std::fill(index_slots_.begin(), index_slots_.end(), -1);
    }
    frame_updates_ = 0;
}

bool UiCanvas::image_size(const char* path, int& w, int& h) const {
    w = 0; h = 0;
    if (!host_ || !path || !path[0]) return false;
    if (!BLSE_HOST_HAS(host_, hud_image_size) || !host_->hud_image_size) return false;
    return host_->hud_image_size(host_->context, path, &w, &h) != 0;
}

bool UiCanvas::measure_text(const char* str, int size_px, const char* face, int weight, int flags,
                            float& w, float& h, float max_width, float line_spacing) const {
    w = 0.0f; h = 0.0f;
    if (!host_ || !str || !str[0]) return false;
    if (!BLSE_HOST_HAS(host_, hud_measure_text) || !host_->hud_measure_text) return false;
    int clamped_px = std::clamp(size_px, 8, 96);
    str = lang::tr(str);
    use_face_for(str, face, clamped_px, flags);
    const char* eff_face = face ? face : "";
    if (measure_cache_w_ != vp_.width || measure_cache_h_ != vp_.height) {
        invalidate_measure_cache();
        measure_cache_w_ = vp_.width;
        measure_cache_h_ = vp_.height;
    }
    if (measure_cache_.empty()) {
        measure_cache_.resize(kMeasureCacheSlots);
    }
    Hasher hs;
    hs.str(str);
    hs.str(eff_face);
    hs.val(clamped_px);
    hs.val(weight);
    hs.val(flags);
    hs.val(max_width);
    hs.val(line_spacing);
    const size_t slot = static_cast<size_t>(hs.value()) & (kMeasureCacheSlots - 1);
    MeasureCacheEntry& ce = measure_cache_[slot];
    if (ce.valid && ce.hash == hs.value() && ce.size_px == clamped_px && ce.weight == weight &&
        ce.flags == flags && ce.max_width == max_width && ce.line_spacing == line_spacing &&
        ce.face == eff_face && ce.text == str) {
        w = ce.out_w;
        h = ce.out_h;
        return true;
    }
    if (host_->hud_measure_text(host_->context, str, clamped_px, face, weight, flags,
                                max_width, line_spacing, &w, &h) == 0) {
        return false;
    }
    ce.hash = hs.value();
    ce.text = str;
    ce.face = eff_face;
    ce.size_px = clamped_px;
    ce.weight = weight;
    ce.flags = flags;
    ce.max_width = max_width;
    ce.line_spacing = line_spacing;
    ce.out_w = w;
    ce.out_h = h;
    ce.valid = true;
    return true;
}

UiCanvas::ElementEntry* UiCanvas::mark_and_check(const char* id, uint64_t hash, bool& changed) {
    changed = false;
    if (!id || !id[0]) return nullptr;
    Hasher id_hs;
    id_hs.str(id);
    const uint64_t ih = id_hs.value();
    int32_t idx = find_element(id, ih);
    if (idx >= 0) {
        ElementEntry& e = elements_[static_cast<size_t>(idx)];
        e.last_seen_gen = frame_gen_;
        if (recording_) recording_->members.push_back(idx);
        if (e.content_hash == hash) return &e;
        e.content_hash = hash;
        ++frame_updates_;
        changed = true;
        return &e;
    }
    if (index_slots_.empty() || (elements_.size() + 1) * 2 >= index_slots_.size()) {
        rebuild_index();
    }
    if (elements_.capacity() < 128) elements_.reserve(128);
    ElementEntry ne;
    ne.id = id;
    ne.id_hash = ih;
    ne.content_hash = hash;
    ne.last_seen_gen = frame_gen_;
    elements_.push_back(std::move(ne));
    const int32_t new_idx = static_cast<int32_t>(elements_.size() - 1);
    index_insert(new_idx);
    if (recording_) recording_->members.push_back(new_idx);
    ++frame_updates_;
    changed = true;
    return &elements_[static_cast<size_t>(new_idx)];
}

// A composite whose inputs are the same as when it was last drawn needs no work: its elements are only
// marked as still in use. Removals move elements, so any since then means drawing it again.
bool UiCanvas::keep_group(const char* prefix, uint64_t key) {
    if (tx_active_ || force_in_menus_) {
        Hasher hs;
        hs.val(key); hs.val(force_in_menus_); hs.val(tx_active_);
        hs.val(tx_ax_); hs.val(tx_ay_); hs.val(tx_dx_); hs.val(tx_dy_); hs.val(tx_scale_);
        key = hs.value();
    }
    Group* group = nullptr;
    for (Group& g : groups_) if (g.prefix == prefix) { group = &g; break; }
    if (!group) {
        if (groups_.size() >= kMaxGroups) return false;
        if (groups_.capacity() < kMaxGroups) groups_.reserve(kMaxGroups); // recording_ points into it
        groups_.emplace_back();
        group = &groups_.back();
        group->prefix = prefix;
    }
    if (group->key == key && group->structure_gen == structure_gen_ && group->width == vp_.width &&
        group->height == vp_.height && group->ui_scale == vp_.ui_scale && !group->members.empty()) {
        for (const int32_t idx : group->members) elements_[static_cast<size_t>(idx)].last_seen_gen = frame_gen_;
        return true;
    }
    group->key = key;
    group->structure_gen = structure_gen_;
    group->width = vp_.width;
    group->height = vp_.height;
    group->ui_scale = vp_.ui_scale;
    group->members.clear();
    recording_ = group;
    return false;
}

void UiCanvas::forget_props(ElementEntry& e) {
    ElementEntry fresh;
    fresh.id = std::move(e.id);
    fresh.id_hash = e.id_hash;
    fresh.content_hash = e.content_hash;
    fresh.last_seen_gen = e.last_seen_gen;
    e = std::move(fresh);
}

void UiCanvas::sync_common_props(ElementEntry& e, const char* id, int z, bool in_menus, const ClipRect* clip) {
    if (e.z != z) {
        if (BLSE_HOST_HAS(host_, hud_z) && host_->hud_z) host_->hud_z(host_->context, id, z);
        e.z = z;
    }
    if (e.in_menus != in_menus) {
        if (BLSE_HOST_HAS(host_, hud_in_menus) && host_->hud_in_menus) host_->hud_in_menus(host_->context, id, in_menus ? 1 : 0);
        e.in_menus = in_menus;
    }
    if (clip) {
        const bool want_clip = clip->enabled;
        const bool clip_diff = (want_clip != e.clip_on) ||
            (want_clip && (clip->x != e.clip_x || clip->y != e.clip_y || clip->w != e.clip_w || clip->h != e.clip_h));
        if (clip_diff) {
            if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
                if (want_clip) host_->hud_clip(host_->context, id, clip->x, clip->y, clip->w, clip->h);
                else host_->hud_clip(host_->context, id, 0.0f, 0.0f, 0.0f, 0.0f);
            }
            e.clip_on = want_clip;
            e.clip_x = want_clip ? clip->x : 0.0f;
            e.clip_y = want_clip ? clip->y : 0.0f;
            e.clip_w = want_clip ? clip->w : 0.0f;
            e.clip_h = want_clip ? clip->h : 0.0f;
        }
    } else if (e.clip_on) {
        if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
            host_->hud_clip(host_->context, id, 0.0f, 0.0f, 0.0f, 0.0f);
        }
        e.clip_on = false;
        e.clip_x = e.clip_y = e.clip_w = e.clip_h = 0.0f;
    }
}

void UiCanvas::box(const char* id, float x, float y, float w, float h,
                   uint32_t color, uint32_t border, int z,
                   float corner_radius, uint32_t grad_color2, int grad_dir,
                   bool in_menus, const ClipRect& clip) {
    in_menus = in_menus || force_in_menus_;
    if (!ready() || w <= 0.0f || h <= 0.0f) return;
    ClipRect c = clip;
    if (tx_active_) {
        x = tx_ax_ + (x - tx_ax_) * tx_scale_ + tx_dx_;
        y = tx_ay_ + (y - tx_ay_) * tx_scale_ + tx_dy_;
        w *= tx_scale_;
        h *= tx_scale_;
        corner_radius *= tx_scale_;
        if (c.enabled) {
            c.x = tx_ax_ + (c.x - tx_ax_) * tx_scale_ + tx_dx_;
            c.y = tx_ay_ + (c.y - tx_ay_) * tx_scale_ + tx_dy_;
            c.w *= tx_scale_;
            c.h *= tx_scale_;
        }
    }
    Hasher hs;
    hs.val(1u);
    hs.val(x); hs.val(y); hs.val(w); hs.val(h);
    hs.val(color); hs.val(border); hs.val(z);
    hs.val(corner_radius); hs.val(grad_color2); hs.val(grad_dir);
    hs.val(in_menus);
    hs.val(c.enabled); hs.val(c.x); hs.val(c.y); hs.val(c.w); hs.val(c.h);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    const bool kind_changed = (e->kind != 1);
    e->kind = 1;
    if (!host_->hud_box(host_->context, id, x, y, w, h, color, border)) { forget_props(*e); return; }
    sync_common_props(*e, id, z, in_menus, &c);
    if (kind_changed || e->corner_radius != corner_radius) {
        if (corner_radius != 0.0f || e->corner_radius != 0.0f) {
            if (BLSE_HOST_HAS(host_, hud_corner_radius) && host_->hud_corner_radius)
                host_->hud_corner_radius(host_->context, id, corner_radius);
        }
        e->corner_radius = corner_radius;
    }
    if (kind_changed || e->grad_dir != grad_dir || (grad_dir != BLSE_GRADIENT_NONE && e->grad_color2 != grad_color2)) {
        if (grad_dir != BLSE_GRADIENT_NONE || e->grad_dir != BLSE_GRADIENT_NONE) {
            if (BLSE_HOST_HAS(host_, hud_gradient) && host_->hud_gradient)
                host_->hud_gradient(host_->context, id, grad_color2, grad_dir);
        }
        e->grad_dir = grad_dir;
        e->grad_color2 = grad_color2;
    }
}

void UiCanvas::line(const char* id, float x0, float y0, float x1, float y1,
                    uint32_t color, int width, int z, bool in_menus) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !BLSE_HOST_HAS(host_, hud_line) || !host_->hud_line) return;
    if (tx_active_) {
        x0 = tx_ax_ + (x0 - tx_ax_) * tx_scale_ + tx_dx_;
        y0 = tx_ay_ + (y0 - tx_ay_) * tx_scale_ + tx_dy_;
        x1 = tx_ax_ + (x1 - tx_ax_) * tx_scale_ + tx_dx_;
        y1 = tx_ay_ + (y1 - tx_ay_) * tx_scale_ + tx_dy_;
        width = static_cast<int>(std::lround(static_cast<float>(width) * tx_scale_));
    }
    width = std::clamp(width, 1, 32);
    Hasher hs;
    hs.val(2u);
    hs.val(x0); hs.val(y0); hs.val(x1); hs.val(y1);
    hs.val(color); hs.val(width); hs.val(z); hs.val(in_menus);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    e->kind = 2;
    if (!host_->hud_line(host_->context, id, x0, y0, x1, y1, color, width)) { forget_props(*e); return; }
    sync_common_props(*e, id, z, in_menus, nullptr);
}

void UiCanvas::polygon(const char* id, const float* xy, size_t count,
                       uint32_t color, uint32_t border, bool strip,
                       int z, bool in_menus) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !BLSE_HOST_HAS(host_, hud_polygon) || !host_->hud_polygon) return;
    if (!xy || count < 3) return;
    float stack_pts[256];
    const float* pts = xy;
    if (tx_active_) {
        float* dst = stack_pts;
        if (count > 128) {
            scratch_pts_.resize(count * 2);
            dst = scratch_pts_.data();
        }
        for (size_t i = 0; i < count; ++i) {
            dst[i * 2 + 0] = tx_ax_ + (xy[i * 2 + 0] - tx_ax_) * tx_scale_ + tx_dx_;
            dst[i * 2 + 1] = tx_ay_ + (xy[i * 2 + 1] - tx_ay_) * tx_scale_ + tx_dy_;
        }
        pts = dst;
    }
    Hasher hs;
    hs.val(3u);
    hs.val(count);
    hs.bytes(pts, sizeof(float) * 2 * count);
    hs.val(color); hs.val(border); hs.val(strip); hs.val(z); hs.val(in_menus);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    e->kind = 3;
    if (!host_->hud_polygon(host_->context, id, pts, count, color, border, strip ? 1 : 0)) { forget_props(*e); return; }
    sync_common_props(*e, id, z, in_menus, nullptr);
}

void UiCanvas::circle(const char* id, float cx, float cy, float radius,
                      uint32_t color, uint32_t border, int z, bool in_menus) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !BLSE_HOST_HAS(host_, hud_circle) || !host_->hud_circle) return;
    if (tx_active_) {
        cx = tx_ax_ + (cx - tx_ax_) * tx_scale_ + tx_dx_;
        cy = tx_ay_ + (cy - tx_ay_) * tx_scale_ + tx_dy_;
        radius *= tx_scale_;
    }
    if (radius <= 0.0f) return;
    Hasher hs;
    hs.val(4u);
    hs.val(cx); hs.val(cy); hs.val(radius);
    hs.val(color); hs.val(border); hs.val(z); hs.val(in_menus);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    e->kind = 4;
    if (!host_->hud_circle(host_->context, id, cx, cy, radius, color, border)) { forget_props(*e); return; }
    sync_common_props(*e, id, z, in_menus, nullptr);
}

void UiCanvas::ring(const char* id, float cx, float cy, float radius, float inner_radius,
                    uint32_t color, uint32_t border, float start_deg, float end_deg,
                    int z, bool in_menus) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !BLSE_HOST_HAS(host_, hud_ring) || !host_->hud_ring) return;
    if (tx_active_) {
        cx = tx_ax_ + (cx - tx_ax_) * tx_scale_ + tx_dx_;
        cy = tx_ay_ + (cy - tx_ay_) * tx_scale_ + tx_dy_;
        radius *= tx_scale_;
        inner_radius *= tx_scale_;
    }
    if (radius <= 0.0f || inner_radius <= 0.0f || inner_radius >= radius) return;
    Hasher hs;
    hs.val(5u);
    hs.val(cx); hs.val(cy); hs.val(radius); hs.val(inner_radius);
    hs.val(color); hs.val(border); hs.val(start_deg); hs.val(end_deg);
    hs.val(z); hs.val(in_menus);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    e->kind = 5;
    if (!host_->hud_ring(host_->context, id, cx, cy, radius, inner_radius, color, border, start_deg, end_deg)) { forget_props(*e); return; }
    sync_common_props(*e, id, z, in_menus, nullptr);
}

void UiCanvas::sprite(const char* id, const char* path, float x, float y, float w, float h,
                      uint32_t color, int z, float rotate_deg, bool in_menus,
                      float u0, float v0, float u1, float v1, const ClipRect& clip) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !path || !path[0] || w <= 0.0f || h <= 0.0f) return;
    if (!BLSE_HOST_HAS(host_, hud_sprite) || !host_->hud_sprite) return;
    ClipRect c = clip;
    if (tx_active_) {
        x = tx_ax_ + (x - tx_ax_) * tx_scale_ + tx_dx_;
        y = tx_ay_ + (y - tx_ay_) * tx_scale_ + tx_dy_;
        w *= tx_scale_;
        h *= tx_scale_;
        if (c.enabled) {
            c.x = tx_ax_ + (c.x - tx_ax_) * tx_scale_ + tx_dx_;
            c.y = tx_ay_ + (c.y - tx_ay_) * tx_scale_ + tx_dy_;
            c.w *= tx_scale_;
            c.h *= tx_scale_;
        }
    }
    // BLSE takes no picture that begins or ends outside the screen: only the part on it is drawn.
    if (rotate_deg == 0.0f && (x < 0.0f || y < 0.0f || x + w > 1.0f || y + h > 1.0f)) {
        auto cut = [](float& from, float& size, float& t0, float& t1) {
            const float a = clampf(from, 0.0f, 1.0f), b = clampf(from + size, 0.0f, 1.0f);
            if (b <= a) return false;
            const float per = (t1 - t0) / size;
            t1 = t0 + (b - from) * per;
            t0 += (a - from) * per;
            from = a;
            size = b - a;
            return true;
        };
        if (!cut(x, w, u0, u1) || !cut(y, h, v0, v1)) return;
    }
    Hasher path_hs;
    path_hs.str(path);
    const uint64_t ph = path_hs.value();
    Hasher hs;
    hs.val(7u);
    hs.val(ph); hs.val(x); hs.val(y); hs.val(w); hs.val(h);
    hs.val(color); hs.val(z); hs.val(rotate_deg); hs.val(in_menus);
    hs.val(u0); hs.val(v0); hs.val(u1); hs.val(v1);
    hs.val(c.enabled); hs.val(c.x); hs.val(c.y); hs.val(c.w); hs.val(c.h);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    const bool kind_changed = (e->kind != 7);
    const bool path_changed = kind_changed || (e->path_hash != ph);
    const bool primary_changed = path_changed || e->x != x || e->y != y || e->w != w || e->h != h || e->color != color;
    e->kind = 7;
    if (primary_changed) {
        if (!host_->hud_sprite(host_->context, id, path, x, y, w, h, color)) { forget_props(*e); return; }
        e->path_hash = ph;
        e->x = x; e->y = y; e->w = w; e->h = h; e->color = color;
        if (path_changed) {
            // BLSE set_sprite resets UVs to (0,0,1,1) when kind or path changes.
            e->u0 = 0.0f; e->v0 = 0.0f; e->u1 = 1.0f; e->v1 = 1.0f;
        }
    }
    if (e->u0 != u0 || e->v0 != v0 || e->u1 != u1 || e->v1 != v1) {
        if (BLSE_HOST_HAS(host_, hud_sprite_uv) && host_->hud_sprite_uv)
            host_->hud_sprite_uv(host_->context, id, u0, v0, u1, v1);
        e->u0 = u0; e->v0 = v0; e->u1 = u1; e->v1 = v1;
    }
    if (kind_changed || e->rotate_deg != rotate_deg) {
        if (rotate_deg != 0.0f || e->rotate_deg != 0.0f) {
            if (BLSE_HOST_HAS(host_, hud_rotate) && host_->hud_rotate)
                host_->hud_rotate(host_->context, id, rotate_deg);
        }
        e->rotate_deg = rotate_deg;
    }
    sync_common_props(*e, id, z, in_menus, &c);
}

void UiCanvas::text(const char* id, const char* str, float x, float y,
                    uint32_t color, int size_px, const char* face,
                    int weight, int flags, int align, int valign,
                    int z, float wrap_w, float line_spacing,
                    bool in_menus, const ClipRect& clip, const TextArc* arc) {
    in_menus = in_menus || force_in_menus_;
    if (!ready() || !str) return;
    ClipRect c = clip;
    TextArc a = arc ? *arc : TextArc{};
    if (tx_active_) {
        a.radius *= tx_scale_;
        x = tx_ax_ + (x - tx_ax_) * tx_scale_ + tx_dx_;
        y = tx_ay_ + (y - tx_ay_) * tx_scale_ + tx_dy_;
        size_px = static_cast<int>(std::lround(static_cast<float>(size_px) * tx_scale_));
        wrap_w *= tx_scale_;
        if (c.enabled) {
            c.x = tx_ax_ + (c.x - tx_ax_) * tx_scale_ + tx_dx_;
            c.y = tx_ay_ + (c.y - tx_ay_) * tx_scale_ + tx_dy_;
            c.w *= tx_scale_;
            c.h *= tx_scale_;
        }
    }
    size_px = std::clamp(size_px, 8, 96);
    str = lang::tr(str);
    use_face_for(str, face, size_px, flags);
    if (optical_center_ && valign == 1 && vp_.height > 0 && !arc) {
        // Offset of the letters' middle below the line box's middle, as a share of the font size, from
        // the faces' Windows metrics (tools: fontTools, usWinAscent/Descent, cap and x height).
        float k = 0.0f;
        if (face && (std::strstr(face, "Cinzel") || std::strstr(face, "Caps") || std::strstr(face, "Titles"))) k = -0.036f;
        else if (face && (std::strstr(face, "Cormorant") || std::strstr(face, "GiltUI Text"))) k = 0.085f;
        y -= k * static_cast<float>(size_px) / static_cast<float>(vp_.height);
    }
    const float eff_wrap = std::clamp(wrap_w, 0.0f, 1.0f);
    const float eff_ls = (line_spacing >= 0.5f && line_spacing <= 4.0f) ? line_spacing : 1.0f;
    Hasher font_hs;
    font_hs.str(face); font_hs.val(weight); font_hs.val(flags);
    const uint64_t fh = font_hs.value();
    Hasher hs;
    hs.val(6u);
    hs.str(str); hs.val(x); hs.val(y); hs.val(color); hs.val(size_px);
    hs.val(fh); hs.val(align); hs.val(valign);
    hs.val(z); hs.val(eff_wrap); hs.val(eff_ls); hs.val(in_menus);
    hs.val(c.enabled); hs.val(c.x); hs.val(c.y); hs.val(c.w); hs.val(c.h);
    Hasher arc_hs;
    arc_hs.val(a.radius); arc_hs.val(a.angle); arc_hs.val(a.spacing); arc_hs.val(a.inside);
    const uint64_t ah = a.radius > 0.0f ? arc_hs.value() : 0;
    hs.val(ah);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    const bool kind_changed = (e->kind != 6);
    e->kind = 6;
    if (!host_->hud_set(host_->context, id, str, x, y, color, size_px)) { forget_props(*e); return; }
    if (kind_changed || e->font_hash != fh) {
        if (BLSE_HOST_HAS(host_, hud_font) && host_->hud_font) host_->hud_font(host_->context, id, face, weight, flags);
        e->font_hash = fh;
    }
    if (e->align != align) {
        if (BLSE_HOST_HAS(host_, hud_align) && host_->hud_align) host_->hud_align(host_->context, id, align);
        e->align = align;
    }
    if (e->valign != valign) {
        if (BLSE_HOST_HAS(host_, hud_valign) && host_->hud_valign) host_->hud_valign(host_->context, id, valign);
        e->valign = valign;
    }
    if (e->wrap_w != eff_wrap || e->line_spacing != eff_ls) {
        if (BLSE_HOST_HAS(host_, hud_wrap) && host_->hud_wrap) host_->hud_wrap(host_->context, id, eff_wrap, eff_ls);
        e->wrap_w = eff_wrap;
        e->line_spacing = eff_ls;
    }
    if (e->arc_hash != ah) {
        if (has_arc_text()) host_->hud_text_arc(host_->context, id, a.radius, a.angle, a.spacing, a.inside ? BLSE_ARC_INSIDE : 0);
        e->arc_hash = ah;
    }
    sync_common_props(*e, id, z, in_menus, &c);
}

void UiCanvas::clickable(const char* id, bool enabled) {
    if (!host_ || !id || !id[0]) return;
    if (!BLSE_HOST_HAS(host_, hud_clickable) || !host_->hud_clickable) return;
    Hasher id_hs;
    id_hs.str(id);
    const int32_t idx = find_element(id, id_hs.value());
    if (idx >= 0) {
        ElementEntry& e = elements_[static_cast<size_t>(idx)];
        if (e.has_clickable && e.clickable == enabled) return;
        host_->hud_clickable(host_->context, id, enabled ? 1 : 0);
        e.clickable = enabled;
        e.has_clickable = true;
        return;
    }
    host_->hud_clickable(host_->context, id, enabled ? 1 : 0);
}

void UiCanvas::input(const char* id, float x, float y, float w, float h,
                     const char* text_override, int size_px, int max_chars,
                     uint32_t bg, uint32_t border, uint32_t text_color,
                     const char* hint, int z, bool in_menus,
                     const char* face, int weight, int flags, int align) {
    in_menus = in_menus || force_in_menus_;
    if (!host_ || !id || !id[0] || w <= 0.0f || h <= 0.0f) return;
    if (!BLSE_HOST_HAS(host_, hud_input) || !host_->hud_input) return;
    if (tx_active_) {
        x = tx_ax_ + (x - tx_ax_) * tx_scale_ + tx_dx_;
        y = tx_ay_ + (y - tx_ay_) * tx_scale_ + tx_dy_;
        w *= tx_scale_;
        h *= tx_scale_;
        size_px = static_cast<int>(std::lround(static_cast<float>(size_px) * tx_scale_));
    }
    size_px = std::clamp(size_px, 8, 96);
    max_chars = std::clamp(max_chars, 1, 255);
    hint = lang::tr(hint);
    use_face_for(text_override && text_override[0] ? text_override : hint, face, size_px, flags);
    Hasher font_hs;
    font_hs.str(face); font_hs.val(weight); font_hs.val(flags);
    const uint64_t fh = font_hs.value();
    Hasher hint_hs;
    hint_hs.str(hint ? hint : "");
    const uint64_t hh = hint_hs.value();
    Hasher hs;
    hs.val(8u);
    hs.val(x); hs.val(y); hs.val(w); hs.val(h);
    hs.val(text_override != nullptr);
    if (text_override) hs.str(text_override);
    hs.val(size_px); hs.val(max_chars);
    hs.val(bg); hs.val(border); hs.val(text_color);
    hs.val(hh); hs.val(z); hs.val(in_menus);
    hs.val(fh); hs.val(align);
    bool changed = false;
    ElementEntry* e = mark_and_check(id, hs.value(), changed);
    if (!e || !changed) return;

    const bool kind_changed = (e->kind != 8);
    e->kind = 8;
    if (!host_->hud_input(host_->context, id, x, y, w, h, text_override, size_px, max_chars, bg, border, text_color)) {
        if (host_->log) {
            char line[200];
            snprintf(line, sizeof(line), "GiltUI: BLSE refused input %s (%.4f %.4f %.4f %.4f size %d)", id, x, y, w, h, size_px);
            host_->log(line);
        }
        forget_props(*e);
        return;
    }
    // BLSE set_input always resets align to left (0).
    e->align = 0;
    if (kind_changed || e->hint_hash != hh) {
        if ((hint && hint[0]) || e->hint_hash != 0) {
            if (BLSE_HOST_HAS(host_, hud_hint) && host_->hud_hint) host_->hud_hint(host_->context, id, hint ? hint : "");
        }
        e->hint_hash = hh;
    }
    sync_common_props(*e, id, z, in_menus, nullptr);
    if (face && face[0] && (kind_changed || e->font_hash != fh)) {
        if (BLSE_HOST_HAS(host_, hud_font) && host_->hud_font) host_->hud_font(host_->context, id, face, weight, flags);
        e->font_hash = fh;
    }
    if (align != 0) {
        if (BLSE_HOST_HAS(host_, hud_align) && host_->hud_align) host_->hud_align(host_->context, id, align);
        e->align = align;
    }
}

void UiCanvas::diamond(const char* id, float cx, float cy, float radius_y,
                       uint32_t fill, uint32_t border, int z, bool in_menus) {
    if (radius_y <= 0.0f) return;
    float rx = radius_y * vp_.aspect();
    const float pts[8] = {
        cx,      cy - radius_y,
        cx + rx, cy,
        cx,      cy + radius_y,
        cx - rx, cy
    };
    polygon(id, pts, 4, fill, border, false, z, in_menus);
}

void UiCanvas::feather_underlay(const char* prefix, float x, float y, float w, float h,
                                float alpha, bool fade_left_to_right,
                                int layers, uint32_t step_color, int z_base) {
    if (alpha <= 0.005f || w <= 0.0f || h <= 0.0f || layers <= 0) return;
    // One pre-blurred shadow (a Gaussian-blurred box, hud_shadow.png) instead of stacked boxes, so it
    // has no edges or steps. Its darkness is what the old `layers` steps of `step_color` added up to.
    // The texture's full-strength box covers its middle 60% x 50%, so the sprite is sized to put that
    // over (x, y, w, h) and lets the falloff spread around it. Slightly toward the screen edge the
    // cluster hangs from, so the shade gathers there.
    const float step_a = static_cast<float>(step_color & 0xFFu) / 255.0f;
    const float core = clampf((1.0f - std::pow(1.0f - step_a, static_cast<float>(layers))) * 1.15f, 0.0f, 0.85f);
    const float sw = w / 0.60f, sh = h / 0.50f;
    const float shift = (fade_left_to_right ? -0.06f : 0.06f) * w;
    const float sx = x + w * 0.5f - sw * 0.5f + shift;
    const float sy = y + h * 0.5f - sh * 0.5f;
    const uint32_t tint = (step_color & 0xFFFFFF00u) |
                          static_cast<uint32_t>(std::lround(clampf(core * alpha, 0.0f, 1.0f) * 255.0f));
    char id[64];
    part_id(id, prefix, ".sh");
    sprite(id, theme::kHudShadowPath, sx, sy, sw, sh, tint, z_base);
}

void UiCanvas::soft_shadow(const char* prefix, float x, float y, float w, float h, float spread_y,
                           float strength, float alpha, int z) {
    const float a = clampf(strength * alpha, 0.0f, 1.0f);
    if (a <= 0.004f || w < 0.0f || h < 0.0f || spread_y <= 0.0f) return;
    Hasher key;
    key.val(x); key.val(y); key.val(w); key.val(h); key.val(spread_y); key.val(a); key.val(z);
    if (keep_group(prefix, key.value())) return;
    const GroupEnd group_end{this};
    const uint32_t tint = static_cast<uint32_t>(std::lround(a * 255.0f));
    const float spread_x = spread_y * vp_.aspect();
    // Columns and rows: falloff, middle, falloff. The falloff starts inside the content (up to 45% of
    // the spread, never past its middle) so there is no flat plate with an edge, only a soft blur.
    const float in_x = std::min(spread_x * 0.45f, w * 0.5f), in_y = std::min(spread_y * 0.45f, h * 0.5f);
    const float out_x = spread_x * 0.55f, out_y = spread_y * 0.55f;
    const float xs[4] = { x - out_x, x + in_x, x + w - in_x, x + w + out_x };
    const float ys[4] = { y - out_y, y + in_y, y + h - in_y, y + h + out_y };
    const float us[3][2] = { { 0.0f, 0.5f }, { 0.49f, 0.51f }, { 0.5f, 1.0f } };
    char id[64];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            const float sw = xs[c + 1] - xs[c], sh = ys[r + 1] - ys[r];
            const char part[] = {'.', 's', static_cast<char>('0' + r), static_cast<char>('0' + c), '\0'}; // 0..2
            part_id(id, prefix, part);
            if (sw <= 0.0f || sh <= 0.0f) continue;
            sprite(id, theme::kHudShadow9Path, xs[c], ys[r], sw, sh, tint, z, 0.0f, false,
                   us[c][0], us[r][0], us[c][1], us[r][1]);
        }
    }
}

void UiCanvas::sigil_ankh(const char* prefix, float cx, float cy, float alpha,
                          uint32_t color, int z_base) {
    if (alpha <= 0.005f) return;
    (void)color;
    const float w = vp_.rx(22.0f);
    const float h = vp_.ry(30.0f);
    sprite(prefix, "materials/giltui/sigil_ankh.png", cx - w * 0.5f, cy - h * 0.5f, w, h,
           mul_alpha(0xFFFFFFFFu, alpha), z_base + 1);
}

void UiCanvas::sigil_drop(const char* prefix, float cx, float cy, float alpha, int z_base) {
    if (alpha <= 0.005f) return;
    char id[64];
    const float sx = vp_.rx(1.0f);
    const float sy = vp_.ry(1.0f);

    // Convex teardrop (+15% scale): sharp tip at (cx, cy - 8.6px), bulb centered at (cx, cy + 3.4px), r = 6.0px
    constexpr int kArcPts = 19;
    float pts[2 * (1 + kArcPts)];
    float pts_sh[2 * (1 + kArcPts)];

    pts[0] = cx;
    pts[1] = cy - 8.6f * sy;
    pts_sh[0] = pts[0] + sx;
    pts_sh[1] = pts[1] + 1.5f * sy;

    const float bulb_cy = cy + 3.4f * sy;
    const float r = 6.0f;
    // Tangent angles from tip above bulb: from -29 deg clockwise through bottom to 209 deg
    const float a_start = -0.49f;
    const float a_end   = kPi + 0.49f;
    for (int i = 0; i < kArcPts; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(kArcPts - 1);
        float a = a_start + (a_end - a_start) * t;
        float x = cx + r * std::cos(a) * sx;
        float y = bulb_cy + r * std::sin(a) * sy;
        pts[(1 + i) * 2 + 0] = x;
        pts[(1 + i) * 2 + 1] = y;
        pts_sh[(1 + i) * 2 + 0] = x + sx;
        pts_sh[(1 + i) * 2 + 1] = y + 1.5f * sy;
    }

    part_id(id, prefix, ".sh");
    polygon(id, pts_sh, 1 + kArcPts, mul_alpha(theme::kInk, alpha), 0, false, z_base);

    part_id(id, prefix, ".drp");
    polygon(id, pts, 1 + kArcPts, mul_alpha(theme::kBloodDropFill, alpha),
            mul_alpha(0x00000050u, alpha), false, z_base + 1);

    // Specular liquid glint
    part_id(id, prefix, ".gl");
    circle(id, cx - 1.8f * sx, cy + 1.4f * sy, 1.35f * sy,
           mul_alpha(theme::kBloodDropGleam, alpha), 0, z_base + 2);
}

void UiCanvas::vial_bar(const char* prefix, const VialBarSpec& s) {
    if (!s.housing || !s.housing->path) {
        vial_tube(prefix, s, false);
        return;
    }
    if (s.alpha <= 0.005f) return;
    Hasher key;
    key.val(s.x); key.val(s.cy); key.val(s.value); key.val(s.trail); key.val(s.alpha); key.val(s.pulse);
    key.val(vial_time(s.time)); key.val(s.slosh); key.val(s.wave_px); key.val(s.wave_speed); key.val(s.bubbles);
    key.val(s.body_color); key.val(s.rim_color); key.val(s.shimmer_tint); key.val(s.meniscus_color);
    key.val(s.bubble_color); key.val(s.trail_color); key.val(s.cap_color); key.val(s.z_base);
    key.val(s.flip_x); key.val(s.flip_y); key.val(s.housing);
    if (keep_group(prefix, key.value())) return;
    const GroupEnd group_end{this};
    const VialHousing& hz = *s.housing;
    // The fluid fills the housing's glass window; the housing (metal, and what lies on the glass:
    // its shadows, streaks, ticks, dried blood) goes on top.
    VialBarSpec g = s;
    const float wx0 = s.flip_x ? (hz.length - hz.window_x1) : hz.window_x0;
    g.x = s.x + vp_.rx(wx0);
    g.w = vp_.rx(hz.window_x1 - hz.window_x0);
    g.h = vp_.ry(hz.window_h);
    vial_tube(prefix, g, true);

    // Low-level warning: the brass takes a faint red glow with the pulse
    const uint32_t tint = s.pulse > 0.01f ? lerp_color(0xFFFFFFFFu, 0xFF9488FFu, s.pulse * 0.40f) : 0xFFFFFFFFu;
    char id[64];
    part_id(id, prefix, ".hs");
    const float u0 = s.flip_x ? 1.0f : 0.0f, u1 = s.flip_x ? 0.0f : 1.0f;
    const float v0 = s.flip_y ? 1.0f : 0.0f, v1 = s.flip_y ? 0.0f : 1.0f;
    sprite(id, hz.path, s.x - vp_.rx(hz.margin), s.cy - vp_.ry(hz.height * 0.5f + hz.margin),
           vp_.rx(hz.length + 2.0f * hz.margin), vp_.ry(hz.height + 2.0f * hz.margin),
           mul_alpha(tint, s.alpha), s.z_base + 9, 0.0f, false, u0, v0, u1, v1);
}

void UiCanvas::vial_tube(const char* prefix, const VialBarSpec& s, bool framed) {
    if (s.alpha <= 0.005f || s.w <= 0.0f || s.h <= 0.0f) return;
    char id[64];
    const float sx = vp_.rx(1.0f);
    const float sy = vp_.ry(1.0f);
    const float a = s.alpha;
    // Cap ambient fluid ripple/caustic/bubble animation phase at 60 Hz so high-refresh displays
    // (144-300 FPS) avoid 3-5x redundant polygon/bubble updates per second while value/alpha/pulse
    // transitions still track at full native frame rate.
    const float t = vial_time(s.time);

    // Horizontally UV-crops an unrotated sprite to [clip_x0, clip_x1] without D3D9 scissor switches.
    auto cropped_sprite_x = [&](const char* sid, const char* path,
                                float rx, float ry, float rw, float rh,
                                uint32_t col, int z,
                                float u0, float v0, float u1, float v1,
                                float clip_x0, float clip_x1) {
        if (rw <= 0.0f || rh <= 0.0f) return;
        const float x0 = std::max(rx, clip_x0);
        const float x1 = std::min(rx + rw, clip_x1);
        if (x1 <= x0) return;
        const float t0 = (x0 - rx) / rw;
        const float t1 = (x1 - rx) / rw;
        const float cu0 = u0 + (u1 - u0) * t0;
        const float cu1 = u0 + (u1 - u0) * t1;
        sprite(sid, path, x0, ry, x1 - x0, rh, col, z, 0.0f, false, cu0, v0, cu1, v1);
    };

    // --- Tube geometry. Rounded shapes start one radius left of s.x and are clipped at s.x,
    //     so the left (open) end is flat and only the right end is a dome.
    const float half_h = s.h * 0.5f;
    const float y0 = s.cy - half_h;
    const float dome_rx = half_h * vp_.aspect();          // dome radius in x fractions
    const float x_end = s.x + s.w;
    const float x_dome = std::max(s.x, x_end - dome_rx);  // where the straight glass meets the dome

    const uint32_t cap_col = s.pulse > 0.01f
        ? lerp_color(s.cap_color, theme::kBloodPulse, s.pulse * 0.65f)
        : s.cap_color;

    if (framed) {
        // 1-2. Inside the housing's window: dark smoked glass behind the fluid, rounded at both ends
        //      (the housing hides the corners); the housing casts the shadow.
        part_id(id, prefix, ".tb");
        box(id, s.x, y0, s.w, s.h, mul_alpha(0x231B1894u, a), 0, s.z_base + 1, half_h,
            mul_alpha(0x0B0809B0u, a), BLSE_GRADIENT_VERTICAL);
    } else {
        // 1. Soft contact shadow
        part_id(id, prefix, ".sh");
        box(id, s.x - dome_rx + sx, y0 + 2.0f * sy, s.w + dome_rx, s.h,
            mul_alpha(theme::kInk, a), 0, s.z_base, half_h, 0, BLSE_GRADIENT_NONE, false,
            ClipRect{ true, s.x + sx, y0, s.w + 4.0f * sx, s.h + 4.0f * sy });

        // 2. Clear, lightly smoked glass (the world shows through the empty part) with a faint gilt rim
        part_id(id, prefix, ".tb");
        box(id, s.x - dome_rx, y0, s.w + dome_rx, s.h,
            mul_alpha(0x1A13146Cu, a), mul_alpha(0xC9A35C5Cu, a), s.z_base + 1, half_h,
            mul_alpha(0x0806077Cu, a), BLSE_GRADIENT_VERTICAL, false,
            ClipRect{ true, s.x, y0 - 2.0f * sy, s.w + 4.0f * sx, s.h + 4.0f * sy });
    }

    // --- Inner chamber: glass walls 1.5px thick (1px in a housing), the fluid starts under the lip
    //     (at the window's left end in a housing, whose rounded opening hides the corners).
    const float wall = framed ? 1.0f : 1.5f;
    const float ix = s.x + (framed ? 0.0f : 3.0f) * sx;
    const float iy = y0 + wall * sy;
    const float ih = std::max(2.0f * sy, s.h - 2.0f * wall * sy);
    const float ix_end = x_end - wall * sx;
    const float ry_in = ih * 0.5f;
    const float rx_in = ry_in * vp_.aspect();
    const float clx = framed ? std::min(ix_end, ix + rx_in) : ix; // centre of left dome (framed housings)
    const float ccx = std::max(clx, ix_end - rx_in);              // centre of right dome
    auto chamber_left = [&](float y) {
        if (!framed) return ix;
        float dy = clampf((y - s.cy) / ry_in, -1.0f, 1.0f);
        return clx - rx_in * std::sqrt(std::max(0.0f, 1.0f - dy * dy));
    };
    auto chamber_right = [&](float y) {
        float dy = clampf((y - s.cy) / ry_in, -1.0f, 1.0f);
        return ccx + rx_in * std::sqrt(std::max(0.0f, 1.0f - dy * dy));
    };

    const float val = clampf(s.value, 0.0f, 1.0f);
    const float trl = clampf(s.trail, val, 1.0f);
    const float slosh = clampf(s.slosh, 0.0f, 1.0f);
    const float wave_px = s.wave_px * (1.0f + 1.4f * slosh);
    // The fill maps a little past the dome so that at 100% even the troughs of the ripple fill it.
    const float reach = (ix_end - ix) + (wave_px + 3.5f) * sx;

    // 3. Delayed drain trail behind the fluid (straight cut, rounded only inside the dome)
    if (trl > val + 0.004f) {
        part_id(id, prefix, ".tr");
        if (s.flip_x) {
            const float tr_w = reach * trl;
            const float tr_x = std::max(ix, ix_end - tr_w);
            box(id, ix, iy, ix_end - ix + rx_in, ih,
                mul_alpha(s.trail_color, a), 0, s.z_base + 2, ry_in, 0, BLSE_GRADIENT_NONE, false,
                ClipRect{ true, tr_x, iy - sy, ix_end - tr_x, ih + 2.0f * sy });
        } else {
            box(id, ix - rx_in, iy, ix_end - ix + rx_in, ih,
                mul_alpha(s.trail_color, a), 0, s.z_base + 2, ry_in, 0, BLSE_GRADIENT_NONE, false,
                ClipRect{ true, ix, iy - sy, reach * trl, ih + 2.0f * sy });
        }
    }

    // Where the empty glass starts: just under the fluid's surface. Steady while the level holds (the
    // ripples are ignored), so the stains do not change every frame.
    const float stain_from = val > 0.003f ? ix + reach * val - (wave_px + 2.5f) * sx : s.x;
    const float stain_to   = val > 0.003f ? ix_end - reach * val + (wave_px + 2.5f) * sx : x_end;
    if (val > 0.003f) {
        // 4. Fluid body: one quad strip from the anchored end to a living surface.
        const float fx = s.flip_x
            ? (ix_end - reach * val - 0.45f * std::sin(t * 1.3f) * sx)
            : (ix + reach * val + 0.45f * std::sin(t * 1.3f) * sx);
        const float slosh_tilt = slosh * std::sin(t * 8.5f * s.wave_speed) * 5.0f;
        const float tw = t * s.wave_speed;
        constexpr int kRows = 13;
        float body[kRows * 4];
        float surf[kRows * 4];
        float min_edge = 1e9f;
        float max_edge = -1e9f;
        bool surface_free = false;
        for (int k = 0; k < kRows; ++k) {
            const float yn = static_cast<float>(k) / static_cast<float>(kRows - 1);
            const float y = iy + ih * yn;
            const float c = 2.0f * yn - 1.0f;
            const float w1 = std::sin(yn * 4.2f + tw * 2.4f);
            const float w2 = std::sin(yn * 8.0f - tw * 3.3f + 1.7f);
            const float px = (0.72f * w1 + 0.28f * w2) * wave_px   // ripples
                           + (1.0f - c * c) * 1.0f - 1.0f          // slightly convex front, walls trail
                           + slosh_tilt * c;                       // slosh tilt
            const float lim_l = chamber_left(y);
            const float lim_r = chamber_right(y);
            if (s.flip_x) {
                const float edge = fx - px * sx;
                float xl = std::max(edge, lim_l);
                if (edge > lim_l + 0.3f * sx) surface_free = true;
                xl = std::min(xl, lim_r);
                max_edge = std::max(max_edge, xl);
                body[k * 4 + 0] = xl;     body[k * 4 + 1] = y;
                body[k * 4 + 2] = lim_r;  body[k * 4 + 3] = y;
                surf[k * 4 + 0] = xl;                            surf[k * 4 + 1] = y;
                surf[k * 4 + 2] = std::min(lim_r, xl + 1.1f * sx); surf[k * 4 + 3] = y;
            } else {
                const float edge = fx + px * sx;
                float xr = std::min(edge, lim_r);
                if (edge < lim_r - 0.3f * sx) surface_free = true;
                xr = std::max(xr, lim_l);
                min_edge = std::min(min_edge, xr);
                body[k * 4 + 0] = lim_l;  body[k * 4 + 1] = y;
                body[k * 4 + 2] = xr;     body[k * 4 + 3] = y;
                surf[k * 4 + 0] = std::max(lim_l, xr - 1.1f * sx); surf[k * 4 + 1] = y;
                surf[k * 4 + 2] = xr;                              surf[k * 4 + 3] = y;
            }
        }

        uint32_t body_c = s.body_color;
        uint32_t rim_c = s.rim_color;
        if (s.pulse > 0.01f) {
            body_c = lerp_color(body_c, theme::kBloodPulse, s.pulse * 0.30f);
            rim_c = lerp_color(rim_c, theme::kBloodPulse, s.pulse * 0.45f);
        }
        part_id(id, prefix, ".fl");
        polygon(id, body, kRows * 2, mul_alpha(body_c, a), 0, true, s.z_base + 3);

        // 5. Wall rim & caustics — UV-cropped (zero D3D9 scissor switches) and grouped by texture
        //    on distinct Z-layers (rm=z+4, lc/rc=z+5, ca/cb=z+6) so Health & Blood vials batch
        //    together into 1 D3D9 draw call per texture instead of 10-12 separate flushes.
        const float cw = s.flip_x ? (ix_end - max_edge - 1.0f * sx) : (min_edge - ix - 1.0f * sx);
        if (s.flip_x) {
            // Right dome rim cap (filled anchored end)
            if (framed && max_edge < ix_end - 0.5f * sx && rx_in > 0.0f) {
                const float rclip_x = std::max(max_edge + 0.5f * sx, ccx);
                const float rclip_w = ix_end - rclip_x;
                if (rclip_w > 0.5f * sx) {
                    part_id(id, prefix, ".rc");
                    cropped_sprite_x(id, theme::kVialRimCapPath, ccx, iy, rx_in, ih,
                                     mul_alpha(rim_c, a), s.z_base + 5, 0.0f, 0.0f, 1.0f, 1.0f,
                                     rclip_x, rclip_x + rclip_w);
                }
            }
            const float rim_end = framed ? ccx : ix_end;
            const float rim_start = (max_edge <= clx ? clx : max_edge + 1.0f * sx);
            const float rim_w = rim_end - rim_start;
            if (rim_w > 1.0f * sx) {
                part_id(id, prefix, ".rm");
                cropped_sprite_x(id, theme::kVialRimPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(rim_c, a), s.z_base + 4, 0.0f, 0.0f, 1.0f, 1.0f,
                                 rim_start, rim_start + rim_w);
            }
            const float level_x = fx + (wave_px + 1.0f + 5.0f * slosh) * sx;
            if (framed && level_x < clx - 0.5f * sx && rx_in > 0.0f) {
                const float lx = std::max(level_x, ix);
                part_id(id, prefix, ".lc");
                cropped_sprite_x(id, theme::kVialRimCapPath, ix, iy, rx_in, ih,
                                 mul_alpha(rim_c, a), s.z_base + 5, 1.0f, 0.0f, 0.0f, 1.0f,
                                 lx, clx);
            }
            if (cw > 2.0f * sx) {
                const float fl_x0 = max_edge + 1.0f * sx;
                const float fl_x1 = fl_x0 + cw;
                const float ua = std::fmod(t * 0.045f, 1.0f) * 0.5f;
                part_id(id, prefix, ".ca");
                cropped_sprite_x(id, theme::kVialShimmerPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(s.shimmer_tint, a * 0.85f), s.z_base + 6,
                                 ua + 0.5f, 0.0f, ua, 1.0f, fl_x0, fl_x1);
                const float ub = std::fmod(t * 0.07f + 0.37f, 1.0f) * 0.5f;
                part_id(id, prefix, ".cb");
                cropped_sprite_x(id, theme::kVialShimmerPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(s.shimmer_tint, a * 0.50f), s.z_base + 6,
                                 ub, 1.0f, ub + 0.5f, 0.0f, fl_x0, fl_x1);
            }
        } else {
            if (framed && min_edge > ix + 0.5f * sx && rx_in > 0.0f) {
                const float lclip_w = std::min(min_edge - 0.5f * sx, clx) - ix;
                if (lclip_w > 0.5f * sx) {
                    part_id(id, prefix, ".lc");
                    cropped_sprite_x(id, theme::kVialRimCapPath, ix, iy, rx_in, ih,
                                     mul_alpha(rim_c, a), s.z_base + 5, 1.0f, 0.0f, 0.0f, 1.0f,
                                     ix, ix + lclip_w);
                }
            }
            const float rim_start = framed ? clx : ix;
            const float rim_w = (min_edge >= ccx ? ccx : min_edge - 1.0f * sx) - rim_start;
            if (rim_w > 1.0f * sx) {
                part_id(id, prefix, ".rm");
                cropped_sprite_x(id, theme::kVialRimPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(rim_c, a), s.z_base + 4, 0.0f, 0.0f, 1.0f, 1.0f,
                                 rim_start, rim_start + rim_w);
            }
            const float level_x = fx - (wave_px + 1.0f + 5.0f * slosh) * sx;
            if (level_x > ccx + 0.5f * sx && rx_in > 0.0f) {
                part_id(id, prefix, ".rc");
                cropped_sprite_x(id, theme::kVialRimCapPath, ccx, iy, rx_in, ih,
                                 mul_alpha(rim_c, a), s.z_base + 5, 0.0f, 0.0f, 1.0f, 1.0f,
                                 ccx, std::min(level_x, ix_end));
            }
            if (cw > 2.0f * sx) {
                const float fl_x0 = ix;
                const float fl_x1 = ix + cw;
                const float ua = std::fmod(t * 0.045f, 1.0f) * 0.5f;
                part_id(id, prefix, ".ca");
                cropped_sprite_x(id, theme::kVialShimmerPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(s.shimmer_tint, a * 0.85f), s.z_base + 6,
                                 ua, 0.0f, ua + 0.5f, 1.0f, fl_x0, fl_x1);
                const float ub = std::fmod(t * 0.07f + 0.37f, 1.0f) * 0.5f;
                part_id(id, prefix, ".cb");
                cropped_sprite_x(id, theme::kVialShimmerPath, ix, iy, ix_end - ix, ih,
                                 mul_alpha(s.shimmer_tint, a * 0.50f), s.z_base + 6,
                                 ub + 0.5f, 1.0f, ub, 0.0f, fl_x0, fl_x1);
            }
        }

        // 6. Bubbles: each slot rises from the bottom, wobbles, and pops at the top.
        //    Idle/faded slots stay parked at alpha 0 so BLSE skips drawing them in O(1) without
        //    triggering HudOverlay::remove() + rebuild_index() + stable_sort() every ~0.3s.
        const uint64_t seed64 = name_seed(prefix);
        const uint32_t seed = static_cast<uint32_t>(seed64 ^ (seed64 >> 32));
        const float bx_lo = s.flip_x ? (std::max(max_edge, clx) + 2.5f * sx) : (ix + 3.0f * sx);
        const float bx_hi = s.flip_x ? (ix_end - 3.0f * sx) : (std::min(min_edge, ccx) - 2.5f * sx);
        const int n_bub = std::clamp(s.bubbles, 0, 8);
        const bool can_bub = (bx_hi > bx_lo + 2.0f * sx);
        for (int i = 0; i < n_bub; ++i) {
            const char part[] = {'.', 'b', 'b', static_cast<char>('0' + i), '\0'}; // 0..7
            part_id(id, prefix, part);
            if (!can_bub) {
                circle(id, ix, s.cy, 0.001f, 0x00000000u, 0, s.z_base + 7);
                continue;
            }
            const uint32_t ui = static_cast<uint32_t>(i);
            const float period = 1.2f + 1.5f * hash01(seed, ui * 8u + 1u);
            const float ph = t / period + hash01(seed, ui * 8u + 2u);
            const uint32_t cyc = static_cast<uint32_t>(static_cast<int64_t>(std::floor(ph)));
            const float f = ph - std::floor(ph);
            if (hash01(seed ^ (cyc * 0x9E3779B9u), ui * 8u + 3u) < 0.25f) {
                circle(id, ix, s.cy, 0.001f, 0x00000000u, 0, s.z_base + 7);
                continue; // idle cycle
            }
            const float r = (0.75f + 0.8f * hash01(seed + cyc * 131u, ui * 8u + 4u)) * sy;
            float bx = bx_lo + (bx_hi - bx_lo) * hash01(seed + cyc * 977u, ui * 8u + 5u);
            bx += std::sin(f * 9.4f + static_cast<float>(i)) * 0.7f * sx;
            const float y_bot = iy + ih - r - 0.6f * sy;
            const float y_top = iy + r + 0.6f * sy;
            const float by = y_bot + (y_top - y_bot) * std::pow(f, 1.35f);
            const float fade = smooth01(f / 0.14f) * (1.0f - smooth01((f - 0.80f) / 0.20f));
            if (fade < 0.03f) {
                circle(id, ix, s.cy, 0.001f, 0x00000000u, 0, s.z_base + 7);
                continue;
            }
            circle(id, bx, by, r, mul_alpha(s.bubble_color, a * fade), 0, s.z_base + 7);
        }

        // 7. Bright meniscus line riding the surface (only while the surface is visible)
        if (surface_free) {
            part_id(id, prefix, ".mn");
            polygon(id, surf, kRows * 2, mul_alpha(s.meniscus_color, a * 0.65f), 0, true, s.z_base + 7);
        }
    }

    if (framed) {
        // Dried blood left on the glass where the fluid has drained (housing's stain image)
        if (s.housing && s.housing->stain_path) {
            const float u0 = s.flip_x ? 1.0f : 0.0f, u1 = s.flip_x ? 0.0f : 1.0f;
            const float v0 = s.flip_y ? 1.0f : 0.0f, v1 = s.flip_y ? 0.0f : 1.0f;
            if (s.flip_x && stain_to > s.x) {
                const float to = std::min(stain_to, x_end);
                part_id(id, prefix, ".st");
                cropped_sprite_x(id, s.housing->stain_path, s.x, y0, s.w, s.h,
                                 mul_alpha(0xFFFFFFFFu, a), s.z_base + 8, u0, v0, u1, v1, s.x, to);
            } else if (!s.flip_x && stain_from < x_end) {
                const float from = std::max(stain_from, s.x);
                part_id(id, prefix, ".st");
                cropped_sprite_x(id, s.housing->stain_path, s.x, y0, s.w, s.h,
                                 mul_alpha(0xFFFFFFFFu, a), s.z_base + 8, u0, v0, u1, v1, from, x_end);
            }
        }
        return; // the housing image carries the glass reflections and the end caps
    }

    // 8. Glass reflections over fluid and empty glass alike: a stretched straight section plus a
    //    dome drawn r wide and 2r tall so it stays round.
    if (x_dome > s.x) {
        part_id(id, prefix, ".gl");
        sprite(id, theme::kVialGlassBodyPath, s.x, y0, x_dome - s.x, s.h,
               mul_alpha(0xFFFFFFFFu, a), s.z_base + 8);
    }
    part_id(id, prefix, ".gd");
    sprite(id, theme::kVialGlassCapPath, x_dome, y0, x_end - x_dome, s.h,
           mul_alpha(0xFFFFFFFFu, a), s.z_base + 8);

    // 9. Gilt lip at the open (left) end of the tube, with a thin second ring
    const float cap_w = 5.0f * sx;
    const float cap_h = s.h + 4.0f * sy;
    const float cap_y = s.cy - cap_h * 0.5f;
    part_id(id, prefix, ".cl");
    box(id, s.x - 1.0f * sx, cap_y, cap_w, cap_h,
        mul_alpha(lighten_color(cap_col, 0.20f), a),
        mul_alpha(0x0B0709C8u, a),
        s.z_base + 9, 1.6f * sy,
        mul_alpha(0x5A4424F0u, a),
        BLSE_GRADIENT_VERTICAL);

    part_id(id, prefix, ".cl2");
    line(id, s.x + cap_w + 1.0f * sx, y0, s.x + cap_w + 1.0f * sx, y0 + s.h,
         mul_alpha(with_alpha(cap_col, 0xB0), a), 1, s.z_base + 9);
}

void UiCanvas::medallion(const char* prefix, const MedallionSpec& m) {
    if (m.alpha <= 0.005f || m.scale <= 0.1f) return;
    char id[64];
    const float sy = vp_.ry(1.0f) * m.scale;
    const float sx = vp_.rx(1.0f) * m.scale;

    // 1. Silky smooth radial Gaussian glow sprite (zero flat-circle rim banding)
    if (m.active) {
        float pulse = 0.72f + 0.16f * m.breath;
        float gw = 104.0f * sx;
        float gh = 104.0f * sy;
        part_id(id, prefix, ".glw");
        uint32_t gc = with_alpha(m.tint, static_cast<uint8_t>(std::clamp(pulse * m.alpha * 175.0f, 0.0f, 255.0f)));
        sprite(id, theme::kMedallionGlowPath, m.cx - gw * 0.5f, m.cy - gh * 0.5f, gw, gh, gc, m.z_base);
    }

    // 2. Obsidian backplate disc (r = 28px)
    part_id(id, prefix, ".bk");
    circle(id, m.cx, m.cy, 28.0f * sy, mul_alpha(theme::kMedallionBack, m.alpha), 0, m.z_base + 3);

    // 3. Gilt bezel ring (r 30 -> 27.5)
    part_id(id, prefix, ".bz");
    ring(id, m.cx, m.cy, 30.0f * sy, 27.5f * sy,
         mul_alpha(theme::kGilt, m.alpha), mul_alpha(0x00000060u, m.alpha),
         0.0f, 360.0f, m.z_base + 5);

    // 4. Real duration arc (ONLY when real timing is known; never faked)
    if (m.active && m.has_duration) {
        float rem = clampf(m.remaining, 0.0f, 1.0f);
        part_id(id, prefix, ".atrk");
        ring(id, m.cx, m.cy, 34.0f * sy, 32.0f * sy,
             mul_alpha(0xFFFFFF18u, m.alpha), 0, 0.0f, 360.0f, m.z_base + 4);
        if (rem > 0.005f) {
            part_id(id, prefix, ".arc");
            ring(id, m.cx, m.cy, 34.0f * sy, 32.0f * sy,
                 mul_alpha(m.tint, m.alpha), 0, 0.0f, rem * 360.0f, m.z_base + 6);

            // Luminous tip bead at arc head
            float rad = (rem * 360.0f - 90.0f) * (kPi / 180.0f);
            float bx = m.cx + 33.0f * sx * std::cos(rad);
            float by = m.cy + 33.0f * sy * std::sin(rad);
            part_id(id, prefix, ".tip");
            circle(id, bx, by, 2.5f * sy, mul_alpha(lighten_color(m.tint, 0.35f), m.alpha), 0, m.z_base + 7);
        }
    }

    // 5. Centered 50x50 sculpted discipline PNG sprite (clean ~6.4px obsidian margin inside r=27.5 bezel)
    if (m.sprite_path && m.sprite_path[0]) {
        float sw = 50.0f * sx;
        float sh = 50.0f * sy;
        part_id(id, prefix, ".ico");
        uint32_t scol = mul_alpha(0xFFFFFFFFu, m.alpha);
        sprite(id, m.sprite_path, m.cx - sw * 0.5f, m.cy - sh * 0.5f, sw, sh, scol, m.z_base + 4);
    }

    // 7. Tracked Cinzel caption beneath medallion (y = cy + 44px)
    if (m.caption && m.caption[0]) {
        part_id(id, prefix, ".cap");
        text(id, m.caption, m.cx, m.cy + 44.0f * sy,
             mul_alpha(theme::kGiltCaption, m.alpha),
             vp_.font_px(13.0f), m.font_display, 700, 0, 1, 1, m.z_base + 8);
    }
}

void UiCanvas::sprite_shadowed(const char* prefix, const char* path, float x, float y, float w, float h,
                               uint32_t tint, float alpha, float shadow_dx_px, float shadow_dy_px,
                               int z_base, bool flip_x, bool flip_y) {
    if (alpha <= 0.005f || !path || !path[0] || w <= 0.0f || h <= 0.0f) return;
    char id[64];
    const float u0 = flip_x ? 1.0f : 0.0f, u1 = flip_x ? 0.0f : 1.0f;
    const float v0 = flip_y ? 1.0f : 0.0f, v1 = flip_y ? 0.0f : 1.0f;

    part_id(id, prefix, ".sh");
    sprite(id, path, x + vp_.rx(shadow_dx_px), y + vp_.ry(shadow_dy_px), w, h,
           mul_alpha(theme::kSpriteShadow, alpha), z_base, 0.0f, false, u0, v0, u1, v1);

    part_id(id, prefix, ".fg");
    sprite(id, path, x, y, w, h, mul_alpha(tint, alpha), z_base + 1, 0.0f, false, u0, v0, u1, v1);
}

void UiCanvas::procedural_dagger(const char* prefix, float x, float y, float w, float h,
                                 uint32_t tint, float alpha, int z_base) {
    if (alpha <= 0.005f || w <= 0.0f || h <= 0.0f) return;
    char id[64];
    const float cx = x + w * 0.5f;
    const float cy = y + h * 0.5f;
    const float sx = vp_.rx(1.0f);
    const float sy = vp_.ry(1.0f);

    // Diagonal gothic dagger tilted 20 deg up-right
    const float rad = -20.0f * (kPi / 180.0f);
    const float ca = std::cos(rad), sa = std::sin(rad);
    auto rot = [&](float lx, float ly, float& ox, float& oy) {
        ox = cx + (lx * ca - ly * sa) * sx;
        oy = cy + (lx * sa + ly * ca) * sy;
    };

    float blade[10];
    rot(-12.0f, -3.5f, blade[0], blade[1]);
    rot( 26.0f, -2.5f, blade[2], blade[3]);
    rot( 42.0f,  0.0f, blade[4], blade[5]);
    rot( 26.0f,  2.5f, blade[6], blade[7]);
    rot(-12.0f,  3.5f, blade[8], blade[9]);

    float guard[8];
    rot(-15.0f, -12.0f, guard[0], guard[1]);
    rot(-11.0f, -12.0f, guard[2], guard[3]);
    rot(-11.0f,  12.0f, guard[4], guard[5]);
    rot(-15.0f,  12.0f, guard[6], guard[7]);

    float hilt[8];
    rot(-36.0f, -3.0f, hilt[0], hilt[1]);
    rot(-15.0f, -3.0f, hilt[2], hilt[3]);
    rot(-15.0f,  3.0f, hilt[4], hilt[5]);
    rot(-36.0f,  3.0f, hilt[6], hilt[7]);

    uint32_t c = mul_alpha(tint, alpha);
    uint32_t b = mul_alpha(theme::kInk, alpha);

    part_id(id, prefix, ".bl");
    polygon(id, blade, 5, c, b, false, z_base + 1);
    part_id(id, prefix, ".gd");
    polygon(id, guard, 4, mul_alpha(theme::kGilt, alpha), b, false, z_base + 2);
    part_id(id, prefix, ".hl");
    polygon(id, hilt, 4, mul_alpha(theme::kBoneDim, alpha), b, false, z_base + 1);
}

void UiCanvas::needle_rule(const char* prefix, float cx, float y, float half_inner, float half_outer,
                           float alpha, uint32_t color, int z_base) {
    if (alpha <= 0.005f || half_inner <= 0.0f) return;
    char id[64];
    const float gap = vp_.rx(6.0f);
    const float half = std::max(half_inner, half_outer);
    const float h = vp_.ry(1.0f);
    const float y0 = y - h * 0.5f;
    const uint32_t c_mid = mul_alpha(with_alpha(color, 0xB8), alpha);
    const uint32_t c_end = with_alpha(color, 0x00);

    if (half > gap) {
        part_id(id, prefix, ".il");
        box(id, cx - half, y0, half - gap, h, c_end, 0, z_base, 0.0f, c_mid, BLSE_GRADIENT_HORIZONTAL);
        part_id(id, prefix, ".ir");
        box(id, cx + gap, y0, half - gap, h, c_mid, 0, z_base, 0.0f, c_end, BLSE_GRADIENT_HORIZONTAL);
    }
    part_id(id, prefix, ".d");
    diamond(id, cx, y, vp_.ry(2.5f), mul_alpha(color, alpha), 0, z_base + 1);
}

void UiCanvas::stealth_eye(const char* prefix, float cx, float cy, float shown, float openness,
                           float detected, int z_base) {
    shown = clampf(shown, 0.0f, 1.0f);
    if (shown <= 0.01f) return;
    char id[64];
    const float sx = vp_.rx(1.0f);
    const float sy = vp_.ry(1.0f);
    const float open = clampf(openness, 0.0f, 1.0f);
    const float det = clampf(detected, 0.0f, 1.0f);

    // Skyrim-inspired symmetric almond eye:
    // - Closed (hidden): two clean constant-thickness horizontal bars flanking the crosshair dot
    //   with generous breathing space around the dot so they never crowd or collide with it.
    // - Opening / Open: unbroken continuous upper & lower arcs offset along the exact curve normal
    //   with mitered almond corners so stroke thickness is 100% uniform everywhere (zero thinning).
    const float half_w = (8.0f + 18.0f * shown) * (1.0f - 0.04f * open);
    const uint32_t ink   = mul_alpha(lerp_color(theme::kEyeInk, theme::kEyeDetected, det), shown);
    const uint32_t shade = mul_alpha(theme::kEyeShade, shown);
    constexpr float kStrokeHalf = 0.92f;
    constexpr float kShadePad   = 1.15f;

    if (open <= 0.02f) {
        // Hidden state: crisp flanking horizontal bars clear of the center dot (dot r=2.0 + border).
        const float inner_x = 7.5f;
        const float outer_x = std::max(inner_x + 4.0f, half_w);
        auto draw_bar = [&](const char* tag, float x0, float x1) {
            const float lx = cx + x0 * sx;
            const float rx = cx + x1 * sx;
            const float sw = rx - lx;
            std::snprintf(id, sizeof(id), "%s.%ss", prefix, tag);
            box(id, lx - kShadePad * sx, cy - (kStrokeHalf + kShadePad) * sy,
                sw + (kShadePad * 2.0f) * sx, (kStrokeHalf + kShadePad) * 2.0f * sy,
                shade, 0, z_base, 0.8f * sy);
            std::snprintf(id, sizeof(id), "%s.%s", prefix, tag);
            box(id, lx, cy - kStrokeHalf * sy, sw, kStrokeHalf * 2.0f * sy,
                ink, 0, z_base + 2, 0.4f * sy);
        };
        draw_bar("ul", -outer_x, -inner_x);
        draw_bar("ur", inner_x, outer_x);
        return;
    }

    // Smoothly unfold from a slender almond slit (2.4px) to a full Skyrim-style eye (12.0px)
    // using two exact concentric circular arcs (vesica piscis) joined as one closed AA strip:
    // constant stroke thickness everywhere, zero open end-cap overlap, and smooth pointed tips.
    const float open_t = clampf((open - 0.02f) / 0.98f, 0.0f, 1.0f);
    const float eye_h = 2.4f + 9.6f * std::pow(open_t, 0.85f);
    const float R_mid = (half_w * half_w + eye_h * eye_h) / (2.0f * eye_h);
    const float D     = R_mid - eye_h;
    const float phi_mid = std::acos(clampf(D / R_mid, -1.0f, 1.0f));

    // Subtle dark sclera backing inside the circular almond aperture for crisp contrast on bright scenes.
    {
        constexpr int kBgN = 25;
        float fill_xy[kBgN * 4];
        for (int i = 0; i < kBgN; ++i) {
            const float s = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(kBgN - 1);
            const float p = s * phi_mid;
            const float px = cx + (R_mid * std::sin(p)) * sx;
            const float dy = std::max(0.0f, R_mid * std::cos(p) - D) * sy;
            fill_xy[i * 4 + 0] = px; fill_xy[i * 4 + 1] = cy - dy;
            fill_xy[i * 4 + 2] = px; fill_xy[i * 4 + 3] = cy + dy;
        }
        part_id(id, prefix, ".bg");
        polygon(id, fill_xy, kBgN * 2, mul_alpha(0x0A080C68u, shown * clampf(open_t / 0.25f, 0.0f, 1.0f)),
                0, true, z_base - 1);
    }

    // Single closed loop strip (49 pairs = 98 vertices <= 128 BLSE limit) so hud_aa_strip_fill
    // closes seamlessly across both almond tips with exact circular curvature and mitered corners.
    auto draw_almond_strip = [&](const char* tag, float half_stroke, uint32_t col, int z) {
        constexpr int kArc = 24;
        constexpr int kPairs = kArc * 2 + 1; // 49 pairs -> 98 verts
        const float w_eff = std::min(half_stroke, eye_h * 0.82f);
        const float R_out = R_mid + w_eff;
        const float R_in  = R_mid - w_eff;
        const float phi_out = std::acos(clampf(D / R_out, -1.0f, 1.0f));
        const float phi_in  = std::acos(clampf(D / R_in,  -1.0f, 1.0f));

        float pts[kPairs * 4];
        int k = 0;
        // Upper arc: left corner (s = -1) -> top -> right corner (s = +1)
        for (int i = 0; i <= kArc; ++i, ++k) {
            const float s  = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(kArc);
            const float po = s * phi_out;
            const float pi = s * phi_in;
            const float ox = R_out * std::sin(po);
            const float oy = (i == 0 || i == kArc) ? 0.0f : (D - R_out * std::cos(po));
            const float ix = R_in  * std::sin(pi);
            const float iy = (i == 0 || i == kArc) ? 0.0f : (D - R_in  * std::cos(pi));
            pts[k * 4 + 0] = cx + ox * sx; pts[k * 4 + 1] = cy + oy * sy;
            pts[k * 4 + 2] = cx + ix * sx; pts[k * 4 + 3] = cy + iy * sy;
        }
        // Lower arc: right corner -> bottom -> left corner (closes exactly onto pair 0)
        for (int i = 1; i <= kArc; ++i, ++k) {
            const float s  = 1.0f - 2.0f * static_cast<float>(i) / static_cast<float>(kArc);
            const float po = s * phi_out;
            const float pi = s * phi_in;
            const float ox = R_out * std::sin(po);
            const float oy = (i == kArc) ? 0.0f : (-D + R_out * std::cos(po));
            const float ix = R_in  * std::sin(pi);
            const float iy = (i == kArc) ? 0.0f : (-D + R_in  * std::cos(pi));
            pts[k * 4 + 0] = cx + ox * sx; pts[k * 4 + 1] = cy + oy * sy;
            pts[k * 4 + 2] = cx + ix * sx; pts[k * 4 + 3] = cy + iy * sy;
        }
        std::snprintf(id, sizeof(id), "%s.%s", prefix, tag);
        polygon(id, pts, kPairs * 2, col, 0, true, z);
    };

    draw_almond_strip("bds", kStrokeHalf + kShadePad, shade, z_base);
    draw_almond_strip("bd",  kStrokeHalf,             ink,   z_base + 2);

    // Concentric iris ring fades in gracefully once the eyelids part wide enough to hold it.
    const float iris_a = clampf((eye_h - 6.0f) / 3.2f, 0.0f, 1.0f) * shown;
    if (iris_a > 0.01f) {
        const float r_out = std::min(3.4f + 4.3f * open_t, std::max(3.4f, eye_h - 3.0f));
        const float r_in  = std::max(1.8f, r_out - 1.75f);
        part_id(id, prefix, ".irs");
        ring(id, cx, cy, (r_out + 1.05f) * sy, std::max(0.8f, r_in - 1.05f) * sy,
             mul_alpha(theme::kEyeShade, iris_a), 0, 0.0f, 360.0f, z_base + 1);
        part_id(id, prefix, ".ir");
        ring(id, cx, cy, r_out * sy, r_in * sy, mul_alpha(ink, iris_a), 0,
             0.0f, 360.0f, z_base + 2);
    }
}

} // namespace giltui
