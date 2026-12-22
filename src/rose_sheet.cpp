#include "rose_sheet.h"

#include "rose_art.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace giltui {

using namespace rose;

const char* const RoseSheet::kPictures[5] = {
    "materials/giltui/sheet/haze.png", "materials/giltui/sheet/window.png", "materials/giltui/sheet/panes.png",
    "materials/giltui/sheet/glows.png", "materials/giltui/sheet/signs.png",
};

namespace {

enum Picture { kHaze = 0, kWindow, kPanesPic, kGlowsPic, kSigns };

constexpr float kCx = 960.0f, kCy = 575.0f; // the window's centre
constexpr float kDeg = 3.14159265f / 180.0f;
constexpr int kAttrCount = kNumAttributes;  // stats 0..8 are attributes, 9..20 abilities
constexpr int kStatCount = kNumAttributes + kNumAbilities;
constexpr int kStamina = 2;
constexpr int kSoak = 4, kResearch = 9, kPersuasion = 10;

static_assert(kNumAttributes == 9 && kNumAbilities == 12 && kNumDisciplines == 11, "rose_art.h was made for these");

// The game's feats (the order of MenuSnapshot::feats) and what they are made of. Soak: Stamina and armor.
struct Feat { const char* name; int attribute; int ability; };
constexpr Feat kFeats[14] = {
    {"Unarmed", 0, 0},     {"Melee", 0, 5},      {"Ranged", 6, 4},      {"Defense", 8, 1},     {"Soak", kStamina, -1},
    {"Lockpicking", 1, 6}, {"Sneaking", 1, 7},   {"Hacking", 8, 8},     {"Inspection", 6, 10}, {"Research", 7, 11},
    {"Persuasion", 3, 11}, {"Seduction", 5, 3},  {"Intimidate", 7, 2},  {"Haggle", 4, 9},
};

// Colours (RRGGBBAA)
constexpr uint32_t kBoneText = 0xECE0C8FFu, kGiltText = 0xD6AE64FFu, kMutedText = 0xA89A84FFu, kDimText = 0x7A6C58FFu;
constexpr uint32_t kBodyText = 0xD8CCB4FFu, kLitText = 0xFFF0CCFFu, kRedText = 0xD0504CFFu;
constexpr uint32_t kStone = 0xDEC698E0u, kStoneAside = 0xCEB68A80u; // lettering, and while something else is selected

// The columns beside the window
constexpr float kLeft = 88.0f, kRight = 1484.0f, kColumn = 348.0f;

// The lancets of the disciplines fill the left column
constexpr float kLancetsMid = 532.0f;

struct LancetRow { float x, step, scale; };
LancetRow lancet_row(size_t n) {
    if (n <= 3) return {kLeft, (kColumn - kLancetW) * 0.5f, 1.0f};
    const float scale = std::min(1.0f, (kColumn / static_cast<float>(n) - 6.0f) / kLancetW);
    return {kLeft, (kColumn - kLancetW * scale) / static_cast<float>(n - 1), scale};
}
float lancet_top(const LancetRow& row) { return kLancetsMid - kLancetH * 0.5f * row.scale; }


float ease(float x) {
    x = clampf(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

int stat_points(const MenuSnapshot& s, int stat) {
    return stat < kAttrCount ? s.attributes[stat] : s.abilities[stat - kAttrCount];
}

int humanity(const MenuSnapshot& s) { return std::clamp<int>(s.humanity, 0, 10); }
int violations(const MenuSnapshot& s) { return std::clamp<int>(s.masquerade, 0, 5); }

int feat_sum(const MenuSnapshot& s, int feat) {
    const Feat& f = kFeats[feat];
    if (feat == kSoak) return s.attributes[kStamina] + s.armor_rating + s.disciplines[5]; // Fortitude helps too
    return s.attributes[f.attribute] + s.abilities[f.ability];
}

// "Strength 5  +  Brawl 5", and what else the game counts in (clan, clothes, effects)
std::string feat_formula(const MenuSnapshot& s, int feat) {
    const Feat& f = kFeats[feat];
    char a[96];
    const StatMetaInfo& attr = kAttributeDefs[f.attribute];
    int n;
    if (feat == kSoak) {
        n = std::snprintf(a, sizeof(a), "Stamina %d  +  Armor %d", s.attributes[kStamina], s.armor_rating);
        if (s.disciplines[5] > 0) n = std::snprintf(a, sizeof(a), "Stamina %d + Armor %d + Fortitude %d", s.attributes[kStamina], s.armor_rating, s.disciplines[5]);
    } else {
        const StatMetaInfo& abil = kAbilityDefs[f.ability];
        n = std::snprintf(a, sizeof(a), "%s %d  +  %s %d", attr.display_name, s.attributes[f.attribute], abil.display_name, s.abilities[f.ability]);
    }
    std::string out(a, static_cast<size_t>(std::clamp<int>(n, 0, static_cast<int>(sizeof(a)) - 1)));
    const int more = RoseSheet::feat_value(s, feat) - feat_sum(s, feat);
    if (more != 0) {
        std::snprintf(a, sizeof(a), "  %s  %d", more > 0 ? "+" : "\xE2\x88\x92", std::abs(more));
        out += a;
        out += more > 0 ? " bonus" : " penalty";
    }
    return out;
}

std::string capitals(const char* s) {
    std::string out = s;
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return out;
}

// The smoke: six moments of a loop, two in a row. A layer shows a part of a moment over the whole
// screen, blends on to the next one and wanders about in it.
struct HazeLayer {
    const char* id;
    float part;             // of the moment's width: smaller is nearer
    float start;            // moments ahead of the clock
    float moment;           // seconds from one moment to the next
    float round_x, round_y; // seconds for wandering there and back
    bool mirrored;
    uint32_t tint, beast;   // with Humanity, and without
    float alpha;
    int z;
};
uint32_t blend(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int k = 0; k < 32; k += 8) {
        const float x = static_cast<float>((a >> k) & 0xFFu), y = static_cast<float>((b >> k) & 0xFFu);
        out |= static_cast<uint32_t>(x + (y - x) * t + 0.5f) << k;
    }
    return out;
}
constexpr HazeLayer kHazeLayers[3] = {
    {"ms.rs.hzb", 0.78f, 0.0f, 9.0f, 97.0f, 71.0f, false, 0x3B3546FFu, 0x4A1A22FFu, 0.80f, 0}, // behind the light of the glass
    {"ms.rs.hzd", 0.62f, 2.4f, 7.5f, 83.0f, 113.0f, true, 0x070608FFu, 0x0B0305FFu, 0.46f, 3}, // dark, drifting through that light
    {"ms.rs.hzf", 0.46f, 4.1f, 8.0f, 127.0f, 89.0f, false, 0x5A5262FFu, 0x64272FFFu, 0.10f, 4}, // a thin veil in front
};
void draw_haze(UiCanvas& canvas, const char* picture, float clock, float alpha, int z, float humanity_light) {
    constexpr float kW = 640.0f, kH = 360.0f, kSheetW = 1280.0f, kSheetH = 1080.0f;
    const float aspect = static_cast<float>(canvas.viewport().width) / static_cast<float>(std::max(1, canvas.viewport().height));
    for (const HazeLayer& l : kHazeLayers) {
        const float w = std::min(l.part * kW, 0.92f * kH * aspect), h = w / aspect;
        const float x = 1.0f + (kW - 2.0f - w) * (0.5f + 0.5f * std::sin(clock * 6.2831853f / l.round_x + l.start));
        const float y = 1.0f + (kH - 2.0f - h) * (0.5f + 0.5f * std::sin(clock * 6.2831853f / l.round_y + l.start * 2.0f));
        const float at = std::fmod(clock / l.moment + l.start, 6.0f);
        const int now = std::clamp(static_cast<int>(at), 0, 5);
        const float next = at - static_cast<float>(now);
        for (int k = 0; k < 2; ++k) { // the later moment over the earlier one: together as dense as each of them
            const float a = k ? l.alpha * next : l.alpha * (1.0f - next) / std::max(0.001f, 1.0f - l.alpha * next);
            const int cell = (now + k) % 6;
            const float u0 = (static_cast<float>(cell % 2) * kW + x) / kSheetW, v0 = (static_cast<float>(cell / 2) * kH + y) / kSheetH;
            const float u1 = u0 + w / kSheetW, v1 = v0 + h / kSheetH;
            char id[24];
            std::snprintf(id, sizeof(id), "%s%d", l.id, k);
            canvas.sprite(id, picture, 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(blend(l.beast, l.tint, humanity_light), a * alpha), z + l.z, 0.0f, false, l.mirrored ? u1 : u0, v0, l.mirrored ? u0 : u1, v1);
        }
    }
}

// Draws in 1080p reference pixels; everything goes through one alpha.
struct Pen {
    UiCanvas& canvas;
    const MenuFrame& mf;
    const char* display;
    const char* face_text;
    float alpha;
    int z;

    void picture(const char* id, int pic, float atlas_w, float atlas_h, const Rect& r, float x, float y, float scale,
                 uint32_t tint, float a, int dz, float turn = 0.0f) const {
        const uint32_t c = mul_alpha(tint, a * alpha);
        if ((c & 0xFFu) == 0 || r.w <= 0.0f) return;
        canvas.sprite(id, RoseSheet::kPictures[pic], mf.x(x), mf.y(y), mf.dw(r.w * scale), mf.dh(r.h * scale), c, z + dz, turn, false,
                      r.x / atlas_w, r.y / atlas_h, (r.x + r.w) / atlas_w, (r.y + r.h) / atlas_h);
    }
    void sign(const char* id, const Rect& r, float x, float y, float scale, uint32_t tint, float a, int dz, float turn = 0.0f) const {
        picture(id, kSigns, kSignsW, kSignsH, r, x, y, scale, tint, a, dz, turn);
    }
    void sign_centred(const char* id, const Rect& r, float cx, float cy, float scale, uint32_t tint, float a, int dz, float turn = 0.0f) const {
        sign(id, r, cx - r.w * scale * 0.5f, cy - r.h * scale * 0.5f, scale, tint, a, dz, turn);
    }
    // A sign that belongs somewhere around the window's centre, turned round it.
    void around(const char* id, const Rect& r, uint32_t tint, float a, int dz, float turn = 0.0f) const {
        const float mx = r.ox + r.w * kPaneScale * 0.5f, my = r.oy + r.h * kPaneScale * 0.5f;
        const float c = std::cos(turn * kDeg), s = std::sin(turn * kDeg);
        sign_centred(id, r, kCx + mx * c - my * s, kCy + mx * s + my * c, kPaneScale, tint, a, dz, turn);
    }
    void glow(const char* id, float cx, float cy, float radius, uint32_t tint, float a, int dz) const {
        sign_centred(id, kGlowDot, cx, cy, radius * 2.0f / kGlowDot.w, tint, a, dz);
    }
    // y: the baseline, as in the design. Display lettering is all capitals.
    void text(const char* id, const char* s, float x, float baseline, float size, uint32_t color, bool caps, int dz,
              int align = 0, bool bold = false, bool italic = false) const {
        if (!s || !s[0]) return;
        canvas.text(id, s, mf.x(x), mf.y(baseline - size * (caps ? 0.35f : 0.27f)), mul_alpha(color, alpha), mf.font(size),
                    caps ? display : face_text, caps || bold ? 700 : 400, italic ? BLSE_FONT_ITALIC : 0, align, 1, z + dz);
    }
    float width(const char* s, float size, bool caps, bool bold = false, bool italic = false) const {
        return text_w_ref(canvas, mf, s, mf.font(size), caps ? display : face_text, caps || bold ? 700 : 400, italic ? BLSE_FONT_ITALIC : 0);
    }
    // Capitals along a ring of the window: their middle runs at `radius`, centred at `angle`; in the lower half they
    // stand the other way up. As large as fits into `room` degrees. `tracking`: room between letters, of their size.
    void ring(const char* id, const char* s, float angle, float radius, float size, float tracking, float room, uint32_t color, int dz) const {
        const std::string up = capitals(s);
        const float letters = static_cast<float>(std::count_if(up.begin(), up.end(), [](char c) { return (c & 0xC0) != 0x80; }));
        const float have = room * kDeg * radius;
        // Small screens: the menu's smallest letters are too wide for the rings, so measure large and go smaller.
        const bool small = mf.fit < 0.75f;
        auto wide = [&](float at) { return small ? width(up.c_str(), 40.0f, true) * at / 40.0f : width(up.c_str(), at, true); };
        float need = wide(size) + (letters - 1.0f) * tracking * size;
        if (need > have) { // first less room between the letters, then smaller ones
            const float tight = tracking * 0.25f;
            const float most = need;
            need = wide(size) + (letters - 1.0f) * tight * size;
            if (need <= have) tracking = std::max(tight, tracking - (most - have) / std::max(1.0f, letters - 1.0f) / size);
            else { tracking = tight; size *= have / need; }
        }
        const int px = small ? std::max(8, static_cast<int>(size * MenuFrame::kEmToCell * mf.fit)) : mf.font(size);
        TextArc arc;
        arc.radius = mf.dh(radius);
        arc.angle = angle;
        arc.spacing = tracking;
        arc.inside = angle > 95.0f && angle < 265.0f;
        canvas.text(id, up.c_str(), mf.x(kCx), mf.y(kCy), mul_alpha(color, alpha), px, display, 700, 0, 1, 1, z + dz, 0.0f, 1.0f, false, {}, &arc);
    }
    // The largest size up to `size` at which the text fits.
    float fit(const char* s, float size, float max_w, bool caps, bool bold = false, bool italic = false) const {
        const float w = width(s, size, caps, bold, italic);
        return w > max_w ? std::max(size * 0.45f, std::floor(size * max_w / w * 2.0f) * 0.5f) : size;
    }
};

} // namespace

std::vector<int> RoseSheet::shown_disciplines(const MenuSnapshot& snap) {
    bool show[kNumDisciplines] = {};
    static const int kClans[7][3] = {{2, 7, 8}, {0, 5, 9}, {1, 3, 6}, {0, 6, 7}, {1, 2, 8}, {1, 4, 10}, {4, 5, 8}}; // clan_id 2..8
    if (snap.clan_id >= 2 && snap.clan_id <= 8)
        for (int d : kClans[snap.clan_id - 2]) show[d] = true;
    std::vector<int> out;
    for (int i = 0; i < kNumDisciplines; ++i)
        if (snap.disciplines[i] > 0 || show[i]) out.push_back(i);
    while (out.size() > 5) { // the ones without a point go first
        size_t k = out.size() - 1;
        for (size_t i = 0; i < out.size(); ++i)
            if (snap.disciplines[out[i]] == 0) k = i;
        out.erase(out.begin() + static_cast<std::ptrdiff_t>(k));
    }
    return out;
}

int RoseSheet::feat_value(const MenuSnapshot& snap, int feat) {
    return snap.feats[feat] >= 0 ? static_cast<int>(snap.feats[feat]) : feat_sum(snap, feat);
}

void RoseSheet::open() {
    sel_ = Selection{};
    focus_ = sel_;
    focus_anim_ = 1.0f;
    time_ = 0.0f;
}

bool RoseSheet::point_at(const MenuSnapshot& snap, float x, float y) {
    const float dx = x - kCx, dy = y - kCy;
    const float r = std::sqrt(dx * dx + dy * dy);
    const float a = std::fmod(std::atan2(dx, -dy) / kDeg + 360.0f, 360.0f);
    Selection hit;
    bool found = false;
    if (r < kDisc + 2.0f) {
        found = true;
    } else if (r < kStaminaNames) {
        hit = {Kind::Attribute, kStamina};
        found = true;
    } else if (r < kRingNames) {
        for (int i : kAttrRing)
            if (a >= kSectors[i].a0 && a < kSectors[i].a1) { hit = {Kind::Attribute, i}; found = true; }
    } else if (r < 474.0f) {
        hit = {Kind::Ability, kAbilRing[std::clamp(static_cast<int>(a / 30.0f), 0, 11)]};
        found = true;
    } else if (x < kLeft + kColumn + 6.0f && y > 780.0f && y < 890.0f) {
        hit = {Kind::Humanity, 0};
        found = true;
    } else if (x < kLeft + kColumn + 6.0f && y >= 890.0f && y < 1024.0f) {
        hit = {Kind::Masquerade, 0};
        found = true;
    } else {
        const std::vector<int> discs = shown_disciplines(snap);
        const LancetRow row = lancet_row(discs.size());
        for (size_t i = 0; i < discs.size(); ++i) {
            const float x0 = row.x + static_cast<float>(i) * row.step - (row.step - kLancetW * row.scale) * 0.5f;
            if (x >= x0 && x < x0 + row.step && y > lancet_top(row) - 6.0f && y < lancet_top(row) + kLancetH * row.scale + 66.0f) { hit = {Kind::Discipline, discs[i]}; found = true; }
        }
    }
    if (!found || hit == sel_) return false;
    sel_ = hit;
    return true;
}

bool RoseSheet::move(const MenuSnapshot& snap, char key) {
    const Selection was = sel_;
    const std::vector<int> discs = shown_disciplines(snap);
    auto place_in = [](const int* ring, int n, int what) { return static_cast<int>(std::find(ring, ring + n, what) - ring); };
    const int disc_at = static_cast<int>(std::find(discs.begin(), discs.end(), sel_.index) - discs.begin());
    const int nd = static_cast<int>(discs.size());
    if (key == 'a' || key == 'd') {
        const int side = key == 'a' ? -1 : 1;
        if (sel_.kind == Kind::Ability) {
            sel_.index = kAbilRing[(place_in(kAbilRing, 12, sel_.index) + side + 12) % 12];
        } else if (sel_.kind == Kind::Attribute && sel_.index != kStamina) {
            sel_.index = kAttrRing[(place_in(kAttrRing, 8, sel_.index) + side + 8) % 8];
        } else if (sel_.kind == Kind::Discipline && nd > 0) {
            if (side > 0 && disc_at >= nd - 1) sel_ = {Kind::Clan, 0}; // on to the window
            else sel_.index = discs[static_cast<size_t>(std::clamp(disc_at + side, 0, nd - 1))];
        } else if (side < 0) {
            if (nd > 0) sel_ = {Kind::Discipline, discs.back()};
        } else {
            sel_ = {Kind::Attribute, 0};
        }
    } else if (key == 'w') {
        switch (sel_.kind) {
            case Kind::Clan: sel_ = {Kind::Attribute, kStamina}; break;
            case Kind::Attribute:
                if (sel_.index == kStamina) { sel_.index = 0; break; }
                for (int b : kAbilRing) { // the first ability that works with it
                    bool with = false;
                    for (const Feat& f : kFeats) with = with || (f.ability == b && f.attribute == sel_.index);
                    if (with) { sel_ = {Kind::Ability, b}; break; }
                }
                break;
            case Kind::Humanity: sel_ = nd > 0 ? Selection{Kind::Discipline, discs.front()} : Selection{}; break;
            case Kind::Masquerade: sel_ = {Kind::Humanity, 0}; break;
            default: break;
        }
    } else if (key == 's') {
        switch (sel_.kind) {
            case Kind::Ability:
                for (const Feat& f : kFeats)
                    if (f.ability == sel_.index) { sel_ = {Kind::Attribute, f.attribute}; break; }
                break;
            case Kind::Attribute:
                sel_ = sel_.index == kStamina ? Selection{} : Selection{Kind::Attribute, kStamina};
                break;
            case Kind::Discipline: sel_ = {Kind::Humanity, 0}; break;
            case Kind::Humanity: sel_ = {Kind::Masquerade, 0}; break;
            default: break;
        }
    }
    return sel_ != was;
}

void RoseSheet::draw(UiCanvas& canvas, const Page& page, float alpha, float dt) {
    if (!page.snap) return;
    const MenuSnapshot& S = *page.snap;
    const MenuFrame mf(frame(canvas.viewport()));
    const Pen pen{canvas, mf, page.font_display, page.font_text, alpha, theme::kZMenuBase + 30};
    const Pen caps{canvas, mf, page.font_caps, page.font_text, alpha, pen.z};
    char id[40], buf[128];

    int points[kStatCount];
    for (int i = 0; i < kStatCount; ++i) points[i] = std::clamp(stat_points(S, i), 0, 5);
    if (time_ < 1.0f) { // just opened: what was gained since last time?
        const bool same = have_seen_ && seen_name_ == S.char_name;
        for (int i = 0; i < kStatCount; ++i) flare_from_[i] = same && points[i] > seen_[i] ? seen_[i] : 5;
    }
    time_ += dt;
    const float T = page.still ? 30.0f : time_;
    if (T > 1.0f) { // the snapshot may come a moment after the page
        std::copy(points, points + kStatCount, seen_);
        have_seen_ = true;
        seen_name_ = S.char_name;
    }
    if (focus_ != sel_) {
        focus_ = sel_;
        focus_anim_ = 0.0f;
    }
    focus_anim_ = page.still ? 1.0f : std::min(1.0f, focus_anim_ + dt * 4.0f);
    // What is meant lights up from the inside out: attribute, ability, feat.
    auto lights = [&](int step) { return ease((focus_anim_ - 0.17f * static_cast<float>(step)) / 0.66f); };
    auto towards = [&](float& v, float to, float per_second) { v = page.still ? to : v + (to - v) * std::min(1.0f, dt * per_second); };
    towards(rose_level_, sel_.kind == Kind::Discipline || sel_.kind == Kind::Masquerade ? 0.74f : 1.0f, 9.0f);
    towards(swell_, sel_.kind == Kind::Humanity ? 1.0f : 0.0f, 5.0f);

    // Humanity is the light behind the glass: its colour and strength. It flickers a little.
    const float hk = ease(static_cast<float>(humanity(S)) / 7.0f);
    const float glow = 0.30f + 0.07f * static_cast<float>(humanity(S));
    float flicker = 1.0f;
    if (!page.still) {
        if (humanity(S) > 6) flicker += 0.02f * std::sin(time_ * 1.9f) + 0.012f * std::sin(time_ * 4.7f + 1.0f); // breathes
        else if (humanity(S) > 3) flicker += 0.03f * std::sin(time_ * 3.2f) + 0.03f * std::sin(time_ * 7.9f + 1.0f) * std::sin(time_ * 1.3f); // gutters
        else { // the Beast's heart
            const float beat = std::fmod(time_, 1.15f), one = (beat - 0.12f) / 0.07f, two = (beat - 0.40f) / 0.09f;
            flicker += 0.16f * std::exp(-one * one) + 0.10f * std::exp(-two * two) - 0.03f;
        }
    }
    flicker *= 1.0f + 0.35f * swell_;
    auto lit = [&](float r, float g, float b) {
        auto ch = [](float v) { return static_cast<uint32_t>(clampf(v, 0.0f, 255.0f) + 0.5f); };
        return (ch(r * (0.78f + 0.22f * hk)) << 24) | (ch(g * (0.40f + 0.58f * hk)) << 16) | (ch(b * (0.48f + 0.45f * hk)) << 8) | 0xFFu;
    };
    const uint32_t light = lit(255.0f, 255.0f, 255.0f);

    // What belongs to the selected attribute or ability
    bool related[kStatCount] = {};
    const bool focus_stat = sel_.kind == Kind::Attribute || sel_.kind == Kind::Ability;
    if (focus_stat) {
        related[sel_.kind == Kind::Attribute ? sel_.index : kAttrCount + sel_.index] = true;
        for (const Feat& f : kFeats) {
            if (f.ability < 0) continue;
            if (sel_.kind == Kind::Attribute && f.attribute == sel_.index) related[kAttrCount + f.ability] = true;
            if (sel_.kind == Kind::Ability && f.ability == sel_.index) related[f.attribute] = true;
        }
    }
    for (int i = 0; i < kStatCount; ++i) {
        if (time_ <= dt) level_[i] = 1.0f;
        towards(level_[i], focus_stat && !related[i] ? 0.45f : 1.0f, 10.0f);
    }
    auto shown = [&](int stat) { return level_[stat] * rose_level_; };
    float starts[kStatCount]; // when a stat's panes begin to light up
    starts[kStamina] = 0.0f;
    for (int i = 0; i < 8; ++i) starts[kAttrRing[i]] = 0.12f + 0.012f * static_cast<float>(i);
    for (int i = 0; i < 12; ++i) starts[kAttrCount + kAbilRing[i]] = 0.42f + 0.012f * static_cast<float>(i);

    // ---- the smoke, the light in it and the window
    canvas.box("ms.rs.bg", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x070608FFu, alpha), 0, pen.z - 5);
    haze_ = std::fmod(haze_ + dt, 100000.0f);
    draw_haze(canvas, kPictures[kHaze], page.still ? 20.0f : haze_, alpha, pen.z - 5, hk);
    // Calm dark air behind the texts, under the light of the glass.
    {
        const uint32_t air = mul_alpha(0x070508A8u, alpha), none = 0x07050800u;
        canvas.box("ms.rs.al", 0.0f, 0.0f, mf.x(560.0f), 1.0f, air, 0, pen.z - 4, 0.0f, none, BLSE_GRADIENT_HORIZONTAL);
        canvas.box("ms.rs.ar", mf.x(1360.0f), 0.0f, 1.0f - mf.x(1360.0f), 1.0f, none, 0, pen.z - 4, 0.0f, air, BLSE_GRADIENT_HORIZONTAL);
        canvas.box("ms.rs.at", 0.0f, 0.0f, 1.0f, mf.y(150.0f), mul_alpha(0x07050890u, alpha), 0, pen.z - 4, 0.0f, none, BLSE_GRADIENT_VERTICAL);
    }
    for (int i = 0; i < kStatCount; ++i) {
        if (points[i] <= 0) continue;
        std::snprintf(id, sizeof(id), "ms.rs.gl%d", i);
        const Rect& r = kGlows[i];
        const float a = static_cast<float>(points[i]) / 5.0f * 1.3f * glow * shown(i) * flicker * ease((T - starts[i] - 0.1f) / 0.5f);
        pen.picture(id, kGlowsPic, kGlowsW, kGlowsH, r, kCx - kPaneOrigin + r.ox, kCy - kPaneOrigin + r.oy, kGlowScale, light, std::min(1.0f, a), -3);
    }
    canvas.sprite("ms.rs.win", kPictures[kWindow], mf.x(kCx - kWindowSide * 0.5f), mf.y(kCy - kWindowSide * 0.5f), mf.dw(kWindowSide),
                  mf.dh(kWindowSide), mul_alpha(0xFFFFFFFFu, alpha), pen.z + 3);
    if (hk < 0.995f) { // with little Humanity left the whole window goes dark, not only the lit panes
        const uint32_t dark = mul_alpha(0x140205FFu, 0.56f * (1.0f - 0.2f * swell_) * (1.0f - hk) * alpha);
        const float rings[3][2] = {{kPetalTip - 2.0f, kAbilIn}, {kAttrOut, kAttrIn}, {kStaminaOut, kStaminaIn}};
        for (int k = 0; k < 3; ++k) {
            std::snprintf(id, sizeof(id), "ms.rs.dk%d", k + 1);
            canvas.ring(id, mf.x(kCx), mf.y(kCy), mf.dh(rings[k][0]), mf.dh(rings[k][1]), dark, 0, 0.0f, 360.0f, pen.z + 4);
        }
    }

