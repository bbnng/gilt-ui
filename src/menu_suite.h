#ifndef GILTUI_MENU_SUITE_H
#define GILTUI_MENU_SUITE_H

#include "blse_api.h"
#include "layout_config.h"
#include "menu_data.h"
#include "rose_sheet.h"
#include "ui_kit.h"
#include "ui_primitives.h"
#include "ui_sound.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace giltui {

enum class SortColumn : int32_t {
    Name   = 0,
    Type   = 1,
    Effect = 2,
    Value  = 3,
    Qty    = 4,
    Ammo   = 5   // Firearms category only
};

enum class JournalFilter : int32_t {
    Active    = 0,
    Completed = 1,
    Failed    = 2,
    Letters   = 3
};

// Unified SkyUI-inspired Menu Suite (Inventory | Character | Journal).
// Leaves the main HUD completely untouched; draws onto UiCanvas only while open.
class MenuSuite {
public:
    using ActionSender = std::function<void(const MenuRequestMsg&)>;
    using VanillaCharOpener = std::function<void()>;

    void init(const BLSE_HostAPI* host, ActionSender send_action, VanillaCharOpener open_vanilla_char);
    void set_fonts(const char* display_face, const char* detail_face,
                   const char* text_face = nullptr, const char* caps_face = nullptr);
    void set_blur_strength(float strength);
    void set_show_item_descriptions(bool show) { show_item_descriptions_ = show; }
    bool show_item_descriptions() const { return show_item_descriptions_; }
    // Tab on the Inventory, Character, Journal and Upgrades pages: closes the menu, or goes back to the Tween Menu.
    void set_tab_closes_menus(bool closes) { tab_closes_menus_ = closes; }
    // The character page as a stained-glass window (experimental).
    void set_rose_sheet(bool on);
    const RoseSheet& rose_sheet() const { return rose_; }
    void show_list(bool on) { list_shown_ = on; } // tests: as if Alt was held
    bool list_shown_ = false;

    MenuCatalog& catalog() { return catalog_; }
    const MenuCatalog& catalog() const { return catalog_; }

    bool is_open() const { return open_; }
    bool is_search_focused() const { return search_focused_; }
    MenuTab active_tab() const { return tab_; }

    // Open, switch tab, or close (returns true if now open).
    void open(MenuTab tab);
    void close();
    void toggle_or_switch(MenuTab tab);
    void force_close_for_game_event();

    // Sync from World process (or local MenuWorld in NONE mode).
    void apply_snapshot(const MenuSnapshot& snap);
    void record_quest_stage(const char* quest_title, int state_id);
    void record_read_letter(const char* classname);
    void set_quest_history(const std::unordered_map<std::string, std::vector<int>>& hist) { quest_history_ = hist; }

    // Live weapon ammo override from BLSE weapon_selection (weapon currently in hand).
    void set_active_weapon_ammo(const char* weapon_class, int clip, int clip_size, int reserve);
    void set_layout(const LayoutConfig* cfg) { layout_ = cfg; }

    // Input event handlers (called from giltui.cpp only when menu is open).
    void on_key_down(const char* key_name, const char* context);
    void on_hud_click(const char* id, const char* button, float x, float y);
    void on_hud_hover(const char* id);
    void on_mouse_move(float dx, float dy, float x, float y);
    void on_text_changed(const char* id, const char* text);
    void on_text_submit(const char* id);
    void on_text_cancel(const char* id);

    // Main per-frame update & draw (draws nothing if closed).
    void update_and_draw(UiCanvas& canvas, float dt);

    // Exposes current filter/sort/modal state for unit tests & previews.
    void set_category(ItemCategory cat);
    void set_sort(SortColumn col, bool ascending);
    void set_search_query(const std::string& q);
    void set_journal_filter(JournalFilter f);
    void set_selected_row(int idx);
    void set_open_for_preview(MenuTab tab); // Instant full-alpha open without host hooks (offline tests)
    void open_inspect_modal_for_preview();  // Opens Inspect modal for selected inventory item (offline tests)

