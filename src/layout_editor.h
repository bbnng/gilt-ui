#ifndef GILTUI_LAYOUT_EDITOR_H
#define GILTUI_LAYOUT_EDITOR_H

#include "barter_screen.h"
#include "hud_screen.h"
#include "layout_config.h"
#include "menu_suite.h"
#include "ui_primitives.h"

#include <functional>
#include <string>
#include <vector>

namespace giltui {

// Interactive visual drag-and-resize editor for GiltUI's HUD, Inventory/Barter, and QuickLoot.
// Launched from GiltUI's MCM ("Layout Editor" tab) or console (`giltui_layout hud|inventory|quickloot`).
class LayoutEditor {
public:
    using NotifyFn = std::function<void()>;

    void init(const BLSE_HostAPI* host, MenuCatalog* catalog, LayoutConfig* cfg,
              NotifyFn on_changed, NotifyFn on_close);
    void set_fonts(const char* display_face, const char* detail_face,
                   const char* text_face, const char* caps_face);

    void open(LayoutMode mode, const std::wstring& loader_dir, bool return_to_mcm);
    void close();

    bool is_open() const { return mode_ != LayoutMode::None; }
    bool should_return_to_mcm() const { return return_to_mcm_; }
    LayoutMode mode() const { return mode_; }
    LayoutSlot selected_slot() const { return selected_slot_; }
    const std::string& status_message() const { return status_msg_; }

    // Draws the live UI preview + interactive drag/resize handles + bottom/top editor toolbar.
    void draw(UiCanvas& canvas, float dt, float mouse_x, float mouse_y, bool mouse1_down);

    // Input handlers (return true when consumed).
    bool on_hud_click(const char* id, const char* button, float norm_x, float norm_y);
    void on_hud_hover(const char* id);
    bool on_key(const char* key);

private:
    enum class DragKind { None, Move, Resize, ResizeLeft, ResizeRight, ResizeTop, ResizeBottom, ResizeCornerWH };

    void seed_previews();
    void refresh_presets();
    void notify_changed();
    void set_status(const std::string& msg);
    void cycle_preset(int delta);
    void save_active_preset();
    void load_active_preset();

    const BLSE_HostAPI* host_ = nullptr;
    MenuCatalog* catalog_ = nullptr;
    LayoutConfig* cfg_ = nullptr;
    NotifyFn on_changed_;
    NotifyFn on_close_;

    std::string font_display_ = theme::kFontDisplayPrimary;
    std::string font_detail_  = theme::kFontDetailPrimary;
    std::string font_text_    = theme::kFontTextPrimary;
    std::string font_caps_    = theme::kFontCapsPrimary;

    LayoutMode mode_ = LayoutMode::None;
    bool return_to_mcm_ = false;
    std::wstring loader_dir_;
    std::vector<std::string> presets_;
    int preset_idx_ = 0;

    LayoutSlot selected_slot_ = LayoutSlot::Vitals;
    std::string hovered_id_;
    DragKind drag_kind_ = DragKind::None;
    float drag_start_mx_ = 0.0f;
    float drag_start_my_ = 0.0f;
    float drag_orig_dx_ = 0.0f;
    float drag_orig_dy_ = 0.0f;
    float drag_orig_dw_ = 0.0f;
    float drag_orig_dh_ = 0.0f;
    float drag_orig_scale_ = 1.0f;
    float drag_ref_span_ = 0.1f;

    std::string status_msg_;
    float status_timer_ = 0.0f;
    UiViewport last_vp_;

    // Isolated preview instances so live HUD/Menu/Barter runtime state is never disturbed
    HudScreen preview_hud_;
    MenuSuite preview_menu_;
    BarterScreen preview_quickloot_;
    bool previews_seeded_ = false;
};

} // namespace giltui

#endif