    // ---- the panes that are paid for
    const float pane_a = 0.93f + 0.07f * glow;
    auto pane = [&](int stat, int n, float a) {
        const Rect& r = kPanes[stat][n];
        std::snprintf(id, sizeof(id), "ms.rs.p%d_%d", stat, n);
        pen.picture(id, kPanesPic, kPanesW, kPanesH, r, kCx - kPaneOrigin + r.ox, kCy - kPaneOrigin + r.oy, kPaneScale, light, a, 5);
    };
    for (int i = 0; i < kStatCount; ++i) {
        const float v = shown(i);
        for (int n = 0; n < points[i]; ++n) {
            const bool fresh = n >= flare_from_[i] && !page.still;
            const float begins = fresh ? 1.1f + 0.18f * static_cast<float>(n - flare_from_[i]) : starts[i] + 0.055f * static_cast<float>(n + 1);
            const float at = T - begins;
            pane(i, n, ease(at / 0.22f) * v * pane_a);
            if (fresh && at > 0.0f && at < 1.1f) { // a new one flares up
                const Rect& r = kPanes[i][n];
                std::snprintf(id, sizeof(id), "ms.rs.fl%d_%d", i, n);
                const float left = 1.0f - at / 1.1f;
                pen.glow(id, kCx - kPaneOrigin + r.ox + r.w * kPaneScale * 0.5f, kCy - kPaneOrigin + r.oy + r.h * kPaneScale * 0.5f, 150.0f,
                         0xFFE8B4FFu, 0.75f * left * left, 6);
            }
        }
        if (i < kAttrCount) continue;
        // The emblem lights with the first point (a little when an empty one is looked at), the petal's tip towards the fifth.
        const float emblem = points[i] > 0 ? ease((T - starts[i] - 0.3f) / 0.3f) : (related[i] ? 0.42f * lights(1) : 0.0f);
        if (emblem > 0.0f) pane(i, 5, emblem * v);
        const float tip = points[i] > 4 ? 1.0f : points[i] == 4 ? 0.42f : points[i] == 3 ? 0.20f : 0.0f;
        if (tip > 0.0f) pane(i, 6, tip * ease((T - starts[i] - 0.45f) / 0.4f) * v);
    }

