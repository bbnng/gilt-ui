#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "layout_editor.h"
#include "lang.h"
#include "ui_kit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace giltui {

namespace {

constexpr int kZLayoutBase = 760;
constexpr uint32_t kLeGilt    = 0xC9A35CFFu;
constexpr uint32_t kLeGiltHi  = 0xEAD08EFFu;
constexpr uint32_t kLeBone    = 0xEAE0CCFFu;
constexpr uint32_t kLeMuted   = 0xA89C8EFFu;
constexpr uint32_t kLeBg      = 0x0C090DEEu;

bool ieq_le(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

std::string upper_le(const std::string& s) {
    return lang::upper(lang::tr(s));
}

struct InMenusGuard {
    UiCanvas& c;
    explicit InMenusGuard(UiCanvas& cv) : c(cv) { c.set_force_in_menus(true); c.set_optical_center(true); }
    ~InMenusGuard() { c.set_optical_center(false); c.set_force_in_menus(false); }
    InMenusGuard(const InMenusGuard&) = delete;
    InMenusGuard& operator=(const InMenusGuard&) = delete;
};

} // namespace

void LayoutEditor::init(const BLSE_HostAPI* host, MenuCatalog* catalog, LayoutConfig* cfg,
                        NotifyFn on_changed, NotifyFn on_close) {
    host_ = host;
    catalog_ = catalog;
    cfg_ = cfg;
    on_changed_ = std::move(on_changed);
    on_close_ = std::move(on_close);
    preview_hud_.set_layout(cfg_);
    preview_menu_.init(host_, nullptr, nullptr);
    preview_menu_.set_layout(cfg_);
    preview_quickloot_.init(host_, catalog_, nullptr);
    preview_quickloot_.set_layout(cfg_);
}

void LayoutEditor::set_fonts(const char* display_face, const char* detail_face,
                             const char* text_face, const char* caps_face) {
    if (display_face) font_display_ = display_face;
    if (detail_face)  font_detail_  = detail_face;
    if (text_face)    font_text_    = text_face;
    if (caps_face)    font_caps_    = caps_face;
    preview_hud_.set_fonts(font_display_.c_str(), font_detail_.c_str());
    preview_menu_.set_fonts(font_display_.c_str(), font_detail_.c_str(), font_text_.c_str(), font_caps_.c_str());
    preview_quickloot_.set_fonts(font_display_.c_str(), font_detail_.c_str(), font_text_.c_str(), font_caps_.c_str());
}

void LayoutEditor::seed_previews() {
    if (previews_seeded_) return;
    previews_seeded_ = true;

    // Seed sample Inventory items for the Inventory & Barter editor preview
    auto ms_ptr = std::make_unique<MenuSnapshot>();
    MenuSnapshot& ms = *ms_ptr;
    ms.health = 88; ms.max_health = 100;
    ms.blood = 11;  ms.max_blood = 15;
    ms.money = 340;
    ms.armor_rating = 2;
    ms.humanity = 7;
    std::snprintf(ms.char_name, sizeof(ms.char_name), "Fledgling");
    std::snprintf(ms.clan_name, sizeof(ms.clan_name), "Toreador");
    struct SampleItem { const char* cls; int count; uint32_t flags; };
    static const SampleItem kInvSamples[] = {
        {"item_w_thirtyeight",    1, kItemFlagEquipped},
        {"item_w_ithaca_m_37",    1, 0},
        {"item_w_tire_iron",      1, 0},
        {"item_a_body_armor",     1, kItemFlagWorn},
        {"item_g_bloodpack",      3, 0},
        {"item_g_lockpick",       1, 0},
    };
    ms.item_count = static_cast<int32_t>(sizeof(kInvSamples) / sizeof(kInvSamples[0]));
    for (int i = 0; i < ms.item_count; ++i) {
        std::snprintf(ms.items[i].classname, sizeof(ms.items[i].classname), "%s", kInvSamples[i].cls);
        ms.items[i].count = kInvSamples[i].count;
        ms.items[i].flags = kInvSamples[i].flags;
    }
    preview_menu_.apply_snapshot(ms);
    preview_menu_.set_open_for_preview(MenuTab::Inventory);

    // Seed sample QuickLoot container for the QuickLoot editor preview
    auto ql_ptr = std::make_unique<BLSE_BarterState>();
    BLSE_BarterState& ql = *ql_ptr;
    ql.struct_size = sizeof(ql);
    ql.active = 1;
    ql.mode = BLSE_BARTER_MODE_HOVER_LOOT;
    ql.target_entity = 1;
    std::snprintf(ql.merchant_name, sizeof(ql.merchant_name), "Footlocker");
    ql.merchant_count = 3;
    std::snprintf(ql.merchant_items[0].classname, sizeof(ql.merchant_items[0].classname), "item_w_tire_iron");
    std::snprintf(ql.merchant_items[0].name, sizeof(ql.merchant_items[0].name), "Tire Iron");
    ql.merchant_items[0].price = 15; ql.merchant_items[0].count = 1; ql.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;
    std::snprintf(ql.merchant_items[1].classname, sizeof(ql.merchant_items[1].classname), "item_g_bloodpack");
    std::snprintf(ql.merchant_items[1].name, sizeof(ql.merchant_items[1].name), "Blood Pack");
    ql.merchant_items[1].price = 45; ql.merchant_items[1].count = 2; ql.merchant_items[1].flags = BLSE_BARTER_ITEM_CAN_TRADE | BLSE_BARTER_ITEM_STACKABLE;
    std::snprintf(ql.merchant_items[2].classname, sizeof(ql.merchant_items[2].classname), "item_g_lockpick");
    std::snprintf(ql.merchant_items[2].name, sizeof(ql.merchant_items[2].name), "Lockpick");
    ql.merchant_items[2].price = 50; ql.merchant_items[2].count = 1; ql.merchant_items[2].flags = BLSE_BARTER_ITEM_CAN_TRADE;
    preview_quickloot_.set_preview_state(ql, "Fledgling");
}

void LayoutEditor::refresh_presets() {
    presets_ = layout_list_presets(loader_dir_);
    preset_idx_ = 0;
    if (cfg_ && !cfg_->active_preset.empty()) {
        for (int i = 0; i < static_cast<int>(presets_.size()); ++i) {
            if (ieq_le(presets_[static_cast<size_t>(i)], cfg_->active_preset)) {
                preset_idx_ = i;
                break;
            }
        }
    }
}

void LayoutEditor::open(LayoutMode mode, const std::wstring& loader_dir, bool return_to_mcm) {
    if (mode == LayoutMode::None || !cfg_) return;
    loader_dir_ = loader_dir;
    return_to_mcm_ = return_to_mcm;
    mode_ = mode;
    drag_kind_ = DragKind::None;
    hovered_id_.clear();
    status_msg_.clear();
    status_timer_ = 0.0f;
    seed_previews();
    refresh_presets();

    const auto slots = layout_slots_for_mode(mode_);
    if (!slots.empty()) selected_slot_ = slots.front();
    if (mode_ == LayoutMode::Inventory) {
        set_status("Drag panels to move  \xC2\xB7  Drag sides/bottom to resize  \xC2\xB7  Wheel to scale  \xC2\xB7  H / V to flip  \xC2\xB7  Right-click to reset");
    } else {
        set_status("Drag elements to move  \xC2\xB7  Corner / wheel to resize  \xC2\xB7  H / V to flip  \xC2\xB7  Right-click to reset");
    }
}

void LayoutEditor::close() {
    if (mode_ == LayoutMode::None) return;
    mode_ = LayoutMode::None;
    drag_kind_ = DragKind::None;
    hovered_id_.clear();
    notify_changed();
    if (on_close_) on_close_();
}

void LayoutEditor::notify_changed() {
    if (on_changed_) on_changed_();
}

void LayoutEditor::set_status(const std::string& msg) {
    status_msg_ = msg;
    status_timer_ = 3.5f;
}

void LayoutEditor::cycle_preset(int delta) {
    if (presets_.empty()) refresh_presets();
    if (presets_.empty()) return;
    const int n = static_cast<int>(presets_.size());
    preset_idx_ = (preset_idx_ + delta % n + n) % n;
    set_status(lang::fill("Selected preset: %s (click LOAD or SAVE)", {lang::tr(presets_[static_cast<size_t>(preset_idx_)])}));
}

void LayoutEditor::save_active_preset() {
    if (!cfg_) return;
    if (presets_.empty()) refresh_presets();
    std::string target = presets_.empty() ? "Preset 1" : presets_[static_cast<size_t>(preset_idx_)];
    if (ieq_le(target, "Default")) {
        // Never overwrite Default: redirect cleanly to Preset 1
        target = "Preset 1";
        for (int i = 0; i < static_cast<int>(presets_.size()); ++i) {
            if (ieq_le(presets_[static_cast<size_t>(i)], target)) { preset_idx_ = i; break; }
        }
    }
    cfg_->active_preset = target;
    const bool ok = layout_save_preset(loader_dir_, target, *cfg_);
    notify_changed();
    set_status(ok ? lang::fill("Saved preset \"%s\"", {lang::tr(target)}) : std::string("Saved active layout to giltui.ini"));
}

void LayoutEditor::load_active_preset() {
    if (!cfg_ || presets_.empty()) return;
    const std::string target = presets_[static_cast<size_t>(preset_idx_)];
    if (layout_load_preset(loader_dir_, target, *cfg_)) {
        notify_changed();
        set_status(lang::fill("Loaded preset \"%s\"", {lang::tr(target)}));
    } else {
        set_status(lang::fill("Preset \"%s\" has not been saved yet", {lang::tr(target)}));
    }
}

void LayoutEditor::draw(UiCanvas& canvas, float dt, float mouse_x, float mouse_y, bool mouse1_down) {
    if (!is_open() || !cfg_) return;
    last_vp_ = canvas.viewport();
    if (status_timer_ > 0.0f) status_timer_ = std::max(0.0f, status_timer_ - dt);

    // Handle active drag / resize smoothly at frame rate
    if (drag_kind_ != DragKind::None) {
        if (mouse1_down) {
            LayoutTransform& tr = cfg_->get(selected_slot_);
            const auto& meta = layout_slot_meta(selected_slot_);
            if (drag_kind_ == DragKind::Move) {
                float ddx = 0.0f, ddy = 0.0f;
                layout_norm_delta_to_ref(selected_slot_, last_vp_,
                                         mouse_x - drag_start_mx_, mouse_y - drag_start_my_,
                                         ddx, ddy);
                tr.dx = std::round((drag_orig_dx_ + ddx) * 2.0f) * 0.5f;
                tr.dy = std::round((drag_orig_dy_ + ddy) * 2.0f) * 0.5f;
                tr.clamp();
                // Keep every element free to touch all 4 screen edges on any aspect ratio without leaving the screen
                const LayoutScreenRect r = layout_slot_rect(selected_slot_, last_vp_, *cfg_);
                float fix_nx = 0.0f, fix_ny = 0.0f;
                if (r.x < 0.0f) fix_nx = -r.x;
                else if (r.x + r.w > 1.0f) fix_nx = 1.0f - (r.x + r.w);
                if (r.y < 0.0f) fix_ny = -r.y;
                else if (r.y + r.h > 1.0f) fix_ny = 1.0f - (r.y + r.h);
                if (fix_nx != 0.0f || fix_ny != 0.0f) {
                    float fdx = 0.0f, fdy = 0.0f;
                    layout_norm_delta_to_ref(selected_slot_, last_vp_, fix_nx, fix_ny, fdx, fdy);
                    tr.dx = std::round((tr.dx + fdx) * 2.0f) * 0.5f;
                    tr.dy = std::round((tr.dy + fdy) * 2.0f) * 0.5f;
                    tr.clamp();
                }
            } else if (drag_kind_ == DragKind::Resize) {
                const float dmx = mouse_x - drag_start_mx_;
                const float dmy = mouse_y - drag_start_my_;
                // Combine diagonal drag motion relative to box size for intuitive corner resizing
                const float delta = (dmx + dmy) * 0.5f;
                const float factor = 1.0f + delta / std::max(0.04f, drag_ref_span_);
                const float raw_sc = drag_orig_scale_ * factor;
                tr.scale = clampf(std::round(raw_sc * 20.0f) / 20.0f, meta.min_scale, meta.max_scale);
            } else {
                float ddx = 0.0f, ddy = 0.0f;
                layout_norm_delta_to_ref(selected_slot_, last_vp_,
                                         mouse_x - drag_start_mx_, mouse_y - drag_start_my_,
                                         ddx, ddy);
                const float inv_sc = 1.0f / std::max(0.25f, tr.scale);
                if (drag_kind_ == DragKind::ResizeRight || drag_kind_ == DragKind::ResizeCornerWH) {
                    tr.dw = std::round(drag_orig_dw_ + ddx * inv_sc);
                }
                if (drag_kind_ == DragKind::ResizeBottom || drag_kind_ == DragKind::ResizeCornerWH) {
                    tr.dh = std::round(drag_orig_dh_ + ddy * inv_sc);
                }
                if (drag_kind_ == DragKind::ResizeLeft) {
                    const float prev_dw = drag_orig_dw_;
                    const float want_dw = clampf(std::round(prev_dw - ddx * inv_sc), -284.0f, 460.0f);
                    const float applied_dw = want_dw - prev_dw;
                    tr.dw = want_dw;
                    tr.dx = std::round((drag_orig_dx_ - applied_dw * tr.scale) * 2.0f) * 0.5f;
                }
                if (drag_kind_ == DragKind::ResizeTop) {
                    const float prev_dh = drag_orig_dh_;
                    const float want_dh = clampf(std::round(prev_dh - ddy * inv_sc), -436.0f, 100.0f);
                    const float applied_dh = want_dh - prev_dh;
                    tr.dh = want_dh;
                    tr.dy = std::round((drag_orig_dy_ - applied_dh * tr.scale) * 2.0f) * 0.5f;
                }
                tr.clamp();
            }
        } else {
            drag_kind_ = DragKind::None;
            notify_changed();
        }
    }

    InMenusGuard guard(canvas);
    const MenuFrame mf(last_vp_);

    // 1. Subtle dark scrim so the live UI preview & gilded drag frames read cleanly
    canvas.box("le.scrim", 0.0f, 0.0f, 1.0f, 1.0f, 0x05040678u, 0, theme::kZFeather - 10);

    // 2. Render the actual live GiltUI components with the current LayoutConfig applied
    if (mode_ == LayoutMode::Hud) {
        preview_hud_.draw_layout_preview(canvas, dt);
    } else if (mode_ == LayoutMode::Inventory) {
        preview_menu_.update_and_draw(canvas, dt);
    } else if (mode_ == LayoutMode::QuickLoot) {
        preview_quickloot_.update_and_draw(canvas, dt);
    }

    // 3. Draw gilded drag/resize handles over every editable slot in this mode
    const auto slots = layout_slots_for_mode(mode_);
    char id[48];
    for (LayoutSlot sl : slots) {
        const size_t idx = static_cast<size_t>(sl);
        const auto& meta = layout_slot_meta(sl);
        const auto& tr = cfg_->get(sl);
        const LayoutScreenRect r = layout_slot_rect(sl, last_vp_, *cfg_);

        std::snprintf(id, sizeof(id), "le.box.%u", static_cast<unsigned>(idx));
        const bool sel = (sl == selected_slot_);
        const bool hot = (hovered_id_ == id) || (sel && drag_kind_ != DragKind::None);
        const uint32_t fill = sel ? 0xC9A35C20u : (hot ? 0xC9A35C14u : 0x08060A26u);
        const uint32_t bord = sel ? kLeGiltHi : (hot ? kLeGilt : 0xC9A35C78u);
        const int z_box = kZLayoutBase + (sel ? 10 : 0);

        canvas.box(id, r.x, r.y, std::max(0.02f, r.w), std::max(0.02f, r.h),
                   fill, bord, z_box, mf.dh(3.0f));
        canvas.clickable(id, true);

        // Label tag anchored cleanly to top-left of bounding box (inside if near screen top)
        const char* flip_badge = (tr.flip_x && tr.flip_y) ? "  [HV]" : (tr.flip_x ? "  [H]" : (tr.flip_y ? "  [V]" : ""));
        char tag_txt[192];
        if (meta.resizable_wh) {
            float lx0 = 0.0f, ly0 = 0.0f, lx1 = 0.0f, ly1 = 0.0f;
            layout_inv_list_bounds(cfg_, lx0, ly0, lx1, ly1);
            std::snprintf(tag_txt, sizeof(tag_txt), "%s  %.0fx%.0f  (%.2fx)%s",
                          upper_le(meta.label).c_str(),
                          static_cast<double>(lx1 - lx0), static_cast<double>(ly1 - ly0),
                          static_cast<double>(tr.scale), flip_badge);
        } else {
            std::snprintf(tag_txt, sizeof(tag_txt), "%s  %.2fx%s", upper_le(meta.label).c_str(),
                          static_cast<double>(tr.scale), flip_badge);
        }
        const int tag_px = mf.font(11.5f);
        const float tag_w = text_w_ref(canvas, mf, tag_txt, tag_px, font_caps_.c_str(), 700) + 14.0f;
        const float tag_x = std::max(0.0f, std::min(r.x, 1.0f - mf.dw(tag_w + 4.0f))); // whole on the screen
        const float tag_h_n = mf.dh(20.0f);
        const float tag_y = (r.y > tag_h_n + 0.01f) ? (r.y - tag_h_n - mf.dh(2.0f)) : (r.y + mf.dh(2.0f));
        std::snprintf(id, sizeof(id), "le.tg.%u", static_cast<unsigned>(idx));
        canvas.box(id, tag_x, tag_y, mf.dw(tag_w), tag_h_n,
                   sel ? 0x1A130CE8u : 0x0D0A0DD8u, bord, z_box + 2, mf.dh(2.0f));
        std::snprintf(id, sizeof(id), "le.tl.%u", static_cast<unsigned>(idx));
        canvas.text(id, tag_txt, tag_x + mf.dw(7.0f), tag_y + tag_h_n * 0.5f,
                    sel ? kLeGiltHi : kLeBone, tag_px, font_caps_.c_str(), 700, 0, 0, 1, z_box + 3);

        // Side edge grab handles (Left / Right / Top / Bottom) for width & height resizable windows
        if (meta.resizable_wh) {
            const float rw = std::max(0.02f, r.w);
            const float rh = std::max(0.02f, r.h);
            const float hit_w = mf.dw(14.0f);
            const float hit_h = mf.dh(14.0f);
            const float inset_x = mf.dw(20.0f);
            const float inset_y = mf.dh(20.0f);
            auto draw_edge = [&](const char* pfx, DragKind dk, float ex, float ey, float ew, float eh,
                                 float px, float py, float pw, float ph) {
                std::snprintf(id, sizeof(id), "le.%s.%u", pfx, static_cast<unsigned>(idx));
                const bool ehot = (hovered_id_ == id) || (sel && drag_kind_ == dk);
                canvas.box(id, ex, ey, ew, eh, ehot ? 0xC9A35C2Cu : 0x00000000u, 0, z_box + 3);
                canvas.clickable(id, true);
                char pid[48];
                std::snprintf(pid, sizeof(pid), "le.%sp.%u", pfx, static_cast<unsigned>(idx));
                canvas.box(pid, px, py, pw, ph,
                           ehot ? kLeGiltHi : (sel ? kLeGilt : 0xC9A35C99u),
                           ehot ? 0xFFF2C8FFu : 0x1A130CE0u, z_box + 4, mf.dh(2.0f));
            };
            const float pill_len_v = std::min(mf.dh(54.0f), rh * 0.35f);
            const float pill_len_h = std::min(mf.dw(54.0f), rw * 0.35f);
            const float pill_t_w = mf.dw(5.0f);
            const float pill_t_h = mf.dh(5.0f);
            // Right edge
            draw_edge("er", DragKind::ResizeRight,
                      r.x + rw - hit_w * 0.5f, r.y + inset_y, hit_w, std::max(0.01f, rh - inset_y * 2.0f),
                      r.x + rw - pill_t_w * 0.5f, r.y + (rh - pill_len_v) * 0.5f, pill_t_w, pill_len_v);
            // Left edge
            draw_edge("el", DragKind::ResizeLeft,
                      r.x - hit_w * 0.5f, r.y + inset_y, hit_w, std::max(0.01f, rh - inset_y * 2.0f),
                      r.x - pill_t_w * 0.5f, r.y + (rh - pill_len_v) * 0.5f, pill_t_w, pill_len_v);
            // Bottom edge
            draw_edge("eb", DragKind::ResizeBottom,
                      r.x + inset_x, r.y + rh - hit_h * 0.5f, std::max(0.01f, rw - inset_x * 2.0f), hit_h,
                      r.x + (rw - pill_len_h) * 0.5f, r.y + rh - pill_t_h * 0.5f, pill_len_h, pill_t_h);
            // Top edge
            draw_edge("et", DragKind::ResizeTop,
                      r.x + inset_x, r.y - hit_h * 0.5f, std::max(0.01f, rw - inset_x * 2.0f), hit_h,
                      r.x + (rw - pill_len_h) * 0.5f, r.y - pill_t_h * 0.5f, pill_len_h, pill_t_h);
        }

        // Bottom-right corner resize grip handle
        const float g_w = mf.dw(16.0f);
        const float g_h = mf.dh(16.0f);
        const float gx = r.x + std::max(0.02f, r.w) - g_w;
        const float gy = r.y + std::max(0.02f, r.h) - g_h;
        std::snprintf(id, sizeof(id), "le.rsz.%u", static_cast<unsigned>(idx));
        const bool rhot = (hovered_id_ == id) || (sel && (drag_kind_ == DragKind::Resize || drag_kind_ == DragKind::ResizeCornerWH));
        canvas.box(id, gx, gy, g_w, g_h,
                   rhot ? kLeGiltHi : (sel ? kLeGilt : 0x261D14E8u),
                   kLeGiltHi, z_box + 4, mf.dh(2.0f));
        canvas.clickable(id, true);
        std::snprintf(id, sizeof(id), "le.rg.%u", static_cast<unsigned>(idx));
        canvas.line(id, gx + g_w * 0.25f, gy + g_h * 0.78f, gx + g_w * 0.78f, gy + g_h * 0.25f,
                    rhot ? 0x0A080AFFu : kLeBone, 2, z_box + 5);
    }

    // 4. Compact gothic editor toolbar (bottom-center for HUD & QuickLoot, top-center for Inventory)
    const bool tb_top = (mode_ == LayoutMode::Inventory);
    const float tb_w = 1112.0f;
    const float tb_h = 62.0f;
    const float tb_x = 960.0f - tb_w * 0.5f;
    const float tb_y = tb_top ? 4.0f : 1010.0f;
    const float tb_cy = tb_y + tb_h * 0.5f;
    const int z_tb = kZLayoutBase + 30;

    canvas.box("le.tb.bg", mf.x(tb_x), mf.y(tb_y), mf.dw(tb_w), mf.dh(tb_h),
               kLeBg, 0xC9A35C99u, z_tb, mf.dh(4.0f));
    canvas.clickable("le.tb.bg", true); // absorb clicks on toolbar background

    // Left: Mode & Selected Element Live Coordinates
    const auto& smeta = layout_slot_meta(selected_slot_);
    const auto& str = cfg_->get(selected_slot_);
    const char* mode_lbl = (mode_ == LayoutMode::Hud) ? "HUD" : ((mode_ == LayoutMode::Inventory) ? "INVENTORY / BARTER" : "QUICKLOOT");
    char info_top[96], info_sub[224];
    std::snprintf(info_top, sizeof(info_top), "LAYOUT EDITOR  \xC2\xB7  %s", mode_lbl);
    if (smeta.resizable_wh) {
        float lx0 = 0.0f, ly0 = 0.0f, lx1 = 0.0f, ly1 = 0.0f;
        layout_inv_list_bounds(cfg_, lx0, ly0, lx1, ly1);
        std::snprintf(info_sub, sizeof(info_sub), "%s   %s: %.0f  %s: %.0f  X: %+.0f  Y: %+.0f",
                      lang::tr(smeta.label), lang::tr("Width"), static_cast<double>(lx1 - lx0), lang::tr("Height"), static_cast<double>(ly1 - ly0),
                      static_cast<double>(str.dx), static_cast<double>(str.dy));
    } else {
        std::snprintf(info_sub, sizeof(info_sub), "%s   X: %+.0f   Y: %+.0f   %s: %.2fx",
                      lang::tr(smeta.label), static_cast<double>(str.dx), static_cast<double>(str.dy), lang::tr("Size"), static_cast<double>(str.scale));
    }
    canvas.text("le.tb.m", info_top, mf.x(tb_x + 18.0f), mf.y(tb_y + 18.0f),
                kLeGilt, mf.font(11.5f), font_caps_.c_str(), 700, 0, 0, 1, z_tb + 2);
    canvas.text("le.tb.s", info_sub, mf.x(tb_x + 18.0f), mf.y(tb_y + 42.0f),
                kLeBone, mf.font(15.5f), font_text_.c_str(), 400, 0, 0, 1, z_tb + 2);

    // Helper for compact toolbar buttons
    auto draw_btn = [&](const char* bid, const char* label, float bx, float bw, bool primary) {
        const bool bhot = (hovered_id_ == bid);
        const uint32_t bg = primary
            ? (bhot ? 0x4A361EF4u : 0x2A1F12EEu)
            : (bhot ? 0x2F2316F0u : 0x16110DE4u);
        const uint32_t bd = (primary || bhot) ? kLeGiltHi : 0xC9A35C70u;
        canvas.box(bid, mf.x(bx), mf.y(tb_cy - 16.0f), mf.dw(bw), mf.dh(32.0f),
                   bg, bd, z_tb + 2, mf.dh(3.0f));
        canvas.clickable(bid, true);
        char tid[48];
        std::snprintf(tid, sizeof(tid), "%s.t", bid);
        canvas.text(tid, label, mf.x(bx + bw * 0.5f), mf.y(tb_cy),
                    (primary || bhot) ? kLeGiltHi : kLeBone, fit_px(canvas, mf, label, 12.5f, font_caps_.c_str(), 700, bw - 12.0f), font_caps_.c_str(), 700, 0, 1, 1, z_tb + 3);
    };

    // Center: Flip H / Flip V toggles for selected element
    const float fx0 = tb_x + 410.0f;
    draw_btn("le.fliph", "FLIP H", fx0,        74.0f, str.flip_x);
    draw_btn("le.flipv", "FLIP V", fx0 + 82.0f, 74.0f, str.flip_y);

    // Center-Right: Preset Selector (< Name > + LOAD + SAVE) + RESET + DONE
    const std::string cur_pre = presets_.empty() ? "Default" : presets_[static_cast<size_t>(preset_idx_)];
    const float px0 = fx0 + 168.0f;
    draw_btn("le.pr.prev", "\xE2\x97\x82", px0, 28.0f, false);
    canvas.box("le.pr.box", mf.x(px0 + 32.0f), mf.y(tb_cy - 16.0f), mf.dw(116.0f), mf.dh(32.0f),
               0x100C0EE8u, 0xC9A35C55u, z_tb + 2, mf.dh(2.0f));
    canvas.text("le.pr.nm", upper_le(cur_pre).c_str(), mf.x(px0 + 90.0f), mf.y(tb_cy),
                kLeBone, mf.font(12.0f), font_caps_.c_str(), 700, 0, 1, 1, z_tb + 3);
    draw_btn("le.pr.next", "\xE2\x96\xB8", px0 + 152.0f, 28.0f, false);

    draw_btn("le.pr.load", "LOAD",  px0 + 188.0f, 68.0f, false);
    draw_btn("le.pr.save", "SAVE",  px0 + 264.0f, 68.0f, false);
    draw_btn("le.reset",   "RESET", px0 + 344.0f, 78.0f, false);
    draw_btn("le.done",    "DONE",  px0 + 430.0f, 82.0f, true);

    // Subtle status hint just above/below the toolbar
    if (status_timer_ > 0.0f && !status_msg_.empty()) {
        const float sa = clampf(status_timer_ / 0.45f, 0.0f, 1.0f);
        const float sy = tb_top ? (tb_y + tb_h + 14.0f) : (tb_y - 16.0f);
        canvas.text("le.stat", status_msg_.c_str(), mf.x(960.0f), mf.y(sy),
                    mul_alpha(kLeGiltHi, sa), mf.font(14.0f), font_text_.c_str(), 400, BLSE_FONT_ITALIC, 1, 1, z_tb + 4);
    }
}

void LayoutEditor::on_hud_hover(const char* id) {
    if (!is_open()) return;
    hovered_id_ = id ? id : "";
}

bool LayoutEditor::on_hud_click(const char* id, const char* button, float norm_x, float norm_y) {
    if (!is_open() || !cfg_ || !id || !id[0]) return false;
    const bool is_m1 = (!button || _stricmp(button, "MOUSE1") == 0);
    const bool is_m2 = (button && _stricmp(button, "MOUSE2") == 0);

    if (std::strcmp(id, "le.done") == 0 && is_m1) {
        close();
        return true;
    }
    if (std::strcmp(id, "le.reset") == 0 && is_m1) {
        cfg_->reset_mode(mode_);
        notify_changed();
        set_status("Reset all elements in this view to defaults");
        return true;
    }
    if (std::strcmp(id, "le.fliph") == 0 && is_m1) {
        auto& tr = cfg_->get(selected_slot_);
        tr.flip_x = !tr.flip_x;
        notify_changed();
        set_status(lang::fill(tr.flip_x ? "%s flipped horizontally" : "%s horizontal flip cleared", {lang::tr(std::string(layout_slot_meta(selected_slot_).label))}));
        return true;
    }
    if (std::strcmp(id, "le.flipv") == 0 && is_m1) {
        auto& tr = cfg_->get(selected_slot_);
        tr.flip_y = !tr.flip_y;
        notify_changed();
        set_status(lang::fill(tr.flip_y ? "%s flipped vertically" : "%s vertical flip cleared", {lang::tr(std::string(layout_slot_meta(selected_slot_).label))}));
        return true;
    }
    if (std::strcmp(id, "le.pr.prev") == 0 && is_m1) { cycle_preset(-1); return true; }
    if (std::strcmp(id, "le.pr.next") == 0 && is_m1) { cycle_preset(+1); return true; }
    if (std::strcmp(id, "le.pr.load") == 0 && is_m1) { load_active_preset(); return true; }
    if (std::strcmp(id, "le.pr.save") == 0 && is_m1) { save_active_preset(); return true; }

    if (std::strncmp(id, "le.box.", 7) == 0) {
        const int idx = std::atoi(id + 7);
        if (idx >= 0 && idx < static_cast<int>(kLayoutSlotCount)) {
            selected_slot_ = static_cast<LayoutSlot>(idx);
            if (button && (_stricmp(button, "MWHEELUP") == 0 || _stricmp(button, "MWHEELDOWN") == 0)) {
                return on_key(button);
            }
            if (is_m2) {
                cfg_->get(selected_slot_).reset();
                notify_changed();
                set_status(lang::fill("Reset %s to default", {lang::tr(std::string(layout_slot_meta(selected_slot_).label))}));
                return true;
            }
            if (is_m1) {
                drag_kind_ = DragKind::Move;
                drag_start_mx_ = norm_x;
                drag_start_my_ = norm_y;
                drag_orig_dx_ = cfg_->get(selected_slot_).dx;
                drag_orig_dy_ = cfg_->get(selected_slot_).dy;
                return true;
            }
        }
    }
    auto start_edge_drag = [&](DragKind dk, int idx) -> bool {
        if (idx < 0 || idx >= static_cast<int>(kLayoutSlotCount)) return false;
        selected_slot_ = static_cast<LayoutSlot>(idx);
        const auto& tr = cfg_->get(selected_slot_);
        drag_kind_ = dk;
        drag_start_mx_ = norm_x;
        drag_start_my_ = norm_y;
        drag_orig_dx_ = tr.dx;
        drag_orig_dy_ = tr.dy;
        drag_orig_dw_ = tr.dw;
        drag_orig_dh_ = tr.dh;
        drag_orig_scale_ = tr.scale;
        return true;
    };
    if (is_m1) {
        if (std::strncmp(id, "le.er.", 6) == 0) return start_edge_drag(DragKind::ResizeRight,  std::atoi(id + 6));
        if (std::strncmp(id, "le.el.", 6) == 0) return start_edge_drag(DragKind::ResizeLeft,   std::atoi(id + 6));
        if (std::strncmp(id, "le.eb.", 6) == 0) return start_edge_drag(DragKind::ResizeBottom, std::atoi(id + 6));
        if (std::strncmp(id, "le.et.", 6) == 0) return start_edge_drag(DragKind::ResizeTop,    std::atoi(id + 6));
    }
    if (std::strncmp(id, "le.rsz.", 7) == 0 && is_m1) {
        const int idx = std::atoi(id + 7);
        if (idx >= 0 && idx < static_cast<int>(kLayoutSlotCount)) {
            selected_slot_ = static_cast<LayoutSlot>(idx);
            const auto& meta = layout_slot_meta(selected_slot_);
            if (meta.resizable_wh) {
                return start_edge_drag(DragKind::ResizeCornerWH, idx);
            }
            const LayoutScreenRect r = layout_slot_rect(selected_slot_, last_vp_, *cfg_);
            drag_kind_ = DragKind::Resize;
            drag_start_mx_ = norm_x;
            drag_start_my_ = norm_y;
            drag_orig_scale_ = cfg_->get(selected_slot_).scale;
            drag_ref_span_ = std::max(0.06f, 0.5f * (r.w + r.h));
            return true;
        }
    }
    return std::strncmp(id, "le.", 3) == 0;
}

bool LayoutEditor::on_key(const char* key) {
    if (!is_open() || !cfg_ || !key) return false;
    if (_stricmp(key, "ESCAPE") == 0) {
        close();
        return true;
    }

    LayoutTransform& tr = cfg_->get(selected_slot_);
    const auto& meta = layout_slot_meta(selected_slot_);
    auto adjust_scale = [&](float d) {
        tr.scale = clampf(std::round((tr.scale + d) * 20.0f) / 20.0f, meta.min_scale, meta.max_scale);
        notify_changed();
    };

    if (_stricmp(key, "MWHEELUP") == 0 || _stricmp(key, "=") == 0 || _stricmp(key, "KP_PLUS") == 0) {
        adjust_scale(+0.05f);
        return true;
    }
    if (_stricmp(key, "MWHEELDOWN") == 0 || _stricmp(key, "-") == 0 || _stricmp(key, "KP_MINUS") == 0) {
        adjust_scale(-0.05f);
        return true;
    }
    if (_stricmp(key, "LEFTARROW") == 0)  { tr.dx -= 4.0f; tr.clamp(); notify_changed(); return true; }
    if (_stricmp(key, "RIGHTARROW") == 0) { tr.dx += 4.0f; tr.clamp(); notify_changed(); return true; }
    if (_stricmp(key, "UPARROW") == 0)    { tr.dy -= 4.0f; tr.clamp(); notify_changed(); return true; }
    if (_stricmp(key, "DOWNARROW") == 0)  { tr.dy += 4.0f; tr.clamp(); notify_changed(); return true; }
    if (_stricmp(key, "h") == 0) {
        tr.flip_x = !tr.flip_x;
        notify_changed();
        set_status(lang::fill(tr.flip_x ? "%s flipped horizontally" : "%s horizontal flip cleared", {lang::tr(std::string(meta.label))}));
        return true;
    }
    if (_stricmp(key, "v") == 0) {
        tr.flip_y = !tr.flip_y;
        notify_changed();
        set_status(lang::fill(tr.flip_y ? "%s flipped vertically" : "%s vertical flip cleared", {lang::tr(std::string(meta.label))}));
        return true;
    }
    if (_stricmp(key, "BACKSPACE") == 0 || _stricmp(key, "DEL") == 0) {
        tr.reset();
        notify_changed();
        set_status(lang::fill("Reset %s to default", {lang::tr(std::string(meta.label))}));
        return true;
    }
    return true; // consume all keys while editor is active
}

} // namespace giltui
