#ifndef GILTUI_BARTER_SCREEN_H
#define GILTUI_BARTER_SCREEN_H

#include "blse_api.h"
#include "layout_config.h"
#include "menu_data.h"
#include "menu_suite.h"
#include "ui_kit.h"
#include "ui_primitives.h"
#include "ui_sound.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace giltui {

// Unified SkyUI-inspired Barter / Shop screen AND Fallout 4 / Skyrim QuickLoot container widget.
// - BLSE_BARTER_MODE_SHOP:       Full SkyUI Barter screen (left smoked-obsidian list, bottom 2-way
//                                Merchant <> Player Buy/Sell switcher, 3D turntable, detail card,
//                                live money delta).
// - BLSE_BARTER_MODE_LOOT:       Compact floating QuickLoot card beside the container (E Take,
//                                R Take All, Q Search/Store -> expands into full SkyUI Container
//                                Transfer screen with Take <> Store switcher & 3D turntable).
// - BLSE_BARTER_MODE_HOVER_LOOT: Non-blocking live QuickLoot preview while aiming at an unlocked
//                                container (when items are client-replicated).
class BarterScreen {
public:
    using ActionFn = std::function<void(int action, int entity_index)>;

    void init(const BLSE_HostAPI* host, MenuCatalog* catalog, ActionFn run_action);
    void set_fonts(const char* display_face, const char* detail_face,
                   const char* text_face = nullptr, const char* caps_face = nullptr);
    void set_blur_strength(float strength);
    void set_show_item_descriptions(bool show) { show_item_descriptions_ = show; }
    bool show_item_descriptions() const { return show_item_descriptions_; }
    void set_player_name(const std::string& name);
    // The game lets the player pick up only one melee weapon of each kind: the shop then sells no second one.
    void set_one_melee_each(bool on);
    void set_layout(const LayoutConfig* cfg) { layout_ = cfg; }

    bool is_active() const { return active_; }
    bool is_modal() const { return active_ && (mode_ == BLSE_BARTER_MODE_SHOP || mode_ == BLSE_BARTER_MODE_LOOT); }
    bool is_quickloot() const {
        return active_ && (mode_ == BLSE_BARTER_MODE_HOVER_LOOT ||
                           (mode_ == BLSE_BARTER_MODE_LOOT && !loot_search_expanded_));
    }
    bool is_fullscreen_mode() const { return active_ && !is_quickloot(); }
    bool in_quick_take_hold() const { return quick_take_hold_timer_ > 0.0f; }
    bool is_search_focused() const { return search_focused_; }
    bool is_selling() const { return selling_; }
    bool is_loot_search_expanded() const { return loot_search_expanded_; }
    int mode() const { return mode_; }
    int filtered_count() const { return static_cast<int>(rows_.size()); }
    int selected_index() const { return selected_; }
    ItemCategory category() const { return category_; }

    // Called each frame with live BLSE_BarterState (active==0 closes & releases cursor/blur/3D scene).
    void sync_state(const BLSE_BarterState& st);
    void force_close();
    // A new level: closes, and forgets the containers of the old one (entity numbers are used again).
    void reset_for_level();
    // Each frame nothing of this is drawn: time still passes for the "just hovered" / "just emptied" windows.
    void tick_idle(float dt) { clock_ += dt; }

    // Input handlers (routed from giltui.cpp while is_active()).
    void on_key_down(const char* key_name, const char* context);
    void on_hud_click(const char* id, const char* button, float x, float y);
    void on_hud_hover(const char* id);
    void on_mouse_move(float dx, float dy, float x, float y);
    void on_text_changed(const char* id, const char* text);
    void on_text_submit(const char* id);
    void on_text_cancel(const char* id);

    // Main per-frame update & draw (draws nothing if inactive).
    void update_and_draw(UiCanvas& canvas, float dt);

    // Helpers for offline tests & previews.
    void set_preview_state(const BLSE_BarterState& st, const std::string& player_name);
    void set_selling(bool sell);
    void set_loot_search_expanded(bool expanded);
    void set_category(ItemCategory cat);
    void set_search_query(const std::string& q);
    void execute_trade_selected();
    void begin_take_all();

private:
    struct BarterRow {
        int raw_index = -1;
        int entity_index = -1;
        std::string classname;
        std::string display_name;
        const ItemCatalogMeta* meta = nullptr;
        int price = 0;
        int count = 1;
        int max_count = 1;
        int ammo_have = 0;
        unsigned int flags = 0;
        bool carried = false; // a melee weapon the player already has, and the game allows only one
    };

    enum class PendingHoverOp { None, TakeSelected, TakeAll, OpenSearch };