    // ---- outlines of the selection
    if (focus_stat) {
        for (int i = 0; i < kStatCount; ++i) {
            if (!related[i]) continue;
            std::snprintf(id, sizeof(id), "ms.rs.o%d", i);
            const Sector& c = kSectors[i];
            const float mid = (c.a0 + c.a1) * 0.5f;
            if (i == kStamina) pen.around(id, kOutlineStamina, 0xFFFFFFFFu, lights(0), 7);
            else pen.around(id, i < kAttrCount ? outline_attr(c.a1 - c.a0) : kOutlineAbility, 0xFFFFFFFFu, lights(i < kAttrCount ? 0 : 1), 7, mid);
        }
    }

    // ---- lettering in the stone, and the feats around the window
    auto stone = [&](bool on) { return mul_alpha(on ? kLitText : (focus_stat ? kStoneAside : kStone), rose_level_); };
    for (int i = 0; i < kAttrCount; ++i) {
        std::snprintf(id, sizeof(id), "ms.rs.n%d", i);
        const Sector& c = kSectors[i];
        const float w = c.a1 - c.a0;
        if (i == kStamina) pen.ring(id, kAttributeDefs[i].display_name, 0.0f, kStaminaNames, 14.0f, 0.14f, 110.0f, stone(related[i]), 8);
        else pen.ring(id, kAttributeDefs[i].display_name, (c.a0 + c.a1) * 0.5f, kRingNames, w < 45.0f ? 13.5f : 15.0f, w < 45.0f ? 0.08f : 0.18f, w - (w < 45.0f ? 4.6f : 3.6f), stone(related[i]), 8);
    }
    for (int i = 0; i < kNumAbilities; ++i) { // the abilities, on the band under their emblems
        std::snprintf(id, sizeof(id), "ms.rs.b%d", i);
        const Sector& c = kSectors[kAttrCount + i];
        const bool on = related[kAttrCount + i];
        pen.ring(id, kAbilityDefs[i].display_name, (c.a0 + c.a1) * 0.5f, kBandNames, 13.5f, 0.12f, 27.0f,
                 mul_alpha(on ? kLitText : (focus_stat ? 0xCEB68A78u : 0xE4CE9EECu), rose_level_), 8);
    }
    const bool sta_sel = sel_.kind == Kind::Attribute && sel_.index == kStamina;
    std::snprintf(buf, sizeof(buf), "%s %d", kFeats[kSoak].name, std::max(0, feat_value(S, kSoak)));
    pen.ring("ms.rs.soak", buf, 180.0f, kStaminaNames, 14.0f, 0.14f, 110.0f, stone(sta_sel), 8);
    for (int f = 0; f < 14; ++f) {
        if (f == kSoak) continue;
        const bool on = (sel_.kind == Kind::Ability && kFeats[f].ability == sel_.index) || (sel_.kind == Kind::Attribute && kFeats[f].attribute == sel_.index);
        const float x = kCx + 416.0f * std::sin(kFeatAngle[f] * kDeg), y = kCy - 416.0f * std::cos(kFeatAngle[f] * kDeg);
        std::snprintf(id, sizeof(id), "ms.rs.fd%d", f);
        pen.sign_centred(id, kFeatDisc, x, y, kPaneScale, 0xFFFFFFFFu, 1.0f, 8);
        std::snprintf(id, sizeof(id), "ms.rs.fo%d", f);
        if (on) pen.sign_centred(id, kOutlineFeat, x, y, kPaneScale, 0xFFFFFFFFu, lights(2), 9);
        else pen.sign_centred(id, kFeatRim, x, y, kPaneScale, focus_stat ? 0x6D572FFFu : 0xA88449FFu, rose_level_, 9);
        std::snprintf(id, sizeof(id), "ms.rs.fv%d", f);
        std::snprintf(buf, sizeof(buf), "%d", std::max(0, feat_value(S, f)));
        pen.text(id, buf, x, y + 6.6f, 23.0f, mul_alpha(on ? kLitText : (focus_stat ? 0x93815FFFu : 0xECDCB8FFu), rose_level_), false, 10, 1, true);
        std::snprintf(id, sizeof(id), "ms.rs.fn%d", f);
        const bool shares = f == kResearch || f == kPersuasion; // two on one petal
        // The two that share a sector keep clear of the bead between them.
        const float aside = f == kPersuasion ? 0.6f : 0.0f;
        pen.ring(id, kFeats[f].name, kFeatAngle[f] + aside, 457.0f, shares ? 14.0f : 15.5f, shares ? 0.08f : 0.19f, shares ? 12.2f : 27.0f, stone(on), 8);
    }