    int filtered_item_count() const { return static_cast<int>(filtered_items_.size()); }
    int filtered_journal_count() const { return static_cast<int>(journal_rows_.size()); }
    int char_focus_kind() const { return char_hover_kind_; }
    int char_focus_index() const { return char_hover_idx_; }
    int tween_selected_dir() const { return tween_sel_; }
    int staged_xp_spent() const;
    int remaining_xp() const;
    bool stage_upgrade(int kind, int idx, int delta);
    void apply_staged_upgrades();
    void reset_staged_upgrades();
    int upg_focus_kind() const { return upg_hover_kind_; }
    int upg_focus_index() const { return upg_hover_idx_; }
    SortColumn sort_column() const { return sort_col_; }
    bool sort_ascending() const { return sort_asc_; }
    int journal_hub_filter() const { return j_hub_filter_; }
    const std::string& inventory_search() const { return inv_search_; }
    int hud_parts_mask_while_open() const;

private:
    struct DisplayItemRow {
        int snap_index = -1;
        const ItemCatalogMeta* meta = nullptr;
        int count = 1;
        uint32_t flags = 0;
        int rounds = -1; // loaded + carried, only while sorted by Ammo
    };

    struct DisplayJournalRow {
        bool is_letter = false;
        std::string key;          // quest title or item classname
        std::string display_name;
        std::string hub;
        int state_id = 0;
        int status_type = 0;      // 0=incomplete, 1=success, 2=failure
        const QuestDef* qdef = nullptr;
        const ItemCatalogMeta* imeta = nullptr;
    };

    enum class ModalKind : int32_t {
        None = 0,
        Inspect = 2
    };

    void acquire_input_and_world_freeze();
    void release_input_and_world_freeze();
    void play_sound(UiSound sound) const;
    void request_snapshot();
    void send_op(MenuOp op, const char* classname);
    void send_world_freeze(bool frozen);
    bool try_handle_menu_hotkey(const std::string& key_low);

    void rebuild_inventory_view();
    void rebuild_journal_view();
    int inv_visible_rows() const;
    void update_3d_scene(const UiViewport& vp, const ItemCatalogMeta* meta, float dt, float alpha, bool enlarged);
    void clear_3d_scene();
    bool point_over_scene(float rx, float ry) const;  // 1920x1080 reference pixels

    void draw_shell(UiCanvas& canvas, float alpha, float y_off);
    void draw_tween_menu(UiCanvas& canvas, float alpha, float y_off, float dt);
    void draw_inventory_tab(UiCanvas& canvas, float alpha, float y_off, float dt);
    void draw_character_tab(UiCanvas& canvas, float alpha, float y_off);
    void draw_rose_sheet(UiCanvas& canvas, float alpha, float dt);
    std::string place_name() const;
    void draw_journal_tab(UiCanvas& canvas, float alpha, float y_off);
    void draw_upgrades_tab(UiCanvas& canvas, float alpha, float y_off);
    void draw_modal(UiCanvas& canvas, float alpha);

    std::vector<int> visible_upgrade_disciplines() const;
    bool can_stage_upgrade(int kind, int idx, int delta) const;
    int stat_base_value(int kind, int idx) const;
    int stat_staged_value(int kind, int idx) const;
    int stat_max_value(int kind, int idx) const;

    void activate_tween_dir(int dir);
    int tween_dir_from_cursor(float rx, float ry) const;
    void run_primary_inventory_action();
    void open_inspect_modal_for_selected(bool play_sfx);
    void begin_drop_action();
    void switch_tab(MenuTab next);

    const BLSE_HostAPI* host_ = nullptr;
    const LayoutConfig* layout_ = nullptr;
    ActionSender send_action_;
    VanillaCharOpener open_vanilla_char_;
    MenuCatalog catalog_;
    MenuSnapshot snap_;
    TraitRules rules_;     // limits and prices, asked with every snapshot
    std::unordered_map<std::string, std::vector<int>> quest_history_;
    std::vector<std::string> read_letters_;

    std::string font_display_ = theme::kFontDisplayPrimary;
    std::string font_detail_  = theme::kFontTextPrimary;   // body text (Cormorant with lining digits)
    std::string font_text_    = theme::kFontTextPrimary;  // list rows, numbers, descriptions
    std::string font_caps_    = theme::kFontCapsPrimary;  // small capital labels and titles

    bool open_ = false;
    bool preview_mode_ = false;
    UiViewport last_vp_;
    bool input_acquired_ = false;
    bool blur_active_ = false;
    float blur_strength_ = 0.35f;
    bool show_item_descriptions_ = true;
    bool tab_closes_menus_ = false;
    bool scene_active_ = false;
    bool scene_enlarged_ = false;
    std::string scene_model_path_;
    float scene_yaw_ = 32.0f;
    float scene_pitch_ = 10.0f;
    float scene_zoom_ = 1.0f;
    // The preview turns by itself until the player clicks, drags or zooms it; from then on
    // only the player turns it, until another item is shown or the menu is reopened.
    bool scene_manual_ = false;
    bool scene_dragging_ = false;

