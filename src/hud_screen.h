#ifndef GILTUI_HUD_SCREEN_H
#define GILTUI_HUD_SCREEN_H

#include "layout_config.h"
#include "ui_primitives.h"
#include "world_state.h"
#include <deque>
#include <string>
#include <vector>

namespace giltui {

struct ActiveToast {
    ToastKind kind = ToastKind::Info;
    std::string title;
    std::string detail;
    float age = 0.0f;
    float duration = 4.0f;
};

// The game's weapon selection list as BLSE reports it (window process only, never bridged).
struct WeaponListView {
    int open = 0;
    int category = 0;           // 1 melee, 2 ranged, 3 thrown, 4 armor (others: not drawn)
    int count = 0;
    int highlighted = -1;
    char classes[8][64] = {};
    char names[8][64] = {};     // the game's printnames (or readable classnames)
};

// Ambient NPC subtitle lines read from BLSE's subtitle_state (replaces top-left CHudChat).
struct SubtitleLineView {
    char text[512] = {};
    float alpha = 1.0f;
    int r = 240, g = 232, b = 216;
};
struct SubtitleView {
    int count = 0;
    SubtitleLineView lines[BLSE_SUBTITLE_MAX_LINES];
};

// Active VTMB tutorial popup read from BLSE sign_state (replaces vanilla black CSignUI box).
struct TutorialPopupView {
    bool active = false;
    float alpha = 1.0f;
    std::string title;
    std::string text;
    std::string prompt;
};

// Live feeding bar state read from BLSE hud_live_state (replaces vanilla CFeedBar).
struct FeedingBarView {
    bool active = false;
    bool is_feeding = false;
    float ratio = 0.0f;
    int32_t blood = 0;
    int32_t max_blood = 0;
};

// Live progress bar state read from BLSE hud_live_state (replaces vanilla spiky red CProgBar).
struct ProgressBarView {
    bool active = false;
    int32_t percent = 0;      // 0..100
    int32_t difficulty = 0;   // lock difficulty (when lockpicking)
    int32_t failed = 0;       // non-zero on failure
    uint32_t flags = 0;       // 0x04=lockpick, 0x08=success, 0x20=explosive, 0x40=armed, 0x80=zombie
    std::string label;        // raw CProgBar label (e.g. "Lockpicking", "Arming Explosive")
};

// Active timed status effect widget (experimental SkyUI-style right-edge column).
struct StatusEffectView {
    std::string icon;        // "strength", "dexterity", "stamina", "charisma", "wits", "healing_rate"
    std::string label;
    float remaining = 1.0f;  // 0..1 remaining duration fraction (1.0 when untimed)
    float duration = 0.0f;   // total duration in seconds (0 when untimed)
    bool is_debuff = false;  // true -> crimson red tint; false -> warm gilt
    int32_t amount = 0;
};

// Skyrim-style centered top-of-screen quest banner (replaces vanilla "Quest Log Updated" InfoBar).
enum class QuestBannerKind : int32_t {
    Started   = 0,
    Updated   = 1,
    Completed = 2,
    Failed    = 3
};

struct QuestBannerEntry {
    QuestBannerKind kind = QuestBannerKind::Started;
    std::string title;       // Quest display name
    std::string objective;   // Current stage objective description
    std::string reward_text; // Optional reward summary (e.g. "+2 XP · $100")
    float age = 0.0f;
};

// Granular World Pickup & Interactable Info settings (configured under GiltUI's "Pickup Info" MCM tab).
struct PickupPromptConfig {
    bool enabled       = true;  // Master toggle ([HUD] pickup_info)
    bool show_interact = false; // Show action-only prompts for world doors, notes, computers, switches (default off)
    bool show_grab     = false; // Show action-only [E] Grab prompt for throwable/grabbable physics props (default off)
    bool show_action   = true;  // Show [E] keycap + action verb (Take / Read / Open / Use)
    bool show_rule     = true;  // Show tapered gilt divider line beneath item name
    bool show_value    = true;  // Show monetary VALUE ($N)
    bool show_stats    = true;  // Show VTMB stats (Damage, Armor, Dex, Blood, Skill Book & Research req, Occult)
    bool show_category = true;  // Show item category tag (Firearm, Melee, Armor, Ammo, Skill Book, etc.)
    bool show_status   = true;  // Show already-read eye icon & Owned / Full indicators
};

// Live world pickup / interactable target info shown below the crosshair (MoreHUD-inspired, VTMB-authentic).
struct PickupPromptView {
    bool active = false;
    bool is_item = false;        // true for ground item pickups, false for doors/notes/computers/switches/grab
    bool is_grab = false;        // true for throwable/grabbable physics props (use_icon == 9)
    bool accent_crimson = false; // deep crimson accent for locked doors or full ammo/stacks
    std::string key_label;       // e.g. "E"
    std::string action_verb;     // e.g. "Take", "Read", "Open", "Lockpick", "Use"
    std::string name;            // Item display name or interactable label
    int32_t worth = 0;           // Monetary value (>0 to show)
    int32_t count = 1;           // Stack count or ammo rounds (>1 appends " (N)")
    std::string stat_label;      // Primary stat label ("DAMAGE", "ARMOR", "BLOOD", "OCCULT")
    std::string stat_value;      // Primary stat value ("3 LETHAL", "3", "+3", "DEXTERITY")
    std::string stat2_label;     // Secondary stat label ("DEX", "RESEARCH")
    std::string stat2_value;     // Secondary stat value ("-1", "8")
    std::string skill_book;      // Skill book ability name in bright gilt ("FIREARMS", "COMPUTER", ...)
    std::string category;        // Item type tag ("FIREARM", "MELEE", "ARMOR", "AMMO", "SKILL BOOK", ...)
    bool is_owned = false;       // Already in inventory
    bool is_full = false;        // Stack / ammo full
    bool is_read = false;        // Already-read skill book or world note (shows eye icon)
};

// Granular Dynamic HUD settings (configured under GiltUI's "Dynamic HUD" MCM tab).
struct DynamicHudConfig {
    bool enabled        = false; // Master toggle ([HUD] dynamic_hud)
    bool hide_bars      = true;  // Hide Health & Blood vials when sheathed out of combat
    bool hide_combat    = true;  // Hide Weapon, Ammo & Discipline when sheathed out of combat
    bool hide_crosshair = true;  // Hide center crosshair when sheathed out of combat
    bool xh_interact    = true;  // Reveal crosshair when aiming at interactable objects
    bool xh_npc         = true;  // Reveal crosshair when aiming at NPCs
    bool xh_stealth     = true;  // Reveal crosshair & sneak eye while crouched in stealth
};

class HudScreen {
public:
    void reset();
    void set_fonts(const char* display_face, const char* detail_face);
    void push_toast(const HudToastMsg& msg);
    void set_demo_mode(bool enabled);
    // Each frame before update_and_draw: the weapon list to draw (open = 0 hides it).
    void set_weapon_list(const WeaponListView& view) { wlist_in_ = view; }
    // Each frame before update_and_draw: ambient NPC subtitles (count = 0 hides them).
    void set_subtitles(const SubtitleView& view) { subs_ = view; }
    // MCM subtitle linger duration multiplier (0.40x..2.00x; 1.0 = crisp default pacing).
    void set_subtitle_duration(float scale) { subtitle_duration_scale_ = clampf(scale, 0.40f, 2.00f); }
    float subtitle_duration() const { return subtitle_duration_scale_; }
    // Experimental SkyUI-style status effect widgets on the right side of the HUD.
    void set_status_widgets_enabled(bool enabled) { status_widgets_enabled_ = enabled; }
    bool status_widgets_enabled() const { return status_widgets_enabled_; }
    // Independent toggle to hide text status effect & Discipline notices (Effect Gained/Lost, Obfuscate Timer, etc.).
    void set_hide_status_notices(bool hide) { hide_status_notices_ = hide; }
    bool hide_status_notices() const { return hide_status_notices_; }
    // Dynamic HUD: granular visibility control when weapon is sheathed & out of combat.
    void set_dynamic_hud(bool enabled) { dyn_cfg_.enabled = enabled; }
    void set_dynamic_hud_config(const DynamicHudConfig& cfg) { dyn_cfg_ = cfg; }
    bool dynamic_hud() const { return dyn_cfg_.enabled; }
    const DynamicHudConfig& dynamic_hud_config() const { return dyn_cfg_; }
    // World Pickup & Interactable Info prompt configuration and live frame input.
    void set_pickup_prompt_config(const PickupPromptConfig& cfg) { pickup_cfg_ = cfg; }
    const PickupPromptConfig& pickup_prompt_config() const { return pickup_cfg_; }
    void set_pickup_prompt(const PickupPromptView& view) {
        if (view.active || pickup_in_.active) pickup_in_ = view;
    }
    float pickup_prompt_alpha() const { return pickup_alpha_; }
    float dynamic_bars_alpha() const { return dynamic_bars_alpha_; }
    float dynamic_combat_alpha() const { return dynamic_combat_alpha_; }
    float dynamic_hud_alpha() const { return std::min(dynamic_bars_alpha_, dynamic_combat_alpha_); }
    float execute_alpha() const { return execute_alpha_; }
    void set_status_effects(std::vector<StatusEffectView> effects) { status_effects_ = std::move(effects); }
    // Custom HUD element positions & scales (managed by LayoutEditor & MCM presets).
    void set_layout(const LayoutConfig* cfg) { layout_ = cfg; }
    // Draws all customizable HUD elements simultaneously with sample data for the Layout Editor.
    void draw_layout_preview(UiCanvas& canvas, float dt);
    // Each frame before update_and_draw: active tutorial popup (active = false hides it).
    void set_tutorial_popup(const TutorialPopupView& view) { tut_in_ = view; }
    // Each frame before update_and_draw: whether crosshair points at a non-NPC interactable, stealth kill, or NPC.
    void set_interactable(bool interactable, bool stealth_kill = false, bool npc_target = false) {
        interactable_in_ = interactable;
        stealth_kill_in_ = stealth_kill;
        npc_target_in_ = npc_target;
    }
    // Each frame before update_and_draw: whether player is aiming down iron sights / zoomed scope.
    void set_aiming_sights(bool aiming) { aiming_in_ = aiming; }
    // Each frame before update_and_draw: whether the player is seen from outside, and whether the game itself has a
    // crosshair for the middle of the screen then (camera mods with an aimed shot do; the game marks the target instead).
    void set_view(bool third_person, bool game_crosshair) { third_person_in_ = third_person; game_crosshair_in_ = game_crosshair; }
    // The dot itself: on at all, and also in third person. The sneak eye is not touched by either.
    void set_crosshair_config(bool on, bool in_third_person) { xh_on_ = on; xh_third_person_ = in_third_person; }
    // Each frame before update_and_draw: whether a readable note/sign (non-popup CSignUI) is open.
    void set_note_open(bool open) { note_open_in_ = open; }
    // Each frame before update_and_draw: live feeding progress (replaces vanilla CFeedBar).
    void set_feeding_state(const FeedingBarView& view) { feed_in_ = view; }
    // Each frame before update_and_draw: live lockpicking / action progress bar (replaces vanilla CProgBar).
    void set_progress_bar(const ProgressBarView& view) { prog_in_ = view; }
    // Enqueues a Skyrim-style top-center quest banner (Started -> Objective, Updated, Completed, Failed).
    void push_quest_banner(QuestBannerKind kind, const std::string& title,
                           const std::string& objective = std::string(),
                           const std::string& reward_text = std::string());
    // Triggers the RDR2-style cracked-cross Humanity Lost emblem on the right-middle of screen.
    void trigger_humanity_lost();
    bool demo_mode() const { return demo_mode_; }