    // ---- the clan at its heart
    pen.glow("ms.rs.cg", kCx, kCy, 60.0f, lit(190.0f, 120.0f, 60.0f), 0.55f * flicker * ease(T / 0.5f), 8);
    const float clan_a = (sel_.kind == Kind::Clan ? 1.0f : 0.85f) * ease(T / 0.4f);
    if (S.clan_id >= 2 && S.clan_id <= 8) {
        const Rect& r = kClanSigns[S.clan_id - 2];
        pen.sign_centred("ms.rs.clan", r, kCx, kCy, 107.0f / r.w, 0xF8D48EFFu, clan_a, 9);
    } else { // a clan from a mod: its wax seal
        canvas.sprite("ms.rs.clan", clan_seal_path(page.clan, false), mf.x(kCx - 51.0f), mf.y(kCy - 51.0f), mf.dw(102.0f), mf.dh(102.0f),
                      mul_alpha(0xFFFFFFFFu, clan_a * alpha), pen.z + 9);
    }

    // ---- header: this page and the journal
    auto hot = [&](const char* what) { return page.hovered && *page.hovered == what; };
    auto header_hit = [&](const char* hit, float cx) {
        canvas.box(hit, mf.x(cx - 120.0f), mf.y(22.0f), mf.dw(240.0f), mf.dh(46.0f), 0x00000000u, 0, pen.z + 10);
        canvas.clickable(hit, true);
    };
    header_hit("ms.rs.tab2", 1104.0f);
    caps.text("ms.rs.t1", capitals("Character").c_str(), 816.0f, 52.0f, 21.0f, kBoneText, true, 11, 1);
    caps.text("ms.rs.t2", capitals("Journal").c_str(), 1104.0f, 52.0f, 21.0f, hot("ms.rs.tab2") ? kGiltText : 0x7F725DFFu, true, 11, 1);
    pen.sign_centred("ms.rs.tg", kGems[0], 816.0f, 71.0f, 0.24f, 0xFFFFFFFFu, 1.0f, 11);
    draw_keycap(canvas, mf, "ms.rs.kq", "Q", mf.x(652.0f), mf.y(45.0f), 28.0f, alpha, pen.z + 10, page.font_display, true);
    draw_keycap(canvas, mf, "ms.rs.ke", "E", mf.x(1268.0f), mf.y(45.0f), 28.0f, alpha, pen.z + 10, page.font_display, true);

