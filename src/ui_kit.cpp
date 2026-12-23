#include "ui_kit.h"
#include "lang.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

namespace giltui {

const char* clan_seal_path(const char* clan_name, bool broken) {
    const std::string english = lang::english_clan(clan_name ? clan_name : "");
    clan_name = english.c_str();
    char k[64];
    size_t n = 0;
    if (clan_name) {
        for (const char* p = clan_name; *p && n + 1 < sizeof(k); ++p) {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (!std::isspace(c))
                k[n++] = static_cast<char>(std::tolower(c));
        }
    }
    k[n] = '\0';
    if (std::strcmp(k, "brujah") == 0) return broken ? "materials/giltui/seals/seal_brujah_broken.png" : "materials/giltui/seals/seal_brujah.png";
    if (std::strcmp(k, "gangrel") == 0) return broken ? "materials/giltui/seals/seal_gangrel_broken.png" : "materials/giltui/seals/seal_gangrel.png";
    if (std::strcmp(k, "malkavian") == 0) return broken ? "materials/giltui/seals/seal_malkavian_broken.png" : "materials/giltui/seals/seal_malkavian.png";
    if (std::strcmp(k, "nosferatu") == 0) return broken ? "materials/giltui/seals/seal_nosferatu_broken.png" : "materials/giltui/seals/seal_nosferatu.png";
    if (std::strcmp(k, "toreador") == 0) return broken ? "materials/giltui/seals/seal_toreador_broken.png" : "materials/giltui/seals/seal_toreador.png";
    if (std::strcmp(k, "tremere") == 0) return broken ? "materials/giltui/seals/seal_tremere_broken.png" : "materials/giltui/seals/seal_tremere.png";
    if (std::strcmp(k, "ventrue") == 0) return broken ? "materials/giltui/seals/seal_ventrue_broken.png" : "materials/giltui/seals/seal_ventrue.png";
    if (std::strcmp(k, "gladiusdei") == 0 || std::strcmp(k, "condotierre") == 0 || std::strcmp(k, "mercenary") == 0 ||
        std::strcmp(k, "societyofleopold") == 0 || std::strcmp(k, "inquisitor") == 0)
        return broken ? "materials/giltui/seals/seal_leopold_broken.png" : "materials/giltui/seals/seal_leopold.png";
    return broken ? "materials/giltui/seals/seal_ankh_broken.png" : "materials/giltui/seals/seal_ankh.png";
}

void draw_step_button(UiCanvas& canvas, const MenuFrame& mf, const char* id, bool plus, float cx, float cy, float size,
                      uint32_t fill, uint32_t border, uint32_t sign, float corner, int z, bool in_menus, const ClipRect& clip) {
    // Even sizes everywhere: then everything has the same middle, between two pixels. BLSE cuts box edges
    // down to whole pixels; the quarter pixel keeps rounding errors from moving one.
    const auto even = [](float px, int least) { return std::max(least, 2 * static_cast<int>(std::lround(px * 0.5f))); };
    const int mx = static_cast<int>(std::lround(cx * mf.w)), my = static_cast<int>(std::lround(cy * mf.h));
    const int side = even(size * mf.fit, 10);
    const int length = even(size * 0.42f * mf.fit, 6);
    const int thick = even(1.6f * mf.fit, 2);
    const auto part = [&](const char* part_id, int x, int y, int w, int h, uint32_t color, uint32_t edge, int pz, float radius) {
        canvas.box(part_id, (static_cast<float>(mx + x) + 0.25f) / mf.w, (static_cast<float>(my + y) + 0.25f) / mf.h,
                   static_cast<float>(w) / mf.w, static_cast<float>(h) / mf.h, color, edge, pz, radius, 0, BLSE_GRADIENT_NONE, in_menus, clip);
    };
    part(id, -side / 2, -side / 2, side, side, fill, border, z, corner);
    char pid[64];
    std::snprintf(pid, sizeof(pid), "%s.h", id);
    part(pid, -length / 2, -thick / 2, length, thick, sign, 0, z + 1, 0.0f);
    if (!plus) return;
    // In two halves: where see-through bars cross, the middle would be brighter.
    const int half = (length - thick) / 2;
    std::snprintf(pid, sizeof(pid), "%s.u", id);
    part(pid, -thick / 2, -length / 2, thick, half, sign, 0, z + 1, 0.0f);
    std::snprintf(pid, sizeof(pid), "%s.d", id);
    part(pid, -thick / 2, thick / 2, thick, half, sign, 0, z + 1, 0.0f);
}

// Width of a text in reference pixels (an estimate before the first frame, when BLSE can't measure).
float text_w_ref(const UiCanvas& canvas, const MenuFrame& mf, const char* str, int size_px,
                 const char* face, int weight, int flags) {
    if (!str || !str[0]) return 0.0f;
    float w = 0.0f, h = 0.0f;
    if (canvas.measure_text(str, size_px, face, weight, flags, w, h) && w > 0.0f) return w * mf.w / mf.fit;
    return static_cast<float>(std::strlen(str)) * static_cast<float>(size_px) * 0.5f / mf.fit;
}

int fit_px(const UiCanvas& canvas, const MenuFrame& mf, const char* str, float size, const char* face, int weight, float room, int flags) {
    const int px = mf.font(size);
    const float w = text_w_ref(canvas, mf, str, px, face, weight, flags);
    return w > room && room > 0.0f ? std::max(mf.font(size * 0.55f), static_cast<int>(static_cast<float>(px) * room / w)) : px;
}

void ListColumns::begin(int list, bool searching) {
    keep_ = searching && list == list_;
    list_ = list;
    measured_ = true;
    for (bool& s : skipped_) s = false;
    if (!keep_) for (float& w : width_) w = 0.0f;
}

void ListColumns::fit(int col, const UiCanvas& canvas, const MenuFrame& mf, const char* str, int size_px, const char* face, int weight) {
    if (keep_ || !str || !str[0]) return;
    // UiCanvas::measure_text has an exact zero-allocation cache, so no per-cell heap key is needed.
    float w = 0.0f, h = 0.0f;
    if (canvas.measure_text(str, size_px, face, weight, 0, w, h) && w > 0.0f) w = w * mf.w / mf.fit;
    else {
        w = text_w_ref(canvas, mf, str, size_px, face, weight);
        measured_ = false;
    }
    width_[col] = std::max(width_[col], w);
}

bool ListColumns::place(int n, float x0, float x1) {
    float used = 0.0f;
    int shown = 0;
    for (int i = 0; i < n; ++i) if (!skipped_[i]) { used += width_[i]; ++shown; }
    gap_ = shown > 1 ? (x1 - x0 - used) / static_cast<float>(shown - 1) : 0.0f;
    const bool fits = gap_ >= kMinGap || shown < 2;
    float first = width_[0];
    if (!fits) {
        gap_ = kMinGap;
        first = std::max(0.0f, x1 - x0 - (used - width_[0]) - gap_ * static_cast<float>(shown - 1));
    }
    float x = x0;
    for (int i = 0; i < n; ++i) {
        left_[i] = x;
        right_[i] = x;
        if (skipped_[i]) continue;
        right_[i] = x + (i == 0 ? first : width_[i]);
        x = right_[i] + gap_;
    }
    return fits;
}

// A panel: soft shadow, a dark body that deepens toward the bottom, a faint hairline border and the
// gilt corner ornaments (corner_px: their size in reference pixels).
void draw_panel_frame(UiCanvas& canvas, const MenuFrame& mf, const char* prefix,
                      float x, float y, float w, float h, float alpha, int z, float corner_px) {
    char id[48];
    std::snprintf(id, sizeof(id), "%s.sh", prefix);
    canvas.soft_shadow(id, x, y, w, h, mf.dh(26.0f), 0.55f, alpha, z - 6);
    canvas.box(prefix, x, y, w, h, mul_alpha(0x100B0CE8u, alpha), mul_alpha(0xC9A35C40u, alpha),
               z, 0.0f, mul_alpha(0x070506F4u, alpha), BLSE_GRADIENT_VERTICAL);

    // Corner ornaments with their straight lines lying on the border (the fleur reaches past the corner).
    const float cw = mf.dw(corner_px), ch = mf.dh(corner_px);
    const float ox = cw * kCornerLineFrac, oy = ch * kCornerLineFrac;
    const uint32_t col = mul_alpha(0xFFFFFFFFu, alpha);
    const float r = x + w, b = y + h;
    std::snprintf(id, sizeof(id), "%s.tl", prefix);
    draw_chrome(canvas, id, chrome::k_corner_clasp, x - ox, y - oy, cw, ch, col, z + 1, false, false);
    std::snprintf(id, sizeof(id), "%s.tr", prefix);
    draw_chrome(canvas, id, chrome::k_corner_clasp, r + ox - cw, y - oy, cw, ch, col, z + 1, true, false);
    std::snprintf(id, sizeof(id), "%s.bl", prefix);
    draw_chrome(canvas, id, chrome::k_corner_clasp, x - ox, b + oy - ch, cw, ch, col, z + 1, false, true);
    std::snprintf(id, sizeof(id), "%s.br", prefix);
    draw_chrome(canvas, id, chrome::k_corner_clasp, r + ox - cw, b + oy - ch, cw, ch, col, z + 1, true, true);
}

// A key cap sized to its key name, and what the key does, starting at x (reference px). `hit_id`
// (optional) makes the whole prompt clickable. Returns where the next prompt can start.
float draw_key_prompt(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, const char* hit_id,
                      const char* key, const char* label, float x, float cy, float alpha,
                      bool enabled, bool hovered, const char* text_face, int z) {
    const int key_px = mf.font(14.0f);
    const int lbl_px = mf.font(18.0f);
    const float kw = std::max(26.0f, text_w_ref(canvas, mf, key, key_px, text_face, 700) + 14.0f);
    const float kh = 24.0f;
    const float lw = text_w_ref(canvas, mf, label, lbl_px, text_face, 400);
    const float a = alpha * (enabled ? 1.0f : 0.36f);
    const bool hot = enabled && hovered;
    char id[48];
    if (hit_id) {
        canvas.box(hit_id, mf.x(x - 6.0f), cy - mf.dh(17.0f), mf.dw(kw + 9.0f + lw + 12.0f), mf.dh(34.0f),
                   hot ? mul_alpha(0xC9A35C18u, alpha) : 0x00000000u, 0, z, mf.dh(3.0f));
        canvas.clickable(hit_id, enabled);
    }
    std::snprintf(id, sizeof(id), "%s.k", prefix);
    canvas.box(id, mf.x(x), cy - mf.dh(kh * 0.5f), mf.dw(kw), mf.dh(kh),
               mul_alpha(0x0A0708D0u, a), mul_alpha(hot ? 0xE2C078E0u : 0xC9A35C78u, a), z + 1, mf.dh(3.0f));
    std::snprintf(id, sizeof(id), "%s.kt", prefix);
    canvas.text(id, key, mf.x(x + kw * 0.5f), cy, mul_alpha(theme::kBone, a), key_px, text_face, 700, 0, 1, 1, z + 2);
    std::snprintf(id, sizeof(id), "%s.l", prefix);
    canvas.text(id, label, mf.x(x + kw + 9.0f), cy, mul_alpha(hot ? theme::kGiltCaption : theme::kBone, a),
                lbl_px, text_face, 400, 0, 0, 1, z + 2);
    return x + kw + 9.0f + lw + 30.0f;
}

void draw_chrome(UiCanvas& canvas, const char* id, const chrome::AtlasUv& uv,
                 float x, float y, float w, float h, uint32_t tint, int z,
                 bool mirror_x, bool mirror_y, const ClipRect& clip) {
    float u0 = mirror_x ? uv.u1 : uv.u0;
    float u1 = mirror_x ? uv.u0 : uv.u1;
    float v0 = mirror_y ? uv.v1 : uv.v0;
    float v1 = mirror_y ? uv.v0 : uv.v1;
    canvas.sprite(id, chrome::kAtlasPath, x, y, w, h, tint, z, 0.0f, false, u0, v0, u1, v1, clip);
}

// ---- Menu chrome pieces shared by the menus and character creation (moved from menu_suite.cpp)

namespace {
// Points beyond the strip (mods allow more than five): gold ones laid over the first pips again.
void draw_pips_over(UiCanvas& canvas, const char* prefix, float x, float y, float total_w, float pip_h,
                    int owned, int staged, int max_pips, float alpha, int z) {
    const int n = std::clamp(owned, 0, max_pips), all = std::clamp(n + std::max(0, staged), 0, max_pips);
    char id[48];
    auto part = [&](const char* tail, const chrome::AtlasUv& uv, int from, int to) {
        if (to <= from) return;
        const float f0 = static_cast<float>(from) / static_cast<float>(max_pips), f1 = static_cast<float>(to) / static_cast<float>(max_pips);
        std::snprintf(id, sizeof(id), "%s.%s", prefix, tail);
        canvas.sprite(id, chrome::kAtlasPath, x + total_w * f0, y, total_w * (f1 - f0), pip_h, mul_alpha(0xFFFFFFFFu, alpha), z,
                      0.0f, false, uv.u0 + (uv.u1 - uv.u0) * f0, uv.v0, uv.u0 + (uv.u1 - uv.u0) * f1, uv.v1);
    };
    part("po", chrome::k_pip_over, 0, n);
    part("pq", chrome::k_pip_over_pending, n, all);
}
} // namespace

void draw_pips(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x, float y, float pip_h_ref,
               int value, int max_pips, float alpha, int z, bool pending) {
    const int n = std::clamp(value, 0, max_pips);
    const float total_w = mf.dw(static_cast<float>(max_pips) * pip_h_ref);  // square cells, any size
    const float pip_h = mf.dh(pip_h_ref);
    char id[48];
    std::snprintf(id, sizeof(id), "%s.pe", prefix);
    draw_chrome(canvas, id, chrome::k_pip_empty, x, y, total_w, pip_h,
                mul_alpha(0xFFFFFFFFu, alpha), z);
    if (n > 0) {
        float frac = static_cast<float>(n) / static_cast<float>(max_pips);
        const auto& uv = pending ? chrome::k_pip_pending : chrome::k_pip_filled;
        float u1 = uv.u0 + (uv.u1 - uv.u0) * frac;
        std::snprintf(id, sizeof(id), "%s.pf", prefix);
        canvas.sprite(id, chrome::kAtlasPath, x, y, total_w * frac, pip_h,
                      mul_alpha(0xFFFFFFFFu, alpha), z + 1, 0.0f, false, uv.u0, uv.v0, u1, uv.v1);
    }
    if (value > max_pips) draw_pips_over(canvas, prefix, x, y, total_w, pip_h, value - max_pips, 0, max_pips, alpha, z + 3);
}

void draw_pips_staged(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x, float y, float pip_h_ref,
                      int base_val, int staged_val, int max_pips, float alpha, int z) {
    const int b = std::clamp(base_val, 0, max_pips);
    const int tot = std::clamp(base_val + std::max(0, staged_val), 0, max_pips);
    const float total_w = mf.dw(static_cast<float>(max_pips) * pip_h_ref);
    const float pip_h = mf.dh(pip_h_ref);
    char id[48];
    std::snprintf(id, sizeof(id), "%s.pe", prefix);
    draw_chrome(canvas, id, chrome::k_pip_empty, x, y, total_w, pip_h,
                mul_alpha(0xFFFFFFFFu, alpha), z);
    if (b > 0) {
        const float frac = static_cast<float>(b) / static_cast<float>(max_pips);
        const auto& uv = chrome::k_pip_filled;
        const float u1 = uv.u0 + (uv.u1 - uv.u0) * frac;
        std::snprintf(id, sizeof(id), "%s.pf", prefix);
        canvas.sprite(id, chrome::kAtlasPath, x, y, total_w * frac, pip_h,
                      mul_alpha(0xFFFFFFFFu, alpha), z + 1, 0.0f, false, uv.u0, uv.v0, u1, uv.v1);
    }
    if (tot > b) {
        const float f0 = static_cast<float>(b) / static_cast<float>(max_pips);
        const float f1 = static_cast<float>(tot) / static_cast<float>(max_pips);
        const auto& uv = chrome::k_pip_pending;
        const float u0 = uv.u0 + (uv.u1 - uv.u0) * f0;
        const float u1 = uv.u0 + (uv.u1 - uv.u0) * f1;
        std::snprintf(id, sizeof(id), "%s.ps", prefix);
        canvas.sprite(id, chrome::kAtlasPath, x + total_w * f0, y, total_w * (f1 - f0), pip_h,
                      mul_alpha(0xFFFFFFFFu, alpha), z + 2, 0.0f, false, u0, uv.v0, u1, uv.v1);
    }
    const int over = std::max(0, base_val - max_pips);
    const int over_all = std::max(0, base_val + std::max(0, staged_val) - max_pips);
    if (over_all > 0) draw_pips_over(canvas, prefix, x, y, total_w, pip_h, over, over_all - over, max_pips, alpha, z + 3);
}

void draw_flat_rail(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x0, float x1, float cy,
                    float h_px, bool with_boss, float alpha, int z) {
    const float end_w = mf.dw(h_px * 1.55f);
    const float end_h = mf.dh(h_px * 1.35f);
    const float mid_h = mf.dh(h_px);
    const uint32_t col = mul_alpha(0xFFFFFFFFu, alpha);
    char id[48];

    std::snprintf(id, sizeof(id), "%s.el", prefix);
    draw_chrome(canvas, id, chrome::k_rail_end, x0, cy - end_h * 0.5f, end_w, end_h, col, z + 1);

    std::snprintf(id, sizeof(id), "%s.er", prefix);
    draw_chrome(canvas, id, chrome::k_rail_end, x1 - end_w, cy - end_h * 0.5f, end_w, end_h, col, z + 1, true, false);

    float mx0 = x0 + end_w * 0.85f;
    float mx1 = x1 - end_w * 0.85f;
    if (mx1 > mx0) {
        std::snprintf(id, sizeof(id), "%s.rm", prefix);
        draw_chrome(canvas, id, chrome::k_rail_mid, mx0, cy - mid_h * 0.5f, mx1 - mx0, mid_h, col, z);
    }

    if (with_boss) {
        const float bw = mf.dw(64.0f);
        const float bh = mf.dh(26.0f);
        const float cx = (x0 + x1) * 0.5f;
        std::snprintf(id, sizeof(id), "%s.rb", prefix);
        draw_chrome(canvas, id, chrome::k_rail_boss, cx - bw * 0.5f, cy - bh * 0.5f, bw, bh, col, z + 2);
    }
}

void draw_keycap(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, const char* label,
                 float cx, float cy, float size_u, float alpha, int z,
                 const char* font_display, bool clickable) {
    const float kw = mf.dw(size_u);
    const float kh = mf.dh(size_u);
    char id[48];
    std::snprintf(id, sizeof(id), "%s.kc", prefix);
    draw_chrome(canvas, id, chrome::k_keycap, cx - kw * 0.5f, cy - kh * 0.5f, kw, kh,
                mul_alpha(0xFFFFFFFFu, alpha), z);
    if (clickable) canvas.clickable(id, true);
    std::snprintf(id, sizeof(id), "%s.kt", prefix);
    canvas.text(id, label, cx, cy, mul_alpha(theme::kBone, alpha),
                mf.font(size_u * 0.48f), font_display, 700, 0, 1, 1, z + 1);
}

} // namespace giltui