    // Advances animations, contextual calm fading & renders all active HUD elements.
    // Pass paused_by_menu=true while a game screen is open so toasts never expire unseen.
    // Pass suppressed_by_game=true during cutscenes/cinematic bars to hide HUD clusters while keeping subtitles.
    void update_and_draw(UiCanvas& canvas, const HudSnapshot& live_snap, float dt,
                         bool paused_by_menu = false, bool suppressed_by_game = false);

    size_t toast_count() const { return toasts_.size(); }
    size_t quest_banner_count() const { return quest_banners_.size(); }
    bool tutorial_popup_visible() const { return tut_alpha_ > 0.01f; }
    float interact_ring_alpha() const { return interact_ring_alpha_; }
    float crosshair_alpha() const { return crosshair_alpha_; }
    float feeding_alpha() const { return feed_alpha_; }
    float progress_alpha() const { return prog_alpha_; }
    bool humanity_lost_active() const { return humanity_lost_active_; }
    float humanity_lost_age() const { return humanity_lost_age_; }
    float health_display() const { return hp_smooth_; }
    float blood_display() const { return blood_smooth_; }
    float vitals_calm_alpha() const { return hp_cluster_alpha_; }

private:
    void build_demo_snapshot(HudSnapshot& out) const;
    void draw_vitals(UiCanvas& canvas, const HudSnapshot& snap);
    void draw_combat_cluster(UiCanvas& canvas, const HudSnapshot& snap);
    void draw_stealth_and_target(UiCanvas& canvas, const HudSnapshot& snap);
    void draw_pickup_prompt(UiCanvas& canvas);
    void draw_toasts(UiCanvas& canvas);
    void draw_weapon_list(UiCanvas& canvas);
    void draw_subtitles(UiCanvas& canvas);
    void draw_tutorial_popup(UiCanvas& canvas);
    void draw_quest_banner(UiCanvas& canvas);
    void draw_feeding_bar(UiCanvas& canvas);
    void draw_progress_bar(UiCanvas& canvas);
    void draw_status_effects(UiCanvas& canvas);
    void draw_humanity_lost_emblem(UiCanvas& canvas);