    // ---- the columns beside the window: both begin on the same lines
    auto rule = [&](const char* what, float x, float y, uint32_t color, bool from_right = false) { // a gilt line that fades out
        const uint32_t full = mul_alpha(color, alpha), none = color & 0xFFFFFF00u;
        canvas.box(what, mf.x(x), mf.line_y(y), mf.dw(kColumn), mf.line_h(), from_right ? none : full, 0, pen.z + 11, 0.0f,
                   from_right ? full : none, BLSE_GRADIENT_HORIZONTAL);
    };
    constexpr uint32_t kEyebrow = 0xC9A35CFFu, kCaption = 0xA89A84FFu, kRule = 0xD6AE6470u;
    constexpr float lx = kLeft, lr = kLeft + kColumn;

    // ---- left: who you are
    const char* name = S.char_name[0] ? S.char_name : "Fledgling";
    std::string who = page.clan;
    if (!page.place.empty()) who += "  \xC2\xB7  " + page.place;
    pen.text("ms.rs.who", who.c_str(), lx, 138.0f, pen.fit(who.c_str(), 21.0f, kColumn, false, false, true), kEyebrow, false, 11, 0, false, true);
    pen.text("ms.rs.name", name, lx - 1.0f, 182.0f, pen.fit(name, 38.0f, kColumn, true), kBoneText, true, 11);
    rule("ms.rs.r1", lx, 199.0f, kRule);
    if (S.xp > 0) {
        std::snprintf(buf, sizeof(buf), "%d", S.xp);
        pen.text("ms.rs.xp", buf, lx, 231.0f, 25.0f, 0xF3E4C2FFu, false, 11, 0, true);
        pen.text("ms.rs.xpt", "experience to spend", lx + pen.width(buf, 25.0f, false, true) + 8.0f, 230.0f, 21.0f, kCaption, false, 11);
    }

