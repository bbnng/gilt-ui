#include "dialog_box.h"
#include "ui_kit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {

namespace {

// Layout, in 1080p reference pixels (MenuFrame).
constexpr float kBoxW = 1120.0f;
constexpr float kBoxBottom = 1080.0f - 46.0f;
constexpr float kTextInset = 76.0f;   // symmetrical left/right text margin inside the dialogue box
constexpr float kTextRightPad = 76.0f;
constexpr float kPadTop = 24.0f, kPadBottomReplies = 26.0f, kPadBottomNpc = 31.0f;
constexpr float kRowGap = 2.0f;
constexpr int kZ = theme::kZMenuBase + 60;

// Colours
constexpr uint32_t kNpcText = 0xEADFC8FFu;
constexpr uint32_t kReplyText = 0xD6CAB4FFu;
constexpr uint32_t kReplyHot = 0xF6EBD3FFu;
constexpr uint32_t kReplySilent = 0x9C907EFFu;   // "...." replies (the player says nothing)
constexpr uint32_t kEcho = 0xC4A468FFu;          // the reply the player gave, above the NPC's answer
constexpr uint32_t kDivider = 0xC9A35C3Cu;       // the needle rule's outer (faint) colour

const char* kEllipsis = "\xE2\x80\xA6";          // U+2026
const char* kEmDash = "\xE2\x80\x94";            // U+2014

float smooth01(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Height of a wrapped text in reference pixels (an estimate before BLSE can measure).
float text_h_ref(const UiCanvas& canvas, const MenuFrame& mf, const std::string& s, int size_px,
                 const char* face, int flags, float wrap_ref) {
    if (s.empty()) return 0.0f;
    float w = 0.0f, h = 0.0f;
    if (canvas.measure_text(s.c_str(), size_px, face, 400, flags, w, h, mf.dw(wrap_ref), 1.0f) && h > 0.0f)
        return h * mf.h / mf.fit;
    const float per_line = std::max(1.0f, wrap_ref * mf.fit / (static_cast<float>(size_px) * 0.42f));
    const float lines = std::ceil(static_cast<float>(s.size()) / per_line);
    return lines * static_cast<float>(size_px) / mf.fit;
}

bool silent(const std::string& s) { return s == "...." || s == "..."; }

struct ForceInMenus {
    UiCanvas& c;
    explicit ForceInMenus(UiCanvas& canvas) : c(canvas) { c.set_force_in_menus(true); c.set_optical_center(true); }
    ~ForceInMenus() { c.set_force_in_menus(false); c.set_optical_center(false); }
    ForceInMenus(const ForceInMenus&) = delete;
    ForceInMenus& operator=(const ForceInMenus&) = delete;
};

} // namespace

DialogView dialog_view_from(const BLSE_DialogState& s) {
    DialogView v;
    v.active = s.active != 0;
    v.replies_shown = s.replies_shown != 0;
    v.picked_shown = s.picked_shown != 0;
    v.malkavian = s.malkavian != 0;
    v.reply_count = std::clamp(static_cast<int>(s.reply_count), 0, 4);
    for (int i = 0; i < v.reply_count; ++i) {
        v.reply_kind[i] = s.reply_kind[i];
        v.reply_level[i] = std::clamp(static_cast<int>(s.reply_level[i]), 0, 10);
        v.replies[i].assign(s.replies[i], strnlen(s.replies[i], sizeof(s.replies[i])));
    }
    v.picked = s.picked;
    v.npc_text.assign(s.npc_text, strnlen(s.npc_text, sizeof(s.npc_text)));
    v.picked_text.assign(s.picked_text, strnlen(s.picked_text, sizeof(s.picked_text)));
    return v;
}

const char* dialog_kind_tag(int kind) {
    switch (kind) {
        case BLSE_DIALOG_REPLY_PERSUASION:   return "PERSUASION";
        case BLSE_DIALOG_REPLY_INTIMIDATION: return "INTIMIDATION";
        case BLSE_DIALOG_REPLY_SEDUCTION:    return "SEDUCTION";
        case BLSE_DIALOG_REPLY_DOMINATE:     return "DOMINATE";
        case BLSE_DIALOG_REPLY_DEMENTATION:  return "DEMENTATION";
        case BLSE_DIALOG_REPLY_PRESENCE:     return "PRESENCE";
        default:                             return "";
    }
}

// The game's colours for these replies (blue, green, pink, red), muted to sit with the gilt.
uint32_t dialog_kind_color(int kind) {
    switch (kind) {
        case BLSE_DIALOG_REPLY_PERSUASION:   return 0x86A9E6FFu;
        case BLSE_DIALOG_REPLY_INTIMIDATION: return 0x7FC694FFu;
        case BLSE_DIALOG_REPLY_SEDUCTION:    return 0xDE93CFFFu;
        case BLSE_DIALOG_REPLY_DOMINATE:     return 0xDE5E52FFu;
        case BLSE_DIALOG_REPLY_DEMENTATION:  return 0xB58AE0FFu;
        case BLSE_DIALOG_REPLY_PRESENCE:     return 0xE89D72FFu;
        default:                             return theme::kGiltCaption;
    }
}

// Deep saturated tones for Stylized Dialogue Fonts mode so the reply text matches the rich
// depth of the discipline/skill colors instead of washing out toward bone ivory.
uint32_t dialog_stylized_color(int kind) {
    switch (kind) {
        case BLSE_DIALOG_REPLY_PERSUASION:   return 0x6E95D8FFu;
        case BLSE_DIALOG_REPLY_INTIMIDATION: return 0x68B47EFFu;
        case BLSE_DIALOG_REPLY_SEDUCTION:    return 0xD278C2FFu;
        case BLSE_DIALOG_REPLY_DOMINATE:     return 0xD4483EFFu;
        case BLSE_DIALOG_REPLY_DEMENTATION:  return 0xA372D6FFu;
        case BLSE_DIALOG_REPLY_PRESENCE:     return 0xDD8456FFu;
        default:                             return theme::kGiltCaption;
    }
}

void DialogPanel::reset() {
    const char* text = text_face_;
    const char* caps = caps_face_;
    const char* sed  = seduction_face_;
    const char* intm = intimidation_face_;
    const char* pres = presence_face_;
    const char* dom  = dominate_face_;
    const char* mad  = madness_face_;
    const bool styl  = stylized_fonts_;
    *this = DialogPanel{};
    text_face_         = text;
    caps_face_         = caps;
    seduction_face_    = sed;
    intimidation_face_ = intm;
    presence_face_     = pres;
    dominate_face_     = dom;
    madness_face_      = mad;
    stylized_fonts_    = styl;
}

void DialogPanel::resolve_reply_style(int kind, bool is_silent,
                                      const char*& out_face, int& out_flags,
                                      float& out_ref_px, float& out_y_off) const {
    out_face = text_face_;
    out_flags = malkavian_ ? BLSE_FONT_ITALIC : 0;
    out_ref_px = 18.5f;
    out_y_off = 0.0f;
    if (!stylized_fonts_ || is_silent) return;

    // Per-font vertical optical offsets compensate for each TTF's OS/2 winAscent/winDescent ratio
    // so every stylized typeface's first line sits vertically centered against the [1]-[4] keycaps.
    switch (kind) {
        case BLSE_DIALOG_REPLY_PERSUASION:
            out_face = text_face_;
            out_flags = BLSE_FONT_ITALIC;
            out_ref_px = 19.0f;
            out_y_off = -0.3f;
            return;
        case BLSE_DIALOG_REPLY_SEDUCTION:
            out_face = seduction_face_;
            out_flags = 0;
            out_ref_px = 20.5f;
            out_y_off = 0.2f;
            return;
        case BLSE_DIALOG_REPLY_INTIMIDATION:
            out_face = intimidation_face_;
            out_flags = 0;
            out_ref_px = 19.5f;
            out_y_off = 0.0f;
            return;
        case BLSE_DIALOG_REPLY_PRESENCE:
            out_face = presence_face_;
            out_flags = 0;
            out_ref_px = 16.0f;
            out_y_off = 3.2f;
            return;
        case BLSE_DIALOG_REPLY_DOMINATE:
            out_face = dominate_face_;
            out_flags = 0;
            out_ref_px = 17.5f;
            out_y_off = 2.0f;
            return;
        case BLSE_DIALOG_REPLY_DEMENTATION:
            out_face = madness_face_;
            out_flags = 0;
            out_ref_px = 18.5f;
            out_y_off = 2.8f;
            return;
        default:
            if (malkavian_) {
                out_face = madness_face_;
                out_flags = 0;
                out_ref_px = 18.5f;
                out_y_off = 2.8f;
            }
            return;
    }
}

int DialogPanel::on_hud_click(const char* id) const {
    if (!id || !was_active_ || alpha_ <= 0.001f) return -1;
    if (id[0] == '\0' || std::strcmp(id, "dlg.box") == 0 || std::strcmp(id, "dlg.skip") == 0) {
        return mode_ != Mode::Replies ? kSkip : -1;
    }
    if (std::strncmp(id, "dlg.r", 5) == 0 && id[5] >= '0' && id[5] <= '3' && id[6] == '\0') {
        const int i = id[5] - '0';
        return mode_ == Mode::Replies && i < shown_count_ ? i : -1;
    }
    return -1;
}

void DialogPanel::on_hud_hover(const char* id) {
    hovered_ = -1;
    if (id && std::strncmp(id, "dlg.r", 5) == 0 && id[5] >= '0' && id[5] <= '3' && id[6] == '\0') hovered_ = id[5] - '0';
}

void DialogPanel::track(const DialogView& v, float dt) {
    npc_anim_ += dt;
    replies_anim_ += dt;
    echo_anim_ += dt;
    if (pick_pending_) others_fade_ = std::max(0.0f, others_fade_ - dt / 0.25f);

    if (v.active && !was_active_) {
        // A new conversation (the old one may still be fading out: start clean).
        const float a = alpha_;
        reset();
        alpha_ = a;
    }
    was_active_ = v.active;
    alpha_ = v.active ? std::min(1.0f, alpha_ + dt / 0.18f) : std::max(0.0f, alpha_ - dt / 0.22f);
    if (!v.active) return; // fading out: the last content stays

    malkavian_ = v.malkavian;
    if (v.npc_text != npc_text_) {
        npc_text_ = v.npc_text;
        npc_anim_ = 0.0f;
        if (pick_pending_) { // the NPC answers the reply just picked: echo it above the answer
            echo_ = silent(pick_text_) ? std::string() : pick_text_;
            echo_anim_ = 0.0f;
            pick_pending_ = false;
            picked_ = -1;
        }
    }

    if (v.replies_shown && v.reply_count > 0) {
        bool changed = v.reply_count != shown_count_ || picked_ >= 0;
        for (int i = 0; i < v.reply_count && !changed; ++i)
            changed = v.replies[i] != shown_[i] || v.reply_kind[i] != shown_kind_[i] || v.reply_level[i] != shown_level_[i];
        if (changed) {
            shown_count_ = v.reply_count;
            for (int i = 0; i < 4; ++i) {
                shown_[i] = i < v.reply_count ? v.replies[i] : std::string();
                shown_kind_[i] = i < v.reply_count ? v.reply_kind[i] : 0;
                shown_level_[i] = i < v.reply_count ? v.reply_level[i] : 0;
            }
            replies_anim_ = 0.0f;
        }
        pick_pending_ = false;
        picked_ = -1;
        mode_ = Mode::Replies;
    } else if (v.picked_shown && v.picked >= 0 && v.picked < shown_count_ && !pick_pending_ && picked_ < 0 &&
               mode_ == Mode::Replies) {
        // The player picked a reply: it stays lit while the others fade, until the NPC answers.
        picked_ = v.picked;
        pick_text_ = !v.picked_text.empty() ? v.picked_text : shown_[v.picked];
        pick_pending_ = true;
        others_fade_ = 1.0f;
        mode_ = Mode::Picked;
    } else if (!(pick_pending_ && mode_ == Mode::Picked)) {
        mode_ = Mode::None;
    }
}

bool DialogPanel::update_and_draw(UiCanvas& canvas, const DialogView& v, float dt) {
    track(v, dt);
    if (alpha_ <= 0.001f) {
        box_h_ = 0.0f;
        return false;
    }
    ForceInMenus scope(canvas);
    const MenuFrame mf(canvas.viewport());
    const float a = alpha_;

    const int npc_px = mf.font(21.0f);
    const int echo_px = mf.font(17.5f);
    const int tag_px = mf.font(11.0f);
    const int key_px = mf.font(14.0f);

    const float box_x = 960.0f - kBoxW * 0.5f;
    const float text_x = box_x + kTextInset;
    const float text_w = kBoxW - kTextInset - kTextRightPad;

    // --- Measure, from the bottom up: replies, divider, the NPC's line, the echo.
    const bool rows = mode_ != Mode::None && shown_count_ > 0;
    const int n = rows ? shown_count_ : 0;
    const float base_cell = static_cast<float>(mf.font(18.5f)) / mf.fit;
    float prefix_w[4] = {}, row_h[4] = {}, row_text_w[4] = {}, row_y_off[4] = {}, row_line_w[4] = {};
    const char* row_face[4] = {};
    int row_flags[4] = {};
    int row_px[4] = {};
    std::string row_text[4];
    for (int i = 0; i < n; ++i) {
        const char* tag = dialog_kind_tag(shown_kind_[i]);
        const int level = shown_level_[i];
        float pw = 0.0f;
        float right_pips_w = 0.0f;
        if (stylized_fonts_) {
            // Stylized mode: hide text tags and place specialty diamonds on the right of the line so
            // all replies align cleanly flush-left with the numbered keycaps.
            if (level > 0) right_pips_w = 12.0f + static_cast<float>(std::min(level, 10)) * 9.0f + 4.0f;
        } else {
            if (tag[0]) pw += text_w_ref(canvas, mf, tag, tag_px, caps_face_, 400) + 9.0f;
            if (level > 0) pw += static_cast<float>(level) * 9.0f + 3.0f;
            if (pw > 0.0f) pw += 12.0f;
        }
        prefix_w[i] = pw;
        const bool is_sil = silent(shown_[i]);
        row_text[i] = is_sil ? std::string(kEllipsis) : shown_[i];
        row_text_w[i] = std::max(120.0f, text_w - pw - right_pips_w);

        float ref_px = 18.5f;
        resolve_reply_style(shown_kind_[i], is_sil, row_face[i], row_flags[i], ref_px, row_y_off[i]);
        row_px[i] = mf.font(ref_px);
        float mw = 0.0f, mh = 0.0f;
        if (canvas.measure_text(row_text[i].c_str(), row_px[i], row_face[i], 400, row_flags[i], mw, mh) && mw > 0.0f) {
            row_line_w[i] = mw * mf.w / mf.fit;
        } else {
            row_line_w[i] = static_cast<float>(row_text[i].size()) * ref_px * 0.44f;
        }
        const float th = text_h_ref(canvas, mf, row_text[i], row_px[i], row_face[i], row_flags[i], row_text_w[i]);
        row_h[i] = std::max(36.0f, th + 12.0f + std::max(0.0f, row_y_off[i]));
        // After a pick the other replies shrink away as they fade, and the chosen one glides into place.
        if (mode_ == Mode::Picked && i != picked_) row_h[i] *= smooth01(others_fade_);
    }
    const float npc_h = text_h_ref(canvas, mf, npc_text_, npc_px, text_face_, 0, text_w);
    std::string echo_line;
    if (!echo_.empty()) echo_line = std::string(kEmDash) + " " + echo_;
    const float echo_h = text_h_ref(canvas, mf, echo_line, echo_px, text_face_, BLSE_FONT_ITALIC, text_w);

    float row_top[4] = {};
    const float pad_bottom = (n > 0) ? kPadBottomReplies : kPadBottomNpc;
    float y = kBoxBottom - pad_bottom;
    for (int i = n - 1; i >= 0; --i) {
        row_top[i] = y - row_h[i];
        y = row_top[i] - (row_h[i] > 0.5f ? kRowGap : 0.0f);
    }
    float div_y = 0.0f;
    if (n > 0) {
        y += kRowGap;
        div_y = y - 13.0f;
        y = div_y - (npc_h > 0.0f ? 15.0f : 0.0f);
    }
    const float npc_top = y - npc_h;
    y = npc_top;
    float echo_top = 0.0f;
    if (echo_h > 0.0f) {
        echo_top = y - 10.0f - echo_h;
        y = echo_top;
    }
    const float target_h = kBoxBottom - (y - kPadTop);
    box_h_ = box_h_ <= 0.0f ? target_h : exp_lerp(box_h_, target_h, 20.0f, dt);
    const float box_top = kBoxBottom - box_h_;

    // --- Full-screen invisible click catcher while the NPC is speaking so LMB anywhere skips the line.
    const bool can_skip = was_active_ && mode_ != Mode::Replies;
    canvas.box("dlg.skip", 0.0f, 0.0f, 1.0f, 1.0f, 0x00000000u, 0, kZ - 12);
    canvas.clickable("dlg.skip", can_skip);

    // --- A dark band rising from the bottom of the screen seats the box; then the panel.
    canvas.box("dlg.vig", 0.0f, mf.y(box_top - 170.0f), 1.0f, std::max(0.0f, 1.0f - mf.y(box_top - 170.0f)),
               0x00000000u, 0, kZ - 10, 0.0f, mul_alpha(0x000000B4u, a), BLSE_GRADIENT_VERTICAL);
    draw_panel_frame(canvas, mf, "dlg.box", mf.x(box_x), mf.y(box_top), mf.dw(kBoxW), mf.dh(box_h_), a, kZ, 72.0f);
    canvas.clickable("dlg.box", can_skip);

    // --- The reply the player gave, echoed above the NPC's answer.
    if (!echo_line.empty()) {
        const float ea = a * smooth01(echo_anim_ / 0.35f);
        canvas.text("dlg.echo", echo_line.c_str(), mf.x(text_x), mf.y(echo_top), mul_alpha(kEcho, ea), echo_px,
                    text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 6, mf.dw(text_w), 1.0f);
    }

    // --- The NPC's line.
    if (!npc_text_.empty()) {
        const float t = smooth01(npc_anim_ / 0.35f);
        const float drift = (1.0f - t) * 6.0f;
        canvas.text("dlg.npc", npc_text_.c_str(), mf.x(text_x), mf.y(npc_top + drift), mul_alpha(kNpcText, a * t),
                    npc_px, text_face_, 400, 0, 0, 0, kZ + 6, mf.dw(text_w), 1.0f);
    }

    if (n == 0) return true;

    // --- Divider, then the replies.
    // One faint hairline across the text column (user: no brighter middle).
    canvas.line("dlg.div", mf.x(text_x), mf.y(div_y), mf.x(text_x + text_w), mf.y(div_y), mul_alpha(kDivider, a), 1, kZ + 5);

    char id[32];
    for (int i = 0; i < n; ++i) {
        float ra = a * smooth01((replies_anim_ - 0.06f * static_cast<float>(i)) / 0.22f);
        const bool chosen = mode_ == Mode::Picked && i == picked_;
        if (mode_ == Mode::Picked && !chosen) ra *= smooth01(others_fade_) * smooth01(others_fade_);
        const bool hot = (mode_ == Mode::Replies && hovered_ == i) || chosen;
        const float top = row_top[i];
        const float cy = top + 6.0f + base_cell * 0.585f;   // consistent optical centre across all rows & keycaps

        // The whole row is the click target; lit while hovered or chosen.
        std::snprintf(id, sizeof(id), "dlg.r%d", i);
        canvas.box(id, mf.x(box_x + 24.0f), mf.y(top), mf.dw(kBoxW - 48.0f), mf.dh(row_h[i]),
                   hot ? mul_alpha(0xC9A35C2Cu, ra) : 0x00000000u, 0, kZ + 2, mf.dh(3.0f),
                   hot ? mul_alpha(0xC9A35C00u, ra) : 0x00000000u, BLSE_GRADIENT_HORIZONTAL);
        canvas.clickable(id, mode_ == Mode::Replies);
        if (ra <= 0.004f) continue;
        if (hot) {
            std::snprintf(id, sizeof(id), "dlg.r%d.bar", i);
            canvas.box(id, mf.x(box_x + 24.0f), mf.y(top + 5.0f), mf.dw(2.0f), mf.dh(row_h[i] - 10.0f),
                       mul_alpha(0xE2C078E6u, ra), 0, kZ + 3);
        }

        // Key cap with the reply's number (keys 1-4 pick it, as in the game).
        const float kw = 26.0f, kh = 24.0f, kx = box_x + 36.0f;
        std::snprintf(id, sizeof(id), "dlg.r%d.k", i);
        canvas.box(id, mf.x(kx), mf.y(cy - kh * 0.5f), mf.dw(kw), mf.dh(kh), mul_alpha(0x0A0708D0u, ra),
                   mul_alpha(hot ? 0xE2C078E6u : 0xC9A35C78u, ra), kZ + 3, mf.dh(3.0f));
        char num[4];
        std::snprintf(num, sizeof(num), "%d", i + 1);
        std::snprintf(id, sizeof(id), "dlg.r%d.kt", i);
        canvas.text(id, num, mf.x(kx + kw * 0.5f), mf.y(cy), mul_alpha(hot ? kReplyHot : theme::kBone, ra), key_px,
                    text_face_, 700, 0, 1, 1, kZ + 4);

        // Skill / Discipline tag and its level, in the kind's colour.
        // When stylized fonts are enabled, hide the discipline/skill name label and draw the
        // specialty diamond pip(s) on the right side of the line instead.
        const int kind = shown_kind_[i];
        const uint32_t kcol = stylized_fonts_ ? dialog_stylized_color(kind) : dialog_kind_color(kind);
        float px = text_x;
        const char* tag = dialog_kind_tag(kind);
        if (!stylized_fonts_ && tag[0]) {
            std::snprintf(id, sizeof(id), "dlg.r%d.tg", i);
            canvas.text(id, tag, mf.x(px), mf.y(cy), mul_alpha(kcol, ra), tag_px, caps_face_, 400, 0, 0, 1, kZ + 4);
            px += text_w_ref(canvas, mf, tag, tag_px, caps_face_, 400) + 9.0f;
        }
        const float pip_start_x = stylized_fonts_
            ? (text_x + std::min(row_line_w[i], row_text_w[i]) + 12.0f)
            : px;
        for (int k = 0; k < shown_level_[i] && k < 10; ++k) {
            std::snprintf(id, sizeof(id), "dlg.r%d.p%d", i, k);
            canvas.diamond(id, mf.x(pip_start_x + 3.5f + 9.0f * static_cast<float>(k)), mf.y(cy), mf.dh(3.4f),
                           mul_alpha(kcol, ra), 0, kZ + 4);
        }

        // The reply.
        uint32_t col = hot ? kReplyHot : kReplyText;
        if (kind != BLSE_DIALOG_REPLY_NORMAL) {
            if (stylized_fonts_) {
                col = hot ? lerp_color(kcol, 0xFFF5E6FFu, 0.22f) : kcol;
            } else {
                col = lerp_color(col, kcol, hot ? 0.16f : 0.24f);
            }
        }
        if (silent(shown_[i])) col = hot ? kReplyText : kReplySilent;
        std::snprintf(id, sizeof(id), "dlg.r%d.t", i);
        canvas.text(id, row_text[i].c_str(), mf.x(text_x + prefix_w[i]), mf.y(top + 6.0f + row_y_off[i]),
                    mul_alpha(col, ra), row_px[i], row_face[i], 400, row_flags[i], 0, 0, kZ + 4,
                    mf.dw(row_text_w[i]), 1.0f);
    }
    return true;
}

} // namespace giltui