    bool initialized_ = false;
    bool demo_mode_ = false;
    float clock_ = 0.0f;

    std::string font_display_ = theme::kFontDisplayPrimary;
    std::string font_detail_  = theme::kFontDetailPrimary;

    // Smoothed bar values & delayed drain trails (0..1)
    float hp_smooth_ = 1.0f;
    float hp_trail_ = 1.0f;
    float blood_smooth_ = 1.0f;
    float blood_trail_ = 1.0f;
    float hp_slosh_ = 0.0f;     // 0..1 fluid surface agitation after a level change
    float blood_slosh_ = 0.0f;

    // Change detection for contextual timers & calm fading
    int32_t last_hp_ = -1;
    int32_t last_blood_ = -1;
    int32_t last_masq_ = -1;
    int32_t last_hum_ = -1;
    int32_t last_clip_ = -1;
    std::string last_weapon_class_;
    std::string last_active_disc_;
    std::string last_selected_disc_;

    float calm_timer_ = 0.0f;
    float hp_change_timer_ = 0.0f;
    float blood_change_timer_ = 0.0f;
    float masq_change_timer_ = 0.0f;
    float hum_change_timer_ = 0.0f;
    float weapon_switch_timer_ = 0.0f;
    float weapon_name_timer_ = 0.0f;
    float disc_end_timer_ = 0.0f;
    std::string ending_disc_;
    int32_t ending_disc_level_ = 0;