    const std::vector<int> discs = shown_disciplines(S);
    const LancetRow row = lancet_row(discs.size());
    if (!discs.empty()) {
        caps.text("ms.rs.dh", "DISCIPLINES", lx, 331.0f, 14.0f, sel_.kind == Kind::Discipline ? kLitText : kEyebrow, true, 11);
        rule("ms.rs.r2", lx, 343.0f, kRule);
    }
    // Their names in one size; when they are too narrow for that, every second name goes a line lower.
    const bool stagger = discs.size() > 3;
    float label_size = 14.0f;
    for (int d : discs) label_size = std::min(label_size, caps.fit(capitals(kDisciplineDefs[d].display_name).c_str(), 14.0f, row.step * (stagger ? 1.7f : 1.0f) - (stagger ? 0.0f : 10.0f), true));
    for (size_t k = 0; k < discs.size(); ++k) {
        const int d = discs[k];
        const float nth = static_cast<float>(k);
        const float x = row.x + nth * row.step, y = lancet_top(row), z = row.scale, mid = x + kLancetW * z * 0.5f, sill = y + (kLancetH - 5.0f) * z;
        const int n = std::clamp<int>(S.disciplines[d], 0, 5);
        const bool on = sel_.kind == Kind::Discipline && sel_.index == d;
        const float a = sel_.kind == Kind::Discipline && !on ? 0.55f : 1.0f;
        auto part = [&](const char* what, const Rect& r, uint32_t tint, float al, int dz) {
            std::snprintf(id, sizeof(id), "ms.rs.l%d%s", d, what);
            pen.sign(id, r, x + r.ox * z, y + r.oy * z, kLancetScale * z, tint, al, dz);
        };
        std::snprintf(id, sizeof(id), "ms.rs.lg%d", d);
        pen.glow(id, mid, y + (kLancetH - 30.0f * static_cast<float>(n)) * z, 160.0f, lit(150.0f, 46.0f, 190.0f),
                 0.17f * static_cast<float>(n) * glow * a * flicker, -3);
        part("f", kLancetFrame, 0xFFFFFFFFu, 1.0f, 3);
        for (int i = 0; i < n; ++i) {
            char what[4] = {'p', static_cast<char>('1' + i), 0, 0};
            part(what, kLancetPanes[i], light, ease((T - 0.35f - 0.08f * nth - 0.06f * static_cast<float>(i + 1)) / 0.25f) * a, 5);
        }
        // The head warms with every point, so that it is not taken for one of them, and shines at the fifth.
        const float head = n == 5 ? 1.0f : n > 0 ? 0.16f + 0.13f * static_cast<float>(n) : 0.0f;
        if (n > 0) part("h", kLancetPanes[5], light, head * ease((T - 0.5f - 0.08f * nth) / 0.3f) * a, 5);
        const Rect& icon = kDiscSigns[d];
        std::snprintf(id, sizeof(id), "ms.rs.li%d", d);
        pen.sign_centred(id, icon, mid, y + kLancetSignY * z, 36.0f * z / std::max(icon.w, icon.h), n > 0 ? 0xFFFFFFFFu : 0x9A8E82FFu, a, 6);
        if (on) {
            std::snprintf(id, sizeof(id), "ms.rs.lo%d", d);
            pen.sign(id, kOutlineLancet, x + kOutlineLancet.ox * z, y + kOutlineLancet.oy * z, kPaneScale * z, 0xFFFFFFFFu, lights(0), 7);
        }
        // Its value, on the sill
        const float seal = std::max(11.5f, 14.0f * z) / 18.0f * kPaneScale;
        std::snprintf(id, sizeof(id), "ms.rs.ld%d", d);
        pen.sign_centred(id, kFeatDisc, mid, sill, seal, 0xFFFFFFFFu, 1.0f, 8);
        std::snprintf(id, sizeof(id), "ms.rs.lr%d", d);
        pen.sign_centred(id, kFeatRim, mid, sill, seal, on ? kLitText : 0xC9A35CFFu, on ? 1.0f : a, 9);
        std::snprintf(id, sizeof(id), "ms.rs.lv%d", d);
        std::snprintf(buf, sizeof(buf), "%d", std::max<int>(0, S.disciplines[d]));
        const float digits = std::max(17.0f, 20.0f * z);
        pen.text(id, buf, mid, sill + digits * 0.285f, digits, mul_alpha(on ? kLitText : n > 0 ? 0xF2E2BEFFu : 0x94866EFFu, on ? 1.0f : a), false, 10, 1, true);
        const std::string label = capitals(kDisciplineDefs[d].display_name);
        const float half = caps.width(label.c_str(), label_size, true) * 0.5f, low = stagger && (k & 1) ? 22.0f : 0.0f;
        const float at = std::clamp(mid, lx + half, lr - half);
        std::snprintf(id, sizeof(id), "ms.rs.ln%d", d);
        caps.text(id, label.c_str(), at, sill + 38.0f + low, label_size, on ? kLitText : mul_alpha(0xC9AE78FFu, a), true, 11, 1);
    }

    const int hum = humanity(S), vio = violations(S);
    rule("ms.rs.r3", lx, 776.0f, kRule);
    if (sel_.kind == Kind::Humanity || sel_.kind == Kind::Masquerade) { // what is looked at, by a gilt bar beside it
        const float top = sel_.kind == Kind::Humanity ? 794.0f : 906.0f, half = 43.0f;
        const uint32_t gilt = mul_alpha(0xF2D898E0u, alpha * lights(0));
        const float bar_w = std::max(1.0f, std::round(2.0f * mf.fit)) / mf.w;
        canvas.box("ms.rs.sb1", mf.x(lx - 16.0f), mf.y(top), bar_w, mf.dh(half), 0xF2D89800u, 0, pen.z + 11, 0.0f, gilt, BLSE_GRADIENT_VERTICAL);
        canvas.box("ms.rs.sb2", mf.x(lx - 16.0f), mf.y(top + half), bar_w, mf.dh(half), gilt, 0, pen.z + 11, 0.0f, 0xF2D89800u, BLSE_GRADIENT_VERTICAL);
    }
    caps.text("ms.rs.hum", "HUMANITY", lx, 809.0f, 14.0f, sel_.kind == Kind::Humanity ? kLitText : kEyebrow, true, 11);
    pen.text("ms.rs.hu2", "/ 10", lr, 811.0f, 19.0f, 0x94866EFFu, false, 11, 2);
    std::snprintf(buf, sizeof(buf), "%d", hum);
    pen.text("ms.rs.hu1", buf, lr - pen.width("/ 10", 19.0f, false) - 6.0f, 811.0f, 30.0f, hum > 3 ? kBoneText : 0xE0605AFFu, false, 11, 2, true);
    for (int i = 0; i < 10; ++i) {
        std::snprintf(id, sizeof(id), "ms.rs.hp%d", i);
        pen.sign_centred(id, i < hum ? kGems[hum > 3 ? 4 : 0] : kGemOff, lx + 8.0f + static_cast<float>(i) * (kColumn - 16.0f) / 9.0f, 836.0f, 0.36f, 0xFFFFFFFFu, 1.0f, 11);
    }
    pen.text("ms.rs.hut", hum > 6 ? "The light still burns" : hum > 3 ? "The light is failing" : hum > 0 ? "Almost dark" : "Only the Beast is left",
             lx, 870.0f, 20.0f, hum > 3 ? kCaption : kRedText, false, 11, 0, false, true);