    void acquire_session(bool with_blur);
    void sync_blur(bool want_blur);
    void sync_hover_key_blocks(bool block);
    void release_session();
    void play_sound(UiSound sound) const;
    void rebuild_rows();
    bool already_carried(const BLSE_BarterItem& item, const ItemCatalogMeta* meta) const;
    int visible_row_limit() const;
    void update_3d_scene(const UiViewport& vp, const ItemCatalogMeta* meta, bool is_ammo, float dt, float alpha);
    void clear_3d_scene();
    bool point_over_scene(float rx, float ry) const;
    void draw_quickloot(UiCanvas& canvas, float dt, float alpha);
    void draw_full_barter(UiCanvas& canvas, float dt, float alpha);
    void step_take_all(float dt);

    const BLSE_HostAPI* host_ = nullptr;
    MenuCatalog* catalog_ = nullptr;
    const LayoutConfig* layout_ = nullptr;
    ActionFn run_action_;

    std::string font_display_ = theme::kFontDisplayPrimary;
    std::string font_detail_  = theme::kFontTextPrimary;
    std::string font_text_    = theme::kFontTextPrimary;
    std::string font_caps_    = theme::kFontCapsPrimary;

    bool active_ = false;
    int mode_ = BLSE_BARTER_MODE_NONE;
    int target_entity_ = 0;
    bool loot_search_expanded_ = false;
    bool loot_had_items_ = false;
    bool preview_mode_ = false;
    bool session_acquired_ = false;
    bool hover_keys_blocked_ = false;
    bool blur_active_ = false;
    float blur_strength_ = 0.35f;
    bool show_item_descriptions_ = true;
    float open_anim_ = 0.0f;
    float clock_ = 0.0f;
    float take_all_sound_ = -1.0f; // when "take all" was last heard
    UiViewport last_vp_;

    // Pending quick-action triggered while hovering a container (executes once showloot arrives)
    PendingHoverOp pending_hover_op_ = PendingHoverOp::None;
    int pending_hover_target_ = 0;
    int pending_hover_entity_ = -1;
    std::string pending_hover_cls_;
    bool pending_hover_is_ammo_ = false;
    float pending_hover_ttl_ = 0.0f;

    // Paced Take All & auto-close-on-empty state for QuickLoot
    bool take_all_active_ = false;
    float take_all_cooldown_ = 0.0f;
    int take_all_units_ = -1;       // units left at the last step
    float take_all_stall_ = 0.0f;   // seconds without one leaving
    bool auto_close_armed_ = false;
    float auto_close_timer_ = 0.0f;

    // Seamless zero-blink Quick-Take hold across the brief VBarterUI::Hide transition
    float quick_take_hold_timer_ = 0.0f;
    int quick_take_hold_target_ = 0;
    bool quick_take_pending_ = false;
    int quick_take_initial_units_ = 0;

    // Last Hover QuickLoot container seen, so rapid/edge-frame E presses never fall into cursor mode
    int last_hover_target_ = 0;
    float last_hover_time_ = -10.0f;

    // Containers emptied by the player in QuickLoot: repeated E presses silently close with zero flash
    int last_emptied_target_ = 0;
    float last_emptied_time_ = -100.0f;

    BLSE_BarterState state_{};
    std::string player_name_ = "Fledgling";
    bool selling_ = false; // Shop: false=Buy, true=Sell. Loot Search: false=Take, true=Store.
    ItemCategory category_ = ItemCategory::All;
    SortColumn sort_col_ = SortColumn::Name;
    ListColumns columns_;
    bool one_melee_each_ = false;
    std::string bought_cls_;       // the last thing bought, until the game shows it among the player's items
    float bought_time_ = -100.0f;
    uint32_t rows_version_ = 0;
    int cat_counts_[static_cast<int>(ItemCategory::Count)] = {};
    bool cols_valid_ = false;
    uint32_t cols_lang_ = 0;
    uint32_t cols_rows_ver_ = 0;
    int cols_list_id_ = -1;
    bool cols_searching_ = false;
    float cols_fit_ = 0.0f;
    float cols_x0_ = 0.0f;
    float cols_x1_ = 0.0f;
    int cols_vp_w_ = 0;
    int cols_vp_h_ = 0;
    bool sort_asc_ = true;
    std::string search_;
    bool search_focused_ = false;
    bool search_dirty_override_ = false;
    bool search_hotkey_just_focused_ = false;
    int text_cancel_cooldown_ = 0;

    std::vector<BarterRow> rows_;
    int selected_ = 0;
    int scroll_ = 0;
    std::string hovered_id_;
    std::string last_click_id_;
    float last_click_time_ = -10.0f;
    std::string feedback_msg_;
    float feedback_timer_ = 0.0f;
    bool feedback_is_error_ = false;

    // 3D turntable state
    bool scene_active_ = false;
    std::string scene_model_path_;
    float scene_yaw_ = 32.0f;
    float scene_pitch_ = 10.0f;
    float scene_zoom_ = 1.0f;
    bool scene_manual_ = false;
    bool scene_dragging_ = false;
};

} // namespace giltui

#endif