    // Smoothly interpolated visibility alphas
    float hp_cluster_alpha_ = 1.0f;
    float blood_cluster_alpha_ = 1.0f;
    float weapon_cluster_alpha_ = 1.0f;
    float ammo_alpha_ = 0.0f;
    float disc_caption_alpha_ = 0.0f;
    float disc_ready_alpha_ = 0.0f;
    float stealth_alpha_ = 0.0f;
    float stealth_open_ = 0.0f;
    float stealth_detected_ = 0.0f;
    float target_alpha_ = 0.0f;
    int32_t last_shown_clip_ = 0;
    int32_t last_shown_reserve_ = 0;
    int32_t last_shown_mag_ = 0;
    std::string last_target_;

    std::deque<ActiveToast> toasts_;

    // Weapon selection list (replaces the game's F1 / F2 / mouse-wheel list)
    WeaponListView wlist_in_;
    WeaponListView wlist_;      // the last open list, kept while it fades out
    float wlist_alpha_ = 0.0f;
    float wlist_hl_pos_ = -1.0f; // smoothed highlighted row

    // Ambient NPC subtitles (lower-center modern style, per-line pacing & speaker de-stacking)
    struct SubTrack {
        std::string text;
        std::string speaker;
        float first_seen = 0.0f;
        float cap_end = -1.0f;
        float base_dur_unit = 2.0f;
    };
    struct SubClassifyCache {
        std::string raw;
        std::string cleaned;
        std::string speaker;
        uint8_t kind = 0; // 0 = speech, 1 = status effect notice, 2 = system notice
    };
    SubtitleView subs_;
    float subtitle_duration_scale_ = 1.0f;
    std::vector<SubTrack> sub_tracks_;
    std::vector<SubClassifyCache> sub_cache_;