    caps.text("ms.rs.mah", "MASQUERADE", lx, 921.0f, 14.0f, sel_.kind == Kind::Masquerade ? kLitText : kEyebrow, true, 11);
    pen.text("ms.rs.ma2", "/ 5 violations", lr, 923.0f, 19.0f, 0x94866EFFu, false, 11, 2);
    std::snprintf(buf, sizeof(buf), "%d", vio);
    pen.text("ms.rs.ma1", buf, lr - pen.width("/ 5 violations", 19.0f, false) - 6.0f, 923.0f, 30.0f, vio > 0 ? 0xE0605AFFu : kBoneText, false, 11, 2, true);
    for (int i = 0; i < 5; ++i) { // whole masks are the player's; broken ones are blood
        const float x = lx + 1.0f + 40.0f * static_cast<float>(i);
        if (i < vio) {
            std::snprintf(id, sizeof(id), "ms.rs.mg%d", i);
            pen.glow(id, x + 12.0f, 951.0f, 27.0f, 0xC01824FFu, 0.42f, 10);
        }
        std::snprintf(id, sizeof(id), "ms.rs.mk%d", i);
        pen.sign(id, kMask, x, 936.0f, 30.0f / kMask.h, i < vio ? 0xD42636FFu : 0xC4AE84FFu, i < vio ? 1.0f : 0.80f, 11);
    }
    pen.text("ms.rs.vio", vio == 0 ? "The Masquerade holds" : vio < 3 ? "Whispers in the night" : vio < 5 ? "The hunters are watching" : "The Masquerade is broken", lx, 994.0f, 20.0f,
             vio > 0 ? kRedText : kCaption, false, 11, 0, false, true);

    // ---- right: only what is selected
    {
        constexpr float x = kRight, w = kColumn;
        const Pen side{canvas, mf, page.font_display, page.font_text, alpha * ease(focus_anim_ * 1.4f), pen.z};
        const Pen side_caps{canvas, mf, page.font_caps, page.font_text, side.alpha, pen.z};
        std::string kind, title, body;
        int value = -1, gem = 3; // its glass: 0 physical, 1 social, 2 mental, 3 disciplines
        int feats[4], nf = 0;
        switch (sel_.kind) {
            case Kind::Clan:
                kind = "Your clan";
                title = page.clan;
                if (page.catalog) body = page.catalog->clan_text(page.clan);
                break;
            case Kind::Humanity:
                kind = "The light behind the glass";
                title = "Humanity";
                if (page.catalog) body = page.catalog->stat_help_text("humanity");
                break;
            case Kind::Masquerade:
                kind = "The code of secrecy";
                title = "Masquerade";
                if (page.catalog) body = page.catalog->stat_help_text("masquerade");
                break;
            case Kind::Discipline:
                kind = "Discipline";
                title = kDisciplineDefs[sel_.index].display_name;
                if (page.catalog) body = page.catalog->stat_help_text(kDisciplineDefs[sel_.index].internal_name);
                value = S.disciplines[sel_.index];
                break;
            case Kind::Attribute: {
                static const char* const kKinds[3] = {"Physical attribute", "Social attribute", "Mental attribute"};
                kind = kKinds[std::clamp(sel_.index / 3, 0, 2)];
                title = kAttributeDefs[sel_.index].display_name;
                if (page.catalog) body = page.catalog->stat_help_text(kAttributeDefs[sel_.index].internal_name);
                value = S.attributes[sel_.index];
                gem = kSectors[sel_.index].hue;
                for (int f = 0; f < 14 && nf < 4; ++f)
                    if (kFeats[f].attribute == sel_.index) feats[nf++] = f;
                break;
            }
            case Kind::Ability:
                kind = "Ability";
                title = kAbilityDefs[sel_.index].display_name;
                if (page.catalog) body = page.catalog->stat_help_text(kAbilityDefs[sel_.index].internal_name);
                value = S.abilities[sel_.index];
                gem = kSectors[kAttrCount + sel_.index].hue;
                for (int f = 0; f < 14 && nf < 4; ++f)
                    if (kFeats[f].ability == sel_.index) feats[nf++] = f;
                break;
        }
        side.text("ms.rs.dk", kind.c_str(), x, 138.0f, 21.0f, kEyebrow, false, 11, 0, false, true);
        side.text("ms.rs.dn", title.c_str(), x - 1.0f, 182.0f, side.fit(title.c_str(), 40.0f, w, true), kBoneText, true, 11);
        rule("ms.rs.r4", x, 199.0f, kRule);
        float y = 216.0f; // the top of the text
        if (value >= 0) {
            for (int i = 0; i < 5; ++i) {
                std::snprintf(id, sizeof(id), "ms.rs.dg%d", i);
                side.sign_centred(id, i < value ? kGems[gem] : kGemOff, x + 11.0f + 31.0f * static_cast<float>(i), 226.0f, 0.5f, 0xFFFFFFFFu, 1.0f, 11);
            }
            side.text("ms.rs.dg5", "/ 5", x + w, 233.0f, 19.0f, 0x94866EFFu, false, 11, 2);
            std::snprintf(buf, sizeof(buf), "%d", value); // more than five: blood buff, mods
            side.text("ms.rs.dgn", buf, x + w - side.width("/ 5", 19.0f, false) - 6.0f, 233.0f, 30.0f, kBoneText, false, 11, 2, true);
            y = 254.0f;
        }
        if (!body.empty()) {
            // The text in the largest size that leaves room for the feats and the keys.
            const float room = 962.0f - y - (nf > 0 ? 80.0f + 74.0f * static_cast<float>(nf) : 0.0f);
            float size = 23.0f, h_ref = 0.0f;
            constexpr float kSpacing = 1.04f;
            for (;; size -= 1.0f) {
                float tw = 0.0f, th = 0.0f;
                if (!canvas.measure_text(body.c_str(), mf.font(size), page.font_text, 400, 0, tw, th, mf.dw(w), kSpacing) || th <= 0.0f)
                    h_ref = std::ceil(static_cast<float>(body.size()) * size * 0.42f / w) * size * 1.35f;
                else h_ref = th * mf.h / mf.fit;
                if (h_ref <= room || size <= 16.0f) break;
            }
            const ClipRect clip{true, mf.x(x - 4.0f), mf.y(y - 6.0f), mf.dw(w + 12.0f), mf.dh(room + 12.0f)};
            canvas.text("ms.rs.db", body.c_str(), mf.x(x), mf.y(y), mul_alpha(kBodyText, side.alpha), mf.font(size), page.font_text, 400, 0, 0, 0,
                        side.z + 11, mf.dw(w), kSpacing, false, clip);
            y += std::min(h_ref, room);
        }
        if (nf > 0) {
            y += 14.0f;
            canvas.box("ms.rs.dr", mf.x(x), mf.line_y(y + 12.0f), mf.dw(w), mf.line_h(), mul_alpha(0xD6AE64A6u, side.alpha), 0,
                       side.z + 11, 0.0f, mul_alpha(0xD6AE6400u, side.alpha), BLSE_GRADIENT_HORIZONTAL);
            side_caps.text("ms.rs.xh", nf > 1 ? "FEATS" : "FEAT", x, y + 39.0f, 13.0f, 0xA89A84FFu, true, 11);
            y += 72.0f;
            for (int i = 0; i < nf; ++i, y += 74.0f) {
                const int f = feats[i];
                std::snprintf(id, sizeof(id), "ms.rs.xn%d", i);
                side.text(id, kFeats[f].name, x, y, 24.0f, kBoneText, true, 11);
                const std::string how = feat_formula(S, f);
                std::snprintf(id, sizeof(id), "ms.rs.xf%d", i);
                side.text(id, how.c_str(), x, y + 27.0f, side.fit(how.c_str(), 21.0f, w - 62.0f, false, false, true), kMutedText, false, 11, 0, false, true);
                std::snprintf(id, sizeof(id), "ms.rs.xv%d", i);
                std::snprintf(buf, sizeof(buf), "%d", feat_value(S, f));
                side.text(id, buf, x + w, y + 14.0f, 44.0f, kGiltText, false, 11, 2, true);
            }
        }
    }

