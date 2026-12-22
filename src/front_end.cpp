#include "front_end.h"
#include "ui_kit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {

namespace {

constexpr int kZ = theme::kZMenuBase + 80;
constexpr float kCenterX = 960.0f;         // centered title and buttons
constexpr float kLogoW = 600.0f;
constexpr float kLogoH = 600.0f * (540.0f / 1280.0f); // title_logo.png aspect (1280x540)
constexpr float kLogoTop = 160.0f;
constexpr float kButtonsTop = 528.0f;      // balanced separation below logo (no separator)
constexpr float kEscButtonsTop = 496.0f;   // 7 buttons in Esc menu (incl. Mod Configuration) stay balanced
constexpr float kButtonStep = 58.0f;

constexpr uint32_t kKicker = 0xC9A35CD8u;
constexpr uint32_t kButton = 0xDDD1BCE2u;
constexpr uint32_t kButtonHot = 0xE6C47CFFu;
constexpr uint32_t kGlow = 0xD9B36A34u; // the hover light: gilt, faint
constexpr const char* kGlowPath = "materials/giltui/menu_glow.png";
constexpr const char* kShadePath = "materials/giltui/frontend/menu_shade.png";
constexpr const char* kPauseVignettePath = "materials/giltui/frontend/pause_vignette.png";
constexpr const char* kTitleLogoPath = "materials/giltui/frontend/title_logo.png";
constexpr const char* kDialogCornerPath = "materials/giltui/frontend/dialog_corner.png";
constexpr uint32_t kTipText = 0xE4D9C2F2u;
constexpr uint32_t kBloodLo = 0x7A0E16FFu;
constexpr uint32_t kBloodHi = 0xD02A34FFu;

float smooth01(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void upper_into(const std::string& s, char* out, size_t cap) {
    if (!out || cap == 0) return;
    size_t n = std::min(s.size(), cap - 1);
    for (size_t i = 0; i < n; ++i) out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
    out[n] = '\0';
}

float text_h_ref(const UiCanvas& canvas, const MenuFrame& mf, const std::string& s, int size_px,
                 const char* face, float wrap_ref) {
    if (s.empty()) return 0.0f;
    float w = 0.0f, h = 0.0f;
    if (canvas.measure_text(s.c_str(), size_px, face, 400, 0, w, h, mf.dw(wrap_ref), 1.0f) && h > 0.0f)
        return h * mf.h / mf.fit;
    const float per_line = std::max(1.0f, wrap_ref * mf.fit / (static_cast<float>(size_px) * 0.42f));
    return std::ceil(static_cast<float>(s.size()) / per_line) * static_cast<float>(size_px) / mf.fit;
}

struct InMenus {
    UiCanvas& c;
    explicit InMenus(UiCanvas& canvas) : c(canvas) { c.set_force_in_menus(true); c.set_optical_center(true); }
    ~InMenus() { c.set_force_in_menus(false); c.set_optical_center(false); }
    InMenus(const InMenus&) = delete;
    InMenus& operator=(const InMenus&) = delete;
};

} // namespace

std::vector<PanelRecord> parse_menu_panels(const char* data, size_t size) {
    std::vector<PanelRecord> out;
    if (!data) return out;
    size_t i = 0;
    while (i < size && data[i]) {
        size_t end = i;
        while (end < size && data[end] && data[end] != '\x1e') ++end;
        // fields
        std::vector<std::string> f;
        size_t a = i;
        for (size_t k = i; k <= end; ++k) {
            if (k == end || data[k] == '\x1f') {
                f.emplace_back(data + a, k - a);
                a = k + 1;
            }
        }
        if (f.size() >= 9) {
            PanelRecord r;
            r.path = f[0];
            r.cls = f[1];
            r.visible = f[2] == "1";
            r.x = static_cast<float>(std::atof(f[3].c_str()));
            r.y = static_cast<float>(std::atof(f[4].c_str()));
            r.w = static_cast<float>(std::atof(f[5].c_str()));
            r.h = static_cast<float>(std::atof(f[6].c_str()));
            r.text = f[8];
            if (f.size() >= 10) r.kind = f[9];
            out.push_back(std::move(r));
        }
        i = end < size && data[end] == '\x1e' ? end + 1 : end;
    }
    return out;
}

void FrontEnd::reset() {
    const char* t = text_face_;
    const char* c = caps_face_;
    *this = FrontEnd{};
    text_face_ = t;
    caps_face_ = c;
}

int FrontEnd::on_hud_click(const char* id) const {
    if (!id || std::strncmp(id, "fe.b", 4) != 0) return -1;
    char* end = nullptr;
    const long i = std::strtol(id + 4, &end, 10);
    if (end == id + 4 || *end != '\0' || i < 0 || i >= 16) return -1;
    return static_cast<int>(i);
}

void FrontEnd::on_hud_hover(const char* id) {
    dlg_act_hovered_ = id && std::strcmp(id, "fe.dlg.act") == 0;
    hovered_ = on_hud_click(id);
    if (hovered_ >= 0) focus_ = hovered_;
}

int FrontEnd::on_key(const char* key, int button_count) {
    if (!key || button_count <= 0) return -1;
    if (_stricmp(key, "UPARROW") == 0 || _stricmp(key, "w") == 0) {
        focus_ = focus_ <= 0 ? button_count - 1 : focus_ - 1;
    } else if (_stricmp(key, "DOWNARROW") == 0 || _stricmp(key, "s") == 0) {
        focus_ = focus_ < 0 || focus_ >= button_count - 1 ? 0 : focus_ + 1;
    } else if (_stricmp(key, "ENTER") == 0 || _stricmp(key, "KP_ENTER") == 0) {
        return focus_ >= 0 && focus_ < button_count ? focus_ : -1;
    }
    return -1;
}

bool FrontEnd::draw(UiCanvas& canvas, const FrontView& v, float dt) {
    if (v.mode != last_mode_) {
        last_mode_ = v.mode;
        appear_ = 0.0f;
        t_ = 0.0f;
        hovered_ = -1;
        focus_ = -1;
        dlg_act_hovered_ = false;
        for (float& h : hot_) h = 0.0f;
        shown_progress_ = static_cast<float>(v.progress);
    }
    if (v.mode == FrontView::Mode::None) return false;
    appear_ = std::min(1.0f, appear_ + dt / 0.3f);
    t_ = std::min(t_ + dt, 5.0f);
    InMenus scope(canvas);
    if (v.mode == FrontView::Mode::Menu) draw_menu(canvas, v, dt);
    else draw_loading(canvas, v, dt);
    return true;
}

void FrontEnd::draw_menu(UiCanvas& canvas, const FrontView& v, float dt) {
    const float a = smooth01(appear_);
    if (v.in_level && v.pause_blur && !v.dialog_over) {
        // Real-world pause blur backdrop: smooth radial corner/edge vignette with clear blurred center.
        // Skipped while a VGUI dialog (Options / Load / Save) sits over the menu because the HUD draws over VGUI.
        canvas.sprite("fe.pvig", kPauseVignettePath, 0.0f, 0.0f, 1.0f, 1.0f,
                      mul_alpha(0xFFFFFFFFu, a), kZ - 2);
    }
    if (v.dialog_over) {
        // A game VGUI dialog sits over the menu: dress its 4 corners right on the frame border
        // (matching draw_panel_frame) and center its title evenly between the top edge and divider.
        if (v.dialog_rect.valid && v.dialog_rect.w > 40.0f && v.dialog_rect.h > 40.0f) {
            const UiViewport& vp = canvas.viewport();
            const MenuFrame mf(vp);
            const float sw = static_cast<float>(std::max(1, vp.width));
            const float sh = static_cast<float>(std::max(1, vp.height));
            const float dx = v.dialog_rect.x / sw;
            const float dy = v.dialog_rect.y / sh;
            const float dw = v.dialog_rect.w / sw;
            const float dh = v.dialog_rect.h / sh;
            // Sleek crisp corner ornaments (power-of-two 128px source -> ~54px = razor-sharp mip 1)
            const float c_px = std::clamp(mf.fit * 54.0f, 38.0f, 66.0f);
            const float cw = c_px / sw;
            const float ch = c_px / sh;
            // Measured main bar centers on Corner_small.png so the arms sit directly ON the dialog border
            // and the diamond finial overhangs cleanly outside the corner vertex (like draw_panel_frame).
            constexpr float kBarX = 32.5f / 685.0f;
            constexpr float kBarY = 36.5f / 685.0f;
            const float ox = cw * kBarX;
            const float oy = ch * kBarY;
            const uint32_t col = 0xFFFFFFFFu;
            const int cz = kZ + 60;
            canvas.sprite("fe.dlg.tl", kDialogCornerPath, dx - ox, dy - oy, cw, ch, col, cz, 0.0f, false,
                          0.0f, 0.0f, 1.0f, 1.0f);
            canvas.sprite("fe.dlg.tr", kDialogCornerPath, dx + dw + ox - cw, dy - oy, cw, ch, col, cz, 0.0f, false,
                          1.0f, 0.0f, 0.0f, 1.0f);
            canvas.sprite("fe.dlg.bl", kDialogCornerPath, dx - ox, dy + dh + oy - ch, cw, ch, col, cz, 0.0f, false,
                          0.0f, 1.0f, 1.0f, 0.0f);
            canvas.sprite("fe.dlg.br", kDialogCornerPath, dx + dw + ox - cw, dy + dh + oy - ch, cw, ch, col, cz, 0.0f, false,
                          1.0f, 1.0f, 0.0f, 0.0f);
            if (!v.dialog_rect.title.empty() && v.dialog_rect.sep_y > 16.0f) {
                char t[128];
                upper_into(v.dialog_rect.title, t, sizeof(t));
                const int t_px = mf.font(21.0f);
                const float ty = dy + (v.dialog_rect.sep_y * 0.5f) / sh;
                canvas.text("fe.dlg.title", t, dx + dw * 0.5f, ty, theme::kGilt, t_px, caps_face_, 400, 0,
                            1, 1, cz + 2);
            }
            if (v.dialog_rect.action.active && v.dialog_rect.action.w > 10.0f && v.dialog_rect.action.h > 10.0f) {
                const auto& act = v.dialog_rect.action;
                const float ax = act.x / sw;
                const float ay = act.y / sh;
                const float aw = act.w / sw;
                const float ah = act.h / sh;
                const uint32_t bg = dlg_act_hovered_ ? 0x221A12FFu : 0x100D0CFFu;
                const uint32_t bd = dlg_act_hovered_ ? 0xC9A35CFFu : 0x6A5636B9u;
                const uint32_t fg = dlg_act_hovered_ ? 0xF0DCACFFu : 0xDED4C0FFu;
                canvas.box("fe.dlg.act", ax, ay, aw, ah, bg, bd, cz + 1);
                canvas.clickable("fe.dlg.act", true);
                char lbl[64];
                upper_into(act.label, lbl, sizeof(lbl));
                const int b_px = std::clamp(static_cast<int>(std::lround(act.h * 0.54f)), 13, 22);
                canvas.text("fe.dlg.act.t", lbl, ax + aw * 0.5f, ay + ah * 0.5f, fg, b_px, caps_face_,
                            400, 0, 1, 1, cz + 2);
            }
        }
        return;
    }
    const MenuFrame mf(canvas.viewport());

    // Ultra-soft elliptical Gaussian radial shadow behind the button column (no rectangular edges)
    // plus a subtle bottom vignette (skipped when pause_blur already supplies the full corner vignette).
    const int n = std::min(static_cast<int>(v.buttons.size()), 16);
    const float btn_top = v.in_level ? kEscButtonsTop : kButtonsTop;
    const float btn_span = kButtonStep * static_cast<float>(std::max(1, n) - 1);
    const float shade_cy = btn_top + btn_span * 0.5f;
    const float shade_w = 880.0f;
    const float shade_h = btn_span + 440.0f;
    const uint32_t shade_col = (v.in_level && v.pause_blur) ? 0xFFFFFF78u : 0xFFFFFF94u;
    canvas.sprite("fe.shade", kShadePath, mf.x(kCenterX - shade_w * 0.5f), mf.y(shade_cy - shade_h * 0.5f),
                  mf.dw(shade_w), mf.dh(shade_h), mul_alpha(shade_col, a), kZ);
    if (!(v.in_level && v.pause_blur)) {
        canvas.box("fe.vig", 0.0f, mf.y(760.0f), 1.0f, 1.0f - mf.y(760.0f), 0x00000000u, 0, kZ, 0.0f,
                   mul_alpha(0x000000A8u, a), BLSE_GRADIENT_VERTICAL);
    }

    // Centered crimson VTMB title logo with subtle drop shadow.
    const float drift = (1.0f - a) * 10.0f;
    const float lx = kCenterX - kLogoW * 0.5f;
    const float ly = kLogoTop + drift;
    canvas.sprite("fe.logo.sh", kTitleLogoPath, mf.x(lx + 3.0f), mf.y(ly + 5.0f), mf.dw(kLogoW), mf.dh(kLogoH),
                  mul_alpha(0x000000B0u, a), kZ + 3);
    canvas.sprite("fe.logo", kTitleLogoPath, mf.x(lx), mf.y(ly), mf.dw(kLogoW), mf.dh(kLogoH),
                  mul_alpha(0xFFFFFFFFu, a), kZ + 4);

    // Buttons: centered, in the game's order, with its labels.
    const int lbl_px = mf.font(20.0f);
    char id[24];
    for (int i = 0; i < n; ++i) {
        const bool hot = i == hovered_ || i == focus_;
        hot_[i] = exp_lerp(hot_[i], hot ? 1.0f : 0.0f, 14.0f, dt);
        const float h = hot_[i];
        const float ba = a * smooth01((t_ - 0.05f * static_cast<float>(i)) / 0.25f);
        const float cy = btn_top + kButtonStep * static_cast<float>(i);
        char label[128];
        upper_into(v.buttons[static_cast<size_t>(i)].label, label, sizeof(label));
        const float lw = text_w_ref(canvas, mf, label, lbl_px, caps_face_, 400);
        const float hit_w = std::max(320.0f, lw + 100.0f);

        std::snprintf(id, sizeof(id), "fe.b%d", i);
        // The hit area (invisible) and, on hover, a very soft gilt light behind the label (no edges).
        canvas.box(id, mf.x(kCenterX - hit_w * 0.5f), mf.y(cy - 23.0f), mf.dw(hit_w), mf.dh(46.0f),
                   0xC9A35C00u, 0, kZ + 1);
        canvas.clickable(id, true);
        std::snprintf(id, sizeof(id), "fe.b%d.g", i);
        if (h > 0.01f) {
            const float gw = lw + 320.0f, gh = 96.0f;
            canvas.sprite(id, kGlowPath, mf.x(kCenterX - gw * 0.5f), mf.y(cy - gh * 0.5f), mf.dw(gw), mf.dh(gh),
                          mul_alpha(kGlow, ba * h), kZ + 2);
        } // (not drawn: the canvas drops it at the end of the frame)
        std::snprintf(id, sizeof(id), "fe.b%d.sh", i);
        canvas.text(id, label, mf.x(kCenterX + 1.5f), mf.y(cy + 2.0f), mul_alpha(0x000000B8u, ba),
                    lbl_px, caps_face_, 400, 0, 1, 1, kZ + 3);
        std::snprintf(id, sizeof(id), "fe.b%d.t", i);
        canvas.text(id, label, mf.x(kCenterX), mf.y(cy), mul_alpha(lerp_color(kButton, kButtonHot, h), ba),
                    lbl_px, caps_face_, 400, 0, 1, 1, kZ + 4);
        if (h > 0.01f) {
            const float dx = lw * 0.5f + 22.0f;
            std::snprintf(id, sizeof(id), "fe.b%d.dl", i);
            canvas.diamond(id, mf.x(kCenterX - dx), mf.y(cy), mf.dh(3.8f), mul_alpha(kButtonHot, ba * h), 0, kZ + 4);
            std::snprintf(id, sizeof(id), "fe.b%d.dr", i);
            canvas.diamond(id, mf.x(kCenterX + dx), mf.y(cy), mf.dh(3.8f), mul_alpha(kButtonHot, ba * h), 0, kZ + 4);
            std::snprintf(id, sizeof(id), "fe.b%d.u", i);
            const float uh = lw * 0.5f * h;
            canvas.line(id, mf.x(kCenterX - uh), mf.y(cy + 17.0f), mf.x(kCenterX + uh), mf.y(cy + 17.0f),
                        mul_alpha(0xC9A35C90u, ba * h), 1, kZ + 3);
        }
    }
}

void FrontEnd::draw_loading(UiCanvas& canvas, const FrontView& v, float dt) {
    const MenuFrame mf(canvas.viewport());
    const float a = smooth01(appear_);
    shown_progress_ = exp_lerp(shown_progress_, static_cast<float>(std::clamp(v.progress, 0, 100)), 12.0f, dt);

    // A dark band rising from the bottom carries the tip and the bar (fully opaque at the bottom so no corner logos bleed through).
    canvas.box("fe.vig", 0.0f, mf.y(600.0f), 1.0f, mf.y(870.0f) - mf.y(600.0f), 0x00000000u, 0, kZ, 0.0f,
               0x000000FFu, BLSE_GRADIENT_VERTICAL);
    canvas.box("fe.band", 0.0f, mf.y(869.0f), 1.0f, 1.0f - mf.y(869.0f), 0x000000FFu, 0, kZ);

    // The tip, bottom left, with a gilt rule beside it.
    const float x0 = 170.0f, bar_y = 994.0f, wrap = 1040.0f;
    if (!v.tip.empty()) {
        const int tip_px = mf.font(19.0f);
        const float th = std::min(260.0f, text_h_ref(canvas, mf, v.tip, tip_px, text_face_, wrap));
        const float top = 946.0f - th;
        canvas.box("fe.tipbar", mf.x(x0 - 24.0f), mf.y(top + 2.0f), mf.dw(2.0f), mf.dh(th - 4.0f),
                   mul_alpha(0xC9A35C70u, a), 0, kZ + 3);
        canvas.text("fe.tip", v.tip.c_str(), mf.x(x0), mf.y(top), mul_alpha(kTipText, a), tip_px, text_face_, 400, 0, 0, 0,
                    kZ + 4, mf.dw(wrap), 1.0f);
    }

    // The loading bar: a faint gilt track, a blood fill with a bright head.
    const float bx0 = x0 - 24.0f, bx1 = 1920.0f - bx0;
    const float p = clampf(shown_progress_ / 100.0f, 0.0f, 1.0f);
    canvas.box("fe.track", mf.x(bx0), mf.y(bar_y - 0.5f), mf.dw(bx1 - bx0), mf.dh(1.0f), mul_alpha(0xC9A35C38u, a), 0, kZ + 2);
    const float fx = bx0 + (bx1 - bx0) * p;
    if (p > 0.001f) {
        canvas.box("fe.fill", mf.x(bx0), mf.y(bar_y - 1.5f), mf.dw(fx - bx0), mf.dh(3.0f), mul_alpha(kBloodLo, a), 0, kZ + 3,
                   0.0f, mul_alpha(kBloodHi, a), BLSE_GRADIENT_HORIZONTAL);
        canvas.box("fe.glow", mf.x(std::max(bx0, fx - 70.0f)), mf.y(bar_y - 4.0f), mf.dw(std::min(70.0f, fx - bx0)), mf.dh(8.0f),
                   0xD02A3400u, 0, kZ + 2, mf.dh(4.0f), mul_alpha(0xE0404A50u, a), BLSE_GRADIENT_HORIZONTAL);
        canvas.diamond("fe.head", mf.x(fx), mf.y(bar_y), mf.dh(4.0f), mul_alpha(0xF0D08CFFu, a), 0, kZ + 4);
    }
}

} // namespace giltui