    // Experimental SkyUI-style status effect widgets (right-edge column)
    bool status_widgets_enabled_ = false;
    bool hide_status_notices_ = false;
    DynamicHudConfig dyn_cfg_{};
    PickupPromptConfig pickup_cfg_{};
    PickupPromptView pickup_in_{};
    PickupPromptView pickup_shown_{};
    float pickup_alpha_ = 0.0f;
    float dynamic_bars_alpha_ = 1.0f;
    float dynamic_combat_alpha_ = 1.0f;
    float execute_alpha_ = 0.0f;
    std::vector<StatusEffectView> status_effects_;

    // Custom layout overrides (positions & scales)
    const LayoutConfig* layout_ = nullptr;

    // Gothic tutorial popup card (replaces vanilla black CSignUI tutorial overlay)
    TutorialPopupView tut_in_;
    TutorialPopupView tut_shown_;
    float tut_alpha_ = 0.0f;

    // Crosshair visibility & interactable ring (hides cleanly when aiming down iron sights or reading a note)
    bool interactable_in_ = false;
    bool stealth_kill_in_ = false;
    bool npc_target_in_ = false;
    bool aiming_in_ = false;
    bool note_open_in_ = false;
    float crosshair_alpha_ = 1.0f;
    bool third_person_in_ = false;
    bool game_crosshair_in_ = false;
    bool xh_on_ = true;
    bool xh_third_person_ = false;
    float interact_ring_alpha_ = 0.0f;

    // Gothic-Noir feeding bar (top-center, replaces vanilla CFeedBar)
    FeedingBarView feed_in_;
    float feed_alpha_ = 0.0f;
    float feed_hold_timer_ = 0.0f;
    float feed_smooth_ = 0.0f;
    float feed_trail_ = 0.0f;
    float feed_slosh_ = 0.0f;
    int32_t feed_max_shown_ = 10;
    bool feed_was_active_ = false;

    // Gothic-Noir lockpicking / action progress bar (lower-center, replaces vanilla CProgBar)
    ProgressBarView prog_in_;
    ProgressBarView prog_shown_;
    float prog_alpha_ = 0.0f;
    float prog_smooth_ = 0.0f;
    float prog_hold_timer_ = 0.0f;
    bool prog_was_active_ = false;
    bool prog_prev_live_ = false;
    int32_t prog_result_state_ = 0; // 0 = active/neutral, 1 = success, 2 = failed, 3 = aborted

    // Skyrim-style top-center quest banner queue
    std::deque<QuestBannerEntry> quest_banners_;

    // RDR2-style right-middle Humanity Lost cracked-cross emblem animation (replaces vanilla InfoBar & text toast)
    bool humanity_lost_active_ = false;
    bool humanity_lost_first_frame_ = false;
    float humanity_lost_age_ = 0.0f;

    // Soft shadows follow each cluster's drawn content, gliding when it grows or shrinks.
    struct ShadowBox {
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        bool valid = false;
        void add(float ax, float ay, float bx, float by) {
            if (!valid) { x0 = ax; y0 = ay; x1 = bx; y1 = by; valid = true; return; }
            x0 = (std::min)(x0, ax); y0 = (std::min)(y0, ay); x1 = (std::max)(x1, bx); y1 = (std::max)(y1, by);
        }
    };
    void glide_shadow(ShadowBox& shown, const ShadowBox& target) const;
    float frame_dt_ = 0.0f;
    ShadowBox vitals_shadow_;
    ShadowBox combat_shadow_;
    ShadowBox wlist_shadow_;
};

} // namespace giltui

#endif