    MenuTab tab_ = MenuTab::Inventory;
    MenuTab pending_tab_ = MenuTab::Inventory;
    bool switching_tab_ = false;
    float open_anim_ = 0.0f;
    float tab_anim_ = 1.0f;
    float clock_ = 0.0f;

    // Rounds of a gun: BLSE weapon_ammo (every carried gun), else what weapon_selection told of the one in hand.
    struct GunAmmo { int clip = -1; int clip_size = -1; int reserve = -1; bool known() const { return clip >= 0 || reserve >= 0; } };
    GunAmmo gun_ammo(const char* classname) const;

    // Active weapon ammo from BLSE weapon_selection
    std::string hand_weapon_;
    int hand_clip_ = -1;
    int hand_clip_size_ = -1;
    int hand_reserve_ = -1;

    // Inventory tab state
    ItemCategory category_ = ItemCategory::All;
    SortColumn sort_col_ = SortColumn::Name;
    bool sort_asc_ = true;
    ListColumns inv_columns_;
    uint32_t inv_rows_version_ = 0;
    uint32_t inv_ammo_version_ = 0;
    int inv_cat_counts_[static_cast<int>(ItemCategory::Count)] = {};
    bool inv_cols_valid_ = false;
    uint32_t inv_cols_lang_ = 0;
    uint32_t inv_cols_rows_ver_ = 0;
    uint32_t inv_cols_ammo_ver_ = 0;
    ItemCategory inv_cols_cat_ = ItemCategory::All;
    bool inv_cols_searching_ = false;
    float inv_cols_fit_ = 0.0f;
    float inv_cols_x0_ = 0.0f;
    float inv_cols_x1_ = 0.0f;
    int inv_cols_vp_w_ = 0;
    int inv_cols_vp_h_ = 0;
    bool inv_cols_show_type_ = true;
    std::string inv_search_;
    bool search_focused_ = false;
    bool search_hotkey_just_focused_ = false;
    int text_cancel_cooldown_frames_ = 0;
    bool inv_search_dirty_override_ = false;
    std::vector<DisplayItemRow> filtered_items_;
    int inv_selected_ = 0;
    int inv_scroll_ = 0;
    uint32_t next_seq_ = 1;
    std::string pending_item_cls_;
    std::string footer_error_;
    float footer_error_timer_ = 0.0f;

    // Double-click detection
    std::string last_click_id_;
    float last_click_time_ = -10.0f;

    // Hover state
    std::string hovered_id_;
    float cursor_x_ = 0.5f;
    float cursor_y_ = 0.5f;

    // Character tab state
    int char_hover_kind_ = 0; // 0=attr, 1=ability, 2=disc
    int char_hover_idx_ = 0;
    bool rose_on_ = false;
    RoseSheet rose_;
    bool rose_over_shell_ = false; // it came from the journal, whose frame stays under it while it fades in

    // Native Upgrades tab state (staged XP upgrades before Apply)
    int upg_hover_kind_ = 0; // 0=attr, 1=ability, 2=disc, 3=humanity
    int upg_hover_idx_ = 0;
    uint8_t staged_attr_[kNumAttributes] = {};
    uint8_t staged_abl_[kNumAbilities] = {};
    uint8_t staged_disc_[kNumDisciplines] = {};
    uint8_t staged_humanity_ = 0;

    // Skyrim-style 4-way Tween Menu state (-1=none, 0=Up/Upgrades, 1=Right/Items, 2=Down/Journal, 3=Left/Character)
    int tween_sel_ = -1;
    float tween_hover_[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    // Journal tab state
    JournalFilter j_filter_ = JournalFilter::Active;
    int j_hub_filter_ = 0; // 0=All, 1=Santa Monica, 2=Downtown, 3=Hollywood, 4=Chinatown
    std::string j_search_;
    bool j_search_dirty_override_ = false;
    std::vector<DisplayJournalRow> journal_rows_;
    int j_selected_ = 0;
    int j_scroll_ = 0;

    // Modal state
    ModalKind modal_ = ModalKind::None;
    std::string modal_item_cls_;
    std::string modal_item_name_;
};

} // namespace giltui

#endif
