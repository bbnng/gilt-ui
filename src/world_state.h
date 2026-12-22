#ifndef GILTUI_WORLD_STATE_H
#define GILTUI_WORLD_STATE_H

#include "blse_api.h"
#include <cstddef>
#include <cstdint>
#include <array>
#include <functional>
#include <string>
#include <unordered_map>

namespace giltui {

constexpr uint32_t kHudSnapshotMagic   = 0x42554932u; // "BUI2"
constexpr uint32_t kHudSnapshotVersion = 3u;

constexpr const char* kTopicHudState   = "giltui.hud_state";
constexpr const char* kTopicToast      = "giltui.toast";

enum class CombatState : int32_t {
    Normal = 0,
    Alert  = 1,
    Combat = 2
};

enum class ToastKind : int32_t {
    Info       = 0,
    Quest      = 1,
    Experience = 2,
    Item       = 3,
    Masquerade = 4,
    Humanity   = 5,
    Alert      = 6
};

// Fixed-size POD snapshot synced from BLSE_SPLIT_WORLD -> BLSE_SPLIT_SCREEN
// (and shared directly in-memory in single-process BLSE_SPLIT_NONE mode).
struct HudSnapshot {
    uint32_t magic = kHudSnapshotMagic;
    uint32_t version = kHudSnapshotVersion;

    int32_t in_level = 0;

    int32_t health = 100;
    int32_t max_health = 100;
    int32_t blood = 10;
    int32_t max_blood = 15;

    int32_t humanity = 7;
    int32_t masquerade_violations = 0; // VTMB FindPlayer().masquerade: 0 = clean, 1..5 = violations
    int32_t xp = 0;
    int32_t money = 0;

    int32_t stealth_level = 0;  // 0 unseen, 1 noticed, 2 detected
    int32_t stealth_meter = 0;  // 0..100
    int32_t crouched = 0;       // 1 while the player is crouched (BLSE player_stealth)
    int32_t combat_state = 0;   // CombatState

    int32_t active_disc_level = 0;
    char active_disc[32] = {};
    char selected_disc[32] = {}; // Ready/selected discipline when none active (if exposed)
    int32_t selected_disc_level = 0;
    float disc_duration = 0.0f;  // > 0 only when real duration is known
    float disc_remaining = 0.0f; // >= 0 when real remaining time is known

    int32_t ammo_clip = -1;
    int32_t ammo_mag_size = 0;
    int32_t ammo_reserve = -1;
    int32_t is_melee = 1;
    int32_t one_melee_each = 0; // 1: the game refuses to pick up a melee weapon the player already has
    char weapon_class[64] = {};
    char weapon_name[64] = {};

    char look_target[64] = {};
    char map_name[64] = {};
};

struct HudToastMsg {
    uint32_t magic = kHudSnapshotMagic;
    uint32_t version = kHudSnapshotVersion;
    int32_t kind = 0; // ToastKind
    char title[64] = {};
    char detail[96] = {};
};

// Pure helpers exposed for unit testing.
bool parse_nul_field(const void* payload, size_t size, size_t index, char* out, size_t out_cap);
bool parse_poll_line(const char* line, HudSnapshot& snap);
void format_readable_name(const char* raw, char* out, size_t out_cap);
void format_upper_name(const char* raw, char* out, size_t out_cap);
void clean_npc_target_name(const char* raw, char* out, size_t out_cap);
// The game's stats.txt name for a Discipline -> GiltUI's icon name ("corpus_vampirus" is Blood Buff).
const char* canonical_discipline(const char* name);
// Discipline durations from stats.txt: each "Active_<name>" stat's Durations block, "Initial_<level>" seconds.
// Keys are lower case without "active_" ("celerity", "corpus_vampirus"); index = level 1..5 (0 unused).
using DisciplineDurations = std::unordered_map<std::string, std::array<float, 6>>;
void parse_discipline_durations(const char* stats_txt, DisciplineDurations& out);

using ToastCallback = std::function<void(const HudToastMsg&)>;

class WorldStateBridge {
public:
    void init(const BLSE_HostAPI* host, int split_role, ToastCallback on_toast);
    void on_split_link_changed(bool linked);
    void on_world_frame(float dt);

    const HudSnapshot& snapshot() const { return screen_snap_; }
    HudSnapshot& mutable_screen_snapshot() { return screen_snap_; }

    bool is_world_active() const;
    bool is_screen_active() const;
    int split_role() const { return role_; }
    void set_one_melee_each(bool on) { world_snap_.one_melee_each = on ? 1 : 0; }
    bool split_linked() const { return linked_; }

    void handle_level_init(const void* payload, size_t size);
    void handle_level_shutdown();
    void handle_game_loaded();
    void handle_stat_change(const void* payload, size_t size);
    void handle_humanity_event(const void* payload, size_t size);
    void handle_need_lockpick();
    void handle_lockpick_event(const void* payload, size_t size);
    void handle_infobar_event(const void* payload, size_t size);
    void handle_discipline_activated(const void* payload, size_t size);
    void handle_discipline_ended(const void* payload, size_t size);
    void handle_stealth_changed(const void* payload, size_t size);
    void handle_combat_state(const void* payload, size_t size);
    void handle_item_equipped(const void* payload, size_t size);
    void handle_item_unequipped(const void* payload, size_t size);
    void handle_item_added(const void* payload, size_t size);
    void handle_quest_changed(const void* payload, size_t size);
    void handle_look_target_changed(const void* payload, size_t size);
    void handle_attack(const void* payload, size_t size);

    void handle_remote_hud_state(const void* payload, size_t size);
    void handle_remote_toast(const void* payload, size_t size);

private:
    void ensure_python_helper();
    void poll_player_python();
    void read_player_stealth();
    void refresh_look_target_distance();
    void resolve_weapon_info(const char* classname);
    void emit_toast(ToastKind kind, const char* title, const char* detail);
    void sync_to_screen(bool force);

    const BLSE_HostAPI* host_ = nullptr;
    int role_ = BLSE_SPLIT_NONE;
    bool linked_ = false;
    bool py_helper_installed_ = false;
    bool poll_requested_ = false;
    int full_poll_in_ = 0; // short polls left before the next full one
    float poll_accum_ = 0.0f;
    uint32_t look_target_handle_ = BLSE_NO_ENTITY;
    char look_target_raw_[64] = {};

    HudSnapshot world_snap_;
    HudSnapshot last_sent_snap_;
    HudSnapshot screen_snap_;
    ToastCallback on_toast_;
};

} // namespace giltui

#endif