    // ---- keys
    {
        auto prompt_w = [&](const char* key, const char* label) {
            return std::max(26.0f, text_w_ref(canvas, mf, key, mf.font(14.0f), page.font_text, 700) + 14.0f) + 9.0f + pen.width(label, 18.0f, false);
        };
        rule("ms.rs.r5", kRight, 994.0f, 0xD6AE6460u, true);
        float px = kRight + kColumn - prompt_w("Alt", "Hold for a list") - 30.0f - prompt_w("Tab", page.tab_does);
        px = draw_key_prompt(canvas, mf, "ms.rs.k0", nullptr, "Alt", "Hold for a list", px, mf.y(1023.0f), alpha * 0.85f, true, false, page.font_text, pen.z + 11);
        draw_key_prompt(canvas, mf, "ms.rs.k1", nullptr, "Tab", page.tab_does, px, mf.y(1023.0f), alpha * 0.85f, true, false, page.font_text, pen.z + 11);
    }

    // ---- the plain list, while Alt is held
    if (!page.as_list) return;
    canvas.box("ms.rs.ld", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x060405E8u, alpha), 0, pen.z + 14);
    constexpr float X = 320.0f, Y = 180.0f, W = 1280.0f, H = 720.0f, kInner = 56.0f, kColW = 252.0f, kColStep = 305.0f;
    canvas.box("ms.rs.lb", mf.x(X), mf.y(Y), mf.dw(W), mf.dh(H), mul_alpha(0x0F0A0CF7u, alpha), mul_alpha(0x7A6238FFu, alpha), pen.z + 15, mf.dh(3.0f));
    canvas.box("ms.rs.lb2", mf.x(X + 7.0f), mf.y(Y + 7.0f), mf.dw(W - 14.0f), mf.dh(H - 14.0f), 0x00000000u, mul_alpha(0xC9A35C38u, alpha), pen.z + 15, mf.dh(2.0f));
    pen.text("ms.rs.lnm", name, X + kInner, Y + 58.0f, pen.fit(name, 27.0f, 420.0f, true), kBoneText, true, 16);
    const float after = X + kInner + pen.width(name, pen.fit(name, 27.0f, 420.0f, true), true) + 14.0f;
    pen.text("ms.rs.ldt", "\xC2\xB7", after, Y + 57.0f, 23.0f, 0xC9A35CB0u, false, 16);
    pen.text("ms.rs.lcl", page.clan, after + 18.0f, Y + 57.0f, 23.0f, kGiltText, false, 16, 0, false, true);
    pen.text("ms.rs.lrl", "Release Alt to return", X + W - kInner, Y + 57.0f, 20.0f, kMutedText, false, 16, 2, false, true);
    canvas.box("ms.rs.lhr", mf.x(X + kInner), mf.line_y(Y + 78.0f), mf.dw(W - 2.0f * kInner), mf.line_h(), mul_alpha(0xC9A35C70u, alpha), 0, pen.z + 16);
    int line = 0, nth_column = 0;
    float ly = 0.0f, cx0 = 0.0f;
    auto column = [&](const char* title) {
        cx0 = X + kInner + kColStep * static_cast<float>(nth_column);
        std::snprintf(id, sizeof(id), "ms.rs.lh%d", nth_column);
        caps.text(id, title, cx0, Y + 122.0f, 15.0f, kGiltText, true, 16);
        std::snprintf(id, sizeof(id), "ms.rs.lu%d", nth_column++);
        canvas.box(id, mf.x(cx0), mf.line_y(Y + 135.0f), mf.dw(kColW), mf.line_h(), mul_alpha(0xD6AE6470u, alpha), 0, pen.z + 16, 0.0f, mul_alpha(0xD6AE6400u, alpha), BLSE_GRADIENT_HORIZONTAL);
        ly = Y + 170.0f;
    };
    auto entry = [&](const char* what, int value, int gem, uint32_t color = 0) { // gem: the colour of its glass, -1 none
        const float in = gem >= 0 ? 18.0f : 0.0f;
        if (gem >= 0) {
            std::snprintf(id, sizeof(id), "ms.rs.lg_%d", line);
            pen.sign_centred(id, kGems[gem], cx0 + 5.0f, ly - 6.5f, 0.24f, 0xFFFFFFFFu, value > 0 ? 1.0f : 0.45f, 16);
        }
        std::snprintf(id, sizeof(id), "ms.rs.la%d", line);
        pen.text(id, what, cx0 + in, ly, 25.0f, color ? color : value > 0 ? kBoneText : 0x9C907CFFu, false, 16);
        std::snprintf(id, sizeof(id), "ms.rs.lx%d", line++);
        std::snprintf(buf, sizeof(buf), "%d", value);
        pen.text(id, buf, cx0 + kColW, ly, 26.0f, color ? color : value == 0 ? 0x857860FFu : 0xF3E4C2FFu, false, 16, 2, true);
        ly += 38.0f;
    };
    column("ATTRIBUTES");
    for (int i = 0; i < kNumAttributes; ++i) {
        if (i == 3 || i == 6) ly += 14.0f;
        entry(kAttributeDefs[i].display_name, S.attributes[i], i / 3);
    }
    column("ABILITIES");
    for (int hue = 0; hue < 3; ++hue) { // by the colour of their glass, as the attributes
        if (hue) ly += 14.0f;
        for (int i = 0; i < kNumAbilities; ++i)
            if (kSectors[kAttrCount + i].hue == hue) entry(kAbilityDefs[i].display_name, S.abilities[i], hue);
    }
    column("FEATS");
    for (int i = 0; i < 14; ++i) entry(kFeats[i].name, feat_value(S, i), -1);
    column("VAMPIRE");
    for (int d : discs) entry(kDisciplineDefs[d].display_name, S.disciplines[d], 3);
    if (!discs.empty()) {
        canvas.box("ms.rs.ldv", mf.x(cx0), mf.line_y(ly - 18.0f), mf.dw(kColW), mf.line_h(), mul_alpha(0xD6AE6450u, alpha), 0, pen.z + 16, 0.0f, 0xD6AE6400u, BLSE_GRADIENT_HORIZONTAL);
        ly += 20.0f;
    }
    entry("Humanity", hum, -1, hum > 3 ? kBoneText : 0xE0605AFFu);
    entry("Masquerade violations", vio, -1, vio > 0 ? 0xE0605AFFu : kBoneText);
    entry("Armor", S.armor_rating, -1);
    entry("Experience", S.xp, -1);
}

} // namespace giltui
