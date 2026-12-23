#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "user32.lib")  // the creation test command posts key messages

#include "blse_api.h"
#include "barter_screen.h"
#include "console_screen.h"
#include "creation.h"
#include "dialog_box.h"
#include "front_end.h"
#include "head_bob.h"
#include "hud_screen.h"
#include "item_atlas.h"
#include "lang.h"
#include "layout_config.h"
#include "layout_editor.h"
#include "mcm.h"
#include "menu_chrome.h"
#include "menu_data.h"
#include "menu_suite.h"
#include "screen_transition.h"
#include "ui_kit.h"
#include "ui_primitives.h"
#include "version.h"
#include "weapon_icons.h"
#include "world_state.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

BLSE_PLUGIN_INFO(
    GILTUI_NAME,
    GILTUI_VERSION_STR,
    GILTUI_AUTHOR,
    GILTUI_DESCRIPTION,
    GILTUI_REQUIRES_BLSE,
    nullptr
);

namespace {

using Clock = std::chrono::steady_clock;

HMODULE g_hmodule = nullptr;

// Hide vanilla CHudManager parts GiltUI replaces (health, weapon, blood, stealth, discipline,
// area/masquerade icon, ammo), leaving inventory/character/journal/lockpicking/use icons intact.
constexpr int kGiltUiHudPartsMask =
    BLSE_HUD_PART_HEALTH |
    BLSE_HUD_PART_WEAPON |
    BLSE_HUD_PART_BLOOD |
    BLSE_HUD_PART_STEALTH |
    BLSE_HUD_PART_DISCIPLINE |
    BLSE_HUD_PART_AREA |
    BLSE_HUD_PART_FEED |
    BLSE_HUD_PART_AMMO |
    BLSE_HUD_PART_PHYSICS_HAND;
// BLSE 0.8+: also the game's weapon selection lists (F1, F2, mouse wheel), and CTargeted (BLSE's
// "target" part, 0x8000), which in VTMB also draws the weapon in hand and its "5/6" ammo at the bottom
// left. GiltUI draws both itself from weapon_selection.
constexpr int kGiltUiWeaponListPart = BLSE_HUD_PART_WEAPON_LIST | BLSE_HUD_PART_TARGET;

struct GiltUiState {
    const BLSE_HostAPI* host = nullptr;
    giltui::WorldStateBridge bridge;
    giltui::UiCanvas canvas;
    giltui::HudScreen hud;
    giltui::MenuSuite menu;
    giltui::BarterScreen barter;
    giltui::MenuWorld menu_world;
    giltui::DialogPanel dialog;
    std::unique_ptr<BLSE_DialogState> dialog_state = std::make_unique<BLSE_DialogState>();
    bool dialog_enabled = true;   // [Dialogue] enabled: GiltUI draws the dialogue box
    bool dialog_mouse = true;     // [Dialogue] mouse: replies can be clicked (cursor mode in conversations)
    bool dialog_stylized_fonts = false; // [Dialogue] stylized_fonts: modernized gothic fonts for special replies & Malkavian
    bool dialog_cursor_on = false;
    bool dialog_live = false;     // dialog_state says a conversation runs
    bool dialog_demo = false;     // giltui_dialog_demo: a sample conversation, for looking at the box
    int dialog_demo_stage = 0;
    float dialog_demo_timer = 0.0f;
    int dialog_demo_pick = -1;

    // Main menu, Esc menu and loading screen (front_end.h)
    giltui::FrontEnd front;
    giltui::FrontView front_view;
    giltui::McmScreen mcm;
    giltui::LayoutConfig layout_cfg;
    giltui::LayoutEditor layout_editor;
    giltui::ConsoleScreen console;
    giltui::ScreenTransition transition;
    bool console_enabled = true;       // [Console] enabled: SkyUI-style bottom gothic console overhaul
    bool console_synced = false;       // true once initial buffered log replay was requested from BLSE
    bool console_cursor_on = false;    // true when console itself acquired cursor mode in-level
    bool console_paused_world = false; // true when console itself froze world timescale in-level
    bool console_still_on = false;     // the world behind the console is a still picture
    int console_still_skip = 0;        // frames to show the live world, so a new picture is taken
    float console_still_retake[2] = {-1.0f, -1.0f}; // seconds until the next pictures after a command
    std::string console_map_name;
    std::string console_target_class;
    std::string console_clan_name;
    bool mcm_esc_blocked = false;
    bool note_open = false;
    bool note_esc_blocked = false;
    bool inv_cap_applied = false;
    bool cc_poll_ready = false;  // the creation screens' Python helper is defined (lost with the engine's restart)
    std::unique_ptr<BLSE_BarterState> barter_buf = std::make_unique<BLSE_BarterState>();
    std::unique_ptr<giltui::MenuSnapshot> snap_buf = std::make_unique<giltui::MenuSnapshot>();
    std::vector<giltui::McmMod> mcm_dynamic_mods;
    std::vector<std::string> mcm_world_reg_cache;
    bool front_enabled = true;    // [FrontEnd] enabled
    bool pause_blur = true;       // [FrontEnd] pause_blur: live blurred world + corner vignette behind Esc menu
    float blur_strength = 0.35f;  // [FrontEnd] blur_strength (0.00..1.00)
    float applied_pause_blur_strength = -1.0f;
    bool pause_blur_fx_on = false;
    bool menu_backdrop_transparent = false;
    bool transition_defer_on = false;
    bool awaiting_main_menu = false;
    bool front_drawing = false;   // a front-end screen is up and GiltUI draws it (game frames keep off the canvas)
    bool front_was_loading = false;
    bool loading_listed = false;    // the loading screen was among the open screens at the last frame
    bool stained_glass = false; // the character sheet as a stained-glass window
    bool stained_glass_refused = false;
    bool head_bob_on = false;   // [Gameplay] head_bob
    float head_bob_strength = 1.0f;
    giltui::HeadBob head_bob;
    bool head_bob_moving = false;  // a camera_shift of ours is set
    std::string game_bob;          // cl_bob as it was while ours replaces it; empty: not replaced
    bool pictures_prepared = false; // prepare_pictures ran since the engine started
    bool front_was_in_level = false;
    bool backdrops_set = false;
    std::vector<giltui::FrontButton> menu_buttons; // the game menu's buttons GiltUI hid (it shows them itself)
    std::vector<giltui::FrontButton> menu_buttons_display; // sorted + MCM injected copy
    float front_btn_poll_timer = 0.0f;
    float front_btn_settle = 0.0f; // the game is still setting its buttons up: look every frame
    bool front_btn_in_level = false;
    bool front_btn_valid = false;
    float front_dlg_poll_timer = 0.0f;
    std::string front_dlg_screen;
    giltui::DialogFrameRect front_dlg_rect;
    struct DialogIntercept {
        std::string screen, path, label;
        float rel_x = 0.0f, rel_y = 0.0f, w = 0.0f, h = 0.0f;
    } dlg_intercept;
    struct PendingDlgKey {
        std::string screen;
        bool accept = false;
    } pending_dlg_key;
    float ui_scale = 1.0f;        // [HUD] ui_scale (0.70..1.30)
    float prop_glow = 0.45f;      // [HUD] prop_glow (0.00..1.00): D3D9 container/prop outline glow intensity
    float pickup_glow = 0.45f;    // [HUD] pickup_glow (0.00..1.00): D3D9 ground pickup outline glow intensity
    bool glow_containers = true;  // [HUD] glow_containers: glow for containers & grabbable props
    bool glow_pickups = true;     // [HUD] glow_pickups: glow for ground pickups
    bool prop_hl_synced = false;
    bool prop_hl_on = false;
    float prop_hl_prop_glow = -1.0f;
    float prop_hl_pickup_glow = -1.0f;
    uint32_t prop_hl_flags = 0u;
    bool hide_use_icons = true;   // [HUD] hide_use_icons: hide all vanilla bottom-center CHudUseIcon icons
    bool hide_status_notices = false; // [HUD] hide_status_notices: hide text status effect / discipline notices
    giltui::DynamicHudConfig dyn_hud{}; // [HUD] dynamic_hud + granular sub-toggles
    giltui::PickupPromptConfig pickup_cfg{}; // [HUD] pickup_info + granular sub-toggles
    int last_note_target_ent = 0;
    std::unordered_set<std::string> read_books;       // lowercase classnames of read skill books / readable items
    std::unordered_set<std::string> read_world_notes; // "<map>#<ent_idx>" of opened world notes/signs
    uint32_t read_gen = 0;
    // Per-frame caches to avoid re-cleaning tutorial text & rebuilding PickupPromptView every frame
    std::string tut_cache_bg;
    std::string tut_cache_raw_text;
    std::string tut_cache_title;
    std::string tut_cache_cleaned;
    struct PickupPromptCache {
        bool valid = false;
        int32_t pickup_active = 0;
        char pickup_class[64] = {};
        char pickup_name[128] = {};
        int32_t pickup_worth = 0;
        int32_t pickup_count = 0;
        uint32_t pickup_flags = 0;
        int32_t use_target = 0;
        int32_t use_icon = 0;
        int32_t use_hl_type = 0;
        char use_key[16] = {};
        bool has_look_target = false;
        uint32_t read_gen = 0;
        std::string map_name;
        giltui::PickupPromptView view;
    } pickup_cache;
    bool drop_forward = true;       // [Gameplay] drop_forward: dropped items land in front of the player
    float subtitle_duration = 1.0f; // [HUD] subtitle_duration (0.40..2.00): ambient/cutscene subtitle linger multiplier
    bool status_widgets = false;  // [HUD] status_widgets: experimental SkyUI-style status effect widgets
    int last_loading_image = -1;
    std::vector<int> loading_bag;
    Clock::time_point last_ui_frame{};
    bool has_last_ui_frame = false;
    int paints_without_frame = 0; // painted frames since the last game frame

    // Character creation (creation.h)
    giltui::CreationUI creation;
    bool creation_enabled = true;  // [Creation] enabled
    bool cc_session = false;       // between chargen_started and chargen_finished / cancelled
    bool cc_name_focus = false;    // the game's name field was clicked: keys type, GiltUI's shortcuts wait
    bool cc_drawing = false;       // GiltUI draws the creation screens
    std::string cc_step;           // the questionnaire's last screen (chargen_step)
    int cc_answers = 0;            // answers given in the questionnaire
    std::vector<std::string> cc_answer_buttons;  // per answer: its "CharWizBtn<n>" command name
    Clock::time_point cc_last_answer_at{};       // when BLSE_MSG_CHARGEN_ANSWER last fired
    bool cc_has_last_answer = false;
    bool cc_name_input = false;    // GiltUI's name field (a BLSE input) is up
    float cc_empty_log = 0.0f;     // throttles the "sheet not readable" log line
    std::map<std::string, int> cc_values;  // the player's dots (world poll)
    bool cc_values_known = false;
    float cc_poll_timer = 0.0f;
    std::string cc_info_want, cc_info_sent;
    bool cc_backdrops = false;
    bool cc_sheet_hidden = false;  // the sheet's own panels are hidden / moved away
    std::string cc_sheet_page, cc_base_page;  // paths of the sheet's pages (they change between runs)
    bool acc_present = false;      // Advanced Character Creation answered on acc.creation
    bool acc_open = false;         // its studio is open
    giltui::CreationView cc_view;
    giltui::CreationView::Mode cc_last_mode = giltui::CreationView::Mode::None;
    float cc_refresh = 0.0f;       // seconds until the game's panels are read again
    float cc_sheet_refresh = -1.0f;  // seconds until the sheet's page is told "refresh" (-1 none)
    struct MovedPanel { std::string screen, path; int x, y; };
    std::vector<MovedPanel> cc_moved;  // the game's panels GiltUI moved away (put back when it stops)

    bool enabled = true;
    bool menu_enabled = true;
    bool show_item_descriptions = true;
    std::string language = "auto"; // [Language] language: a file in vdata/giltui/languages
    int language_wait = 29;        // frames since the last try to read the game's files
    bool hide_vanilla_hud = true;
    int applied_hud_mask = 0;
    bool dialog_open = false;
    bool vanilla_char_handoff = false;
    float vanilla_char_handoff_timer = 0.0f;
    bool menu_blocks_active = false;
    bool blocked_inv = false;
    bool blocked_char = false;
    bool blocked_jour = false;
    bool blocked_tab = false;
    bool suppress_next_key_down = false;
    bool logged_budget_warn = false;
    bool fonts_loaded = false;
    bool fonts_verified = false;
    std::vector<std::wstring> registered_fonts;
    std::unordered_set<std::string> open_game_menus;
    std::unordered_map<std::string, std::string> item_names; // classname -> the game's printname
    std::unordered_set<std::string> seen_quests; // lowercase quest keys already active before latest event
    Clock::time_point last_frame{};
    bool has_last_frame = false;
};

constexpr const char* kTopicQuestEvt = "giltui.quest.evt";
struct QuestEventMsg {
    char title[64] = {};
    int32_t state_id = 0;
};

GiltUiState g;

std::string lower_ascii_str(const char* s) {
    std::string out;
    if (!s) return out;
    for (const char* p = s; *p; ++p) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
    }
    return out;
}

void seed_seen_quests_from_snapshot(const giltui::MenuSnapshot& snap) {
    if (snap.char_name[0]) g.barter.set_player_name(snap.char_name);
    if (snap.clan_name[0]) g.console_clan_name = snap.clan_name;
    if (snap.map_name[0]) g.console_map_name = snap.map_name;
    for (int i = 0; i < snap.quest_count; ++i) {
        if (snap.quests[i].state > 0 && snap.quests[i].title[0]) {
            g.seen_quests.insert(lower_ascii_str(snap.quests[i].title));
        }
    }
}

std::string format_popup_title(const char* background) {
    if (!background || !background[0]) return "Tutorial";
    std::string s(background);
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    const size_t dot = s.rfind('.');
    if (dot != std::string::npos) s.resize(dot);
    // Strip common prefixes like "tutorial_popup_" or "popup_"
    std::string low = lower_ascii_str(s.c_str());
    for (const char* pfx : {"tutorial_popup_", "tutorial_", "popup_", "pop_up_"}) {
        const size_t plen = std::strlen(pfx);
        if (low.rfind(pfx, 0) == 0 && s.size() > plen) {
            s = s.substr(plen);
            low = low.substr(plen);
        }
    }
    // Strip trailing digits (e.g., "blood_pool1" -> "blood_pool")
    while (!s.empty() && std::isdigit(static_cast<unsigned char>(s.back()))) s.pop_back();
    while (!s.empty() && (s.back() == '_' || s.back() == '-' || s.back() == ' ')) s.pop_back();
    if (s.empty() || lower_ascii_str(s.c_str()) == "generic" || lower_ascii_str(s.c_str()) == "blank") {
        return "Tutorial";
    }
    // Replace underscores/hyphens with spaces and Title-Case
    bool word_start = true;
    for (char& c : s) {
        if (c == '_' || c == '-') {
            c = ' ';
            word_start = true;
        } else if (word_start) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            word_start = false;
        } else {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return s;
}

void handle_screen_quest_event(const char* qt, int st_id) {
    if (!g.bridge.is_screen_active() || !qt || !qt[0] || st_id <= 0) return;
    g.menu.record_quest_stage(qt, st_id);
    g.menu.catalog().ensure_loaded();

    const giltui::QuestDef* qd = g.menu.catalog().find_quest(qt);
    const giltui::QuestStageDef* st = qd ? qd->find_stage(st_id) : nullptr;

    const std::string key = lower_ascii_str(qt);
    const bool was_seen = (g.seen_quests.count(key) != 0);
    g.seen_quests.insert(key);

    giltui::QuestBannerKind kind = giltui::QuestBannerKind::Updated;
    if (st && st->status_type == 1) {
        kind = giltui::QuestBannerKind::Completed;
    } else if (st && st->status_type == 2) {
        kind = giltui::QuestBannerKind::Failed;
    } else if (!was_seen) {
        kind = giltui::QuestBannerKind::Started;
    } else {
        kind = giltui::QuestBannerKind::Updated;
    }

    std::string display_title;
    if (qd && !qd->display_name.empty()) {
        display_title = qd->display_name;
    } else {
        char readable[64] = {};
        giltui::format_readable_name(qt, readable, sizeof(readable));
        display_title = readable[0] ? readable : qt;
    }

    std::string objective;
    if (kind == giltui::QuestBannerKind::Started || kind == giltui::QuestBannerKind::Updated) {
        objective = g.menu.catalog().short_quest_objective(qt, st_id, st ? st->description : std::string());
    }
    std::string reward_text;
    if (kind == giltui::QuestBannerKind::Completed && st) {
        const int xp = g.menu.catalog().resolve_xp_award(st->award_xp);
        const int money = st->award_money;
        if (xp > 0 && money > 0) {
            char rb[64];
            std::snprintf(rb, sizeof(rb), "+%d Experience  \xC2\xB7  $%d", xp, money);
            reward_text = rb;
        } else if (xp > 0) {
            char rb[48];
            std::snprintf(rb, sizeof(rb), "+%d Experience", xp);
            reward_text = rb;
        } else if (money > 0) {
            char rb[48];
            std::snprintf(rb, sizeof(rb), "+$%d", money);
            reward_text = rb;
        }
    }

    g.hud.push_quest_banner(kind, display_title, objective, reward_text);
}

// <mod> of <mod>\blse\plugins\giltui.dll, without a backslash at the end.
std::wstring mod_dir() {
    wchar_t dll_path[MAX_PATH] = {};
    const DWORD n = g_hmodule ? GetModuleFileNameW(g_hmodule, dll_path, MAX_PATH) : 0;
    if (n == 0 || n >= MAX_PATH) return {};
    std::wstring dir(dll_path, n);
    for (int up = 0; up < 3; ++up) {
        const size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) return {};
        dir.resize(slash);
    }
    return dir;
}

// Registers bundled OFL .ttf fonts privately for this process (FR_PRIVATE)
// so GDI CreateFontW inside BLSE's glyph atlas resolves Cinzel & Cormorant Garamond.
bool load_chinese_font() {
    const std::wstring dir = mod_dir();
    if (dir.empty()) return false;
    const std::wstring file = dir + L"\\fonts\\chinese\\GiltUIHan-Regular.ttf";
    const bool ok = AddFontResourceExW(file.c_str(), FR_PRIVATE, nullptr) > 0;
    if (ok) g.registered_fonts.push_back(file);
    if (g.host && g.host->log) g.host->log(ok ? "GiltUI fonts: Chinese font loaded" : "GiltUI fonts: fonts\\chinese\\GiltUIHan-Regular.ttf is missing; Windows' own is used");
    return ok;
}

void load_bundled_fonts() {
    if (g.fonts_loaded || !g_hmodule) return;
    g.fonts_loaded = true;

    const std::wstring dir = mod_dir();
    if (dir.empty()) return;
    giltui::lang::set_chinese_font_loader(load_chinese_font);
    std::wstring font_dir = dir + L"\\fonts\\";
    std::wstring pattern = font_dir + L"*.ttf";

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    int count = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring full = font_dir + fd.cFileName;
            if (AddFontResourceExW(full.c_str(), FR_PRIVATE, nullptr) > 0) {
                g.registered_fonts.push_back(full);
                ++count;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    if (count > 0) {
        g.hud.set_fonts(giltui::theme::kFontDisplayPrimary, giltui::theme::kFontDetailPrimary);
        g.menu.set_fonts(giltui::theme::kFontDisplayPrimary, giltui::theme::kFontDetailPrimary,
                         giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.barter.set_fonts(giltui::theme::kFontDisplayPrimary, giltui::theme::kFontDetailPrimary,
                           giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.dialog.set_fonts(giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.dialog.set_stylized_faces(giltui::theme::kFontDlgSeduction, giltui::theme::kFontDlgIntimidation,
                                    giltui::theme::kFontDlgPresence, giltui::theme::kFontDlgDominate,
                                    giltui::theme::kFontDlgMadness);
        g.front.set_fonts(giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.creation.set_fonts(giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.mcm.set_fonts(giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.layout_editor.set_fonts(giltui::theme::kFontDisplayPrimary, giltui::theme::kFontDetailPrimary,
                                  giltui::theme::kFontTextPrimary, giltui::theme::kFontCapsPrimary);
        g.console.set_fonts(giltui::theme::kFontDisplayPrimary, giltui::theme::kFontTextPrimary);
    } else {
        g.hud.set_fonts(giltui::theme::kFontDisplayFallback, giltui::theme::kFontDetailFallback);
        g.menu.set_fonts(giltui::theme::kFontDisplayFallback, giltui::theme::kFontDetailFallback);
        g.barter.set_fonts(giltui::theme::kFontDisplayFallback, giltui::theme::kFontDetailFallback);
        g.dialog.set_fonts(giltui::theme::kFontDetailFallback, giltui::theme::kFontDisplayFallback);
        g.dialog.set_stylized_faces(giltui::theme::kFontDetailFallback, giltui::theme::kFontDetailFallback,
                                    giltui::theme::kFontDetailFallback, giltui::theme::kFontDetailFallback,
                                    giltui::theme::kFontDetailFallback);
        g.front.set_fonts(giltui::theme::kFontDetailFallback, giltui::theme::kFontDisplayFallback);
        g.creation.set_fonts(giltui::theme::kFontDetailFallback, giltui::theme::kFontDisplayFallback);
        g.mcm.set_fonts(giltui::theme::kFontDetailFallback, giltui::theme::kFontDisplayFallback);
        g.layout_editor.set_fonts(giltui::theme::kFontDisplayFallback, giltui::theme::kFontDetailFallback,
                                  giltui::theme::kFontDetailFallback, giltui::theme::kFontDisplayFallback);
        g.console.set_fonts(giltui::theme::kFontDisplayFallback, giltui::theme::kFontDetailFallback);
    }

    if (g.host && g.host->log) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "GiltUI fonts: registered %d private TTF(s)", count);
        g.host->log(msg);
    }
}

void unload_bundled_fonts() {
    for (const auto& f : g.registered_fonts) {
        RemoveFontResourceExW(f.c_str(), FR_PRIVATE, nullptr);
    }
    g.registered_fonts.clear();
    g.fonts_loaded = false;
}

float step_dt() {
    auto now = Clock::now();
    if (!g.has_last_frame) {
        g.last_frame = now;
        g.has_last_frame = true;
        return 1.0f / 60.0f;
    }
    float dt = std::chrono::duration<float>(now - g.last_frame).count();
    g.last_frame = now;
    if (dt < 0.0f || dt > 0.25f) dt = 1.0f / 60.0f;
    return dt;
}

constexpr uint32_t kPropGlowLootRgb = 0xF5B356u; // warm candlelight antique gold
constexpr uint32_t kPropGlowGrabRgb = 0xEBC688u; // soft champagne ivory
constexpr uint32_t kPropGlowLockRgb = 0xB81622u; // deep blood crimson outline for locked / lockpick doors
constexpr const char* kPropGlowMaskMat = "highlights/giltui_mask";

void sync_prop_highlight() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    if (!BLSE_HOST_HAS(g.host, fx_prop_highlight) || !g.host->fx_prop_highlight) return;
    const uint32_t glow_flags = (g.glow_containers ? (BLSE_PROP_GLOW_CONTAINERS | BLSE_PROP_GLOW_DOORS) : 0u) |
                                (g.glow_pickups    ? BLSE_PROP_GLOW_PICKUPS    : 0u);
    const bool any_intensity = (g.glow_containers && g.prop_glow > 0.005f) ||
                               (g.glow_pickups && g.pickup_glow > 0.005f);
    const bool want = g.enabled && g.hide_vanilla_hud && (g.bridge.snapshot().in_level != 0) &&
                      any_intensity && glow_flags != 0u;
    if (g.prop_hl_synced && want == g.prop_hl_on &&
        (!want || (std::fabs(g.prop_glow - g.prop_hl_prop_glow) <= 0.0005f &&
                   std::fabs(g.pickup_glow - g.prop_hl_pickup_glow) <= 0.0005f &&
                   glow_flags == g.prop_hl_flags))) {
        return;
    }
    g.prop_hl_on = want;
    if (!want) {
        g.prop_hl_synced = g.host->fx_prop_highlight(g.host->context, nullptr) != 0;
        return;
    }
    g.prop_hl_prop_glow = g.prop_glow;
    g.prop_hl_pickup_glow = g.pickup_glow;
    g.prop_hl_flags = glow_flags;
    BLSE_PropHighlight opt = {};
    opt.struct_size = sizeof(opt);
    opt.intensity = g.prop_glow;
    opt.loot_rgb = kPropGlowLootRgb;
    opt.grab_rgb = kPropGlowGrabRgb;
    opt.material = kPropGlowMaskMat;
    opt.flags = glow_flags;
    opt.pickup_intensity = g.pickup_glow;
    opt.lock_rgb = kPropGlowLockRgb;
    g.prop_hl_synced = g.host->fx_prop_highlight(g.host->context, &opt) != 0;
}

void apply_vanilla_hud_parts(int want_mask) {
    sync_prop_highlight();
    if (!g.host || !BLSE_HOST_HAS(g.host, hide_game_hud_parts) || !g.host->hide_game_hud_parts) return;
    if (!g.bridge.is_screen_active()) return;
    if (want_mask == g.applied_hud_mask) return;
    if (g.host->hide_game_hud_parts(g.host->context, want_mask)) {
        g.applied_hud_mask = want_mask;
    }
}

// The blocks stay on between levels: BLSE applies them while a level loads too. Set only once the level ran,
// a key pressed during or right after the loading screen still opened the game's own screen.
void sync_menu_blocks() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    if (!BLSE_HOST_HAS(g.host, menu_block) || !g.host->menu_block) return;
    const bool active = g.enabled && g.menu_enabled;
    const bool talking = g.dialog_open || g.dialog_live;
    const bool want_inv  = active && !talking;
    const bool want_char = active && !g.vanilla_char_handoff;
    const bool want_jour = active;
    const bool want_tab  = active && !talking;
    if (want_inv != g.blocked_inv) {
        g.host->menu_block(g.host->context, "inventory", want_inv ? 1 : 0);
        g.blocked_inv = want_inv;
    }
    if (want_char != g.blocked_char) {
        g.host->menu_block(g.host->context, "character", want_char ? 1 : 0);
        g.blocked_char = want_char;
    }
    if (want_jour != g.blocked_jour) {
        g.host->menu_block(g.host->context, "journal", want_jour ? 1 : 0);
        g.blocked_jour = want_jour;
    }
    if (want_tab != g.blocked_tab && BLSE_HOST_HAS(g.host, block_key) && g.host->block_key) {
        // Refused until the engine is ready: asked again at the next frame then.
        if (g.host->block_key(g.host->context, "TAB", want_tab ? 1 : 0)) g.blocked_tab = want_tab;
    }
    g.menu_blocks_active = active;
}

// The game stops all sounds but the menus' own while the Esc menu is open; the music goes on under GiltUI's.
void sync_pause_music() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    if (!BLSE_HOST_HAS(g.host, music_while_paused) || !g.host->music_while_paused) return;
    g.host->music_while_paused(g.host->context, g.enabled && g.front_enabled ? 1 : 0);
}

void populate_world_quest_titles() {
    giltui::MenuCatalog tmp;
    tmp.init(g.host);
    tmp.ensure_loaded();
    std::vector<std::string> titles;
    titles.reserve(tmp.quests().size());
    for (const auto& q : tmp.quests()) titles.push_back(q.title);
    g.menu_world.set_known_quest_titles(titles);
}

void dispatch_menu_request(const giltui::MenuRequestMsg& req) {
    if (!g.host) return;
    if (static_cast<giltui::MenuOp>(req.op) == giltui::MenuOp::Use && req.classname[0]) {
        if (g.read_books.insert(lower_ascii_str(req.classname)).second) ++g.read_gen;
    }
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_request(req, *g.snap_buf);
        if (g.bridge.is_screen_active() && static_cast<giltui::MenuOp>(req.op) != giltui::MenuOp::SetFreeze) {
            g.menu.apply_snapshot(*g.snap_buf);
            seed_seen_quests_from_snapshot(*g.snap_buf);
        }
    } else if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
               BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
        g.host->split_send(g.host->context, giltui::kTopicMenuReq, &req, sizeof(req));
    }
}

void on_deferred_menu_snapshot(const giltui::MenuSnapshot& snap) {
    if (g.bridge.is_screen_active()) {
        g.menu.apply_snapshot(snap);
        seed_seen_quests_from_snapshot(snap);
    } else {
        g.menu_world.send_snapshot(snap);
    }
}

void open_vanilla_character_handoff() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    g.vanilla_char_handoff = true;
    g.vanilla_char_handoff_timer = 2.0f;
    sync_menu_blocks();
    if (BLSE_HOST_HAS(g.host, console_command) && g.host->console_command) {
        g.host->console_command(g.host->context, "togglechareditor");
    } else if (BLSE_HOST_HAS(g.host, press_key) && g.host->press_key) {
        g.host->press_key(g.host->context, "c", BLSE_KEY_TAP);
    }
}

const std::string& item_name(const char* classname) {
    static char last_cls[96] = {};
    static const std::string* last_val = nullptr;
    if (last_val && classname && std::strcmp(last_cls, classname) == 0) {
        return *last_val;
    }
    auto it = g.item_names.find(classname);
    if (it != g.item_names.end()) {
        if (classname) {
            std::strncpy(last_cls, classname, sizeof(last_cls) - 1);
            last_cls[sizeof(last_cls) - 1] = '\0';
            last_val = &it->second;
        }
        return it->second;
    }
    char name[128] = {};
    if (g.host && BLSE_HOST_HAS(g.host, item_info) && g.host->item_info) {
        BLSE_ItemInfo info{};
        info.struct_size = sizeof(info);
        if (g.host->item_info(g.host->context, classname, &info) && info.name[0] && info.name[0] != '#')
            std::snprintf(name, sizeof(name), "%s", info.name);
    }
    if (!name[0]) giltui::format_readable_name(classname, name, sizeof(name));
    const std::string& res = g.item_names.emplace(classname, name).first->second;
    if (classname) {
        std::strncpy(last_cls, classname, sizeof(last_cls) - 1);
        last_cls[sizeof(last_cls) - 1] = '\0';
        last_val = &res;
    }
    return res;
}

// Discipline durations (stats.txt), loaded once in the window process.
const giltui::DisciplineDurations& discipline_durations() {
    static giltui::DisciplineDurations table;
    static bool loaded = false;
    if (loaded || !g.host || !BLSE_HOST_HAS(g.host, read_file) || !g.host->read_file) return table;
    loaded = true;
    std::vector<char> buf(4u * 1024u * 1024u);
    size_t size = 0;
    if (g.host->read_file(g.host->context, "vdata/system/stats.txt", buf.data(), buf.size() - 1, &size)) {
        buf[(std::min)(size, buf.size() - 1)] = '\0';
        giltui::parse_discipline_durations(buf.data(), table);
    }
    if (g.host->log) {
        char line[96];
        std::snprintf(line, sizeof(line), "GiltUI: %u Discipline duration(s) read from stats.txt",
                      static_cast<unsigned>(table.size()));
        g.host->log(line);
    }
    return table;
}

// The ring around the medallion: the active Discipline's real duration from stats.txt, timed from when
// it became active (or its level changed).
void time_active_discipline(giltui::HudSnapshot& snap) {
    static std::string name;
    static int level = 0;
    static Clock::time_point start{};
    if (!snap.active_disc[0] || snap.active_disc_level <= 0) { name.clear(); level = 0; return; }
    const auto now = Clock::now();
    if (name != snap.active_disc || level != snap.active_disc_level) {
        name = snap.active_disc;
        level = snap.active_disc_level;
        start = now;
    }
    const auto& table = discipline_durations();
    auto it = table.find(name);
    if (it == table.end() || level < 1 || level > 5) return;
    float duration = it->second[static_cast<size_t>(level)];
    if (duration <= 0.0f) duration = it->second[1];
    if (duration <= 0.0f) return;
    const float elapsed = std::chrono::duration<float>(now - start).count();
    snap.disc_duration = duration;
    snap.disc_remaining = (std::max)(0.0f, duration - elapsed);
}

// The game's weapon selection list, the weapon in hand and the selected Discipline, read from BLSE each
// frame (window process: in the split it knows these directly, without the world's Python).
void read_selection_state(giltui::HudSnapshot& snap) {
    time_active_discipline(snap);
    giltui::WeaponListView view;
    if (BLSE_HOST_HAS(g.host, weapon_selection) && g.host->weapon_selection) {
        BLSE_WeaponSelection ws{};
        ws.struct_size = sizeof(ws);
        const bool ok = g.host->weapon_selection(g.host->context, &ws) != 0;
        if (ok) {
            // The weapon in hand and its ammunition, as the game's own HUD shows them
            std::snprintf(snap.weapon_class, sizeof(snap.weapon_class), "%s", ws.active);
            if (ws.active[0]) std::snprintf(snap.weapon_name, sizeof(snap.weapon_name), "%s", item_name(ws.active).c_str());
            else snap.weapon_name[0] = '\0';
            snap.is_melee = ws.clip < 0 ? 1 : 0;
            snap.ammo_clip = ws.clip;
            snap.ammo_reserve = ws.reserve;
            snap.ammo_mag_size = ws.clip_size > 0 ? ws.clip_size : 0;
        }
        if (ok && ws.open && ws.category >= 1 && ws.category <= 6) {
            view.open = 1;
            view.category = ws.category;
            view.count = (std::min)(ws.item_count, 8);
            view.highlighted = ws.highlighted;
            for (int i = 0; i < view.count; ++i) {
                std::snprintf(view.classes[i], sizeof(view.classes[i]), "%s", ws.items[i]);
                std::snprintf(view.names[i], sizeof(view.names[i]), "%s", item_name(ws.items[i]).c_str());
            }
        }
    }
    g.hud.set_weapon_list(view);

    if (BLSE_HOST_HAS(g.host, selected_discipline) && g.host->selected_discipline) {
        char name[64] = {};
        int level = 0;
        if (g.host->selected_discipline(g.host->context, name, sizeof(name), &level)) {
            std::snprintf(snap.selected_disc, sizeof(snap.selected_disc), "%s", name);
            snap.selected_disc_level = level;
        }
    }
}

// The texts in the player's language. Early on the game's files can't be read yet: tried again later.
void load_language() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    if (giltui::lang::load(g.host, g.language)) g.menu.catalog().refresh_texts();
}
void load_language_once() {
    if (giltui::lang::ready() || ++g.language_wait < 30) return;
    g.language_wait = 0;
    load_language();
}

void load_settings() {
    if (!g.host || !BLSE_HOST_HAS(g.host, ini_get) || !g.host->ini_get) return;
    char buf[32] = {};
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "enabled", buf, sizeof(buf), nullptr)) {
        g.enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "enabled", "1");
    }

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "hide_vanilla_hud", buf, sizeof(buf), nullptr)) {
        g.hide_vanilla_hud = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "hide_vanilla_hud", "1");
    }

    auto load_hud_bool = [&](const char* key, bool& dst, bool def_val) {
        if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", key, buf, sizeof(buf), nullptr)) {
            dst = (std::strcmp(buf, "0") != 0);
        } else {
            dst = def_val;
            if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
                g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", key, def_val ? "1" : "0");
            }
        }
    };
    load_hud_bool("dynamic_hud",            g.dyn_hud.enabled,        false);
    load_hud_bool("dynamic_hide_bars",      g.dyn_hud.hide_bars,      true);
    load_hud_bool("dynamic_hide_combat",    g.dyn_hud.hide_combat,    true);
    load_hud_bool("dynamic_hide_crosshair", g.dyn_hud.hide_crosshair, true);
    load_hud_bool("dynamic_xh_interact",    g.dyn_hud.xh_interact,    true);
    load_hud_bool("dynamic_xh_npc",         g.dyn_hud.xh_npc,         true);
    load_hud_bool("dynamic_xh_stealth",     g.dyn_hud.xh_stealth,     true);
    g.hud.set_dynamic_hud_config(g.dyn_hud);
    bool xh_on = true, xh_third = false;
    load_hud_bool("crosshair",              xh_on,                    true);
    load_hud_bool("crosshair_third_person", xh_third,                 false);
    g.hud.set_crosshair_config(xh_on, xh_third);

    load_hud_bool("pickup_info",            g.pickup_cfg.enabled,       true);
    load_hud_bool("pickup_show_interact",   g.pickup_cfg.show_interact, false);
    load_hud_bool("pickup_show_grab",       g.pickup_cfg.show_grab,     false);
    load_hud_bool("pickup_show_action",     g.pickup_cfg.show_action,   true);
    load_hud_bool("pickup_show_rule",       g.pickup_cfg.show_rule,     true);
    load_hud_bool("pickup_show_value",      g.pickup_cfg.show_value,    true);
    load_hud_bool("pickup_show_stats",      g.pickup_cfg.show_stats,    true);
    load_hud_bool("pickup_show_category",   g.pickup_cfg.show_category, true);
    load_hud_bool("pickup_show_status",     g.pickup_cfg.show_status,   true);
    g.hud.set_pickup_prompt_config(g.pickup_cfg);

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "ui_scale", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        if (parsed >= 0.50f && parsed <= 2.00f) {
            g.ui_scale = std::clamp(parsed, 0.70f, 1.30f);
        } else {
            g.ui_scale = 1.0f;
        }
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "ui_scale", "1.00");
    }

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "prop_glow", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        g.prop_glow = (parsed >= 0.0f && parsed <= 1.0f) ? parsed : 0.45f;
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "prop_glow", "0.45");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "pickup_glow", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        g.pickup_glow = (parsed >= 0.0f && parsed <= 1.0f) ? parsed : 0.45f;
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "pickup_glow", "0.45");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "glow_containers", buf, sizeof(buf), nullptr)) {
        g.glow_containers = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "glow_containers", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "glow_pickups", buf, sizeof(buf), nullptr)) {
        g.glow_pickups = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "glow_pickups", "1");
    }
    sync_prop_highlight();

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "hide_use_icons", buf, sizeof(buf), nullptr)) {
        g.hide_use_icons = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "hide_use_icons", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "subtitle_duration", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        g.subtitle_duration = (parsed >= 0.40f && parsed <= 2.00f) ? parsed : 1.0f;
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "subtitle_duration", "1.00");
    }
    g.hud.set_subtitle_duration(g.subtitle_duration);
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "hide_status_notices", buf, sizeof(buf), nullptr)) {
        g.hide_status_notices = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "hide_status_notices", "0");
    }
    g.hud.set_hide_status_notices(g.hide_status_notices);
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "HUD", "status_widgets", buf, sizeof(buf), nullptr)) {
        g.status_widgets = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "HUD", "status_widgets", "0");
    }
    g.hud.set_status_widgets_enabled(g.status_widgets);

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Menu", "enabled", buf, sizeof(buf), nullptr)) {
        g.menu_enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Menu", "enabled", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Menu", "show_item_descriptions", buf, sizeof(buf), nullptr)) {
        g.show_item_descriptions = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Menu", "show_item_descriptions", "1");
    }
    g.menu.set_show_item_descriptions(g.show_item_descriptions);
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Gameplay", "drop_forward", buf, sizeof(buf), nullptr)) {
        g.drop_forward = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Gameplay", "drop_forward", "1");
    }
    bool bob = false;
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Gameplay", "head_bob", buf, sizeof(buf), nullptr)) {
        bob = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Gameplay", "head_bob", "0");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Gameplay", "head_bob_strength", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        g.head_bob_strength = (parsed >= 0.0f && parsed <= 3.0f) ? parsed : 1.0f;
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Gameplay", "head_bob_strength", "1.00");
    }
    g.head_bob_on = bob;
    bool tab_closes = false;
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Menu", "tab_closes_menus", buf, sizeof(buf), nullptr)) {
        tab_closes = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Menu", "tab_closes_menus", "0");
    }
    g.menu.set_tab_closes_menus(tab_closes);
    bool stained_glass = false;
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Menu", "stained_glass_sheet", buf, sizeof(buf), nullptr)) {
        stained_glass = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Menu", "stained_glass_sheet", "0");
    }
    if (stained_glass && !(BLSE_HOST_HAS(g.host, hud_text_arc) && g.host->hud_text_arc)) { // before BLSE 0.8.1
        if (!g.stained_glass_refused && g.host->log) g.host->log("GiltUI: the stained-glass character sheet needs BLSE 0.8.1; the plain one is shown");
        g.stained_glass_refused = true;
        stained_glass = false;
    }
    if (stained_glass && !g.stained_glass) g.pictures_prepared = false; // load its pictures ahead of its first use
    g.stained_glass = stained_glass;
    g.menu.set_rose_sheet(stained_glass);
    g.barter.set_show_item_descriptions(g.show_item_descriptions);

    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Dialogue", "enabled", buf, sizeof(buf), nullptr)) {
        g.dialog_enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Dialogue", "enabled", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "FrontEnd", "enabled", buf, sizeof(buf), nullptr)) {
        g.front_enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "FrontEnd", "enabled", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "FrontEnd", "pause_blur", buf, sizeof(buf), nullptr)) {
        g.pause_blur = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "FrontEnd", "pause_blur", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "FrontEnd", "blur_strength", buf, sizeof(buf), nullptr)) {
        const float parsed = static_cast<float>(std::atof(buf));
        g.blur_strength = (parsed >= 0.0f && parsed <= 1.0f) ? parsed : 0.35f;
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "FrontEnd", "blur_strength", "0.35");
    }
    g.menu.set_blur_strength(g.blur_strength);
    g.barter.set_blur_strength(g.blur_strength);
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Creation", "enabled", buf, sizeof(buf), nullptr)) {
        g.creation_enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Creation", "enabled", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Dialogue", "mouse", buf, sizeof(buf), nullptr)) {
        g.dialog_mouse = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Dialogue", "mouse", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Dialogue", "stylized_fonts", buf, sizeof(buf), nullptr)) {
        g.dialog_stylized_fonts = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Dialogue", "stylized_fonts", "0");
    }
    g.dialog.set_stylized_fonts(g.dialog_stylized_fonts);
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Console", "enabled", buf, sizeof(buf), nullptr)) {
        g.console_enabled = (std::strcmp(buf, "0") != 0);
    } else if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "Console", "enabled", "1");
    }
    if (g.host->ini_get(g.host->context, GILTUI_NAME, "Language", "language", buf, sizeof(buf), nullptr)) {
        g.language = buf;
    } else {
        g.language = "auto";
        if (g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set)
            g.host->ini_set(g.host->context, GILTUI_NAME, "Language", "language", "auto");
    }
    load_language();
    g.layout_cfg.load_from_host_ini(g.host, GILTUI_NAME);
    sync_pause_music();
}

// With time nearly stopped the level's animated lights flicker. As behind the other menus, BLSE keeps drawing
// the first frame: the blur overlay does that, here with an alpha too small to see (1/255), so nothing is blurred.
void sync_console_still(bool want) {
    if (want == g.console_still_on || !g.host || !BLSE_HOST_HAS(g.host, screen_effect) || !g.host->screen_effect) return;
    g.console_still_on = want;
    if (want) g.host->screen_effect(g.host->context, "giltui_console_still", "giltui/menu_blur", 0.004f, 0.0005f, 0.0f, 0xFFFFFFu, BLSE_FX_FRAME_FULL, 50);
    else g.host->screen_effect(g.host->context, "giltui_console_still", nullptr, 0.0f, 0.0f, 0.0f, 0, 0, 0);
}

// Once per frame. After a command the picture is taken again (at once, and when the world process has
// surely answered), so that its effect can be seen with the console open.
void tick_console_still(float dt) {
    if (!g.console_paused_world || g.pause_blur_fx_on || g.menu.is_open() || g.barter.is_modal() || g.front_drawing) {
        g.console_still_skip = 0;
        g.console_still_retake[0] = g.console_still_retake[1] = -1.0f;
        sync_console_still(false);
        return;
    }
    for (float& t : g.console_still_retake) {
        if (t < 0.0f) continue;
        t -= dt;
        if (t < 0.0f) g.console_still_skip = 2;
    }
    sync_console_still(g.console_still_skip == 0);
    if (g.console_still_skip > 0) --g.console_still_skip;
}

void sync_console_pause_and_cursor(bool open) {
    if (!g.host || !g.bridge.is_screen_active()) return;
    const bool in_level = (g.bridge.snapshot().in_level != 0);
    if (open) {
        const bool other_cursor = g.menu.is_open() || g.barter.is_modal() || g.front_drawing || g.cc_drawing || g.dialog_cursor_on;
        if (in_level && !other_cursor && !g.console_cursor_on &&
            BLSE_HOST_HAS(g.host, hud_cursor) && g.host->hud_cursor) {
            if (g.host->hud_cursor(g.host->context, 1)) g.console_cursor_on = true;
        }
        const bool other_paused = g.menu.is_open() || g.barter.is_modal() || g.front_drawing || g.cc_drawing;
        if (in_level && !other_paused && !g.console_paused_world) {
            if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
                BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
                giltui::MenuRequestMsg req{};
                req.op = static_cast<int32_t>(giltui::MenuOp::SetFreeze);
                req.count = 1;
                g.host->split_send(g.host->context, giltui::kTopicMenuReq, &req, sizeof(req));
                g.console_paused_world = true;
            } else if (BLSE_HOST_HAS(g.host, time_scale) && g.host->time_scale) {
                g.host->time_scale(g.host->context, 0.001f);
                g.console_paused_world = true;
            }
        }
    } else {
        if (g.console_cursor_on) {
            g.console_cursor_on = false;
            const bool keep_cursor = g.menu.is_open() || g.barter.is_modal() || g.dialog_cursor_on;
            if (!keep_cursor && BLSE_HOST_HAS(g.host, hud_cursor) && g.host->hud_cursor) {
                g.host->hud_cursor(g.host->context, 0);
            }
        }
        sync_console_still(false);
        if (g.console_paused_world) {
            g.console_paused_world = false;
            const bool keep_paused = g.menu.is_open() || g.barter.is_modal();
            if (!keep_paused) {
                if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
                    BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
                    giltui::MenuRequestMsg req{};
                    req.op = static_cast<int32_t>(giltui::MenuOp::SetFreeze);
                    req.count = 0;
                    g.host->split_send(g.host->context, giltui::kTopicMenuReq, &req, sizeof(req));
                } else if (BLSE_HOST_HAS(g.host, time_scale) && g.host->time_scale) {
                    g.host->time_scale(g.host->context, 1.0f);
                }
            }
        }
    }
}

void sync_console_overhaul() {
    if (!g.host || !g.bridge.is_screen_active() || !g.host->publish) return;
    const bool want = g.enabled && g.console_enabled;
    const char flag = want ? '1' : '0';
    g.host->publish(g.host->context, "console_ui.overhaul", &flag, 1);
    if (!want) {
        if (g.console.is_open()) g.console.close();
        sync_console_pause_and_cursor(false);
    } else if (!g.console_synced) {
        g.console_synced = true;
        g.host->publish(g.host->context, "console_ui.sync", nullptr, 0);
    }
}

giltui::ConsoleContextInfo build_console_context() {
    giltui::ConsoleContextInfo ci;
    const giltui::HudSnapshot& snap = g.bridge.snapshot();
    ci.in_level     = (snap.in_level != 0);
    ci.map_name     = g.console_map_name;
    ci.target_name  = snap.look_target;
    ci.target_class = g.console_target_class;
    ci.clan_name    = g.console_clan_name;
    ci.health       = snap.health;
    ci.max_health   = snap.max_health;
    ci.blood        = snap.blood;
    ci.max_blood    = snap.max_blood;
    ci.humanity     = snap.humanity;
    ci.masquerade   = snap.masquerade_violations;
    ci.xp           = snap.xp;
    ci.money        = snap.money;
    return ci;
}

void BLSE_CALL on_console_toggle(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !g.enabled || !g.console_enabled) return;
    std::string act;
    if (payload && size > 0) act.assign(static_cast<const char*>(payload), strnlen(static_cast<const char*>(payload), size));
    if (act == "open") g.console.open();
    else if (act == "close") g.console.close();
    else g.console.toggle();
}

void BLSE_CALL on_console_line(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !payload || size < 1) return;
    const char* p = static_cast<const char*>(payload);
    const char sev = p[0];
    std::string txt = (size > 1) ? std::string(p + 1, size - 1) : std::string();
    g.console.push_line(sev, txt);
}

void BLSE_CALL on_console_clear(const char*, const void*, size_t, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.console.clear_lines();
}

void BLSE_CALL on_console_key(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !g.console.is_open()) return;
    char key[64] = {}, flags[16] = {};
    giltui::parse_nul_field(payload, size, 0, key, sizeof(key));
    giltui::parse_nul_field(payload, size, 1, flags, sizeof(flags));
    const bool ctrl = std::strchr(flags, 'C') != nullptr;
    const bool shift = std::strchr(flags, 'S') != nullptr;
    const bool repeat = std::strchr(flags, 'R') != nullptr;
    g.console.on_key(key, ctrl, shift, repeat);
}

void BLSE_CALL on_console_char(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !g.console.is_open() || !payload || size == 0) return;
    g.console.on_char(static_cast<const char*>(payload), size);
}

void BLSE_CALL on_console_complete_res(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    std::vector<giltui::ConsoleSuggestion> items;
    if (payload && size > 0) {
        const char* p = static_cast<const char*>(payload);
        const char* end = p + size;
        while (p < end) {
            const char* z1 = static_cast<const char*>(std::memchr(p, '\0', static_cast<size_t>(end - p)));
            if (!z1) break;
            std::string name(p, static_cast<size_t>(z1 - p));
            p = z1 + 1;
            const char* z2 = (p < end) ? static_cast<const char*>(std::memchr(p, '\0', static_cast<size_t>(end - p))) : nullptr;
            if (!z2) break;
            const bool is_cvar = (z2 > p && p[0] == '1');
            p = z2 + 1;
            const char* z3 = (p < end) ? static_cast<const char*>(std::memchr(p, '\0', static_cast<size_t>(end - p))) : nullptr;
            if (!z3) break;
            std::string detail(p, static_cast<size_t>(z3 - p));
            p = z3 + 1;
            if (!name.empty()) items.push_back({std::move(name), is_cvar, std::move(detail)});
        }
    }
    g.console.set_completions(std::move(items));
}

// GiltUI draws the dialogue box itself (BLSE 0.8 dialog_state).
bool own_dialog_box() {
    return g.enabled && g.dialog_enabled && g.host && BLSE_HOST_HAS(g.host, dialog_state) && g.host->dialog_state &&
           g.host->dialog_pick;
}

giltui::UiViewport current_viewport() {
    giltui::UiViewport vp;
    if (g.host && BLSE_HOST_HAS(g.host, screen_size) && g.host->screen_size) {
        int sw = 0, sh = 0;
        if (g.host->screen_size(g.host->context, &sw, &sh)) vp.update(sw, sh);
    }
    vp.ui_scale = g.ui_scale;
    return vp;
}

bool is_cutscene_suppressed() {
    return !g.hud.demo_mode() && g.host && BLSE_HOST_HAS(g.host, game_hud_suppressed) &&
           g.host->game_hud_suppressed && g.host->game_hud_suppressed(g.host->context) != 0;
}

int current_menu_input_flags() {
    if (!g.host || !BLSE_HOST_HAS(g.host, menu_input_flags) || !g.host->menu_input_flags) return 0;
    return g.host->menu_input_flags(g.host->context);
}

int desired_hud_parts_mask() {
    if (!g.enabled || !g.hide_vanilla_hud || g.bridge.snapshot().in_level == 0) return 0;
    const int dialog_part = own_dialog_box() ? BLSE_HUD_PART_DIALOG : 0;
    const int sub_part = (g.host && BLSE_HOST_HAS(g.host, subtitle_state) && g.host->subtitle_state) ? BLSE_HUD_PART_SUBTITLES : 0;
    const int popup_part = (g.host && BLSE_HOST_HAS(g.host, sign_state) && g.host->sign_state) ? BLSE_HUD_PART_POPUP : 0;
    const int quest_part = BLSE_HUD_PART_QUEST_NOTICE;
    const int barter_part = (g.menu_enabled && g.host && BLSE_HOST_HAS(g.host, barter_state) && g.host->barter_state)
        ? (BLSE_HUD_PART_BARTER | BLSE_HUD_PART_MONEY | BLSE_HUD_PART_USE_LOOT) : 0;
    const int use_icon_part = g.hide_use_icons
        ? (BLSE_HUD_PART_USE_ICON | BLSE_HUD_PART_USE_TALK | BLSE_HUD_PART_USE_GRAB)
        : (BLSE_HUD_PART_USE_TALK | BLSE_HUD_PART_USE_GRAB);
    const int status_part = g.hide_status_notices ? BLSE_HUD_PART_STATUS_EFFECTS : 0;
    const int prog_part = (g.host && BLSE_HOST_HAS(g.host, hud_live_state) && g.host->hud_live_state)
        ? BLSE_HUD_PART_PROGRESS : 0;
    if (g.menu.is_open()) return g.menu.hud_parts_mask_while_open() | dialog_part | sub_part | popup_part | quest_part | barter_part | use_icon_part | status_part | prog_part;
    const bool own_list = g.host && BLSE_HOST_HAS(g.host, weapon_selection) && g.host->weapon_selection;
    return kGiltUiHudPartsMask | (own_list ? kGiltUiWeaponListPart : 0) | dialog_part | sub_part | popup_part | quest_part | barter_part | use_icon_part | status_part | prog_part;
}

// --- The dialogue box: the game's state each frame, or the sample conversation (giltui_dialog_demo).
void demo_dialog_view(giltui::DialogView& v, float dt) {
    v.active = true;
    v.malkavian = false;
    if (g.dialog_demo_stage == 1) { // picked: the NPC answers after a moment
        g.dialog_demo_timer += dt;
        v.picked_shown = true;
        v.picked = g.dialog_demo_pick;
        if (g.dialog_demo_timer > 0.9f) { g.dialog_demo_stage = 2; g.dialog_demo_timer = 0.0f; }
    }
    if (g.dialog_demo_stage == 0 || g.dialog_demo_stage == 1) {
        v.npc_text = "You've got a lot of nerve showing your face in here, fledgling. Half the Kindred in "
                     "Santa Monica already know what you did to the Sheriff's ghoul. Talk fast.";
        v.reply_count = 4;
        v.replies[0] = "I don't know what you're talking about.";
        v.replies[1] = "Relax. If I wanted trouble, you'd already be ash. Let's talk business instead.";
        v.reply_kind[1] = BLSE_DIALOG_REPLY_PERSUASION; v.reply_level[1] = 3;
        v.replies[2] = "You will tell me everything you know.";
        v.reply_kind[2] = BLSE_DIALOG_REPLY_DOMINATE; v.reply_level[2] = 2;
        v.replies[3] = "....";
        if (g.dialog_demo_stage == 1 && v.picked >= 0) v.picked_text = v.replies[v.picked];
        v.replies_shown = g.dialog_demo_stage == 0;
    } else {
        v.npc_text = "Business. Right. Fine. There's a warehouse on the pier the Anarchs won't go near. "
                     "Find out why, and maybe I forget I ever saw you.";
        v.reply_count = 3;
        v.replies[0] = "What's in it for me?";
        v.replies[1] = "Maybe you'd rather forget it right now.";
        v.reply_kind[1] = BLSE_DIALOG_REPLY_INTIMIDATION; v.reply_level[1] = 2;
        v.replies[2] = "I'll look into it. [Leave]";
        v.replies_shown = true;
    }
}

bool read_dialog_view(giltui::DialogView& v, float dt) {
    if (g.dialog_demo) { demo_dialog_view(v, dt); return true; }
    if (!own_dialog_box()) return false;
    BLSE_DialogState& st = *g.dialog_state; // BLSE clears it
    st.struct_size = sizeof(st);
    if (!g.host->dialog_state(g.host->context, &st)) return false;
    v = giltui::dialog_view_from(st);
    return true;
}

void sync_dialog_cursor(bool want) {
    // The layout editor needs the cursor whatever the dialogue's mouse setting is.
    want = want && (g.dialog_mouse || g.layout_editor.is_open()) && !g.menu.is_open();
    if (want == g.dialog_cursor_on || !g.host || !BLSE_HOST_HAS(g.host, hud_cursor) || !g.host->hud_cursor) return;
    if (!want && g.console.is_open()) {
        // Transfer cursor ownership to the open console instead of disabling cursor mode underneath it.
        g.dialog_cursor_on = false;
        g.console_cursor_on = true;
        return;
    }
    if (g.host->hud_cursor(g.host->context, want ? 1 : 0) || !want) g.dialog_cursor_on = want;
}

void pick_dialog_reply(int index) {
    if (g.dialog_demo) {
        if (g.dialog_demo_stage == 0 && index >= 0 && index < 4) {
            g.dialog_demo_stage = 1; g.dialog_demo_pick = index; g.dialog_demo_timer = 0.0f;
        } else if (g.dialog_demo_stage == 1 && index == -2) {
            g.dialog_demo_stage = 2; g.dialog_demo_timer = 0.0f;
        } else if (g.dialog_demo_stage == 2 && index >= 0) {
            g.dialog_demo_stage = 0;
        }
        return;
    }
    if (g.host && BLSE_HOST_HAS(g.host, dialog_pick) && g.host->dialog_pick) g.host->dialog_pick(g.host->context, index);
}

void refresh_open_menus_from_host() {
    if (!g.host || !BLSE_HOST_HAS(g.host, open_menus) || !g.host->open_menus) return;
    if (!g.bridge.is_screen_active()) return;
    char buf[512] = {};
    size_t len = 0;
    g.open_game_menus.clear();
    if (!g.host->open_menus(g.host->context, buf, sizeof(buf), &len) || !buf[0]) return;
    const char* p = buf;
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        std::string name = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        if (!name.empty() && name != "console" && name != "loading") {
            g.open_game_menus.insert(std::move(name));
        }
        if (!nl) break;
        p = nl + 1;
    }
}

void verify_fonts_once();

// ---- Main menu, Esc menu, loading screen
constexpr const char* kMenuPicture = "materials/giltui/frontend/menu.jpg";
constexpr const char* kLoadingPictures[] = {
    "materials/giltui/frontend/loading_1.jpg",
    "materials/giltui/frontend/loading_2.jpg",
    "materials/giltui/frontend/loading_3.jpg",
    "materials/giltui/frontend/loading_4.jpg",
    "materials/giltui/frontend/loading_5.jpg",
    "materials/giltui/frontend/loading_6.jpg",
    "materials/giltui/frontend/loading_7.jpg",
    "materials/giltui/frontend/loading_8.jpg",
};

bool front_available() {
    return g.host && g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, loading_progress) && g.host->menu_backdrop &&
           g.host->menu_panels && g.host->menu_set_visible && g.host->menu_press && g.host->open_menus;
}
bool front_on() { return g.enabled && g.front_enabled && front_available(); }

void pick_loading_picture() {
    if (!front_on()) return;
    const int n = static_cast<int>(sizeof(kLoadingPictures) / sizeof(kLoadingPictures[0]));
    if (g.loading_bag.empty()) {
        g.loading_bag.resize(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) g.loading_bag[static_cast<size_t>(i)] = i;
        uint32_t seed = static_cast<uint32_t>(GetTickCount()) ^
                        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g.loading_bag));
        for (int i = n - 1; i > 0; --i) {
            seed = seed * 1664525u + 1013904223u;
            const int j = static_cast<int>((seed >> 8) % static_cast<uint32_t>(i + 1));
            std::swap(g.loading_bag[static_cast<size_t>(i)], g.loading_bag[static_cast<size_t>(j)]);
        }
        // Avoid repeating the previous screen back-to-back across bag boundaries.
        if (n > 1 && g.loading_bag.back() == g.last_loading_image) {
            std::swap(g.loading_bag.back(), g.loading_bag.front());
        }
    }
    const int pick = g.loading_bag.back();
    g.loading_bag.pop_back();
    g.last_loading_image = pick;
    g.host->menu_backdrop(g.host->context, "loading", kLoadingPictures[pick]);
}

constexpr const char* kTopicTrReq = "giltui.tr.req";
constexpr const char* kTopicTrGo = "giltui.tr.go";
constexpr const char* kTopicMcmChanged = "mcm.changed";
constexpr const char* kTopicMcmRegister = "mcm.register";
constexpr const char* kTopicMcmSyncChg = "giltui.mcm.chg";
constexpr const char* kTopicMcmSyncCmd = "giltui.mcm.cmd";
constexpr const char* kTopicMcmSyncPy = "giltui.mcm.py";
constexpr const char* kTopicMcmSyncReg = "giltui.mcm.reg";

void sync_pause_blur_fx(bool want);
void sync_transition_defer(bool want);
void set_front_backdrops(bool on);
void release_menu_buttons();
void release_dialog_intercept();
void cc_leave();
void cc_focus_name(bool on);

std::wstring detect_loader_dir() {
    if (!g_hmodule) return {};
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(g_hmodule, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::wstring dir(path, n);
    // Walk up from ...\Bin\loader\blse\mods\giltui\blse\plugins\giltui.dll to ...\Bin\loader
    for (int i = 0; i < 8; ++i) {
        const size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) break;
        const std::wstring leaf = dir.substr(slash + 1);
        dir.resize(slash);
        if (_wcsicmp(leaf.c_str(), L"blse") == 0) {
            // Confirm this is the root loader\blse folder rather than <mod>\blse.
            const bool has_mods = GetFileAttributesW((dir + L"\\blse\\mods").c_str()) != INVALID_FILE_ATTRIBUTES;
            const bool has_log = GetFileAttributesW((dir + L"\\blse\\blse.log").c_str()) != INVALID_FILE_ATTRIBUTES;
            const bool has_ini = GetFileAttributesW((dir + L"\\blse\\blse.ini").c_str()) != INVALID_FILE_ATTRIBUTES;
            if (has_mods || has_log || has_ini) {
                return dir;
            }
        }
    }
    return {};
}

void sync_esc_block() {
    if (!g.host || !g.bridge.is_screen_active()) return;
    const bool want_menu = g.mcm.is_open() || g.layout_editor.is_open() ||
                           g.note_open || (g.cc_drawing && !g.acc_open);
    if (want_menu != g.mcm_esc_blocked) {
        if (BLSE_HOST_HAS(g.host, menu_block_key) && g.host->menu_block_key) {
            g.host->menu_block_key(g.host->context, "ESCAPE", want_menu ? 1 : 0);
            g.mcm_esc_blocked = want_menu;
        } else if (BLSE_HOST_HAS(g.host, block_key) && g.host->block_key) {
            g.host->block_key(g.host->context, "ESCAPE", want_menu ? 1 : 0);
            g.mcm_esc_blocked = want_menu;
        }
    }
    const bool want_note_play = g.note_open;
    if (want_note_play != g.note_esc_blocked &&
        BLSE_HOST_HAS(g.host, block_key) && g.host->block_key) {
        g.host->block_key(g.host->context, "ESCAPE", want_note_play ? 1 : 0);
        g.note_esc_blocked = want_note_play;
    }
}

void sync_mcm_esc_block(bool /*want*/) {
    sync_esc_block();
}

void open_mcm() {
    if (!g.bridge.is_screen_active()) return;
    g.mcm.open(detect_loader_dir(), &g.mcm_dynamic_mods);
    sync_esc_block();
}

void close_mcm() {
    if (g.mcm.is_open()) g.mcm.close();
    sync_esc_block();
}

void open_layout_editor(giltui::LayoutMode mode, bool from_mcm) {
    if (!g.bridge.is_screen_active() || mode == giltui::LayoutMode::None) return;
    if (g.mcm.is_open()) g.mcm.close();
    g.layout_editor.open(mode, detect_loader_dir(), from_mcm);
    sync_esc_block();
}

bool exec_mcm_python(const std::string& code) {
    if (!g.host || code.empty()) return false;
    bool ok = false;
    if (BLSE_HOST_HAS(g.host, python_exec) && g.host->python_exec) {
        if (g.host->python_exec(g.host->context, code.c_str()) != 0) ok = true;
    }
    if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
        BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
        g.host->split_send(g.host->context, kTopicMcmSyncPy, code.c_str(), code.size() + 1);
        ok = true;
    }
    return ok;
}

void apply_saved_python_mcm_overrides() {
    if (!g.bridge.is_world_active() || !g.host || !BLSE_HOST_HAS(g.host, python_exec) || !g.host->python_exec) return;
    const std::wstring path = giltui::mcm_python_overrides_path(detect_loader_dir());
    std::string text;
    if (!giltui::mcm_read_text_file(path, text) || text.empty()) return;
    const std::string script = giltui::mcm_build_python_overrides_script(text);
    if (!script.empty()) g.host->python_exec(g.host->context, script.c_str());
}

void register_dynamic_mcm_json(const std::string& json_text) {
    if (json_text.empty()) return;
    giltui::McmMod m;
    m.kind = "BLSE \xC2\xB7 PY";
    m.live = true;
    const std::wstring ovr_path = giltui::mcm_python_overrides_path(detect_loader_dir());
    std::string ovr_text;
    giltui::mcm_read_text_file(ovr_path, ovr_text);
    if (!giltui::mcm_parse_schema_json(json_text, ovr_text, m)) return;
    if (m.id.empty()) {
        m.id = m.name;
        for (char& c : m.id) c = (c == ' ') ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (m.ini_path.empty()) m.ini_path = ovr_path;
    for (auto& existing : g.mcm_dynamic_mods) {
        if (_stricmp(existing.id.c_str(), m.id.c_str()) == 0) {
            existing = std::move(m);
            return;
        }
    }
    g.mcm_dynamic_mods.push_back(std::move(m));
}

std::string expand_mcm_command(const std::string& tmpl, const giltui::McmControl& ctrl) {
    std::string out = tmpl;
    const std::string py_lit = giltui::mcm_python_literal(ctrl.value, ctrl.kind, ctrl.decimals);
    auto rep = [&](const char* tok, const std::string& val) {
        const size_t tlen = std::strlen(tok);
        size_t pos = 0;
        while ((pos = out.find(tok, pos)) != std::string::npos) {
            out.replace(pos, tlen, val);
            pos += val.size();
        }
    };
    rep("{py_value}", py_lit);
    rep("{value}", ctrl.value);
    rep("{key}", ctrl.key);
    rep("{section}", ctrl.section);
    return out;
}

void sync_custom_cursor(bool on);

void apply_mcm_event(const giltui::McmApplyEvent& ev) {
    if (!g.host || !ev.mod || !ev.control) return;
    const auto& mod = *ev.mod;
    const auto& ctrl = *ev.control;

    // 1. GiltUI live self-reload & Layout Editor actions/presets
    if (_stricmp(mod.id.c_str(), GILTUI_NAME) == 0 && ev.is_action) {
        if (ctrl.command == "giltui_layout hud") {
            open_layout_editor(giltui::LayoutMode::Hud, true);
            return;
        }
        if (ctrl.command == "giltui_layout inventory") {
            open_layout_editor(giltui::LayoutMode::Inventory, true);
            return;
        }
        if (ctrl.command == "giltui_layout quickloot") {
            open_layout_editor(giltui::LayoutMode::QuickLoot, true);
            return;
        }
        if (ctrl.command == "giltui_layout_save") {
            std::string target = g.layout_cfg.active_preset;
            if (target.empty() || _stricmp(target.c_str(), "Default") == 0) target = "Preset 1";
            g.layout_cfg.active_preset = target;
            const bool ok = giltui::layout_save_preset(detect_loader_dir(), target, g.layout_cfg);
            g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME);
            g.mcm.set_status(ok ? giltui::lang::fill("Saved layout preset \"%s\"", {giltui::lang::tr(target)}) : std::string("Saved active layout to giltui.ini"), true);
            return;
        }
        if (ctrl.command == "giltui_layout_reset") {
            g.layout_cfg.reset_all();
            g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME);
            g.mcm.set_status("Reset all HUD, Inventory/Barter & QuickLoot layouts to default", true);
            return;
        }
    }
    if (_stricmp(mod.id.c_str(), GILTUI_NAME) == 0 && !ev.is_action &&
        _stricmp(ctrl.section.c_str(), "Layout") == 0 && _stricmp(ctrl.key.c_str(), "preset") == 0) {
        const std::string chosen = giltui::layout_sanitize_preset_name(ctrl.value);
        const bool loaded = giltui::layout_load_preset(detect_loader_dir(), chosen, g.layout_cfg);
        if (!loaded) g.layout_cfg.active_preset = chosen;
        g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME);
        g.mcm.set_status(loaded ? giltui::lang::fill("Loaded layout preset \"%s\"", {giltui::lang::tr(chosen)})
                                : giltui::lang::fill("Selected preset \"%s\" (click Save Preset to store current layout)", {giltui::lang::tr(chosen)}), true);
        return;
    }
    if (_stricmp(mod.id.c_str(), GILTUI_NAME) == 0 && !ev.is_action) {
        load_settings();
        sync_console_overhaul();
        apply_vanilla_hud_parts(desired_hud_parts_mask());
        sync_menu_blocks();
        sync_transition_defer(g.enabled && g.front_enabled);
        if (!g.enabled || !g.front_enabled) {
            if (g.mcm.is_open()) close_mcm();
            release_dialog_intercept();
            set_front_backdrops(false);
            release_menu_buttons();
            g.transition.flush_and_reset();
            if (!g.enabled) {
                sync_custom_cursor(false);
                g.barter.force_close();
                g.menu.force_close_for_game_event();
                sync_dialog_cursor(false);
                if (g.cc_drawing) cc_leave();
            }
        } else {
            sync_custom_cursor(true);
            if (!g.pause_blur) {
                sync_pause_blur_fx(false);
                if (g.backdrops_set && g.menu_backdrop_transparent && front_available()) {
                    g.menu_backdrop_transparent = false;
                    g.host->menu_backdrop(g.host->context, "game_menu", kMenuPicture);
                }
            } else if (g.front_drawing && g.front_view.in_level && !g.cc_drawing) {
                sync_pause_blur_fx(true);
            }
        }
    }

    // 2. Broadcast "mcm.changed" locally and across process split so any BLSE C++/Python mod can hot-reload.
    if (!ev.is_action && !ctrl.section.empty() && !ctrl.key.empty()) {
        std::string payload = mod.id;
        payload.push_back('\0');
        payload += ctrl.section;
        payload.push_back('\0');
        payload += ctrl.key;
        payload.push_back('\0');
        payload += ctrl.value;
        if (g.host->publish) {
            g.host->publish(g.host->context, kTopicMcmChanged, payload.data(), payload.size());
        }
        if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
            BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
            g.host->split_send(g.host->context, kTopicMcmSyncChg, payload.data(), payload.size());
        }
    }

    // 3. Direct engine cvar if configured
    if (!ev.is_action && !ctrl.cvar.empty() && BLSE_HOST_HAS(g.host, cvar_set) && g.host->cvar_set) {
        g.host->cvar_set(g.host->context, ctrl.cvar.c_str(), ctrl.value.c_str());
    }

    // 4. Live Python variable / snippet execution (single-player or forwarded to World in split mode)
    bool ran_py = false;
    if (!ev.is_action && !ctrl.python_var.empty()) {
        const std::string py = giltui::mcm_build_python_var_snippet(ctrl.python_var, ctrl.value, ctrl.kind, ctrl.decimals);
        if (!py.empty() && exec_mcm_python(py)) ran_py = true;
    }
    if (!ctrl.python_code.empty()) {
        const std::string body = expand_mcm_command(ctrl.python_code, ctrl);
        std::string indented;
        indented.reserve(body.size() + 32);
        size_t pos = 0;
        while (pos < body.size()) {
            size_t nl = body.find('\n', pos);
            if (nl == std::string::npos) nl = body.size();
            std::string ln = body.substr(pos, nl - pos);
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            indented += "    " + ln + "\n";
            pos = nl + 1;
        }
        if (indented.empty()) indented = "    pass\n";
        const std::string wrapped = "try:\n" + indented + "except:\n    pass\n";
        if (exec_mcm_python(wrapped)) ran_py = true;
    }

    // 5. Live console command (per-control command takes priority over mod-wide reload_command)
    std::string cmd;
    if (!ctrl.command.empty()) cmd = expand_mcm_command(ctrl.command, ctrl);
    else if (!ev.is_action && !mod.reload_command.empty()) cmd = mod.reload_command;

    bool ran_cmd = false;
    if (!cmd.empty()) {
        if (BLSE_HOST_HAS(g.host, console_command) && g.host->console_command) {
            g.host->console_command(g.host->context, cmd.c_str());
            ran_cmd = true;
        }
        if ((ctrl.world_command || mod.reload_in_world) &&
            g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked() &&
            BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
            g.host->split_send(g.host->context, kTopicMcmSyncCmd, cmd.c_str(), cmd.size() + 1);
            ran_cmd = true;
        }
    }

    if (ev.is_action) {
        g.mcm.set_status(giltui::lang::fill("Executed: %s", {giltui::lang::tr(ctrl.label)}), true);
    } else if (ctrl.live || ran_cmd || ran_py || (_stricmp(mod.id.c_str(), GILTUI_NAME) == 0 && !ctrl.restart)) {
        g.mcm.set_status(giltui::lang::fill("Applied live: %s = %s", {giltui::lang::tr(ctrl.label), ctrl.value}), true);
    } else if (ev.saved_ini) {
        g.mcm.set_status(giltui::lang::fill("Saved %s = %s (restart game to apply)", {giltui::lang::tr(ctrl.label), ctrl.value}), false);
    } else {
        g.mcm.set_status(giltui::lang::fill("Could not write INI for %s", {mod.name}), false);
    }
}

void BLSE_CALL on_mcm_register(const char*, const void* payload, size_t size, void*) {
    if (!payload || !size) return;
    const char* s = static_cast<const char*>(payload);
    const std::string json_text(s, strnlen(s, size));
    if (json_text.empty()) return;
    if (g.bridge.is_screen_active()) {
        register_dynamic_mcm_json(json_text);
    }
    if (g.bridge.split_role() == BLSE_SPLIT_WORLD) {
        giltui::McmMod parsed;
        const bool has_id = giltui::mcm_parse_schema_json(json_text, "", parsed) && !parsed.id.empty();
        bool replaced = false;
        for (auto& cached : g.mcm_world_reg_cache) {
            if (cached == json_text) { replaced = true; break; }
            if (has_id) {
                giltui::McmMod prev;
                if (giltui::mcm_parse_schema_json(cached, "", prev) && _stricmp(prev.id.c_str(), parsed.id.c_str()) == 0) {
                    cached = json_text;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced) g.mcm_world_reg_cache.push_back(json_text);
        if (g.bridge.split_linked() && BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
            g.host->split_send(g.host->context, kTopicMcmSyncReg, json_text.data(), json_text.size());
        }
    }
}

void BLSE_CALL on_remote_mcm_reg(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !payload || !size) return;
    const char* s = static_cast<const char*>(payload);
    register_dynamic_mcm_json(std::string(s, strnlen(s, size)));
}

void BLSE_CALL on_remote_mcm_py(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_world_active() || !g.host || !payload || !size) return;
    if (!BLSE_HOST_HAS(g.host, python_exec) || !g.host->python_exec) return;
    const char* s = static_cast<const char*>(payload);
    const std::string code(s, strnlen(s, size));
    if (!code.empty()) g.host->python_exec(g.host->context, code.c_str());
}

void BLSE_CALL on_post_load(const char*, const void*, size_t, void*) {
    apply_saved_python_mcm_overrides();
}

void BLSE_CALL on_remote_mcm_chg(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_world_active() || !g.host || !payload || !size) return;
    if (g.host->publish) g.host->publish(g.host->context, kTopicMcmChanged, payload, size);
    char mod_id[64] = {};
    if (giltui::parse_nul_field(payload, size, 0, mod_id, sizeof(mod_id)) && _stricmp(mod_id, GILTUI_NAME) == 0) {
        load_settings();
        sync_transition_defer(g.enabled && g.front_enabled);
    }
}

void BLSE_CALL on_remote_mcm_cmd(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_world_active() || !g.host || !payload || !size) return;
    if (!BLSE_HOST_HAS(g.host, console_command) || !g.host->console_command) return;
    const char* s = static_cast<const char*>(payload);
    const std::string cmd(s, strnlen(s, size));
    if (!cmd.empty()) g.host->console_command(g.host->context, cmd.c_str());
}

constexpr const char* kCustomCursorPath = "materials/giltui/cursor.cur";

void sync_custom_cursor(bool on) {
    if (!g.host || !g.bridge.is_screen_active() || !BLSE_HOST_HAS(g.host, hud_cursor_image) || !g.host->hud_cursor_image) return;
    g.host->hud_cursor_image(g.host->context, on ? kCustomCursorPath : "");
}

void sync_pause_blur_fx(bool want) {
    const bool effective = want && g.blur_strength > 0.001f;
    if (effective == g.pause_blur_fx_on &&
        (!effective || std::fabs(g.blur_strength - g.applied_pause_blur_strength) <= 0.001f)) {
        return;
    }
    if (!g.host || !g.bridge.is_screen_active() || !BLSE_HOST_HAS(g.host, screen_effect) || !g.host->screen_effect) return;
    g.pause_blur_fx_on = effective;
    if (effective) {
        g.applied_pause_blur_strength = g.blur_strength;
        const float blur_rad = 0.0005f + g.blur_strength * 0.0065f;
        const float blur_alpha = std::clamp(0.42f + g.blur_strength * 0.54f, 0.0f, 0.96f);
        g.host->screen_effect(g.host->context, "giltui_pause_blur", "giltui/menu_blur",
                              blur_alpha, blur_rad, 0.0f, 0xB8B8B8u, BLSE_FX_FRAME_FULL, 50);
    } else {
        g.applied_pause_blur_strength = -1.0f;
        g.host->screen_effect(g.host->context, "giltui_pause_blur", nullptr,
                              0.0f, 0.0f, 0.0f, 0, 0, 0);
    }
}

void sync_transition_defer(bool want) {
    if (want == g.transition_defer_on) return;
    if (!g.host || !BLSE_HOST_HAS(g.host, transition_defer) || !g.host->transition_defer) return;
    g.transition_defer_on = want;
    g.host->transition_defer(g.host->context, want ? 1 : 0);
}

void commit_deferred_transition(bool remote_world) {
    if (!g.host) return;
    if (remote_world) {
        if (BLSE_HOST_HAS(g.host, split_send) && g.host->split_send)
            g.host->split_send(g.host->context, kTopicTrGo, "1", 1);
    } else if (BLSE_HOST_HAS(g.host, transition_commit) && g.host->transition_commit) {
        g.host->transition_commit(g.host->context);
    }
}

void set_front_backdrops(bool on) {
    if (!front_available()) return;
    if (on == g.backdrops_set) return;
    g.backdrops_set = on;
    g.menu_backdrop_transparent = false;
    g.host->menu_backdrop(g.host->context, "game_menu", on ? kMenuPicture : "");
    if (on) {
        pick_loading_picture();
        sync_transition_defer(true);
    } else {
        sync_pause_blur_fx(false);
        sync_transition_defer(false);
        g.host->menu_backdrop(g.host->context, "loading", "");
    }
}

// Gives the game menu its buttons back (GiltUI off).
void release_menu_buttons() {
    if (front_available()) {
        for (const auto& b : g.menu_buttons) g.host->menu_set_visible(g.host->context, "game_menu", b.path.c_str(), 1);
    }
    g.menu_buttons.clear();
    g.menu_buttons_display.clear();
    g.front_btn_valid = false;
    g.front_btn_poll_timer = 0.0f;
}

void release_dialog_intercept() {
    if (!g.dlg_intercept.screen.empty() && !g.dlg_intercept.path.empty() && front_available()) {
        g.host->menu_set_visible(g.host->context, g.dlg_intercept.screen.c_str(), g.dlg_intercept.path.c_str(), 1);
    }
    g.dlg_intercept = {};
}

// The list is the same for thousands of frames, so it is only taken apart when the text changes.
const std::vector<std::string>& host_open_screens() {
    static std::vector<std::string> out;
    static char last[512] = {};
    char buf[512];
    buf[0] = '\0';
    size_t len = 0;
    if (!g.host->open_menus(g.host->context, buf, sizeof(buf), &len)) buf[0] = '\0';
    buf[sizeof(buf) - 1] = '\0';
    if (std::strcmp(buf, last) == 0) return out;
    std::strcpy(last, buf);
    out.clear();
    const char* p = buf;
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        out.emplace_back(nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p));
        if (!nl) break;
        p = nl + 1;
    }
    return out;
}

std::vector<giltui::PanelRecord> screen_panels(const char* screen) {
    static std::vector<char> buf(32 * 1024);
    size_t size = 0;
    if (!g.host->menu_panels(g.host->context, screen, buf.data(), buf.size(), &size)) return {};
    if (size > buf.size() && size < 4u * 1024u * 1024u) {  // the character sheet is larger
        buf.resize(size + 4096);
        if (!g.host->menu_panels(g.host->context, screen, buf.data(), buf.size(), &size)) return {};
    }
    return giltui::parse_menu_panels(buf.data(), (std::min)(size, buf.size()));
}

// The game menu's visible buttons are taken over: hidden, listed (label, order) and pressed for the player.
void sync_menu_buttons(giltui::FrontView& v, float dt) {
    if (!g.front_btn_valid || g.front_btn_in_level != v.in_level) g.front_btn_settle = 1.0f;
    g.front_btn_poll_timer -= dt;
    g.front_btn_settle -= dt;
    const bool need_poll = !g.front_btn_valid || g.menu_buttons.empty() || g.front_btn_settle > 0.0f ||
                           (g.front_btn_poll_timer <= 0.0f);
    if (need_poll) {
        g.front_btn_poll_timer = g.menu_buttons.empty() ? 0.0f : 0.20f;
        g.front_btn_in_level = v.in_level;
        bool changed = !g.front_btn_valid;
        for (const auto& r : screen_panels("game_menu")) {
            if (r.kind != "button" || r.cls != "CVMenuButton" || !r.visible) continue;
            bool known = false;
            for (auto& b : g.menu_buttons) {
                if (b.path == r.path) {
                    if (b.label != r.text || b.y != r.y) { b.label = r.text; b.y = r.y; changed = true; }
                    known = true;
                    break;
                }
            }
            if (!known) {
                g.menu_buttons.push_back({r.path, r.text, r.y});
                changed = true;
            }
            g.host->menu_set_visible(g.host->context, "game_menu", r.path.c_str(), 0);
        }
        if (changed) {
            g.front_btn_settle = 1.0f;
            g.menu_buttons_display = g.menu_buttons;
            std::stable_sort(g.menu_buttons_display.begin(), g.menu_buttons_display.end(),
                             [](const giltui::FrontButton& a, const giltui::FrontButton& b) { return a.y < b.y; });
            // Inject "Mod Configuration" right after Options (both Pause Menu and Main Menu).
            if (!g.menu_buttons_display.empty()) {
                size_t insert_at = g.menu_buttons_display.size() > 1 ? g.menu_buttons_display.size() - 1 : g.menu_buttons_display.size();
                for (size_t i = 0; i < g.menu_buttons_display.size(); ++i) {
                    std::string low = g.menu_buttons_display[i].label + ' ' + g.menu_buttons_display[i].path; // BTN_OPTIONS in every language
                    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (low.find("option") != std::string::npos) {
                        insert_at = i + 1;
                        break;
                    }
                }
                const float y_hint = insert_at > 0 ? g.menu_buttons_display[insert_at - 1].y + 1.0f : 0.0f;
                g.menu_buttons_display.insert(g.menu_buttons_display.begin() + static_cast<std::ptrdiff_t>(insert_at),
                                              {"__giltui_mcm", "Mod Configuration", y_hint});
            }
            g.front_btn_valid = !g.menu_buttons.empty();
        }
    }
    v.buttons = g.menu_buttons_display;
}

void read_loading_tip(giltui::FrontView& v) {
    for (const auto& r : screen_panels("loading")) {
        if (r.path != "TxtHelp") continue;
        v.tip = r.text;
        if (r.visible) g.host->menu_set_visible(g.host->context, "loading", "TxtHelp", 0);
    }
}

bool should_transition_front_button(const giltui::FrontButton& btn, bool in_level) {
    // Pre-transition on buttons that immediately switch screens without opening a confirmation dialog.
    // Esc menu's "Main Menu" opens "Please Confirm" first; its transition runs after clicking "Okay".
    auto low = [](const std::string& s) {
        std::string out = s;
        for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    const std::string lbl = low(btn.label);
    const std::string pth = low(btn.path);
    if (in_level) {
        // Esc menu's "Reload" and "Main Menu" both open "Please Confirm" first; their transitions run
        // after clicking "Okay" (via try_intercept_dialog_action).
        return false;
    }
    return lbl.find("new game") != std::string::npos || pth.find("newgame") != std::string::npos ||
           pth.find("new_game") != std::string::npos;
}

// The game ignores its menu's buttons while its own console is open, which "-console" in the launch options
// does from the start. GiltUI draws the console itself, so the game's is closed. (BLSE after 0.8 does this too.)
void close_game_console() {
    const HMODULE ui = GetModuleHandleW(L"GameUI.dll");
    using Create = void*(__cdecl*)(const char*, int*);
    const auto create = ui ? reinterpret_cast<Create>(GetProcAddress(ui, "CreateInterface")) : nullptr;
    int rc = 0;
    void* const console = create ? create("GameConsole001", &rc) : nullptr;
    if (!console) return;
    using Call = char(__thiscall*)(void*); // 0 Activate, 1 Hide, 2 Clear, 3 IsConsoleVisible
    bool closed = false;
    __try {
        void** const vt = *static_cast<void***>(console);
        if (reinterpret_cast<Call>(vt[3])(console)) {
            reinterpret_cast<Call>(vt[1])(console);
            closed = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (closed && g.host->log) g.host->log("GiltUI: the game's own console was open; closed, so that the menu's buttons work");
}

// What becomes of each click on the main menu goes to the log: a click that does nothing can be explained then.
void log_menu_click(const std::string& what) {
    static int lines = 0;
    if (lines >= 40 || !g.host || !g.host->log) return;
    ++lines;
    g.host->log(("GiltUI: main menu: " + what).c_str());
}

bool press_menu_button(const std::string& path) {
    close_game_console(); // also with GiltUI's console off: the game would not take the button otherwise
    const bool ok = g.host->menu_press(g.host->context, "game_menu", path.c_str()) != 0;
    log_menu_click("button " + path + (ok ? " handed to the game" : " refused by the game"));
    return ok;
}

void press_front_button(int index) {
    if (index < 0) return; // no button
    if (index >= static_cast<int>(g.front_view.buttons.size()) || !front_available()) {
        log_menu_click("click on button " + std::to_string(index) + " dropped: " +
                       (front_available() ? "the menu has only " + std::to_string(g.front_view.buttons.size()) + " buttons" : "BLSE is too old"));
        return;
    }
    if (g.transition.is_closing()) {
        log_menu_click("click on button " + std::to_string(index) + " dropped: the screen is fading to black");
        return;
    }
    const auto& btn = g.front_view.buttons[static_cast<size_t>(index)];
    if (btn.path == "__giltui_mcm") {
        open_mcm();
        return;
    }
    if (should_transition_front_button(btn, g.front_view.in_level)) {
        const std::string path = btn.path;
        g.transition.start_in_hold([path]() {
            // Refused: back to the menu at once, not after the ten seconds the screen may stay black.
            if (!front_available() || !press_menu_button(path)) g.transition.start_out(0.02f, 0.25f);
        }, 0.36f, 10.0f, 0.56f);
        return;
    }
    press_menu_button(btn.path);
}

// ---- Character creation (creation.h)
constexpr const char* kCreationStage = "materials/giltui/creation/stage.jpg";
constexpr const char* kCreationStageWide = "materials/giltui/creation/stage_wide.jpg";
constexpr const char* kTopicCcQuery = "giltui.cc_q";        // window -> world: send the player's dots
constexpr const char* kTopicCcValues = "giltui.cc_a";       // world -> window: "v,v,v,..." (traits, then disciplines)
constexpr const char* kTopicToAcc = "giltui.creation";      // "on", "off", "appearance" (open the studio)
constexpr const char* kTopicFromAcc = "acc.creation";        // "ready", "open", "closed"

bool str_starts(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}
std::string last_segment(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
int path_depth(const std::string& path) {
    if (path.empty()) return 0;
    return 1 + static_cast<int>(std::count(path.begin(), path.end(), '/'));
}

// The player's dots, read in the world's Python (the window process has no player in split mode).
std::string cc_poll_world() {
    bool& ready = g.cc_poll_ready;
    if (!BLSE_HOST_HAS(g.host, python_eval) || !g.host->python_exec || !g.host->python_eval) return "";
    if (!ready) {
        std::string names;
        for (int i = 0; i < giltui::kCreationTraitCount; ++i) names += std::string("'") + giltui::kCreationTraits[i].stat + "',";
        for (int i = 0; i < 11; ++i) names += std::string("'") + giltui::kDisciplineNames[i] + "',";
        const std::string src =
            "def _giltui_cc_poll():\n"
            "    try:\n"
            "        p = FindPlayer()\n"
            "        if not p: return ''\n"
            "        out = []\n"
            "        for s in (" + names + "):\n"
            "            v = 0\n"
            "            try:\n"
            "                v = int(getattr(p, 'base_' + s))\n"
            "            except:\n"
            "                try:\n"
            "                    v = int(getattr(p, s))\n"
            "                except:\n"
            "                    v = 0\n"
            "            out.append(str(v))\n"
            "        return ','.join(out)\n"
            "    except:\n"
            "        return ''\n";
        ready = g.host->python_exec(g.host->context, src.c_str()) == 1;
        if (!ready) return "";
    }
    char buf[512] = {};
    size_t n = 0;
    if (!g.host->python_eval(g.host->context, "_giltui_cc_poll()", buf, sizeof(buf), &n)) {
        ready = false;  // defined again at the next poll
        return "";
    }
    return buf;
}

void cc_apply_values(const std::string& csv) {
    std::vector<int> vals;
    const char* p = csv.c_str();
    while (*p) {
        vals.push_back(std::atoi(p));
        const char* c = std::strchr(p, ',');
        if (!c) break;
        p = c + 1;
    }
    if (static_cast<int>(vals.size()) < giltui::kCreationTraitCount + 11) return;
    for (int i = 0; i < giltui::kCreationTraitCount; ++i) g.cc_values[giltui::kCreationTraits[i].stat] = vals[static_cast<size_t>(i)];
    for (int i = 0; i < 11; ++i) g.cc_values[giltui::kDisciplineNames[i]] = vals[static_cast<size_t>(giltui::kCreationTraitCount + i)];
    g.cc_values_known = true;
}

void cc_request_values() {
    if (g.bridge.split_role() == BLSE_SPLIT_SCREEN && g.bridge.split_linked()) {
        if (BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) g.host->split_send(g.host->context, kTopicCcQuery, "1", 1);
    } else {
        cc_apply_values(cc_poll_world());
    }
}

void BLSE_CALL on_cc_query(const char*, const void*, size_t, void*) {
    const std::string r = cc_poll_world();
    if (BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) g.host->split_send(g.host->context, kTopicCcValues, r.c_str(), r.size() + 1);
}

void BLSE_CALL on_cc_values(const char*, const void* payload, size_t size, void*) {
    if (!payload || !size) return;
    const char* s = static_cast<const char*>(payload);
    cc_apply_values(std::string(s, strnlen(s, size)));
}

void cc_tell_acc(const char* what) {
    if (g.host && g.host->publish) g.host->publish(g.host->context, kTopicToAcc, what, std::strlen(what) + 1);
}

void BLSE_CALL on_acc_creation(const char*, const void* payload, size_t size, void*) {
    char what[32] = {};
    if (payload && size) std::snprintf(what, sizeof(what), "%.*s", static_cast<int>(strnlen(static_cast<const char*>(payload), size)),
                                       static_cast<const char*>(payload));
    if (std::strcmp(what, "ready") == 0) g.acc_present = true;
    else if (std::strcmp(what, "open") == 0) {  // also from its own key (F11): its step is shown as current
        g.acc_present = true;
        g.acc_open = true;
        g.creation.close_esc_menu();
        g.creation.set_step(giltui::CreationUI::kAppearance);
        sync_esc_block();
    }
    else if (std::strcmp(what, "closed") == 0) {
        g.acc_open = false;
        sync_esc_block();
        // Closed from its own keys (Escape): GiltUI's Appearance page shows; from a step: that step.
    }
}

// Moves a game panel away (remembering where it was) or puts it at (x, y).
void cc_move(const char* screen, const giltui::PanelRecord& r, int x, int y, int w = -1, int h = -1) {
    bool known = false;
    for (const auto& m : g.cc_moved) known = known || (m.screen == screen && m.path == r.path);
    if (!known) g.cc_moved.push_back({screen, r.path, static_cast<int>(r.x), static_cast<int>(r.y)});
    if (static_cast<int>(r.x) != x || static_cast<int>(r.y) != y || w >= 0)
        g.host->menu_move(g.host->context, screen, r.path.c_str(), x, y, w, h);
}

void cc_restore_panels() {
    if (!front_available()) { g.cc_moved.clear(); return; }
    const auto screens = host_open_screens();
    for (const auto& m : g.cc_moved) {
        if (std::find(screens.begin(), screens.end(), m.screen) == screens.end()) continue;
        g.host->menu_move(g.host->context, m.screen.c_str(), m.path.c_str(), m.x, m.y, -1, -1);
    }
    g.cc_moved.clear();
    if (std::find(screens.begin(), screens.end(), std::string("character")) != screens.end()) {
        static const char* const shown[] = {"CBkgnd", "Bkgnd", "ClanIcon", "Name", "NameLabel", "HumanityLabel", "M ",
                                            "H 0", "H 1", "H 2", "H 3", "H 4", "H 5", "H 6", "H 7", "H 8", "H 9"};
        for (const char* p : shown) g.host->menu_set_visible(g.host->context, "character", p, 1);
    }
}

// The questionnaire: its question and answers; its own panels go off screen (GiltUI covers it, and
// a click must not reach a game button under GiltUI's answers).
void cc_read_wizard(giltui::CreationView& v) {
    const auto recs = screen_panels("character_creation");
    // VCharWizardUI creates a Button and (for MultiLineText) a TextEntry both named "CharWizBtn<n>".
    // Deduplicate by action index <n> and keep the command name "CharWizBtn<n>" for menu_command.
    std::map<int, std::pair<std::string, std::string>> by_index;  // index -> (text, "CharWizBtn<n>")
    int child = 0;
    for (const auto& r : recs) {
        if (path_depth(r.path) != 1) continue;
        const int index = child++;
        if (r.cls == "TextEntry" && r.path == "Text" && !r.text.empty()) v.question = r.text;
        if (str_starts(r.path, "CharWizBtn") && r.visible && !r.text.empty() &&
            (r.cls == "TextEntry" || r.kind == "button")) {
            const int btn_idx = std::atoi(r.path.c_str() + 10);
            auto& slot = by_index[btn_idx];
            if (slot.first.empty() || r.cls == "TextEntry") {
                slot.first = r.text;
                slot.second = r.path;
            }
        }
        giltui::PanelRecord at = r;
        at.path = "#" + std::to_string(index);
        if (r.x > -3000.0f) cc_move("character_creation", at, -6000, static_cast<int>(r.y));
    }
    g.cc_answer_buttons.clear();
    for (const auto& kv : by_index) {
        v.answers.push_back(kv.second.first);
        g.cc_answer_buttons.push_back(kv.second.second);
    }
    v.step = g.cc_step;
    v.confirm = str_starts(g.cc_step, "misc_popup");
    v.question_number = (g.cc_step.empty() || g.cc_step == "help_popup0") ? 0 : std::max(1, g.cc_answers);
}

// The sheet: what is chosen, the lists to choose from, the points left and the descriptions.
size_t cc_read_sheet(giltui::CreationView& v, const giltui::UiViewport& vp) {
    const auto recs = screen_panels("character");
    std::string stats, base;
    for (const auto& r : recs) {
        if (r.cls == "CharEditStatsPanel") stats = r.path;
        else if (r.cls == "CharEditCharPanel") base = r.path;
    }
    g.cc_sheet_page = stats;
    g.cc_base_page = base;
    struct Combo { float y; std::string path, text; };
    std::vector<Combo> combos;
    float root_x = 0.0f, root_y = 0.0f;
    for (const auto& r : recs) {
        if (r.path.empty()) { root_x = r.x; root_y = r.y; continue; }
        if (r.path == "Name" && r.kind == "text_entry") v.name = r.text;
        if (!base.empty() && r.cls == "VLabelComboBox" && str_starts(r.path, base + "/") && path_depth(r.path) == path_depth(base) + 1)
            combos.push_back({r.y, r.path, r.text});
        if (!base.empty() && r.path == base + "/InfoTitle") v.base_title = r.text;
        if (!base.empty() && r.path == base + "/InfoWin") v.base_text = r.text;
        if (!stats.empty() && str_starts(r.path, stats + "/")) {
            const std::string leaf = r.path.substr(stats.size() + 1);
            if (leaf == "InfoTitle") v.trait_title = r.text;
            else if (leaf == "InfoWin") v.trait_text = r.text;
            else if (leaf == "AttributesBorder") v.pool_attr[0] = giltui::creation_pool_from_heading(r.text);
            else if (leaf == "AbilitiesBorder") v.pool_abil[0] = giltui::creation_pool_from_heading(r.text);
            else if (leaf == "DisciplinesBorder") v.pool_disc = giltui::creation_pool_from_heading(r.text);
            else if (leaf.size() == 11 && str_starts(leaf, "Attributes") && leaf[10] >= '0' && leaf[10] <= '2')
                v.pool_attr[1 + (leaf[10] - '0')] = giltui::creation_pool_from_heading(r.text);
            else if (leaf.size() == 10 && str_starts(leaf, "Abilities") && leaf[9] >= '0' && leaf[9] <= '2')
                v.pool_abil[1 + (leaf[9] - '0')] = giltui::creation_pool_from_heading(r.text);
            else if (r.cls == "VHOLabel") {
                for (int d = 0; d < 11; ++d)
                    if (leaf == giltui::kDisciplineNames[d]) v.disciplines.push_back(giltui::kDisciplineLabels[d]); // not r.text: a translated game's names are not known here
            }
        }
    }
    std::sort(combos.begin(), combos.end(), [](const Combo& a, const Combo& b) { return a.y < b.y; });
    // The sheet's discipline rows follow a clan change only once that page is shown: the game's clans
    // are known here, others (a mod's) are read from the page.
    static const struct { const char* clan; const char* d[3]; } kClanDisciplines[] = {
        {"Brujah", {"Celerity", "Potence", "Presence"}},       {"Gangrel", {"Animalism", "Fortitude", "Protean"}},
        {"Malkavian", {"Auspex", "Dementation", "Obfuscate"}}, {"Nosferatu", {"Animalism", "Obfuscate", "Potence"}},
        {"Toreador", {"Auspex", "Celerity", "Presence"}},      {"Tremere", {"Auspex", "Dominate", "Thaumaturgy"}},
        {"Ventrue", {"Dominate", "Fortitude", "Presence"}},
    };
    if (!combos.empty()) {
        const std::string clan = giltui::lang::english_clan(combos[0].text);
        g.menu.catalog().ensure_loaded();
        const std::vector<int> listed = g.menu.catalog().clan_disciplines(clan); // the game's clan file, with what mods changed
        if (!listed.empty()) {
            v.disciplines.clear();
            for (int d : listed) v.disciplines.push_back(giltui::kDisciplineLabels[d]);
        } else {
            for (const auto& c : kClanDisciplines)
                if (_stricmp(clan.c_str(), c.clan) == 0) v.disciplines.assign(c.d, c.d + 3);
        }
    }
    std::vector<std::string>* lists[3] = {&v.clans, &v.genders, &v.histories};
    std::string* chosen[3] = {&v.clan, &v.gender, &v.history};
    for (size_t c = 0; c < combos.size() && c < 3; ++c) {
        *chosen[c] = combos[c].text;
        const std::string items = combos[c].path + "/#0/#0/";
        for (const auto& r : recs)
            if (r.cls == "MenuItem" && str_starts(r.path, items) && path_depth(r.path) == path_depth(items) + 0) lists[c]->push_back(r.text);
    }
    v.info_stat = g.cc_info_sent;
    v.catalog = &g.menu.catalog();
    v.values = g.cc_values;
    v.values_known = g.cc_values_known;

    // The game's own sheet goes: its backgrounds and header hidden, its pages and fog moved off screen
    // (the game shows one fog again at every paint); the 3D model stays where it is.
    static const char* const hidden[] = {"CBkgnd", "Bkgnd", "ClanIcon", "NameLabel", "HumanityLabel", "MasqueradeLabel", "M ",
                                         "StatusBkg", "Status", "Strikes0", "Strikes1", "Strikes2", "Strikes3", "Strikes4",
                                         "H 0", "H 1", "H 2", "H 3", "H 4", "H 5", "H 6", "H 7", "H 8", "H 9"};
    float nx = 0, ny = 0, nw = 0, nh = 0;
    g.creation.name_field_rect(nx, ny, nw, nh);
    const giltui::MenuFrame mf(vp);
    for (const auto& r : recs) {
        if (path_depth(r.path) != 1) continue;
        for (const char* h : hidden)
            if (r.path == h && r.visible) g.host->menu_set_visible(g.host->context, "character", h, 0);
        if (r.path == "Sheet" || r.path == "CFogBkgnd" || r.path == "CFogBkgnd2") {
            if (r.x > -3000.0f) cc_move("character", r, -6000, static_cast<int>(r.y));
        } else if (r.path == "Model" && vp.width > 0 && r.w > 0.0f) {
            // Widen the CStudiomodelPanel clip rect across the entire free right-hand stage [1016..1920]
            // and set its off-axis 3D camera projection center directly via BLSE so every clan/gender
            // model stands dead-center in the free space (moving the VGUI panel alone only moves clipping).
            const float stage_left_norm = mf.x(1016.0f);
            const float stage_cx_norm = (stage_left_norm + 1.0f) * 0.5f;
            const int target_x = static_cast<int>(std::lround(stage_left_norm * static_cast<float>(vp.width) - root_x));
            const int target_w = std::max(120, static_cast<int>(std::lround((1.0f - stage_left_norm) * static_cast<float>(vp.width))));
            if (std::abs(static_cast<int>(r.x) - target_x) > 2 || std::abs(static_cast<int>(r.w) - target_w) > 2)
                cc_move("character", r, target_x, static_cast<int>(r.y), target_w, static_cast<int>(r.h));
            if (BLSE_HOST_HAS(g.host, menu_set_model_center_x) && g.host->menu_set_model_center_x)
                g.host->menu_set_model_center_x(g.host->context, "character", "Model", stage_cx_norm);
        } else if (r.path == "Name") {
            nw = 0.0f;  // GiltUI's own input takes the typing; the game's field only holds the name
            if (nw > 0.0f) {
                const int x = static_cast<int>(std::lround(mf.x(nx) * vp.width - root_x));
                const int y = static_cast<int>(std::lround(mf.y(ny) * vp.height - root_y));
                const int w = static_cast<int>(std::lround(mf.dw(nw) * vp.width));
                const int h = static_cast<int>(std::lround(mf.dh(nh) * vp.height));
                if (std::abs(static_cast<int>(r.x) - x) > 1 || std::abs(static_cast<int>(r.y) - y) > 1 || std::abs(static_cast<int>(r.w) - w) > 1)
                    cc_move("character", r, x, y, w, h);
            } else if (r.x > -3000.0f) {
                cc_move("character", r, -6000, static_cast<int>(r.y));
            }
            // Hidden off its step too, so it gives up the keyboard (the step's keys must not type).
            if (r.visible != (nw > 0.0f)) g.host->menu_set_visible(g.host->context, "character", "Name", nw > 0.0f ? 1 : 0);
        }
    }
    return recs.size();
}

void cc_enter() {
    g.cc_drawing = true;
    if (g.front_drawing) {
        g.front_drawing = false;
        g.front.reset();
    }
    g.canvas.clear_all();
    g.creation.reset();
    g.cc_refresh = 0.0f;
    g.cc_poll_timer = 0.0f;
    g.cc_info_sent.clear();
    g.cc_last_mode = giltui::CreationView::Mode::None;
    g.host->menu_backdrop(g.host->context, "character", kCreationStage);
    g.host->menu_backdrop(g.host->context, "character_creation", kCreationStageWide);
    g.cc_backdrops = true;
    cc_tell_acc("on");
    sync_esc_block();
}

void cc_leave() {
    g.cc_drawing = false;
    if (g.mcm.is_open()) g.mcm.close();
    g.creation.close_esc_menu();
    cc_focus_name(false);
    cc_restore_panels();
    if (g.cc_backdrops && front_available()) {
        g.host->menu_backdrop(g.host->context, "character", "");
        g.host->menu_backdrop(g.host->context, "character_creation", "");
    }
    g.cc_backdrops = false;
    g.cc_sheet_page.clear();
    g.cc_base_page.clear();
    g.cc_answer_buttons.clear();
    g.cc_info_sent.clear();
    g.cc_sheet_refresh = -1.0f;
    g.cc_view = giltui::CreationView{};
    g.canvas.clear_all();
    cc_tell_acc("off");
    sync_esc_block();
}

void cc_press(const std::string& path) {
    if (!path.empty()) g.host->menu_press(g.host->context, "character", path.c_str());
}

void cc_sheet_command(const char* command) {
    if (!g.cc_sheet_page.empty() && g.host->menu_command)
        g.host->menu_command(g.host->context, "character", g.cc_sheet_page.c_str(), command);
}

// Points the game's sheet at a trait, as the mouse over its row does: the row's group is set (BLSE
// menu_hover: the dots buy only after it; without it the game's dot handler reads no row and crashes)
// and the trait's description shown ("s <stat>").
void cc_select_trait(const std::string& stat) {
    const std::string& stats = g.cc_sheet_page;
    if (stats.empty() || stat.empty()) return;
    if (BLSE_HOST_HAS(g.host, menu_hover) && g.host->menu_hover) {
        if (!g.cc_info_sent.empty() && g.cc_info_sent != stat)
            g.host->menu_hover(g.host->context, "character", (stats + "/v 1 " + g.cc_info_sent).c_str(), 0);
        g.host->menu_hover(g.host->context, "character", (stats + "/v 1 " + stat).c_str(), 1);
    }
    g.host->menu_command(g.host->context, "character", stats.c_str(), ("s " + stat).c_str());
    g.cc_info_sent = stat;
}

// GiltUI's name input takes the keyboard (BLSE types into it over the game's screen) or gives it back.
void cc_focus_name(bool on) {
    if (on == g.cc_name_focus) return;
    g.cc_name_focus = on;
    int r = -1;
    if (BLSE_HOST_HAS(g.host, hud_focus) && g.host->hud_focus) r = g.host->hud_focus(g.host->context, on ? "cc.name" : "");
    if (on && r != 1 && g.host->log) g.host->log(("GiltUI: the name input could not take focus (" + std::to_string(r) + ")").c_str());
}

void cc_execute(const giltui::CreationAction& a) {
    using K = giltui::CreationAction::Kind;
    const std::string& stats = g.cc_sheet_page;
    switch (a.kind) {
        case K::Answer: {
            if (a.value >= 1 && a.value <= static_cast<int>(g.cc_answer_buttons.size()) &&
                !g.cc_answer_buttons[static_cast<size_t>(a.value - 1)].empty()) {
                const std::string& cmd = g.cc_answer_buttons[static_cast<size_t>(a.value - 1)];
                // VCharWizardUI::OnCommand("CharWizBtn<n>") invokes ProcessPopUp(n) directly for both
                // questionnaire questions and yes/no pop-ups, independent of key bindings or KeyLookup gaps.
                if (BLSE_HOST_HAS(g.host, menu_command) && g.host->menu_command &&
                    g.host->menu_command(g.host->context, "character_creation", "", cmd.c_str())) {
                    g.cc_refresh = 0.0f;
                    break;
                }
                if (g.host->menu_press(g.host->context, "character_creation", cmd.c_str())) {
                    g.cc_refresh = 0.0f;
                    break;
                }
            }
            if (a.value < 1 || a.value > 9 || !BLSE_HOST_HAS(g.host, press_key) || !g.host->press_key) break;
            const char key[2] = {static_cast<char>('0' + a.value), 0};
            g.host->press_key(g.host->context, key, BLSE_KEY_TAP);
            break;
        }
        case K::Clan:
        case K::Gender:
        case K::History: {
            // The option is a MenuItem of the matching drop-down (they are ordered top to bottom).
            const auto recs = screen_panels("character");
            std::vector<std::pair<float, std::string>> combos;
            for (const auto& r : recs)
                if (!g.cc_base_page.empty() && r.cls == "VLabelComboBox" && str_starts(r.path, g.cc_base_page + "/") &&
                    path_depth(r.path) == path_depth(g.cc_base_page) + 1)
                    combos.push_back({r.y, r.path});
            std::sort(combos.begin(), combos.end());
            const size_t which = a.kind == K::Clan ? 0 : (a.kind == K::Gender ? 1 : 2);
            if (which < combos.size()) cc_press(combos[which].second + "/#0/#0/" + a.arg);
            if (a.kind == K::Clan) g.cc_sheet_refresh = 0.3f;  // the discipline rows follow the clan (after the game took it)
            g.cc_poll_timer = 0.15f;
            g.cc_refresh = 0.0f;
            break;
        }
        case K::Dot: {
            // The game's dot ("v <n> <stat>") buys or sells one point per press, and reads the trait
            // selected last ("s <stat>"; the game crashes when none is), so: select, then press once per
            // point. A click on the highest filled dot takes that point back.
            // (An older BLSE without menu_hover: no presses, the game's handler would crash.)
            if (stats.empty() || !BLSE_HOST_HAS(g.host, menu_hover) || !g.host->menu_hover || !g.host->menu_command) break;
            cc_select_trait(a.arg);
            const auto it = g.cc_values.find(a.arg);
            const int cur = (g.cc_values_known && it != g.cc_values.end()) ? it->second : -1;
            if (cur < 0) {
                cc_press(stats + "/v " + std::to_string(a.value) + " " + a.arg);
            } else {
                const int target = (a.value == cur) ? cur - 1 : a.value;
                for (int v = cur + 1; v <= target; ++v) cc_press(stats + "/v " + std::to_string(v) + " " + a.arg);
                for (int v = cur; v > target && v >= 1; --v) cc_press(stats + "/v " + std::to_string(v) + " " + a.arg);
            }
            g.cc_poll_timer = 0.1f;
            g.cc_refresh = 0.0f;
            break;
        }
        case K::Info:
            if (!stats.empty() && a.arg != g.cc_info_sent && BLSE_HOST_HAS(g.host, menu_command) && g.host->menu_command) {
                cc_select_trait(a.arg);
                g.cc_refresh = 0.0f;
            }
            break;
        // The sheet's own buttons (VRButton) do not press from outside: their commands go to the page.
        case K::AutoSpend: cc_sheet_command("AutoSpendPoints"); g.cc_poll_timer = 0.15f; break;
        case K::Reset: cc_sheet_command("reset"); g.cc_poll_timer = 0.15f; break;
        case K::Accept: {
            const bool has_check = BLSE_HOST_HAS(g.host, chargen_can_accept) && g.host->chargen_can_accept;
            if (has_check && !g.host->chargen_can_accept(g.host->context)) {
                cc_sheet_command("refresh");
                g.cc_refresh = 0.0f;
                g.cc_poll_timer = 0.05f;
                giltui::play_ui(g.host, giltui::UiSound::Close);
                break;
            }
            if (!g.transition.is_closing()) {
                const bool want_skip = g.creation.skip_intro();
                g.transition.start_in_hold([want_skip]() {
                    if (!g.cc_drawing || g.cc_sheet_page.empty()) {
                        g.transition.start_out(0.02f, 0.25f);
                        return;
                    }
                    if (want_skip && g.host && BLSE_HOST_HAS(g.host, console_command) && g.host->console_command) {
                        g.host->console_command(g.host->context, "vskip_intro");
                    }
                    cc_sheet_command("accept");
                }, 0.36f, 10.0f, 0.56f);
            }
            break;
        }
        case K::Cancel: cc_sheet_command("cancel"); break;
        case K::SkipIntro:
            // The page reads the check box when told "SkipIntro".
            if (!stats.empty() && BLSE_HOST_HAS(g.host, menu_set_value) && g.host->menu_set_value)
                g.host->menu_set_value(g.host->context, "character", (stats + "/SkipIntro").c_str(), g.creation.skip_intro() ? "1" : "0");
            cc_sheet_command("SkipIntro");
            break;
        case K::Appearance: cc_tell_acc(a.arg == "close" ? "close" : "appearance"); break;
        case K::Denied:
            giltui::play_ui(g.host, giltui::UiSound::Close);
            if (!a.arg.empty()) cc_select_trait(a.arg);
            break;
        case K::Step:
            if (a.value == giltui::CreationUI::kTraits) cc_sheet_command("refresh");  // rows of the clan chosen
            // The Appearance step is Advanced Character Creation's studio; any other step closes it.
            if (a.value == giltui::CreationUI::kAppearance && g.acc_present && !g.acc_open) cc_tell_acc("appearance");
            else if (a.value != giltui::CreationUI::kAppearance && g.acc_open) cc_tell_acc("close");
            g.cc_refresh = 0.0f;
            break;
        case K::OpenMcm:
            g.creation.close_esc_menu();
            open_mcm();
            break;
        case K::MainMenu:
            if (!g.transition.is_closing()) {
                g.creation.close_esc_menu();
                g.awaiting_main_menu = true;
                g.transition.start_in_hold([]() {
                    if (g.cc_drawing) cc_leave();
                    g.cc_session = false;
                    if (g.host && BLSE_HOST_HAS(g.host, console_command) && g.host->console_command) {
                        g.host->console_command(g.host->context, "disconnect");
                    }
                }, 0.34f, 10.0f, 0.56f);
            }
            break;
        case K::Quit:
            if (g.host && BLSE_HOST_HAS(g.host, console_command) && g.host->console_command) {
                g.host->console_command(g.host->context, "quit");
            }
            break;
        default: break;
    }
}

// Draws the creation screens when one is up; false when GiltUI does not draw them.
bool cc_frame(float dt) {
    giltui::CreationView::Mode mode = giltui::CreationView::Mode::None;
    if (g.enabled && g.creation_enabled && front_available() && BLSE_HOST_HAS(g.host, menu_move) && g.host->menu_move) {
        for (const auto& name : host_open_screens()) {
            if (name == "character_creation") mode = giltui::CreationView::Mode::Wizard;
            else if (name == "character" && g.cc_session && mode == giltui::CreationView::Mode::None)
                mode = giltui::CreationView::Mode::Sheet;
        }
    }
    if (mode == giltui::CreationView::Mode::None) {
        if (g.cc_drawing) cc_leave();
        return false;
    }
    if (!g.cc_drawing) cc_enter();
    verify_fonts_once();
    g.menu.force_close_for_game_event();
    sync_dialog_cursor(false);

    giltui::UiViewport vp = current_viewport();
    if (mode != g.cc_last_mode) {
        // After the questionnaire the sheet opens on its summary: everything is chosen already.
        if (g.cc_last_mode == giltui::CreationView::Mode::Wizard && mode == giltui::CreationView::Mode::Sheet && g.cc_answers > 1 &&
            !str_starts(g.cc_step, "misc_popup"))
            g.creation.set_step(giltui::CreationUI::kBegin);
        if (mode == giltui::CreationView::Mode::Sheet) g.cc_sheet_refresh = 0.05f;
        g.cc_last_mode = mode;
        g.cc_refresh = 0.0f;
    }
    g.cc_refresh -= dt;
    if (g.cc_refresh <= 0.0f) {
        g.cc_refresh = 0.1f;
        giltui::CreationView v;
        v.mode = mode;
        bool keep = false;
        if (mode == giltui::CreationView::Mode::Wizard) {
            cc_read_wizard(v);
        } else {
            const size_t n = cc_read_sheet(v, vp);
            if (v.clans.empty()) {
                // The sheet could not be read (seen once in the Steam copy: every list empty). Keep showing
                // the last good reading, and say what was found.
                keep = !g.cc_view.clans.empty() && g.cc_view.mode == mode;
                g.cc_empty_log -= 0.1f;
                if (g.cc_empty_log <= 0.0f && g.host->log) {
                    g.cc_empty_log = 5.0f;
                    char msg[200];
                    std::snprintf(msg, sizeof(msg), "GiltUI: character sheet read: %u panels, base page '%s', stats page '%s', no clans%s",
                                  static_cast<unsigned>(n), g.cc_base_page.c_str(), g.cc_sheet_page.c_str(), keep ? " (last reading kept)" : "");
                    g.host->log(msg);
                }
            }
        }
        v.have_acc = g.acc_present;
        if (!keep) g.cc_view = std::move(v);
    }
    if (mode == giltui::CreationView::Mode::Sheet) {
        if (g.cc_sheet_refresh >= 0.0f) {
            g.cc_sheet_refresh -= dt;
            if (g.cc_sheet_refresh < 0.0f) {
                cc_sheet_command("refresh");
                g.cc_refresh = 0.0f;
            }
        }
        g.cc_poll_timer -= dt;
        if (g.cc_poll_timer <= 0.0f) {
            g.cc_poll_timer = 0.5f;
            cc_request_values();
        }
        g.cc_view.values = g.cc_values;
        g.cc_view.values_known = g.cc_values_known;
        if (BLSE_HOST_HAS(g.host, chargen_can_accept) && g.host->chargen_can_accept) {
            g.cc_view.can_accept = g.host->chargen_can_accept(g.host->context) ? 1 : 0;
        }
    }
    g.cc_view.acc_open = g.acc_open && mode == giltui::CreationView::Mode::Sheet;
    if (g.creation.step() != giltui::CreationUI::kIdentity || mode != giltui::CreationView::Mode::Sheet || g.acc_open) cc_focus_name(false);
    g.cc_view.name_focus = g.cc_name_focus;
    g.canvas.begin_frame(vp);
    g.creation.draw(g.canvas, g.cc_view, dt);
    if (g.mcm.is_open()) {
        float mx = 0.0f, my = 0.0f;
        const bool have_cursor = BLSE_HOST_HAS(g.host, hud_cursor_pos) && g.host->hud_cursor_pos &&
                                 g.host->hud_cursor_pos(g.host->context, &mx, &my) != 0;
        const int primary_vk = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        const bool m1_down = have_cursor && (GetAsyncKeyState(primary_vk) & 0x8000) != 0;
        g.mcm.draw(g.canvas, dt, mx, my, m1_down);
        sync_esc_block();
    }
    if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
    g.transition.update_and_draw(g.canvas, dt);
    g.canvas.end_frame();
    return true;
}

void BLSE_CALL on_chargen_event(const char* topic, const void* payload, size_t size, void*) {
    if (!topic) return;
    char a[64] = {};
    giltui::parse_nul_field(payload, size, 0, a, sizeof(a));
    if (std::strcmp(topic, BLSE_MSG_CHARGEN_STARTED) == 0) {
        g.cc_session = true;
        g.awaiting_main_menu = false;
        g.cc_answers = 0;
        g.cc_step.clear();
        g.cc_values.clear();
        g.cc_values_known = false;
        if (g.bridge.is_screen_active() && front_on()) g.transition.start_out(0.06f, 0.56f);
    } else if (std::strcmp(topic, BLSE_MSG_CHARGEN_STEP) == 0) {
        g.cc_step = a;
        g.cc_refresh = 0.0f;
    } else if (std::strcmp(topic, BLSE_MSG_CHARGEN_ANSWER) == 0) {
        g.cc_last_answer_at = Clock::now();
        g.cc_has_last_answer = true;
        if (!str_starts(a, "misc_popup")) ++g.cc_answers;
        // The game's Yes on "cancel creation?" only marks the sheet; the sheet leaves at its next "refresh"
        // (client 0x10180E20), which nothing sends after a clicked answer. Send one (harmless after No).
        else g.cc_sheet_refresh = 0.15f;
        g.cc_refresh = 0.0f;
    } else if (std::strcmp(topic, BLSE_MSG_CHARGEN_FINISHED) == 0 || std::strcmp(topic, BLSE_MSG_CHARGEN_CANCELLED) == 0) {
        g.cc_session = false;
    } else {
        g.cc_refresh = 0.0f;  // a choice on the sheet: read it again now
        g.cc_poll_timer = std::min(g.cc_poll_timer, 0.1f);
    }
}

std::string trim_clean_label(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '&') continue; // VGUI keyboard mnemonic prefix
        out.push_back(c);
    }
    size_t a = 0;
    while (a < out.size() && (out[a] == ' ' || out[a] == '\t' || out[a] == '\r' || out[a] == '\n')) ++a;
    size_t b = out.size();
    while (b > a && (out[b - 1] == ' ' || out[b - 1] == '\t' || out[b - 1] == '\r' || out[b - 1] == '\n')) --b;
    return out.substr(a, b - a);
}

void try_intercept_dialog_action(const char* screen, const std::vector<giltui::PanelRecord>& recs) {
    if (!front_on() || !screen || !g.host->menu_set_visible) return;
    // Load Game is intercepted cleanly in BLSE (CLoadGameDialog::OnCommand("Load"), covering button click,
    // double-click, and Enter). Confirm dialogs ("Main Menu" -> "Please Confirm") use our overlay button.
    const bool is_confirm = std::strcmp(screen, "confirm") == 0;
    if (!is_confirm) return;
    auto low = [](const std::string& s) {
        std::string out = s;
        for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    bool confirm_is_transition = false;
    for (const auto& r : recs) {
        if (r.path.empty() || r.text.empty()) continue;
        const std::string t = low(r.text);
        if (t.find("progress") != std::string::npos || t.find("lost") != std::string::npos ||
            t.find("quit") != std::string::npos || t.find("exit") != std::string::npos ||
            t.find("main menu") != std::string::npos) {
            confirm_is_transition = true;
            break;
        }
    }
    if (!confirm_is_transition) return;
    for (const auto& r : recs) {
        if (r.kind != "button" || r.path.empty() || r.path.find('/') != std::string::npos) continue;
        if (r.w <= 20.0f || r.h <= 10.0f) continue;
        if (g.dlg_intercept.screen == screen && g.dlg_intercept.path == r.path) {
            g.dlg_intercept.rel_x = r.x;
            g.dlg_intercept.rel_y = r.y;
            g.dlg_intercept.w = r.w;
            g.dlg_intercept.h = r.h;
            return;
        }
        if (!r.visible) continue;
        const std::string clean = trim_clean_label(r.text);
        const std::string lbl = low(clean);
        const std::string pth = low(r.path);
        const bool match_confirm = (pth == "ok" || pth == "okay" || pth == "yes" ||
                                    lbl == "okay" || lbl == "ok" || lbl == "yes");
        if (match_confirm) {
            g.host->menu_set_visible(g.host->context, screen, r.path.c_str(), 0);
            const std::string shown = clean.empty() ? "Okay" : clean;
            g.dlg_intercept = {screen, r.path, shown, r.x, r.y, r.w, r.h};
            return;
        }
    }
}

bool trigger_intercepted_dialog_action() {
    if (g.dlg_intercept.screen.empty() || g.transition.is_closing()) return false;
    const std::string scr = g.dlg_intercept.screen;
    const std::string pth = g.dlg_intercept.path;
    if (scr == "confirm" && g.front_view.in_level) g.awaiting_main_menu = true;
    g.transition.start_in_hold([scr, pth]() {
        if (!front_available() || g.dlg_intercept.screen != scr || g.dlg_intercept.path != pth) {
            g.awaiting_main_menu = false;
            g.transition.start_out(0.02f, 0.25f);
            return;
        }
        g.host->menu_set_visible(g.host->context, scr.c_str(), pth.c_str(), 1);
        g.host->menu_press(g.host->context, scr.c_str(), pth.c_str());
    }, 0.36f, 10.0f, 0.58f);
    return true;
}

bool options_is_capturing_key(const std::vector<giltui::PanelRecord>& recs) {
    for (const auto& r : recs) {
        if (!r.visible || r.text.empty()) continue;
        std::string low = r.text;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low.find("press a key") != std::string::npos || low.find("press key") != std::string::npos) {
            return true;
        }
    }
    return false;
}

void execute_dialog_hotkey(const std::string& ds, bool accept) {
    if (!front_available() || ds.empty() || g.mcm.is_open() || g.transition.is_closing()) return;
    const auto screens = host_open_screens();
    if (std::find(screens.begin(), screens.end(), ds) == screens.end()) return;
    const int flags = current_menu_input_flags();
    if ((flags & BLSE_MENU_INPUT_CAPTURE) != 0) return;
    if (accept && (flags & BLSE_MENU_INPUT_TEXT_FOCUS) != 0) return;

    const auto recs = screen_panels(ds.c_str());
    if (ds == "options" && options_is_capturing_key(recs)) return;

    if (accept && g.dlg_intercept.screen == ds && !g.dlg_intercept.path.empty()) {
        trigger_intercepted_dialog_action();
        return;
    }

    auto low = [](const std::string& s) {
        std::string out = s;
        for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };

    std::string fallback_ok;
    for (const auto& r : recs) {
        if (r.kind != "button" || !r.visible || r.path.empty() || r.path.find('/') != std::string::npos) continue;
        if (r.w <= 20.0f || r.h <= 10.0f) continue;
        const std::string pth = low(r.path);
        const std::string lbl = low(trim_clean_label(r.text));
        if (accept) {
            const bool is_accept =
                pth == "ok" || pth == "okay" || pth == "okbutton" || pth == "accept" || pth == "yes" ||
                pth == "load" || pth == "loadbutton" || pth == "save" || pth == "savebutton" ||
                lbl == "okay" || lbl == "ok" || lbl == "accept" || lbl == "yes" || lbl == "load" || lbl == "save";
            if (is_accept) {
                g.host->menu_press(g.host->context, ds.c_str(), r.path.c_str());
                return;
            }
        } else {
            const bool is_cancel =
                pth == "cancel" || pth == "cancelbutton" || pth == "no" || pth == "close" || pth == "closebutton" ||
                lbl == "cancel" || lbl == "no" || lbl == "close";
            if (is_cancel) {
                g.host->menu_press(g.host->context, ds.c_str(), r.path.c_str());
                return;
            }
            if (fallback_ok.empty() &&
                (pth == "ok" || pth == "okay" || pth == "okbutton" || lbl == "okay" || lbl == "ok")) {
                fallback_ok = r.path;
            }
        }
    }
    if (!accept) {
        if (!fallback_ok.empty() && ds == "notice") {
            g.host->menu_press(g.host->context, ds.c_str(), fallback_ok.c_str());
        } else if (BLSE_HOST_HAS(g.host, menu_command) && g.host->menu_command) {
            g.host->menu_command(g.host->context, ds.c_str(), "", "Close");
        }
    }
}

void BLSE_CALL on_transition_request(const char*, const void* payload, size_t size, void*) {
    char kind[32] = {};
    giltui::parse_nul_field(payload, size, 0, kind, sizeof(kind));
    if (!g.enabled || !g.front_enabled) {
        commit_deferred_transition(false);
        return;
    }
    if (std::strcmp(kind, "load_game") == 0) {
        if (!g.bridge.is_screen_active() || g.transition.is_holding()) {
            commit_deferred_transition(false);
            return;
        }
        if (g.transition.is_closing()) {
            g.transition.add_on_peak([]() { commit_deferred_transition(false); });
        } else {
            g.transition.start_in_hold([]() { commit_deferred_transition(false); }, 0.34f, 10.0f, 0.50f);
        }
        return;
    }
    if (std::strcmp(kind, "changelevel") == 0) {
        if (g.bridge.split_role() == BLSE_SPLIT_WORLD && g.bridge.split_linked() &&
            BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
            if (g.host->split_send(g.host->context, kTopicTrReq, "changelevel", 11) != 0) {
                return;
            }
        }
        if (g.bridge.is_screen_active()) {
            if (g.transition.is_holding()) {
                commit_deferred_transition(false);
            } else if (g.transition.is_closing()) {
                g.transition.add_on_peak([]() { commit_deferred_transition(false); });
            } else {
                g.transition.start_in_hold([]() { commit_deferred_transition(false); }, 0.34f, 10.0f, 0.50f);
            }
            return;
        }
        commit_deferred_transition(false);
    }
}

void BLSE_CALL on_remote_tr_req(const char*, const void*, size_t, void*) {
    if (!g.bridge.is_screen_active()) return;
    if (!g.enabled || !g.front_enabled || !front_on() || g.transition.is_holding()) {
        commit_deferred_transition(true);
        return;
    }
    if (g.transition.is_closing()) {
        g.transition.add_on_peak([]() { commit_deferred_transition(true); });
    } else {
        g.transition.start_in_hold([]() { commit_deferred_transition(true); }, 0.34f, 10.0f, 0.50f);
    }
}

void BLSE_CALL on_remote_tr_go(const char*, const void*, size_t, void*) {
    if (!g.bridge.is_world_active()) return;
    commit_deferred_transition(false);
}

// Has BLSE decode the HUD's and the menu's pictures ahead of time (on another thread): at the first drawn
// frame, when a loading screen appears and when a level begins. Otherwise all of the HUD's were decoded in
// the first frame of play and the menu's when it first opened. Those already loaded cost nothing.
void prepare_pictures() {
    if (!BLSE_HOST_HAS(g.host, hud_prepare_image) || !g.host->hud_prepare_image || !g.enabled) return;
    static const char* const kPictures[] = {
        giltui::theme::kHudShadow9Path, giltui::theme::kVialRimPath, giltui::theme::kVialRimCapPath,
        giltui::theme::kVialShimmerPath, giltui::kHealthHousing.path, giltui::kBloodHousing.path,
        giltui::kBloodHousing.stain_path, giltui::theme::kMedallionGlowPath,
        "materials/giltui/frontend/menu_shade.png", "materials/giltui/frontend/transition_ink.png",
        "materials/giltui/masquerade_mask.png", giltui::chrome::kAtlasPath, giltui::kItemAtlasPath,
    };
    for (const char* path : kPictures)
        if (path && path[0]) g.host->hud_prepare_image(g.host->context, path);
    if (g.stained_glass)
        for (const char* path : giltui::RoseSheet::kPictures) g.host->hud_prepare_image(g.host->context, path);
    // The Disciplines' small icons: the HUD's medallion and the character sheet
    static const char* const kDisciplines[] = {
        "animalism", "auspex", "blood_buff", "blood_healing", "celerity", "dementation", "dominate",
        "fortitude", "obfuscate", "potence", "presence", "protean", "thaumaturgy",
    };
    for (const char* id : kDisciplines)
        if (const auto* meta = giltui::find_discipline_meta(id)) g.host->hud_prepare_image(g.host->context, meta->sprite_path);
}

// The game's own bob gives way while ours is on, and comes back afterwards. Checked at the start of every walk:
// the engine sets its settings up anew when it restarts for a load.
void replace_game_bob(bool replace) {
    if (!g.host->cvar_get || !g.host->cvar_set) return;
    char now[32] = {};
    if (replace) {
        if (!g.host->cvar_get(g.host->context, "cl_bob", now, sizeof(now), nullptr) || !now[0] || std::atof(now) == 0.0) return;
        if (g.host->cvar_set(g.host->context, "cl_bob", "0")) g.game_bob = now;
    } else if (!g.game_bob.empty()) {
        g.host->cvar_set(g.host->context, "cl_bob", g.game_bob.c_str());
        g.game_bob.clear();
    }
}

// The view moves with the player's steps (head_bob.h), in first person only.
void sync_head_bob(bool on) {
    if (!BLSE_HOST_HAS(g.host, player_motion) || !g.host->camera_shift || !g.host->player_motion) { // before BLSE 0.8.1
        static bool told = false;
        if (on && !told && g.host->log) g.host->log("GiltUI: the head bob needs BLSE 0.8.1");
        told = told || on;
        return;
    }
    giltui::HeadBob::Shift s{};
    bool moving = false;
    if (on) {
        BLSE_PlayerMotion m{};
        int third = -1, fov = -1;
        if (g.host->player_motion(g.host->context, &m, sizeof(m)) == 1) {
            g.host->camera_get(g.host->context, &third, &fov);
            const float speed = std::sqrt(m.velocity[0] * m.velocity[0] + m.velocity[1] * m.velocity[1]);
            moving = g.head_bob.update(m.frame_time, third == 0 ? speed : 0.0f, (m.flags & BLSE_PLAYER_ON_GROUND) != 0,
                                       (m.flags & BLSE_PLAYER_CROUCHED) != 0, g.head_bob_strength, s) && third == 0;
        } else {
            g.head_bob.reset();
        }
    }
    if (moving && !g.head_bob_moving) replace_game_bob(true);
    if (!on) replace_game_bob(false);
    if (moving) g.head_bob_moving = g.host->camera_shift(g.host->context, s.move, s.turn, s.hands_move, s.hands_turn) != 0;
    else if (g.head_bob_moving) {
        g.host->camera_shift(g.host->context, nullptr, nullptr, nullptr, nullptr);
        g.head_bob_moving = false;
        if (!on) g.head_bob.reset();
    }
}

void sync_mouse_move();
bool popup_waits_for_frame();
void screen_frame(float dt);

void BLSE_CALL on_ui_frame(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    load_language_once();
    sync_mouse_move();
    sync_head_bob(g.head_bob_on && g.enabled);
    if (!g.pictures_prepared) {
        g.pictures_prepared = true;
        prepare_pictures();
    }
    const auto now = Clock::now();
    float dt = g.has_last_ui_frame ? std::chrono::duration<float>(now - g.last_ui_frame).count() : 1.0f / 60.0f;
    g.last_ui_frame = now;
    g.has_last_ui_frame = true;
    if (dt < 0.0f || dt > 0.25f) dt = 1.0f / 60.0f;

    if (cc_frame(dt)) return;

    giltui::FrontView v;
    if (front_on()) {
        set_front_backdrops(true);
        verify_fonts_once();
        const auto screens = host_open_screens();
        bool menu = false, loading = false, other = false;
        for (const auto& name : screens) {
            if (name == "loading") loading = true;
            else if (name == "game_menu") menu = true;
            else if (name != "console") other = true;
        }
        const int load_p = loading ? g.host->loading_progress(g.host->context) : -1;
        if (loading && !g.loading_listed) prepare_pictures();
        g.loading_listed = loading;
        const bool loading_active = loading && load_p >= 0;
        if (loading_active) {
            g.pending_dlg_key = {};
            v.mode = giltui::FrontView::Mode::Loading;
            v.progress = load_p;
            read_loading_tip(v);
            g.front_was_loading = true;
            g.awaiting_main_menu = false;
            sync_pause_blur_fx(false);
        } else if (menu) {
            if (other && !g.pending_dlg_key.screen.empty()) {
                const auto pending = g.pending_dlg_key;
                g.pending_dlg_key = {};
                execute_dialog_hotkey(pending.screen, pending.accept);
            } else if (!other) {
                g.pending_dlg_key = {};
            }
            v.mode = giltui::FrontView::Mode::Menu;
            v.in_level = payload && size >= 1 && static_cast<const char*>(payload)[0] == '1';
            v.pause_blur = g.pause_blur;
            v.dialog_over = other;
            const bool want_pause_blur = v.in_level && g.pause_blur;
            if (g.backdrops_set && want_pause_blur != g.menu_backdrop_transparent) {
                g.menu_backdrop_transparent = want_pause_blur;
                g.host->menu_backdrop(g.host->context, "game_menu", want_pause_blur ? "transparent" : kMenuPicture);
            }
            sync_pause_blur_fx(want_pause_blur);
            if (other) {
                static const char* const kDialogScreens[] = {"confirm", "notice", "load_game", "save_game", "options"};
                const auto listed = [&](const char* ds) { return std::find(screens.begin(), screens.end(), ds) != screens.end(); };
                const char* first_ds = nullptr;
                for (const char* ds : kDialogScreens) if (listed(ds)) { first_ds = ds; break; }
                if (first_ds) {
                    g.front_dlg_poll_timer -= dt;
                    if (g.front_dlg_screen != first_ds || !g.front_dlg_rect.valid || g.front_dlg_poll_timer <= 0.0f) {
                        const giltui::DialogFrameRect before = g.front_dlg_rect;
                        g.front_dlg_screen = first_ds;
                        g.front_dlg_rect = {};
                        for (const char* ds : kDialogScreens) {
                            if (!listed(ds)) continue;
                            const auto recs = screen_panels(ds);
                            std::string root_title;
                            float rule_y = 0.0f;
                            float sheet_y = 0.0f;
                            for (const auto& r : recs) {
                                if (r.path.empty() && r.w > 40.0f && r.h > 40.0f) {
                                    g.front_dlg_rect.valid = true;
                                    g.front_dlg_rect.x = r.x;
                                    g.front_dlg_rect.y = r.y;
                                    g.front_dlg_rect.w = r.w;
                                    g.front_dlg_rect.h = r.h;
                                    root_title = r.text;
                                } else if (r.path == "giltui_rule") {
                                    rule_y = r.y;
                                } else if (r.path.find('/') == std::string::npos && r.cls == "PropertySheet" && r.y > 24.0f) {
                                    sheet_y = r.y;
                                }
                            }
                            if (!g.front_dlg_rect.valid) continue;
                            const float hdr_y = rule_y > 16.0f ? rule_y : sheet_y;
                            if (hdr_y > 16.0f && !root_title.empty()) {
                                g.front_dlg_rect.sep_y = hdr_y;
                                g.front_dlg_rect.title = root_title;
                                if (BLSE_HOST_HAS(g.host, menu_set_colors) && g.host->menu_set_colors)
                                    g.host->menu_set_colors(g.host->context, ds, "__title", "#00000000", nullptr);
                            }
                            if (std::strcmp(ds, "confirm") == 0) {
                                try_intercept_dialog_action(ds, recs);
                            }
                            if (g.dlg_intercept.screen == ds && g.dlg_intercept.w > 10.0f && g.dlg_intercept.h > 10.0f) {
                                g.front_dlg_rect.action.active = true;
                                g.front_dlg_rect.action.x = g.front_dlg_rect.x + g.dlg_intercept.rel_x;
                                g.front_dlg_rect.action.y = g.front_dlg_rect.y + g.dlg_intercept.rel_y;
                                g.front_dlg_rect.action.w = g.dlg_intercept.w;
                                g.front_dlg_rect.action.h = g.dlg_intercept.h;
                                g.front_dlg_rect.action.label = g.dlg_intercept.label;
                            }
                            break;
                        }
                        // A window that just appeared, moves or changes is followed every frame; a still one 20 times a second.
                        const giltui::DialogFrameRect& cur = g.front_dlg_rect;
                        const bool still = before.valid && before.x == cur.x && before.y == cur.y && before.w == cur.w &&
                                           before.h == cur.h && before.sep_y == cur.sep_y && before.title == cur.title &&
                                           before.action.active == cur.action.active && before.action.label == cur.action.label;
                        g.front_dlg_poll_timer = still ? 0.05f : 0.0f;
                    }
                    v.dialog_rect = g.front_dlg_rect;
                } else {
                    g.front_dlg_screen.clear();
                    g.front_dlg_rect = {};
                }
            } else {
                g.front_dlg_screen.clear();
                g.front_dlg_rect = {};
                if (!g.dlg_intercept.screen.empty()) {
                    release_dialog_intercept();
                }
            }
            if (!g.front_drawing && g.console_enabled) close_game_console(); // the menu just came up
            sync_menu_buttons(v, dt);
            if (!v.in_level && !v.dialog_over && (g.awaiting_main_menu || (g.front_was_in_level && !g.transition.active()))) {
                g.awaiting_main_menu = false;
                g.transition.start_out(0.06f, 0.58f);
            }
            g.front_was_in_level = v.in_level;
            g.front_was_loading = false;
        }
    }
    if (v.mode != giltui::FrontView::Mode::Menu) {
        g.front_dlg_screen.clear();
        g.front_dlg_rect = {};
    }
    if (v.mode == giltui::FrontView::Mode::None) {
        g.pending_dlg_key = {};
        if (g.mcm.is_open()) close_mcm();
        sync_pause_blur_fx(false);
        const bool just_finished_loading = g.front_was_loading && front_on();
        g.front_was_loading = false;
        if (just_finished_loading) {
            g.transition.start_out(0.08f, 0.62f);
        }
        if (g.front_drawing) {
            g.front_drawing = false;
            release_dialog_intercept();
            g.front.draw(g.canvas, v, dt); // resets its state
            if (!g.transition.active()) g.canvas.clear_all();
        }
        // Draw immediately on the frame loading finishes (even when in_level == 1, because on_game_frame
        // ran earlier in the same paint_tick while front_drawing was still true) so Frame 0 of the
        // loaded world is 100% covered in darkness before creeping back out.
        // Also draw the console here when outside a level or when a vanilla game menu not owned by
        // on_game_frame is open (never overwrite GiltUI's own dialogue or barter frames).
        bool has_non_game_frame_menu = false;
        for (const auto& m : g.open_game_menus) {
            if (m == "dialog" && (g.dialog_live || g.dialog.visible())) continue;
            if (m == "inventory" && g.barter.is_active()) continue;
            has_non_game_frame_menu = true;
            break;
        }
        if ((g.transition.active() && (just_finished_loading || g.bridge.snapshot().in_level == 0)) ||
            (g.console.is_visible() && (g.bridge.snapshot().in_level == 0 || has_non_game_frame_menu))) {
            giltui::UiViewport vp = current_viewport();
            g.canvas.begin_frame(vp);
            if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
            if (g.transition.active()) g.transition.update_and_draw(g.canvas, just_finished_loading ? 0.0f : dt);
            g.canvas.end_frame();
        } else if (popup_waits_for_frame()) {
            tick_console_still(dt);
            screen_frame(dt);
        }
        return;
    }
    g.front_drawing = true;
    g.front_view = v;
    g.menu.force_close_for_game_event();
    sync_dialog_cursor(false);
    giltui::UiViewport vp = current_viewport();
    g.canvas.begin_frame(vp);
    if (v.mode == giltui::FrontView::Mode::Menu && (g.layout_editor.is_open() || g.mcm.is_open())) {
        // Hide the pause/main menu title and buttons cleanly while MCM or Layout Editor sits on top.
        giltui::FrontView bg_view = v;
        bg_view.dialog_over = true;
        bg_view.dialog_rect = {};
        g.front.draw(g.canvas, bg_view, dt);
        float mx = 0.0f, my = 0.0f;
        const bool have_cursor = BLSE_HOST_HAS(g.host, hud_cursor_pos) && g.host->hud_cursor_pos &&
                                 g.host->hud_cursor_pos(g.host->context, &mx, &my) != 0;
        const int primary_vk = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        const bool m1_down = have_cursor && (GetAsyncKeyState(primary_vk) & 0x8000) != 0;
        if (g.layout_editor.is_open()) {
            g.layout_editor.draw(g.canvas, dt, mx, my, m1_down);
        } else {
            g.mcm.draw(g.canvas, dt, mx, my, m1_down);
        }
        sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
    } else {
        if (g.layout_editor.is_open()) g.layout_editor.close();
        if (g.mcm.is_open()) close_mcm();
        g.front.draw(g.canvas, v, dt);
    }
    if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
    g.transition.update_and_draw(g.canvas, dt);
    g.canvas.end_frame();
}

// The game's own dialogs (Load / Save Game, "Are you sure?", message boxes, Options) take GiltUI's
// fonts, colours and flat borders from mod/giltui/blse/merge/resource/trackerscheme.res. Here we
// also give the title proper top margin, center all button labels, and replace the old "Sep" divider
// with a clean inset gilt hairline.
void restyle_game_dialog(const char* screen) {
    if (!front_on() || !BLSE_HOST_HAS(g.host, menu_set_colors) || !g.host->menu_add_label || !g.host->menu_set_colors) return;
    const bool can_align = BLSE_HOST_HAS(g.host, menu_set_alignment) && g.host->menu_set_alignment;
    const auto recs = screen_panels(screen);
    auto low = [](const std::string& s) {
        std::string out = s;
        for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    float dlg_w = 0.0f;
    for (const auto& r : recs) {
        if (r.path.empty()) { dlg_w = r.w; break; }
    }
    if (g.dlg_intercept.screen == screen) release_dialog_intercept();
    bool has_header_sep = false;
    for (const auto& r : recs) {
        if (r.path.empty()) continue;
        if (r.path == "Sep") {
            has_header_sep = true;
            g.host->menu_set_visible(g.host->context, screen, "Sep", 0);
            const int inset = dlg_w > 240.0f ? 46 : 20;
            const int rx = dlg_w > 240.0f ? inset : static_cast<int>(r.x);
            const int rw = dlg_w > 240.0f ? static_cast<int>(dlg_w) - inset * 2 : static_cast<int>(r.w);
            const int line_y = static_cast<int>(std::lround(r.y + r.h * 0.5f));
            g.host->menu_add_label(g.host->context, screen, "", "giltui_rule", "", rx, line_y, rw, 1);
            g.host->menu_set_colors(g.host->context, screen, "giltui_rule", "#00000000", "#C9A35C66");
            continue;
        }
        if (r.path.find('/') == std::string::npos && r.cls == "PropertySheet" && r.y > 24.0f) {
            has_header_sep = true;
        }
        // Center all push buttons and PropertySheet PageTabs (Options tabs, Use Defaults, Set New Key, etc.),
        // and clear their legacy dotted focus box via menu_set_alignment; exclude checkboxes, radio buttons,
        // scrollbar arrows, menu items, and column headers.
        if (can_align && r.kind == "button") {
            const std::string lc = low(r.cls);
            const bool is_push = lc.find("check") == std::string::npos && lc.find("radio") == std::string::npos &&
                                 lc.find("scroll") == std::string::npos &&
                                 lc.find("menu") == std::string::npos && lc.find("combo") == std::string::npos &&
                                 lc.find("column") == std::string::npos && lc.find("header") == std::string::npos &&
                                 lc.find("close") == std::string::npos;
            if (is_push) g.host->menu_set_alignment(g.host->context, screen, r.path.c_str(), 4);
        }
    }
    try_intercept_dialog_action(screen, recs);
    if (has_header_sep) {
        // Hide the game's hardcoded y=3 Frame title so FrontEnd draws it centered evenly between top and divider/tabs.
        g.host->menu_set_colors(g.host->context, screen, "__title", "#00000000", nullptr);
    }
}

void BLSE_CALL on_menu_opened(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    char name[64] = {};
    if (giltui::parse_nul_field(payload, size, 1, name, sizeof(name)) && name[0]) {
        g.front_dlg_rect = {}; // a new window: look at it at once
        if (std::strcmp(name, "loading") == 0) {
            pick_loading_picture(); // a new picture for each load
            g.awaiting_main_menu = false;
            sync_pause_blur_fx(false);
            if (front_on()) {
                g.front_was_loading = true;
                g.transition.start_out(0.05f, 0.50f);
            }
        }
        if (std::strcmp(name, "load_game") == 0 || std::strcmp(name, "save_game") == 0 || std::strcmp(name, "confirm") == 0 ||
            std::strcmp(name, "notice") == 0 || std::strcmp(name, "options") == 0)
            restyle_game_dialog(name);
        if (std::strcmp(name, "game_menu") == 0) {
            g.menu_buttons.clear(); // the game sets its buttons up again
            g.menu_buttons_display.clear();
            g.front_btn_valid = false;
            g.front_btn_poll_timer = 0.0f;
            // Pre-apply transparent pause backdrop & blur synchronously before Frame 1 paints
            // so pressing Esc in-level never flashes the static main-menu art or unblurred scene.
            if (g.bridge.snapshot().in_level != 0 && g.pause_blur && front_on()) {
                if (g.backdrops_set && !g.menu_backdrop_transparent) {
                    g.menu_backdrop_transparent = true;
                    g.host->menu_backdrop(g.host->context, "game_menu", "transparent");
                }
                sync_pause_blur_fx(true);
            }
        }
        if (std::strcmp(name, "console") != 0 && std::strcmp(name, "loading") != 0) {
            g.open_game_menus.insert(name);
            if (g.menu.is_open()) {
                g.menu.force_close_for_game_event();
            }
            if (std::strcmp(name, "dialog") == 0) {
                g.dialog_open = true;
                sync_menu_blocks();
            } else if (std::strcmp(name, "character") == 0 && g.vanilla_char_handoff) {
                // Handoff succeeded; timer no longer needed while vanilla sheet is open.
                g.vanilla_char_handoff_timer = 0.0f;
            }
            // Avoid a 1-frame blank canvas blink when GiltUI owns the incoming screen
            // (Esc pause/main menu via on_ui_frame, or Shop/QuickLoot via g.barter).
            const bool owned_transition =
                (std::strcmp(name, "game_menu") == 0 && front_on()) ||
                (std::strcmp(name, "inventory") == 0 && (g.menu_enabled || g.barter.is_active()));
            if (!g.hud.demo_mode() && !owned_transition) {
                g.canvas.clear_all();
            }
        }
    }
}

void BLSE_CALL on_menu_closed(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    char name[64] = {};
    if (giltui::parse_nul_field(payload, size, 1, name, sizeof(name)) && name[0]) {
        g.open_game_menus.erase(name);
        if (g.dlg_intercept.screen == name) release_dialog_intercept();
        if (g.pending_dlg_key.screen == name) g.pending_dlg_key = {};
        if (std::strcmp(name, "game_menu") == 0) {
            if (g.layout_editor.is_open()) g.layout_editor.close();
            if (g.mcm.is_open()) close_mcm();
        }
        if (std::strcmp(name, "dialog") == 0) {
            g.dialog_open = false;
            sync_menu_blocks();
        } else if (std::strcmp(name, "character") == 0 && g.vanilla_char_handoff) {
            g.vanilla_char_handoff = false;
            g.vanilla_char_handoff_timer = 0.0f;
            sync_menu_blocks();
            giltui::MenuRequestMsg req;
            req.op = static_cast<int32_t>(giltui::MenuOp::Snapshot);
            dispatch_menu_request(req);
        }
    }
}

void BLSE_CALL on_menu_blocked(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !g.menu_enabled) return;
    if (g.menu.is_open() && g.menu.is_search_focused()) return;
    if (g.bridge.snapshot().in_level == 0) return;
    if (is_cutscene_suppressed()) return;
    if (!g.open_game_menus.empty()) {
        refresh_open_menus_from_host();
        if (!g.open_game_menus.empty()) return;
    }
    char name[64] = {};
    if (!giltui::parse_nul_field(payload, size, 1, name, sizeof(name)) || !name[0]) return;
    // BLSE publishes BLSE_MSG_MENU_BLOCKED and then immediately publishes BLSE_MSG_KEY_DOWN for
    // the exact same keystroke inside hook_key_event. Suppress that trailing key_down so opening
    // or switching tabs here does not immediately close the menu on the same press.
    if (std::strcmp(name, "inventory") == 0) {
        g.menu.toggle_or_switch(giltui::MenuTab::Inventory);
        g.suppress_next_key_down = true;
    } else if (std::strcmp(name, "character") == 0) {
        g.menu.toggle_or_switch(giltui::MenuTab::Character);
        g.suppress_next_key_down = true;
    } else if (std::strcmp(name, "journal") == 0) {
        g.menu.toggle_or_switch(giltui::MenuTab::Journal);
        g.suppress_next_key_down = true;
    }
}

void BLSE_CALL on_key_down(const char*, const void* payload, size_t size, void*) {
    if (g.suppress_next_key_down) {
        g.suppress_next_key_down = false;
        return;
    }
    if (!g.bridge.is_screen_active()) return;
    char key[64] = {}, ctx[32] = {};
    giltui::parse_nul_field(payload, size, 0, key, sizeof(key));
    giltui::parse_nul_field(payload, size, 1, ctx, sizeof(ctx));
    if (g.cc_drawing) {
        if (g.transition.is_closing()) return;
        if (g.mcm.is_open()) {
            g.mcm.on_key(key);
            sync_esc_block();
            return;
        }
        if (g.cc_name_focus && _stricmp(key, "ESCAPE") == 0) {
            cc_focus_name(false);
            return;
        }
        if (g.cc_view.mode == giltui::CreationView::Mode::Wizard) {
            if (!g.creation.esc_menu_open() && key[0] >= '1' && key[0] <= '4' && key[1] == '\0') {
                // If the player pressed 1..4 on a questionnaire screen and the game did not just handle it
                // synchronously inside Key_Event (e.g. due to a prereq slot gap or KeyLookup mismatch),
                // dispatch the visible answer's exact CharWizBtn<n> command directly.
                const int idx = key[0] - '0';
                const float since = g.cc_has_last_answer
                    ? std::chrono::duration<float>(Clock::now() - g.cc_last_answer_at).count()
                    : 1.0f;
                if (since > 0.08f && idx <= static_cast<int>(g.cc_answer_buttons.size())) {
                    cc_execute({giltui::CreationAction::Kind::Answer, "", idx});
                    return;
                }
            }
            cc_execute(g.creation.on_key(key));
            return;
        }
        if (g.cc_view.mode == giltui::CreationView::Mode::Sheet && !g.acc_open && !g.cc_name_focus && std::strcmp(ctx, "text") != 0)
            cc_execute(g.creation.on_key(key));
        return;
    }
    if (g.front_drawing) {
        if (g.layout_editor.is_open()) {
            g.layout_editor.on_key(key);
            sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
            return;
        }
        if (g.mcm.is_open()) {
            g.mcm.on_key(key);
            sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
            return;
        }
        if (g.front_view.mode == giltui::FrontView::Mode::Menu) {
            if (!g.front_view.dialog_over) {
                press_front_button(g.front.on_key(key, static_cast<int>(g.front_view.buttons.size())));
            } else if (std::strcmp(ctx, "console") != 0 && !g.transition.is_closing()) {
                const bool is_esc = (_stricmp(key, "ESCAPE") == 0);
                const bool is_e = (_stricmp(key, "e") == 0);
                if (is_esc || is_e) {
                    const int flags = current_menu_input_flags();
                    const bool busy = ((flags & BLSE_MENU_INPUT_CAPTURE) != 0) ||
                                      (is_e && (flags & BLSE_MENU_INPUT_TEXT_FOCUS) != 0);
                    if (!busy) {
                        const auto screens = host_open_screens();
                        static const char* const kDialogScreens[] = {"confirm", "notice", "load_game", "save_game", "options"};
                        for (const char* ds : kDialogScreens) {
                            if (std::find(screens.begin(), screens.end(), std::string(ds)) == screens.end()) continue;
                            if (std::strcmp(ds, "options") == 0 && options_is_capturing_key(screen_panels(ds))) break;
                            g.pending_dlg_key = {ds, is_e};
                            break;
                        }
                    }
                }
            }
        }
        return;
    }

    if (g.barter.is_modal()) {
        g.barter.on_key_down(key, ctx);
        return;
    }
    if (g.layout_editor.is_open()) {
        g.layout_editor.on_key(key);
        sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
        return;
    }
    if (g.note_open && _stricmp(key, "ESCAPE") == 0) {
        if (BLSE_HOST_HAS(g.host, close_sign) && g.host->close_sign) {
            g.host->close_sign(g.host->context);
        }
        g.note_open = false;
        g.hud.set_note_open(false);
        sync_esc_block();
        return;
    }
    if (g.barter.is_active()) {
        g.barter.on_key_down(key, ctx);
    }

    if (!g.menu.is_open()) {
        // Tab opens Skyrim-style 4-way Tween Menu during gameplay, blocked during cutscenes.
        if (g.enabled && g.menu_enabled && !g.dialog_open && !g.dialog_live && !is_cutscene_suppressed() &&
            g.bridge.snapshot().in_level != 0 &&
            _stricmp(key, "TAB") == 0 && std::strcmp(ctx, "game") == 0) {
            if (!g.open_game_menus.empty()) {
                refresh_open_menus_from_host();
            }
            if (g.open_game_menus.empty()) {
                g.menu.open(giltui::MenuTab::Tween);
            }
        }
        return;
    }
    g.menu.on_key_down(key, ctx);
}

void BLSE_CALL on_hud_click(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    if (g.console.is_open()) {
        if (g.front_drawing) log_menu_click("click dropped: GiltUI's console is open");
        return;
    }
    char id[64] = {}, btn[32] = {}, xs[32] = {}, ys[32] = {};
    giltui::parse_nul_field(payload, size, 0, id, sizeof(id));
    giltui::parse_nul_field(payload, size, 1, btn, sizeof(btn));
    if (g.cc_drawing) {
        if (g.transition.is_closing()) return;
        if (g.mcm.is_open()) {
            giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
            giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
            g.mcm.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
            sync_esc_block();
            return;
        }
        if (_stricmp(btn, "MOUSE1") == 0) {
            cc_focus_name(!g.creation.esc_menu_open() && std::strcmp(id, "cc.name") == 0);
            cc_execute(g.creation.on_hud_click(id));
        }
        return;
    }
    if (g.front_drawing) {
        if (g.layout_editor.is_open()) {
            giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
            giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
            g.layout_editor.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
            sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
            return;
        }
        if (g.mcm.is_open()) {
            giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
            giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
            g.mcm.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
            sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
            return;
        }
        if (std::strcmp(id, "fe.dlg.act") == 0 && _stricmp(btn, "MOUSE1") == 0) {
            trigger_intercepted_dialog_action();
            return;
        }
        const int b = g.front.on_hud_click(id);
        if (b >= 0 && _stricmp(btn, "MOUSE1") == 0) press_front_button(b);
        return;
    }
    if (g.barter.is_modal()) {
        giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
        giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
        g.barter.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
        return;
    }
    if (g.layout_editor.is_open()) {
        giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
        giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
        g.layout_editor.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
        sync_mcm_esc_block(g.mcm.is_open() || g.layout_editor.is_open());
        return;
    }
    if (!g.menu.is_open()) {
        // The dialogue box: a reply (0-3), or a click anywhere while the NPC is speaking (-2 skips the line).
        const int pick = g.dialog.on_hud_click(id);
        if (pick >= 0 && _stricmp(btn, "MOUSE1") == 0) pick_dialog_reply(pick == giltui::DialogPanel::kSkip ? -2 : pick);
        return;
    }
    giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
    giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
    g.menu.on_hud_click(id, btn, static_cast<float>(std::atof(xs)), static_cast<float>(std::atof(ys)));
}

void BLSE_CALL on_hud_hover(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || g.console.is_open()) return;
    char id[64] = {};
    giltui::parse_nul_field(payload, size, 0, id, sizeof(id));
    if (g.cc_drawing) {
        if (g.mcm.is_open()) g.mcm.on_hud_hover(id);
        else cc_execute(g.creation.on_hud_hover(id));
    } else if (g.front_drawing) {
        if (g.layout_editor.is_open()) g.layout_editor.on_hud_hover(id);
        else if (g.mcm.is_open()) g.mcm.on_hud_hover(id);
        else g.front.on_hud_hover(id);
    } else if (g.layout_editor.is_open()) g.layout_editor.on_hud_hover(id);
    else if (g.barter.is_active()) g.barter.on_hud_hover(id);
    else if (g.menu.is_open()) g.menu.on_hud_hover(id);
    else g.dialog.on_hud_hover(id);
}

void BLSE_CALL on_mouse_move(const char*, const void* payload, size_t size, void*);
// Mouse movement is only asked for while a menu or a shop is open: BLSE follows the pointer several
// times a frame and sends a message for every movement as long as anyone listens.
void sync_mouse_move() {
    static uint64_t token = 0;
    const bool want = g.menu.is_open() || g.barter.is_active();
    if (want == (token != 0)) return;
    if (want) {
        token = g.host->subscribe(g.host->context, BLSE_MSG_MOUSE_MOVE, on_mouse_move, nullptr);
    } else {
        g.host->unsubscribe(g.host->context, token);
        token = 0;
    }
}

void BLSE_CALL on_mouse_move(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || g.console.is_open() || (!g.menu.is_open() && !g.barter.is_active())) return;
    char dxs[32] = {}, dys[32] = {}, xs[32] = {}, ys[32] = {};
    giltui::parse_nul_field(payload, size, 0, dxs, sizeof(dxs));
    giltui::parse_nul_field(payload, size, 1, dys, sizeof(dys));
    giltui::parse_nul_field(payload, size, 2, xs, sizeof(xs));
    giltui::parse_nul_field(payload, size, 3, ys, sizeof(ys));
    const float dx = static_cast<float>(std::atof(dxs));
    const float dy = static_cast<float>(std::atof(dys));
    const float x = static_cast<float>(std::atof(xs));
    const float y = static_cast<float>(std::atof(ys));
    if (g.barter.is_active()) g.barter.on_mouse_move(dx, dy, x, y);
    else g.menu.on_mouse_move(dx, dy, x, y);
}

void BLSE_CALL on_text_changed(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    char id[64] = {}, txt[256] = {};
    giltui::parse_nul_field(payload, size, 0, id, sizeof(id));
    giltui::parse_nul_field(payload, size, 1, txt, sizeof(txt));
    if (g.cc_drawing && std::strcmp(id, "cc.name") == 0) {
        // The name, as typed into GiltUI's input, goes into the game's own field (read on accept).
        if (BLSE_HOST_HAS(g.host, menu_set_text) && g.host->menu_set_text) g.host->menu_set_text(g.host->context, "character", "Name", txt);
        g.cc_refresh = 0.0f;
        return;
    }
    if (g.barter.is_active()) { g.barter.on_text_changed(id, txt); return; }
    if (!g.menu.is_open()) return;
    g.menu.on_text_changed(id, txt);
}

void BLSE_CALL on_text_submit(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    char id[64] = {};
    giltui::parse_nul_field(payload, size, 0, id, sizeof(id));
    if (g.cc_drawing && std::strcmp(id, "cc.name") == 0) { g.cc_name_focus = false; return; }  // Enter: typing ends
    if (g.barter.is_active()) { g.barter.on_text_submit(id); return; }
    if (!g.menu.is_open()) return;
    g.menu.on_text_submit(id);
}

void BLSE_CALL on_text_cancel(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active()) return;
    char id[64] = {};
    giltui::parse_nul_field(payload, size, 0, id, sizeof(id));
    if (g.cc_drawing && std::strcmp(id, "cc.name") == 0) { g.cc_name_focus = false; return; }  // Esc / a click elsewhere
    if (g.barter.is_active()) { g.barter.on_text_cancel(id); return; }
    if (!g.menu.is_open()) return;
    g.menu.on_text_cancel(id);
}

void BLSE_CALL on_before_load(const char*, const void*, size_t, void*) {
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_before_load();
    }
    if (g.bridge.is_screen_active()) {
        if (g.layout_editor.is_open()) g.layout_editor.close();
        if (g.mcm.is_open()) close_mcm();
        if (g.console.is_open()) g.console.close();
        sync_console_pause_and_cursor(false);
        g.menu.force_close_for_game_event();
        g.barter.force_close();
        g.seen_quests.clear();
    }
}

void BLSE_CALL on_before_save(const char*, const void*, size_t, void*) {
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_before_save();
    }
}

void BLSE_CALL on_remote_menu_req(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_world_active() || !payload || size != sizeof(giltui::MenuRequestMsg)) return;
    giltui::MenuRequestMsg req{};
    std::memcpy(&req, payload, sizeof(req));
    if (req.magic != giltui::kMenuProtoMagic || req.version != giltui::kMenuProtoVersion) return;
    g.menu_world.handle_request(req, *g.snap_buf);
    if (static_cast<giltui::MenuOp>(req.op) != giltui::MenuOp::SetFreeze) {
        g.menu_world.send_snapshot(*g.snap_buf);
    }
}

void BLSE_CALL on_remote_menu_snap(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !payload || size != sizeof(giltui::MenuSnapshot)) return;
    std::memcpy(g.snap_buf.get(), payload, sizeof(giltui::MenuSnapshot));
    if (g.snap_buf->magic != giltui::kMenuProtoMagic || g.snap_buf->version != giltui::kMenuProtoVersion) return;
    g.menu.apply_snapshot(*g.snap_buf);
    seed_seen_quests_from_snapshot(*g.snap_buf);
}

void BLSE_CALL on_remote_quest_evt(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_screen_active() || !payload || size != sizeof(QuestEventMsg)) return;
    QuestEventMsg msg{};
    std::memcpy(&msg, payload, sizeof(msg));
    msg.title[sizeof(msg.title) - 1] = '\0';
    handle_screen_quest_event(msg.title, msg.state_id);
}

// Verifies once after the first drawn frame that GDI resolved Cinzel & Cormorant Garamond
// by comparing measured glyph widths against Tahoma; falls back cleanly if unavailable.
void verify_fonts_once() {
    if (g.fonts_verified || !g.host) return;
    float w_cinz = 0.0f, h_cinz = 0.0f, w_tah = 0.0f, h_tah = 0.0f;
    if (!g.canvas.measure_text("BLOODLINES", 24, giltui::theme::kFontDisplayPrimary, 700, 0, w_cinz, h_cinz)) {
        return; // Screen size not ready yet; retry next frame
    }
    g.fonts_verified = true;
    g.canvas.measure_text("BLOODLINES", 24, "Tahoma", 700, 0, w_tah, h_tah);
    bool cinzel_ok = (w_cinz > 0.0f && std::fabs(w_cinz - w_tah) > 0.0005f);

    float w_corm = 0.0f, h_corm = 0.0f;
    g.canvas.measure_text("Santa Monica 19", 24, giltui::theme::kFontDetailPrimary, 400, BLSE_FONT_ITALIC, w_corm, h_corm);
    float w_tah2 = 0.0f, h_tah2 = 0.0f;
    g.canvas.measure_text("Santa Monica 19", 24, "Tahoma", 400, BLSE_FONT_ITALIC, w_tah2, h_tah2);
    bool corm_ok = (w_corm > 0.0f && std::fabs(w_corm - w_tah2) > 0.0005f);

    const char* fdisp = cinzel_ok ? giltui::theme::kFontDisplayPrimary : giltui::theme::kFontDisplayFallback;
    const char* fdet  = corm_ok   ? giltui::theme::kFontDetailPrimary  : giltui::theme::kFontDetailFallback;
    g.hud.set_fonts(fdisp, fdet);
    // The menu's own faces (GiltUI Text / Caps) fall back to the same two when those are missing.
    float w_txt = 0.0f, h_txt = 0.0f;
    g.canvas.measure_text("Santa Monica 19", 24, giltui::theme::kFontTextPrimary, 400, 0, w_txt, h_txt);
    float w_tah3 = 0.0f, h_tah3 = 0.0f;
    g.canvas.measure_text("Santa Monica 19", 24, "Tahoma", 400, 0, w_tah3, h_tah3);
    const bool text_ok = (w_txt > 0.0f && std::fabs(w_txt - w_tah3) > 0.0005f);
    g.menu.set_fonts(fdisp, fdet, text_ok ? giltui::theme::kFontTextPrimary : fdet,
                     text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    g.barter.set_fonts(fdisp, fdet, text_ok ? giltui::theme::kFontTextPrimary : fdet,
                       text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    const char* dlg_text = text_ok ? giltui::theme::kFontTextPrimary : fdet;
    g.dialog.set_fonts(dlg_text, text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    float w_tah_dlg = 0.0f, h_tah_dlg = 0.0f;
    g.canvas.measure_text("With me at your side", 24, "Tahoma", 400, 0, w_tah_dlg, h_tah_dlg);
    auto verify_face = [&](const char* face) -> const char* {
        float wf = 0.0f, hf = 0.0f;
        g.canvas.measure_text("With me at your side", 24, face, 400, 0, wf, hf);
        return (wf > 0.0f && std::fabs(wf - w_tah_dlg) > 0.0005f) ? face : dlg_text;
    };
    g.dialog.set_stylized_faces(verify_face(giltui::theme::kFontDlgSeduction),
                                verify_face(giltui::theme::kFontDlgIntimidation),
                                verify_face(giltui::theme::kFontDlgPresence),
                                verify_face(giltui::theme::kFontDlgDominate),
                                verify_face(giltui::theme::kFontDlgMadness));
    g.front.set_fonts(text_ok ? giltui::theme::kFontTextPrimary : fdet, text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    g.creation.set_fonts(text_ok ? giltui::theme::kFontTextPrimary : fdet, text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    g.mcm.set_fonts(text_ok ? giltui::theme::kFontTextPrimary : fdet, text_ok ? giltui::theme::kFontCapsPrimary : fdisp);
    g.console.set_fonts(fdisp, text_ok ? giltui::theme::kFontTextPrimary : fdet);

    if (g.host->log) {
        char msg[160];
        std::snprintf(msg, sizeof(msg), "GiltUI fonts verified: Cinzel=%s Cormorant=%s",
                      cinzel_ok ? "ok" : "fallback", corm_ok ? "ok" : "fallback");
        g.host->log(msg);
    }
}

void BLSE_CALL on_game_frame(const char*, const void*, size_t, void*) {
    float dt = step_dt();
    g.paints_without_frame = 0;
    tick_console_still(dt);

    if (g.bridge.is_world_active()) {
        g.bridge.on_world_frame(dt);
        g.menu_world.on_world_frame();
    }

    if (g.bridge.is_screen_active()) screen_frame(dt);
}

// A tutorial popup pauses the game, and in one process the server then runs no frames: without this the popup would
// never appear (the game's own is hidden) and the game would look frozen. Called at every painted frame.
bool popup_waits_for_frame() {
    // (In the split the world goes on, and at a high frame rate a few paints pass between two of its frames.)
    const auto now = Clock::now();
    if (++g.paints_without_frame < 3 || (g.has_last_frame && now - g.last_frame < std::chrono::milliseconds(100)) || !g.enabled || g.bridge.snapshot().in_level == 0) return false;
    if (!g.host || !BLSE_HOST_HAS(g.host, sign_state) || !g.host->sign_state) return false;
    static BLSE_SignState st; // BLSE clears it
    st.struct_size = sizeof(st);
    return g.host->sign_state(g.host->context, &st) && st.active;
}

// What the window shows during play: once per game frame, or per painted frame while a popup pauses the game.
void screen_frame(float dt) {
    load_language_once();
    sync_mouse_move();
    g.suppress_next_key_down = false;

    if (g.vanilla_char_handoff && g.vanilla_char_handoff_timer > 0.0f) {
        g.vanilla_char_handoff_timer -= dt;
        if (g.vanilla_char_handoff_timer <= 0.0f) {
            g.vanilla_char_handoff = false;
            g.vanilla_char_handoff_timer = 0.0f;
            sync_menu_blocks();
        }
    }

    if (!g.barter.is_active()) g.barter.tick_idle(dt);

    if (!g.enabled) {
        g.menu.force_close_for_game_event();
        g.barter.force_close();
        g.canvas.clear_all();
        apply_vanilla_hud_parts(0);
        if (g.note_open) {  // the note stays the game's own: give Escape back to it
            g.note_open = false;
            g.hud.set_note_open(false);
            sync_esc_block();
        }
        sync_dialog_cursor(false);
        return;
    }

    verify_fonts_once();
    if (g.front_drawing) return; // the main menu / Esc menu / loading screen is drawn at blse.ui_frame
    if (g.cc_drawing) return;    // so are the creation screens (clearing them here re-made every element each frame,
                                 // and the name input lost what was typed)

    const giltui::HudSnapshot& snap = g.bridge.snapshot();
    bool show_hud = (snap.in_level != 0) || g.hud.demo_mode() || g.menu.is_open();
    if (!show_hud) {
        if (g.transition.active()) {
            giltui::UiViewport vp = current_viewport();
            g.canvas.begin_frame(vp);
            g.transition.update_and_draw(g.canvas, dt);
            g.canvas.end_frame();
        } else {
            g.canvas.clear_all();
        }
        sync_dialog_cursor(false);
        if (snap.in_level == 0) {
            apply_vanilla_hud_parts(0);
        }
        return;
    }

    apply_vanilla_hud_parts(desired_hud_parts_mask());
    sync_menu_blocks();

    giltui::UiViewport vp = current_viewport();

    if (g.layout_editor.is_open()) {
        float mx = 0.0f, my = 0.0f;
        const bool have_cursor = BLSE_HOST_HAS(g.host, hud_cursor_pos) && g.host->hud_cursor_pos &&
                                 g.host->hud_cursor_pos(g.host->context, &mx, &my) != 0;
        const int primary_vk = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        const bool m1_down = have_cursor && (GetAsyncKeyState(primary_vk) & 0x8000) != 0;
        g.canvas.begin_frame(vp);
        g.layout_editor.draw(g.canvas, dt, mx, my, m1_down);
        if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
        g.transition.update_and_draw(g.canvas, dt);
        g.canvas.end_frame();
        sync_dialog_cursor(true);
        return;
    }

    // Auto-close the MenuSuite if a cutscene begins while a menu is open.
    const bool game_suppressed = is_cutscene_suppressed();
    if (g.menu.is_open() && game_suppressed) {
        g.menu.force_close_for_game_event();
    }

    // SkyUI Barter / Shop screen AND Fallout 4 / Skyrim QuickLoot container widget.
    // Note: VTMB sets HideHud (game_suppressed) while VBarterUI is open in Shop/Loot mode, so modal
    // Shop/Loot must NOT be blocked by game_suppressed; only non-blocking Hover QuickLoot is gated by it.
    bool hover_quickloot_ready = false;
    bool quick_take_hold = false;
    bool only_inv_menu = false;
    {
        BLSE_BarterState& bst = *g.barter_buf; // BLSE clears it (about 96 KB: not twice, every frame)
        bst.struct_size = sizeof(bst);
        bool has_barter = false;
        if (g.menu_enabled && g.host && BLSE_HOST_HAS(g.host, barter_state) && g.host->barter_state) {
            if (g.host->barter_state(g.host->context, &bst) && bst.active) {
                has_barter = true;
            }
        }
        bool blocked_by_other = false;
        for (const auto& mname : g.open_game_menus) {
            if (mname != "inventory" && mname != "dialog") { blocked_by_other = true; break; }
        }
        only_inv_menu = (g.open_game_menus.size() == 1 && g.open_game_menus.count("inventory") != 0);
        quick_take_hold = g.barter.in_quick_take_hold() && !blocked_by_other &&
                          !g.menu.is_open() && !g.dialog_open && !g.dialog_live;

        const bool is_modal_mode = has_barter &&
            (bst.mode == BLSE_BARTER_MODE_SHOP || bst.mode == BLSE_BARTER_MODE_LOOT || bst.mode == BLSE_BARTER_MODE_NONE);
        const bool is_hover_mode = has_barter && bst.mode == BLSE_BARTER_MODE_HOVER_LOOT;

        if (is_modal_mode && !blocked_by_other) {
            if (g.menu.is_open()) g.menu.force_close_for_game_event();
            g.barter.set_one_melee_each(snap.one_melee_each != 0);
            g.barter.sync_state(bst);
            if (g.barter.is_modal()) {
                sync_dialog_cursor(false);
                g.canvas.begin_frame(vp);
                if (g.barter.is_quickloot()) {
                    // Compact QuickLoot floats over the live world & unobtrusive HUD
                    giltui::HudSnapshot live = snap;
                    read_selection_state(live);
                    g.hud.update_and_draw(g.canvas, live, dt, false, false);
                }
                g.barter.update_and_draw(g.canvas, dt);
                if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
                g.transition.update_and_draw(g.canvas, dt);
                g.canvas.end_frame();
                return;
            }
        } else if (is_hover_mode && (!game_suppressed || quick_take_hold) &&
                   (g.open_game_menus.empty() || (quick_take_hold && only_inv_menu)) &&
                   !g.menu.is_open() && !g.dialog_open && !g.dialog_live) {
            g.barter.sync_state(bst);
            hover_quickloot_ready = g.barter.is_active();
        } else if (g.barter.is_active()) {
            if (quick_take_hold && (g.open_game_menus.empty() || only_inv_menu)) {
                std::memset(&bst, 0, sizeof(bst));
                bst.struct_size = sizeof(bst);
                g.barter.sync_state(bst);
                hover_quickloot_ready = g.barter.is_active() && !g.barter.is_modal();
            } else {
                g.barter.force_close();
            }
        }
    }

    // The dialogue box: during a conversation it is all GiltUI draws (the game lists the conversation
    // as a screen; the HUD stays hidden as in the game).
    giltui::DialogView dview;
    if (!read_dialog_view(dview, dt)) dview.active = false;
    const bool live_now = dview.active && !g.dialog_demo;
    if (live_now != g.dialog_live) {
        g.dialog_live = live_now;
        sync_menu_blocks();
    }
    const bool allow_hud_during_quick_hold = hover_quickloot_ready && quick_take_hold && only_inv_menu;
    if (!g.open_game_menus.empty() && !g.hud.demo_mode() && !allow_hud_during_quick_hold) {
        const bool only_dialog = g.open_game_menus.size() == 1 && g.open_game_menus.count("dialog") != 0;
        if (only_dialog && (dview.active || g.dialog.visible())) {
            g.canvas.begin_frame(vp);
            g.dialog.update_and_draw(g.canvas, dview, dt);
            if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
            g.transition.update_and_draw(g.canvas, dt);
            g.canvas.end_frame();
            sync_dialog_cursor(dview.active && g.dialog.wants_cursor());
            return;
        }
        sync_dialog_cursor(false);
        if (g.transition.active()) {
            g.canvas.begin_frame(vp);
            g.transition.update_and_draw(g.canvas, dt);
            g.canvas.end_frame();
        } else {
            g.canvas.clear_all();
        }
        return;
    }

    giltui::HudSnapshot live = snap; // plus the window-only selection state
    read_selection_state(live);
    {
        static giltui::SubtitleView sv; // only the first `count` lines count
        const int before = sv.count;
        sv.count = 0;
        if (g.host && BLSE_HOST_HAS(g.host, subtitle_state) && g.host->subtitle_state) {
            static BLSE_SubtitleState st; // BLSE clears it
            st.struct_size = sizeof(st);
            if (g.host->subtitle_state(g.host->context, &st) && st.line_count > 0) {
                sv.count = std::clamp(st.line_count, 0, static_cast<int>(BLSE_SUBTITLE_MAX_LINES));
                for (int i = 0; i < sv.count; ++i) {
                    std::snprintf(sv.lines[i].text, sizeof(sv.lines[i].text), "%s", st.lines[i].text);
                    sv.lines[i].alpha = st.lines[i].alpha;
                    sv.lines[i].r = st.lines[i].r;
                    sv.lines[i].g = st.lines[i].g;
                    sv.lines[i].b = st.lines[i].b;
                }
            }
        }
        if (sv.count || before) g.hud.set_subtitles(sv);
    }
    {
        giltui::TutorialPopupView tv;
        bool note_now = false;
        if (g.host && BLSE_HOST_HAS(g.host, sign_state) && g.host->sign_state) {
            static BLSE_SignState st; // BLSE clears it
            st.struct_size = sizeof(st);
            if (g.host->sign_state(g.host->context, &st) && st.active) {
                if (st.is_popup && st.text[0]) {
                    tv.active = true;
                    tv.alpha = st.alpha;
                    if (g.tut_cache_bg != st.background || g.tut_cache_raw_text != st.text) {
                        g.tut_cache_bg = st.background;
                        g.tut_cache_raw_text = st.text;
                        g.tut_cache_title = format_popup_title(st.background);
                        // Clean tutorial popup copy: strip "(default key MOUSE...)" hints and stray whitespace.
                        std::string cleaned = st.text;
                        for (;;) {
                            std::string low = cleaned;
                            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                            size_t pos = low.find("(default key mouse");
                            if (pos == std::string::npos) break;
                            size_t end = cleaned.find(')', pos);
                            if (end == std::string::npos) {
                                end = cleaned.find_first_of(".\r\n", pos);
                                if (end == std::string::npos) end = cleaned.size();
                            } else {
                                ++end;
                            }
                            if (pos > 0 && cleaned[pos - 1] == ' ') --pos;
                            cleaned.erase(pos, end - pos);
                        }
                        g.tut_cache_cleaned = std::move(cleaned);
                    }
                    tv.title = g.tut_cache_title;
                    tv.text = g.tut_cache_cleaned;
                    tv.prompt = st.prompt;
                } else if (!st.is_popup) {
                    note_now = true;
                }
            }
        }
        if (note_now != g.note_open) {
            if (note_now && g.last_note_target_ent > 0) {
                if (g.read_world_notes.insert(lower_ascii_str(g.console_map_name.c_str()) + "#" + std::to_string(g.last_note_target_ent)).second) {
                    ++g.read_gen;
                }
            }
            g.note_open = note_now;
            sync_esc_block();
        }
        g.hud.set_note_open(note_now);
        g.hud.set_tutorial_popup(tv);
    }
    {
        bool interactable = false;
        bool stealth_kill = false;
        bool npc_target = false;
        bool aiming_sights = false;
        bool third_person = false, game_crosshair = false;
        giltui::FeedingBarView fv;
        giltui::ProgressBarView pv;
        const giltui::PickupPromptView no_prompt;
        const giltui::PickupPromptView* prompt = &no_prompt;
        std::vector<giltui::StatusEffectView> status_effects;
        if (g.host && BLSE_HOST_HAS(g.host, hud_live_state) && g.host->hud_live_state) {
            static BLSE_HudLiveState ls; // BLSE clears it
            ls.struct_size = sizeof(ls);
            if (g.host->hud_live_state(g.host->context, &ls)) {
                third_person = ls.third_person != 0;
                game_crosshair = ls.crosshair != 0;
                // Show crosshair interactable ring on doors, containers, pickups, props, switches, and
                // stealth-kill assassination targets (19=stealth_succeed, 20=stealth_chance),
                // explicitly excluding talkable NPCs (CHudUseIcon 14=Talk_Female, 15=Talk_Male).
                interactable = (ls.use_target > 0 && ((ls.use_icon > 0 && ls.use_icon != 14 && ls.use_icon != 15) || ls.pickup_active != 0));
                npc_target = (ls.use_target > 0 && (ls.use_icon == 14 || ls.use_icon == 15));
                stealth_kill = (ls.use_target > 0 && (ls.use_icon == 19 || ls.use_icon == 20));
                aiming_sights = (ls.aiming_sights != 0);
                fv.active = (ls.feeding_active != 0);
                fv.is_feeding = (ls.is_feeding != 0);
                fv.ratio = ls.feeding_ratio;
                fv.blood = ls.feeding_blood;
                fv.max_blood = ls.feeding_max;
                pv.active = (ls.progress_active != 0);
                pv.percent = ls.progress_percent;
                pv.difficulty = ls.progress_difficulty;
                pv.failed = ls.progress_failed;
                pv.flags = ls.progress_flags;
                pv.label = ls.progress_label;

                // Track the last targeted world note/readable entity so opening CSignUI marks it as read.
                if (ls.use_target > 0 && (ls.use_icon == 18 || ls.use_icon == 40 || ls.use_icon == 41 || ls.use_icon == 46)) {
                    g.last_note_target_ent = ls.use_target;
                }

                // Populate World Pickup & Interactable Info prompt (MoreHUD-inspired, VTMB-authentic).
                // Cached across frames while the aimed entity / pickup metadata is unchanged.
                const bool has_look_target = (live.look_target[0] != '\0');
                auto& pc = g.pickup_cache;
                const bool cache_hit = pc.valid &&
                    pc.pickup_active == ls.pickup_active &&
                    pc.pickup_worth == ls.pickup_worth &&
                    pc.pickup_count == ls.pickup_count &&
                    pc.pickup_flags == ls.pickup_flags &&
                    pc.use_target == ls.use_target &&
                    pc.use_icon == ls.use_icon &&
                    pc.use_hl_type == ls.use_hl_type &&
                    pc.has_look_target == has_look_target &&
                    pc.read_gen == g.read_gen &&
                    std::strcmp(pc.use_key, ls.use_key) == 0 &&
                    (ls.pickup_active == 0 || (std::strcmp(pc.pickup_class, ls.pickup_class) == 0 &&
                                               std::strcmp(pc.pickup_name, ls.pickup_name) == 0)) &&
                    (ls.pickup_active != 0 || pc.map_name == g.console_map_name);

                if (!cache_hit) {
                    giltui::PickupPromptView pkv;
                    auto upper_str = [](const std::string& s) {
                        std::string out = s;
                        for (char& ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                        return out;
                    };
                    auto humanize_power = [](const std::string& raw) {
                        std::string out;
                        for (size_t i = 0; i < raw.size(); ++i) {
                            const unsigned char c = static_cast<unsigned char>(raw[i]);
                            if (c == '_' || c == '-') { out.push_back(' '); continue; }
                            if (i > 0 && std::isupper(c) && std::islower(static_cast<unsigned char>(raw[i - 1]))) {
                                out.push_back(' ');
                            }
                            out.push_back(static_cast<char>(std::toupper(c)));
                        }
                        if (out == "THAUM DAMAGE") return std::string("THAUMATURGY");
                        if (out == "HEAL RATE") return std::string("HEALING");
                        if (out == "PASSIVE DURATIONS") return std::string("DISCIPLINE DURATION");
                        return out;
                    };
                    const std::string key_lbl = ls.use_key[0] ? std::string(ls.use_key) : std::string("E");
                    if (ls.pickup_active != 0 && ls.pickup_class[0]) {
                        const auto& meta = g.menu.catalog().item_meta(ls.pickup_class);
                        const bool is_ammo = (ls.pickup_flags & BLSE_PICKUP_AMMO) != 0;
                        const bool is_owned = (ls.pickup_flags & BLSE_PICKUP_OWNED) != 0;
                        const bool is_full = (ls.pickup_flags & BLSE_PICKUP_FULL) != 0;
                        const std::string low_cls = lower_ascii_str(ls.pickup_class);

                        pkv.active = true;
                        pkv.is_item = true;
                        pkv.key_label = key_lbl;
                        pkv.action_verb = "Take";
                        pkv.name = ls.pickup_name[0] ? std::string(ls.pickup_name) : meta.display_name;
                        pkv.worth = (ls.pickup_worth > 0) ? ls.pickup_worth : (is_ammo ? 0 : meta.worth);
                        pkv.count = std::max(1, static_cast<int>(ls.pickup_count));
                        pkv.is_full = is_full;
                        pkv.is_owned = !is_ammo && !is_full && is_owned;
                        pkv.accent_crimson = is_full;

                        if (is_ammo) {
                            pkv.category = "AMMO";
                        } else if (!meta.upgrade_ability.empty()) {
                            std::string ab = meta.upgrade_ability;
                            for (const auto& def : giltui::kAbilityDefs) {
                                if (_stricmp(def.internal_name, ab.c_str()) == 0) { ab = def.display_name; break; }
                            }
                            pkv.skill_book = upper_str(ab);
                            if (meta.knowledge_min > 0) {
                                pkv.stat2_label = "RESEARCH";
                                pkv.stat2_value = std::to_string(meta.knowledge_min);
                            }
                            pkv.category = "SKILL BOOK";
                            pkv.is_read = (g.read_books.count(low_cls) != 0);
                        } else if (meta.armor_rating > 0) {
                            pkv.stat_label = "ARMOR";
                            pkv.stat_value = std::to_string(meta.armor_rating);
                            if (meta.dex_penalty < 0) {
                                pkv.stat2_label = "DEX";
                                pkv.stat2_value = std::to_string(meta.dex_penalty);
                            }
                            pkv.category = "ARMOR";
                        } else if (meta.dmg_num > 0) {
                            pkv.stat_label = "DAMAGE";
                            pkv.stat_value = std::to_string(meta.dmg_num) + " " + upper_str(meta.dmg_type.empty() ? "Lethal" : meta.dmg_type);
                            pkv.category = upper_str(meta.type_label);
                        } else if (meta.blood_restored > 0) {
                            pkv.stat_label = "BLOOD";
                            pkv.stat_value = "+" + std::to_string(meta.blood_restored);
                            pkv.category = "BLOOD";
                        } else if (!meta.occult_power.empty()) {
                            pkv.stat_label = "OCCULT";
                            pkv.stat_value = humanize_power(meta.occult_power);
                            pkv.category = "OCCULT";
                        } else {
                            pkv.category = meta.is_quest ? "QUEST" : upper_str(meta.type_label);
                            if (meta.is_readable) {
                                pkv.is_read = (g.read_books.count(low_cls) != 0);
                            }
                        }
                    } else if (ls.use_target > 0 && ls.use_icon != 6 && ls.use_icon != 14 && ls.use_icon != 15 &&
                               ls.use_icon != 19 && ls.use_icon != 20 && ls.use_icon != 62 && ls.use_icon != 63 &&
                               !has_look_target) {
                        const std::string note_key = lower_ascii_str(g.console_map_name.c_str()) + "#" + std::to_string(ls.use_target);
                        auto set_interact = [&](const char* verb, bool crimson = false, bool check_read = false, bool is_grab = false) {
                            pkv.active = true;
                            pkv.is_item = false;
                            pkv.is_grab = is_grab;
                            pkv.key_label = key_lbl;
                            pkv.action_verb = verb;
                            pkv.name.clear(); // Action-only prompt for world interactables & throwables (no "Object"/"Door" line)
                            pkv.accent_crimson = crimson;
                            if (check_read) pkv.is_read = (g.read_world_notes.count(note_key) != 0);
                        };
                        // The item of that name is another word in most languages.
                        const std::string pick = giltui::lang::tr(std::string("Lockpick (action)"));
                        if (ls.use_icon == 18 || ls.use_icon == 40 || ls.use_icon == 41 || ls.use_icon == 46) set_interact("Read", false, true);
                        else if (ls.use_hl_type == 2 || ls.use_icon == 3 || ls.use_icon == 53 || ls.use_icon == 54) set_interact(pick == "Lockpick (action)" ? "Lockpick" : pick.c_str(), true);
                        else if (ls.use_icon == 4 || ls.use_icon == 5 || ls.use_icon == 39) set_interact("Unlock", true);
                        else if (ls.use_icon == 30) set_interact("Locked", true);
                        else if (ls.use_hl_type == 3 || ls.use_icon == 10 || ls.use_icon == 59 || ls.use_icon == 45) set_interact("Open");
                        else if (ls.use_icon == 13 || ls.use_icon == 60) set_interact("Enter");
                        else if (ls.use_icon == 7 || ls.use_icon == 2 || ls.use_icon == 8 || ls.use_icon == 47) set_interact("Use");
                        else if (ls.use_icon == 12 || ls.use_icon == 64 || (ls.use_icon >= 21 && ls.use_icon <= 36) || ls.use_icon == 49) set_interact("Activate");
                        else if (ls.use_icon == 65) set_interact("Turn");
                        else if (ls.use_icon == 9) set_interact("Grab", false, false, true);
                        else if (ls.use_icon == 17) set_interact("Plant");
                        else if (ls.use_icon == 50 || ls.use_icon == 51 || ls.use_icon == 56 || ls.use_icon == 57) set_interact("Inspect");
                        else if (ls.use_icon == 38 || ls.use_icon == 43 || ls.use_icon == 44) set_interact("Play");
                        else if (ls.use_icon == 55) set_interact("Break");
                        else if (ls.use_icon == 72) set_interact("Push");
                    }
                    pc.valid = true;
                    pc.pickup_active = ls.pickup_active;
                    std::strncpy(pc.pickup_class, ls.pickup_class, sizeof(pc.pickup_class) - 1);
                    pc.pickup_class[sizeof(pc.pickup_class) - 1] = '\0';
                    std::strncpy(pc.pickup_name, ls.pickup_name, sizeof(pc.pickup_name) - 1);
                    pc.pickup_name[sizeof(pc.pickup_name) - 1] = '\0';
                    pc.pickup_worth = ls.pickup_worth;
                    pc.pickup_count = ls.pickup_count;
                    pc.pickup_flags = ls.pickup_flags;
                    pc.use_target = ls.use_target;
                    pc.use_icon = ls.use_icon;
                    pc.use_hl_type = ls.use_hl_type;
                    std::strncpy(pc.use_key, ls.use_key, sizeof(pc.use_key) - 1);
                    pc.use_key[sizeof(pc.use_key) - 1] = '\0';
                    pc.has_look_target = has_look_target;
                    pc.read_gen = g.read_gen;
                    pc.map_name = g.console_map_name;
                    pc.view = std::move(pkv);
                }
                prompt = &pc.view;
                if (g.status_widgets && ls.status_effect_count > 0) {
                    const int cnt = std::min(static_cast<int>(ls.status_effect_count), static_cast<int>(BLSE_MAX_STATUS_EFFECTS));
                    status_effects.reserve(static_cast<size_t>(cnt));
                    for (int i = 0; i < cnt; ++i) {
                        const BLSE_StatusEffect& se = ls.status_effects[i];
                        if (!se.icon[0]) continue;
                        giltui::StatusEffectView ev;
                        ev.icon = se.icon;
                        ev.label = se.label;
                        ev.remaining = se.remaining;
                        ev.duration = se.duration;
                        ev.is_debuff = (se.is_debuff != 0);
                        ev.amount = se.amount;
                        status_effects.push_back(std::move(ev));
                    }
                }
                // True live discipline timer sync from client.dll's engine clock + active discipline timers:
                // replaces wall-clock stats.txt guesses so pause, recast, save-load, and duration modifiers stay exact.
                if (ls.active_disc_count > 0) {
                    const int acnt = std::min(static_cast<int>(ls.active_disc_count), static_cast<int>(BLSE_MAX_ACTIVE_DISCS));
                    const char* sel_canon = live.selected_disc[0] ? giltui::canonical_discipline(live.selected_disc) : nullptr;
                    const char* act_canon = live.active_disc[0] ? giltui::canonical_discipline(live.active_disc) : nullptr;
                    const BLSE_ActiveDiscipline* picked = nullptr;
                    if (sel_canon) {
                        for (int i = 0; i < acnt; ++i) {
                            if (std::strcmp(giltui::canonical_discipline(ls.active_discs[i].name), sel_canon) == 0) {
                                picked = &ls.active_discs[i];
                                break;
                            }
                        }
                    }
                    if (!picked && act_canon) {
                        for (int i = 0; i < acnt; ++i) {
                            if (std::strcmp(giltui::canonical_discipline(ls.active_discs[i].name), act_canon) == 0) {
                                picked = &ls.active_discs[i];
                                break;
                            }
                        }
                    }
                    if (!picked) {
                        for (int i = 0; i < acnt; ++i) {
                            if (ls.active_discs[i].duration > 0.05f) { picked = &ls.active_discs[i]; break; }
                        }
                    }
                    if (!picked) picked = &ls.active_discs[0];
                    if (picked && picked->name[0]) {
                        std::snprintf(live.active_disc, sizeof(live.active_disc), "%s", picked->name);
                        live.active_disc_level = picked->level;
                        if (picked->duration > 0.05f) {
                            live.disc_duration = picked->duration;
                            live.disc_remaining = picked->remaining;
                        }
                    }
                } else {
                    // Client confirms no active discipline is running: clear any stale active ring immediately.
                    live.active_disc[0] = '\0';
                    live.active_disc_level = 0;
                    live.disc_duration = 0.0f;
                    live.disc_remaining = 0.0f;
                }
            }
        }
        g.hud.set_interactable(interactable, stealth_kill, npc_target);
        g.hud.set_aiming_sights(aiming_sights);
        g.hud.set_view(third_person, game_crosshair);
        g.hud.set_feeding_state(fv);
        g.hud.set_progress_bar(pv);
        g.hud.set_pickup_prompt(*prompt);
        g.hud.set_status_effects(std::move(status_effects));
    }

    g.canvas.begin_frame(vp);
    if (g.menu.is_open()) {
        g.menu.set_active_weapon_ammo(live.weapon_class, live.ammo_clip, live.ammo_mag_size, live.ammo_reserve);
        g.menu.update_and_draw(g.canvas, dt);
    } else if (dview.active && !g.dialog_demo) {
        // A conversation: only the dialogue box (the game hides its HUD too). The conversation is not always
        // reported as a screen, so this does not rely on the "dialog" menu event.
        g.dialog.update_and_draw(g.canvas, dview, dt);
    } else {
        const bool paused_by_menu = (!g.open_game_menus.empty() && !allow_hud_during_quick_hold);
        const bool suppressed_now = (game_suppressed && !quick_take_hold);
        g.hud.update_and_draw(g.canvas, live, dt, paused_by_menu, suppressed_now);
        if (hover_quickloot_ready && g.barter.is_active() && !g.barter.is_modal()) {
            g.barter.update_and_draw(g.canvas, dt);
        }
        g.dialog.update_and_draw(g.canvas, dview, dt); // fading out after the conversation (or the demo)
    }
    if (g.console.is_visible()) g.console.update_and_draw(g.canvas, build_console_context(), dt);
    g.transition.update_and_draw(g.canvas, dt);
    g.canvas.end_frame();
    sync_dialog_cursor(!g.menu.is_open() && dview.active && g.dialog.wants_cursor());

    if (g.menu.is_open() && g.canvas.active_element_count() > 400 && !g.logged_budget_warn && g.host && g.host->log) {
        g.logged_budget_warn = true;
        char msg[128];
        std::snprintf(msg, sizeof(msg), "GiltUI warning: menu element count %u exceeded 400 budget",
                      static_cast<unsigned>(g.canvas.active_element_count()));
        g.host->log(msg);
    }
}

// ---- Tutorial popups keep the view
// While a popup (vampire.dll's CGameSign) is up, the game turns the player's view to a point it noted when
// the popup opened: 2000 units ahead of the eyes. It takes "ahead" from CBaseCombatCharacter::
// BodyDirection2D, which has no up or down, so the camera went level at every popup. The point is noted
// again here with BodyDirection3D, the player's real view: the camera stays where it is.
constexpr const char* kSignStartPattern =
    "83 EC 24 56 57 8B 7C 24 30 8B F1 57 E8 ?? ?? ?? ?? 57 8B CE E8 ?? ?? ?? ?? 8B 07 8D 4C 24 14 51 8B CF FF 90 C0 05 00 00";
constexpr size_t kSlotEyePosition = 0x304 / 4, kSlotBodyDirection3D = 0x5C4 / 4;
constexpr size_t kOffSignLookAt = 0x464;
typedef float*(__fastcall* SignStartFn)(void*, void*, void*);
SignStartFn g_original_sign_start = nullptr;
bool g_sign_start_tried = false;

void note_sign_look_at(void* sign, void* player) {
    typedef float*(__fastcall* VectorFn)(void*, void*, float*);
    __try {
        VectorFn* vt = *reinterpret_cast<VectorFn**>(player);
        float dir[3] = {}, eye[3] = {};
        vt[kSlotBodyDirection3D](player, nullptr, dir);
        vt[kSlotEyePosition](player, nullptr, eye);
        const float length2 = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
        if (!(length2 > 0.9f && length2 < 1.1f)) return; // not a direction: the game's own point stays
        float* at = reinterpret_cast<float*>(static_cast<unsigned char*>(sign) + kOffSignLookAt);
        for (int i = 0; i < 3; ++i) at[i] = eye[i] + dir[i] * 2000.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
float* __fastcall hook_sign_start(void* sign, void* edx, void* player) {
    float* r = g_original_sign_start(sign, edx, player);
    if (sign && player) note_sign_look_at(sign, player);
    return r;
}
void install_sign_view_hook() {
    if (g_sign_start_tried || !g.host || !g.bridge.is_world_active() || !BLSE_HOST_HAS(g.host, find_pattern) ||
        !g.host->hook_function || !g.host->find_pattern) return;
    g_sign_start_tried = true; // once per engine start
    void* target = nullptr;
    int r = g.host->find_pattern(g.host->context, "vampire.dll", kSignStartPattern, &target);
    if (r == 1 && target) {
        static const unsigned char expected[9] = {0x83, 0xEC, 0x24, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x30};
        void* original = nullptr;
        r = g.host->hook_function(g.host->context, target, expected, sizeof(expected), reinterpret_cast<void*>(&hook_sign_start), &original);
        if (r == BLSE_HOOK_OK) g_original_sign_start = reinterpret_cast<SignStartFn>(original);
    } else r = 0;
    if (g.host->log) g.host->log(r == BLSE_HOOK_OK ? "GiltUI: tutorial popups keep the camera where it is"
                                                   : "GiltUI: tutorial popups level the camera (the game's code differs)");
}

// ---- Dropped items stay on the ground
// A dropped item can be touched again after 1.5 seconds. If the player still has one of the same stackable
// kind (blood packs, melee weapons that stack), the touch alone put it back into the stack: what was dropped
// at the player's feet vanished. Stackable items are now only taken with the use key, like all others.
constexpr const char* kItemTouchPattern =
    "8B 44 24 04 56 57 8B F9 85 C0 74 27 8B B0 A8 00 00 00 85 F6 74 1D 6A 00 6A 00 6A 00 57 8B CE E8 ?? ?? ?? ?? "
    "84 C0 74 0B 8B 07 56 8B CF FF 90 54 05 00 00";
constexpr size_t kSlotIsStackable = 0x5CC / 4;
typedef void(__fastcall* ItemTouchFn)(void*, void*, void*);
ItemTouchFn g_original_item_touch = nullptr;
bool g_item_touch_tried = false;

bool item_is_stackable(void* item) {
    typedef bool(__fastcall* BoolFn)(void*, void*);
    __try {
        return (*reinterpret_cast<BoolFn**>(item))[kSlotIsStackable](item, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void __fastcall hook_item_touch(void* item, void* edx, void* other) {
    if (item && other && item_is_stackable(item)) return;
    g_original_item_touch(item, edx, other);
}
void install_item_touch_hook() {
    if (g_item_touch_tried || !g.host || !g.bridge.is_world_active() || !BLSE_HOST_HAS(g.host, find_pattern) ||
        !g.host->hook_function || !g.host->find_pattern) return;
    g_item_touch_tried = true; // once per engine start
    void* target = nullptr;
    int r = g.host->find_pattern(g.host->context, "vampire.dll", kItemTouchPattern, &target);
    if (r == 1 && target) {
        static const unsigned char expected[8] = {0x8B, 0x44, 0x24, 0x04, 0x56, 0x57, 0x8B, 0xF9};
        void* original = nullptr;
        r = g.host->hook_function(g.host->context, target, expected, sizeof(expected), reinterpret_cast<void*>(&hook_item_touch), &original);
        if (r == BLSE_HOOK_OK) g_original_item_touch = reinterpret_cast<ItemTouchFn>(original);
    } else r = 0;
    if (g.host->log) g.host->log(r == BLSE_HOOK_OK ? "GiltUI: dropped stackable items stay on the ground"
                                                   : "GiltUI: dropped stackable items may return to the inventory (the game's code differs)");
}

// ---- Dropped items land in front of the player
// The game lets a dropped item start at the player's feet, inside the body and the ground: the physics push
// it out, high up and in any direction. Here it starts in front of the chest and gets a light push forward.
// Where a wall is too near, the next free direction is taken.
constexpr const char* kItemDropPattern =
    "83 EC 1C A1 ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? 56 57 8B F9 8B 0D ?? ?? ?? ?? 89 4C 24 10 8B CF 89 44 24 0C 89 54 24 14 "
    "E8 ?? ?? ?? ?? 85 C0 74 0B 8B CF E8 ?? ?? ?? ?? 8B F0 EB 37 8B 8F 7C 03 00 00 83 F9 FF 74 22 8B 15";
constexpr size_t kOffDropEntityList = 0x47;                        // the entity list's address in that code
constexpr size_t kOffItemOwner = 0x88C, kOffItemCreator = 0x37C;   // handles
constexpr size_t kOffCharacter = 0x9C, kOffPlayer = 0xA8;          // CBaseEntity -> its character, its player
constexpr size_t kSlotSetOrigin = 0x360 / 4, kSlotOrigin = 0x364 / 4, kSlotThrow = 0x4AC / 4;
constexpr float kDropAhead = 30.0f, kDropBelowEyes = 16.0f, kDropPush = 90.0f, kDropLift = 20.0f;
typedef void(__fastcall* ItemDropFn)(void*, void*);
ItemDropFn g_original_item_drop = nullptr;
const unsigned char* g_item_drop_code = nullptr;
bool g_item_drop_tried = false;

// The engine's own collision test (IEngineTrace of engine.dll, Ray_t and trace_t as this game has them).
struct DropRay {
    float start[3], delta[3], start_offset[3], extents[3];
    unsigned char is_ray, is_swept, pad[2];
    int unused;
};
static_assert(sizeof(DropRay) == 0x38, "Ray_t");
struct DropTraceFilter {
    const void* a;
    const void* b;
    DropTraceFilter(const void* player, const void* item) : a(player), b(item) {}
    virtual bool should_hit(const void* entity, int) { return entity != a && entity != b; }
    virtual int trace_type() { return 0; } // the level and everything in it
};
// How much of the way a small box can go from `from` by `delta`: 1 all of it.
float free_way(void* trace, const float from[3], const float delta[3], DropTraceFilter& filter) {
    DropRay ray = {};
    for (int i = 0; i < 3; ++i) { ray.start[i] = from[i]; ray.delta[i] = delta[i]; ray.extents[i] = 5.0f; }
    ray.is_swept = 1;
    alignas(16) unsigned char result[256] = {};
    typedef void(__fastcall* TraceRayFn)(void*, void*, const DropRay*, unsigned int, DropTraceFilter*, void*);
    (*reinterpret_cast<TraceRayFn**>(trace))[4](trace, nullptr, &ray, 0x200400Bu, &filter, result);
    float fraction = 0.0f;
    std::memcpy(&fraction, result + 0x2C, sizeof(fraction));
    return fraction;
}

void* entity_of_handle(const void* item, size_t offset) {
    uint32_t handle = 0;
    std::memcpy(&handle, static_cast<const unsigned char*>(item) + offset, sizeof(handle));
    if (handle == 0xFFFFFFFFu) return nullptr;
    unsigned char** list = nullptr;
    std::memcpy(&list, g_item_drop_code + kOffDropEntityList, sizeof(list));
    const unsigned char* entry = *list + 4 + 12 * (handle & 0x1FFFu);
    uint32_t serial = 0;
    void* entity = nullptr;
    std::memcpy(&entity, entry, sizeof(entity));
    std::memcpy(&serial, entry + 4, sizeof(serial));
    return serial == (handle >> 13) ? entity : nullptr;
}

// One of a stack is dropped as a new item, made where its owner stands, without a word about the owner.
// So an item nobody owns that is exactly where the player stands is the player's.
void* player_standing_at(void* item) {
    typedef const float*(__fastcall* OriginFn)(void*, void*);
    unsigned char** list = nullptr;
    std::memcpy(&list, g_item_drop_code + kOffDropEntityList, sizeof(list));
    void* player = nullptr;
    std::memcpy(&player, *list + 4 + 12, sizeof(player)); // entity 1
    if (!player) return nullptr;
    const float* a = (*reinterpret_cast<OriginFn**>(item))[kSlotOrigin](item, nullptr);
    const float* b = (*reinterpret_cast<OriginFn**>(player))[kSlotOrigin](player, nullptr);
    if (!a || !b) return nullptr;
    for (int i = 0; i < 3; ++i) if (!(std::fabs(a[i] - b[i]) < 1.0f)) return nullptr;
    return player;
}

bool drop_in_front(void* item) {
    typedef float*(__fastcall* VectorFn)(void*, void*, float*);
    typedef void(__fastcall* SetVectorFn)(void*, void*, const float*);
    typedef void*(__cdecl* CreateInterfaceFn)(const char*, int*);
    __try {
        void* owner = entity_of_handle(item, kOffItemOwner);
        if (!owner) owner = entity_of_handle(item, kOffItemCreator);
        if (!owner) owner = player_standing_at(item);
        if (!owner) return false;
        auto* character = *reinterpret_cast<unsigned char**>(static_cast<unsigned char*>(owner) + kOffCharacter);
        if (!character || !*reinterpret_cast<void**>(character + kOffPlayer)) return false; // NPCs drop as ever
        const HMODULE engine = GetModuleHandleA("engine.dll");
        const auto create = engine ? reinterpret_cast<CreateInterfaceFn>(GetProcAddress(engine, "CreateInterface")) : nullptr;
        void* trace = create ? create("EngineTraceServer003", nullptr) : nullptr;
        if (!trace) return false;

        VectorFn* vt = *reinterpret_cast<VectorFn**>(character);
        float dir[3] = {}, from[3] = {};
        vt[kSlotBodyDirection3D](character, nullptr, dir);
        vt[kSlotEyePosition](character, nullptr, from);
        from[2] -= kDropBelowEyes;
        const float flat = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1]);
        if (!(flat > 0.001f && flat < 1.1f)) return false;
        dir[0] /= flat; dir[1] /= flat;

        DropTraceFilter filter(character, item);
        static const float kTurns[] = {0.0f, 45.0f, -45.0f, 90.0f, -90.0f, 135.0f, -135.0f, 180.0f};
        for (const float turn : kTurns) {
            const float r = turn * 0.01745329f, c = std::cos(r), s = std::sin(r);
            const float way[3] = {(dir[0] * c - dir[1] * s) * kDropAhead, (dir[0] * s + dir[1] * c) * kDropAhead, 0.0f};
            if (free_way(trace, from, way, filter) < 0.999f) continue;
            const float at[3] = {from[0] + way[0], from[1] + way[1], from[2]};
            const float push[3] = {way[0] / kDropAhead * kDropPush, way[1] / kDropAhead * kDropPush, kDropLift};
            SetVectorFn* item_vt = *reinterpret_cast<SetVectorFn**>(item);
            item_vt[kSlotSetOrigin](item, nullptr, at);
            item_vt[kSlotThrow](item, nullptr, push);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void __fastcall hook_item_drop(void* item, void* edx) {
    if (g.drop_forward && item && drop_in_front(item)) return;
    g_original_item_drop(item, edx);
}
void install_item_drop_hook() {
    if (g_item_drop_tried || !g.host || !g.bridge.is_world_active() || !BLSE_HOST_HAS(g.host, find_pattern) ||
        !g.host->hook_function || !g.host->find_pattern) return;
    g_item_drop_tried = true; // once per engine start
    void* target = nullptr;
    int r = g.host->find_pattern(g.host->context, "vampire.dll", kItemDropPattern, &target);
    if (r == 1 && target) {
        g_item_drop_code = static_cast<const unsigned char*>(target);
        unsigned char expected[8]; // holds an address, which depends on where vampire.dll was loaded
        std::memcpy(expected, target, sizeof(expected));
        void* original = nullptr;
        r = g.host->hook_function(g.host->context, target, expected, sizeof(expected), reinterpret_cast<void*>(&hook_item_drop), &original);
        if (r == BLSE_HOOK_OK) g_original_item_drop = reinterpret_cast<ItemDropFn>(original);
    } else r = 0;
    if (g.host->log) g.host->log(r == BLSE_HOOK_OK ? "GiltUI: dropped items can land in front of the player"
                                                   : "GiltUI: dropped items fall as in the original game (the game's code differs)");
}

// ---- One melee weapon of each kind
// CBasePlayer::Weapon_CanUse (vampire.dll) refuses to pick up a melee weapon the player already has, even
// where the item files make it stackable, while shops go on selling it. The Unofficial Patch's
// vtmb-tweaks.vtm (bStackableWeapons = 1) lifts that by sending the check's call to its own code, so a call
// that leaves vampire.dll means that stacks can be picked up again. Other code there: nothing is refused.
constexpr const char* kMeleeOwnedPattern = "6A 00 50 8B CF E8 ?? ?? ?? ?? 85 C0 74 25 8B BF A8 00 00 00 8B CE E8";
bool g_melee_check_tried = false;

bool game_refuses_second_melee(const unsigned char* match) {
    const HMODULE game = GetModuleHandleA("vampire.dll");
    if (!game) return false;
    __try {
        const auto* call = match + 5;
        int32_t rel = 0;
        std::memcpy(&rel, call + 1, sizeof(rel));
        const uintptr_t target = reinterpret_cast<uintptr_t>(call) + 5 + static_cast<uintptr_t>(static_cast<intptr_t>(rel));
        const uintptr_t base = reinterpret_cast<uintptr_t>(game);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + static_cast<uintptr_t>(dos->e_lfanew));
        return target >= base && target < base + nt->OptionalHeader.SizeOfImage;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void check_melee_stacking() {
    if (g_melee_check_tried || !g.host || !g.bridge.is_world_active() || !BLSE_HOST_HAS(g.host, find_pattern) || !g.host->find_pattern) return;
    g_melee_check_tried = true; // once per engine start
    void* match = nullptr;
    const bool found = g.host->find_pattern(g.host->context, "vampire.dll", kMeleeOwnedPattern, &match) == 1 && match;
    const bool one_each = found && game_refuses_second_melee(static_cast<const unsigned char*>(match));
    g.bridge.set_one_melee_each(one_each);
    if (g.host->log) g.host->log(!found ? "GiltUI: the game's melee pickup check differs; the shop refuses nothing"
                                 : one_each ? "GiltUI: one melee weapon of each kind (bStackableWeapons is off): the shop refuses a second one"
                                            : "GiltUI: melee weapons stack (bStackableWeapons is on)");
}

void BLSE_CALL on_level_init(const char*, const void* payload, size_t size, void*) {
    if (g.bridge.is_screen_active()) {
        prepare_pictures();
        load_language();
        if (g.enabled) g.menu.catalog().ensure_loaded(); // quests, stats, descriptions: once, not when the menu first opens
    }
    install_sign_view_hook();
    install_item_touch_hook();
    install_item_drop_hook();
    check_melee_stacking();
    g.applied_hud_mask = 0;
    g.awaiting_main_menu = false;
    g.dialog_open = false;
    g.vanilla_char_handoff = false;
    g.open_game_menus.clear();
    g.bridge.handle_level_init(payload, size);

    char map_name[64] = {};
    giltui::parse_nul_field(payload, size, 0, map_name, sizeof(map_name));
    g.console_map_name = map_name;
    g.console_target_class.clear();
    if (g.bridge.is_world_active()) {
        if (!g.inv_cap_applied && g.host && BLSE_HOST_HAS(g.host, set_inventory_cap) && g.host->set_inventory_cap) {
            const int total = g.host->set_inventory_cap(g.host->context, 256);
            if (total > 224) {
                g.inv_cap_applied = true;
                if (g.host->log) {
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "GiltUI: expanded engine inventory capacity to %d slots (256 per section)", total);
                    g.host->log(msg);
                }
            }
        }
        apply_saved_python_mcm_overrides();
        populate_world_quest_titles();
        g.menu_world.handle_level_init(map_name);
        giltui::MenuRequestMsg req;
        req.op = static_cast<int32_t>(giltui::MenuOp::Snapshot);
        g.menu_world.handle_request(req, *g.snap_buf);
        if (g.bridge.is_screen_active()) {
            g.menu.apply_snapshot(*g.snap_buf);
            seed_seen_quests_from_snapshot(*g.snap_buf);
        }
        else g.menu_world.send_snapshot(*g.snap_buf);
    }
    if (g.bridge.is_screen_active()) {
        g.note_open = false;
        g.hud.set_note_open(false);
        sync_esc_block();
        if (g.layout_editor.is_open()) g.layout_editor.close();
        if (g.mcm.is_open()) close_mcm();
        g.menu.force_close_for_game_event();
        g.barter.reset_for_level();
        refresh_open_menus_from_host();
        sync_menu_blocks();
        apply_vanilla_hud_parts(desired_hud_parts_mask());
        // Pre-configure transparent pause backdrop as soon as a level starts so the very first Esc press never flashes menu.jpg
        if (g.backdrops_set && g.pause_blur && !g.menu_backdrop_transparent && front_available()) {
            g.menu_backdrop_transparent = true;
            g.host->menu_backdrop(g.host->context, "game_menu", "transparent");
        }
        // If loading already finished (e.g. instant cell change) and isn't actively showing progress,
        // start revealing immediately on the first spawned frame.
        const int lp = front_on() ? g.host->loading_progress(g.host->context) : -1;
        if (front_on() && lp < 0 && (g.front_was_loading || g.transition.is_closing())) {
            g.front_was_loading = false;
            g.transition.start_out(0.08f, 0.58f);
        }
    }
}

// `_restart`: the game's Python starts empty again.
void BLSE_CALL on_engine_restart(const char*, const void*, size_t, void*) {
    g.cc_poll_ready = false;
    g_sign_start_tried = false; // vampire.dll is new
    g_melee_check_tried = false;
    g_item_touch_tried = false;
    g_item_drop_tried = false;
    g.pictures_prepared = false;
}

void BLSE_CALL on_level_shutdown(const char*, const void*, size_t, void*) {
    g.applied_hud_mask = 0;
    g.prop_hl_synced = false;
    g.prop_hl_on = false;
    g.pickup_cache.valid = false;
    if (g.host && g.bridge.is_screen_active() && BLSE_HOST_HAS(g.host, fx_prop_highlight) && g.host->fx_prop_highlight) {
        g.host->fx_prop_highlight(g.host->context, nullptr);
    }
    g.pending_dlg_key = {};
    g.dialog_open = false;
    g.dialog_cursor_on = false; // BLSE ends cursor mode with the level
    g.dialog_live = false;
    g.dialog_demo = false;
    g.dialog.reset();
    g.vanilla_char_handoff = false;
    g.open_game_menus.clear();
    g.bridge.handle_level_shutdown();
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_level_shutdown();
    }
    if (g.bridge.is_screen_active()) {
        g.note_open = false;
        g.hud.set_note_open(false);
        sync_esc_block();
        if (g.layout_editor.is_open()) g.layout_editor.close();
        if (g.mcm.is_open()) close_mcm();
        if (g.console.is_open()) g.console.close();
        sync_console_pause_and_cursor(false);
        g.console_target_class.clear();
        g.menu.force_close_for_game_event();
        g.barter.reset_for_level();
        sync_menu_blocks();
        sync_pause_blur_fx(false);
        if (g.backdrops_set && g.menu_backdrop_transparent && front_available()) {
            g.menu_backdrop_transparent = false;
            g.host->menu_backdrop(g.host->context, "game_menu", kMenuPicture);
        }
        g.canvas.clear_all();
        g.hud.reset();
        // If we are holding pitch black waiting for the Main Menu or loading screen to open, keep holding
        // until the destination actually renders (avoids crawling out prematurely while still unloading).
        if (front_on() && !g.awaiting_main_menu && !g.transition.is_holding()) {
            g.transition.start_out(0.08f, 0.58f);
        }
    }
}

void BLSE_CALL on_game_loaded(const char*, const void*, size_t, void*) {
    g.bridge.handle_game_loaded();
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_game_loaded();
    }
    if (g.bridge.is_screen_active()) {
        g.seen_quests.clear();
        g.read_books.clear();
        g.read_world_notes.clear();
        ++g.read_gen;
        g.pickup_cache.valid = false;
        g.last_note_target_ent = 0;
    }
}

void BLSE_CALL on_new_game(const char*, const void*, size_t, void*) {
    g.bridge.handle_game_loaded();
    if (g.bridge.is_world_active()) {
        g.menu_world.handle_new_game();
    }
    if (g.bridge.is_screen_active()) {
        g.seen_quests.clear();
        g.read_books.clear();
        g.read_world_notes.clear();
        ++g.read_gen;
        g.pickup_cache.valid = false;
        g.last_note_target_ent = 0;
    }
}

void BLSE_CALL on_chargen_finished(const char*, const void* payload, size_t size, void*) {
    if (!g.bridge.is_world_active()) return;
    // Field 3 of BLSE_MSG_CHARGEN_FINISHED is the character's name.
    char cname[48] = {};
    if (giltui::parse_nul_field(payload, size, 3, cname, sizeof(cname)) && cname[0]) {
        g.menu_world.handle_chargen_finished(cname);
    }
}

void BLSE_CALL on_split_link(const char*, const void* payload, size_t size, void*) {
    bool linked = (payload && size >= 1 && static_cast<const char*>(payload)[0] == '1');
    g.bridge.on_split_link_changed(linked);
    g.menu_world.on_split_link_changed(linked);
    if (linked && g.bridge.split_role() == BLSE_SPLIT_WORLD && g.host &&
        BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
        for (const auto& reg_json : g.mcm_world_reg_cache) {
            g.host->split_send(g.host->context, kTopicMcmSyncReg, reg_json.data(), reg_json.size());
        }
    } else if (!linked && g.bridge.split_role() == BLSE_SPLIT_WORLD) {
        commit_deferred_transition(false);
    }
}

void BLSE_CALL on_stat_change(const char*, const void* p, size_t s, void*) { g.bridge.handle_stat_change(p, s); }
void BLSE_CALL on_infobar_event(const char*, const void* p, size_t s, void*) { g.bridge.handle_infobar_event(p, s); }
void BLSE_CALL on_disc_on(const char*, const void* p, size_t s, void*) { g.bridge.handle_discipline_activated(p, s); }
void BLSE_CALL on_disc_off(const char*, const void* p, size_t s, void*) { g.bridge.handle_discipline_ended(p, s); }
void BLSE_CALL on_stealth(const char*, const void* p, size_t s, void*) { g.bridge.handle_stealth_changed(p, s); }
void BLSE_CALL on_combat(const char*, const void* p, size_t s, void*) { g.bridge.handle_combat_state(p, s); }
void BLSE_CALL on_equip(const char*, const void* p, size_t s, void*) {
    g.bridge.handle_item_equipped(p, s);
    char owner[32] = {}, cls[64] = {};
    giltui::parse_nul_field(p, s, 0, owner, sizeof(owner));
    giltui::parse_nul_field(p, s, 2, cls, sizeof(cls));
    if (g.bridge.is_world_active() && std::strcmp(owner, "player") == 0 && cls[0]) {
        g.menu_world.handle_item_equipped(cls);
    }
}
void BLSE_CALL on_unequip(const char*, const void* p, size_t s, void*) { g.bridge.handle_item_unequipped(p, s); }
void BLSE_CALL on_item_add(const char*, const void* p, size_t s, void*) { g.bridge.handle_item_added(p, s); }
void BLSE_CALL on_quest(const char*, const void* p, size_t s, void*) {
    g.bridge.handle_quest_changed(p, s);
    char qt[64] = {}, st[16] = {};
    giltui::parse_nul_field(p, s, 0, qt, sizeof(qt));
    giltui::parse_nul_field(p, s, 1, st, sizeof(st));
    const int st_id = std::atoi(st);
    if (qt[0] && st_id > 0) {
        if (g.bridge.is_world_active()) {
            g.menu_world.handle_quest_changed(qt, st_id);
        }
        if (g.bridge.is_screen_active()) {
            handle_screen_quest_event(qt, st_id);
        } else if (g.bridge.split_role() == BLSE_SPLIT_WORLD && g.bridge.split_linked() &&
                   g.host && BLSE_HOST_HAS(g.host, split_send) && g.host->split_send) {
            QuestEventMsg msg{};
            std::strncpy(msg.title, qt, sizeof(msg.title) - 1);
            msg.state_id = st_id;
            g.host->split_send(g.host->context, kTopicQuestEvt, &msg, sizeof(msg));
        }
    }
}
void BLSE_CALL on_look(const char*, const void* p, size_t s, void*) {
    g.bridge.handle_look_target_changed(p, s);
    char cls[64] = {};
    giltui::parse_nul_field(p, s, 0, cls, sizeof(cls));
    g.console_target_class = cls;
}
void BLSE_CALL on_attack(const char*, const void* p, size_t s, void*) { g.bridge.handle_attack(p, s); }
void BLSE_CALL on_remote_state(const char*, const void* p, size_t s, void*) { g.bridge.handle_remote_hud_state(p, s); }
void BLSE_CALL on_remote_toast(const char*, const void* p, size_t s, void*) { g.bridge.handle_remote_toast(p, s); }

void BLSE_CALL cmd_toggle(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.enabled = !g.enabled;
    if (!g.enabled) {
        sync_custom_cursor(false);
        if (g.layout_editor.is_open()) g.layout_editor.close();
        if (g.mcm.is_open()) close_mcm();
        g.menu.force_close_for_game_event();
        g.barter.force_close();
        sync_dialog_cursor(false);
        release_dialog_intercept();
        g.transition.flush_and_reset();
        g.canvas.clear_all();
        apply_vanilla_hud_parts(0);
        set_front_backdrops(false);
        release_menu_buttons();
        sync_pause_blur_fx(false);
        sync_transition_defer(false);
        g.front_drawing = false;
        if (g.cc_drawing) cc_leave();
    } else {
        sync_custom_cursor(true);
        apply_vanilla_hud_parts(desired_hud_parts_mask());
        sync_transition_defer(g.enabled && g.front_enabled);
    }
    sync_menu_blocks();
    sync_pause_music();
    sync_console_overhaul();
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, g.enabled ? "GiltUI HUD: ON\n" : "GiltUI HUD: OFF\n");
    }
}

void BLSE_CALL cmd_menu_open(int argc, const char* const* argv, const char*, void*) {
    if (!g.bridge.is_screen_active() || is_cutscene_suppressed()) return;
    if (argc >= 3 && argv && argv[1] && argv[2] && g.front_drawing && std::strcmp(argv[1], "front") == 0) { // tests: "front <n>", the main menu's button
        press_front_button(std::atoi(argv[2]));
        return;
    }
    if (argc >= 3 && argv && argv[1] && argv[2] && g.menu.is_open()) { // tests: "key <key>", "at <x> <y>" (the mouse, on 1920 x 1080), "list 1"
        if (std::strcmp(argv[1], "list") == 0) { g.menu.show_list(std::atoi(argv[2]) != 0); return; }
        if (std::strcmp(argv[1], "key") == 0) { g.menu.on_key_down(argv[2], "game"); return; }
        if (std::strcmp(argv[1], "at") == 0 && argc >= 4 && argv[3]) {
            g.menu.on_mouse_move(0.0f, 0.0f, static_cast<float>(std::atof(argv[2])) / 1920.0f, static_cast<float>(std::atof(argv[3])) / 1080.0f);
            return;
        }
    }
    giltui::MenuTab tab = giltui::MenuTab::Inventory;
    if (argc >= 2 && argv && argv[1]) {
        if (argv[1][0] == 'c' || argv[1][0] == 'C') tab = giltui::MenuTab::Character;
        else if (argv[1][0] == 'j' || argv[1][0] == 'J') tab = giltui::MenuTab::Journal;
        else if (argv[1][0] == 't' || argv[1][0] == 'T') tab = giltui::MenuTab::Tween;
        else if (argv[1][0] == 'u' || argv[1][0] == 'U') tab = giltui::MenuTab::Upgrades;
    }
    g.menu.toggle_or_switch(tab);
}

void BLSE_CALL cmd_menu_toggle(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.menu_enabled = !g.menu_enabled;
    if (!g.menu_enabled) { g.menu.force_close_for_game_event(); g.barter.force_close(); }
    sync_menu_blocks();
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, g.menu_enabled ? "GiltUI Menu Suite: ON\n" : "GiltUI Menu Suite: OFF (vanilla I/C/L restored)\n");
    }
}

void BLSE_CALL cmd_demo(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    bool next = !g.hud.demo_mode();
    g.hud.set_demo_mode(next);
    if (!next && !g.bridge.snapshot().in_level) {
        g.canvas.clear_all();
    }
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, next ? "GiltUI demo: ON\n" : "GiltUI demo: OFF\n");
    }
}

void BLSE_CALL cmd_dialog_demo(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.dialog_demo = !g.dialog_demo;
    g.dialog_demo_stage = 0;
    g.dialog_demo_timer = 0.0f;
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, g.dialog_demo ? "GiltUI dialogue demo: ON (click a reply; run again to close)\n"
                                                             : "GiltUI dialogue demo: OFF\n");
    }
}

// giltui_cc <id> [hover]: clicks (or points at) one of the creation screens' elements, for tests.
void BLSE_CALL cmd_cc(int argc, const char* const* argv, const char*, void*) {
    if (!g.bridge.is_screen_active() || argc < 2 || !argv || !argv[1]) return;
    if (!g.cc_drawing) {
        if (g.host->console_print) g.host->console_print(g.host->context, "giltui_cc: the creation screens are not up\n");
        return;
    }
    const std::string id = argv[1];  // the game's commands run below may reuse argv
    if (id == "diag") {
        char buf[256] = {};
        size_t n = 0;
        const int r = (BLSE_HOST_HAS(g.host, hud_input_text) && g.host->hud_input_text)
                          ? g.host->hud_input_text(g.host->context, "cc.name", buf, sizeof(buf), &n) : -1;
        if (g.host->log)
            g.host->log(("GiltUI: diag name input " + std::to_string(r) + " text '" + std::string(buf) + "' focus " +
                         std::to_string(g.cc_name_focus ? 1 : 0) + " game name '" + g.cc_view.name + "'").c_str());
        return;
    }
    if (id == "type" && argc >= 3) {
        // "giltui_cc type <text>": real key messages to the game window (down, character, up), as typing does.
        std::string text;
        for (int i = 2; i < argc; ++i) text += std::string(i > 2 ? " " : "") + (argv[i] ? argv[i] : "");
        HWND w = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL {
            if (!IsWindowVisible(h)) return TRUE;
            *reinterpret_cast<HWND*>(p) = h;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&w));
        if (g.host->log) g.host->log(("GiltUI: giltui_cc type '" + text + "' to window " + std::to_string(reinterpret_cast<uintptr_t>(w))).c_str());
        for (char ch : text) {
            const SHORT vk = VkKeyScanA(ch);
            const UINT sc = MapVirtualKeyA(static_cast<UINT>(vk & 0xFF), MAPVK_VK_TO_VSC);
            PostMessageA(w, WM_KEYDOWN, static_cast<WPARAM>(vk & 0xFF), 1 | (static_cast<LPARAM>(sc) << 16));
            // no WM_CHAR: the game translates the key down into one itself (lower case: no Shift is sent)
            PostMessageA(w, WM_KEYUP, static_cast<WPARAM>(vk & 0xFF), 1 | (static_cast<LPARAM>(sc) << 16) | (3u << 30));
        }
        return;
    }
    if (id == "key" && argc >= 3 && argv[argc - 1]) {  // "giltui_cc key s": a key as GiltUI gets it (press_key reaches the game, not key_down)
        const std::string k = argv[argc - 1];
        if (g.host->log) g.host->log(("GiltUI: giltui_cc key " + k + (g.cc_name_focus ? " (name has the keyboard)" : "")).c_str());
        if (!g.cc_name_focus) cc_execute(g.creation.on_key(k.c_str()));
        return;
    }
    const bool hover = argc >= 3 && argv[2] && _stricmp(argv[2], "hover") == 0;
    if (g.host->log) {
        char msg[160];
        std::snprintf(msg, sizeof(msg), "GiltUI: giltui_cc %s%s (step %d)", id.c_str(), hover ? " hover" : "", static_cast<int>(g.creation.step()));
        g.host->log(msg);
    }
    if (hover) {
        cc_execute(g.creation.on_hud_hover(id.c_str()));
    } else {
        cc_focus_name(id == "cc.name");  // as a real click (on_hud_click)
        cc_execute(g.creation.on_hud_click(id.c_str()));
    }
}

void BLSE_CALL cmd_mcm(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    if (g.mcm.is_open()) close_mcm();
    else open_mcm();
}

void BLSE_CALL cmd_layout(int argc, const char* const* argv, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    giltui::LayoutMode mode = giltui::LayoutMode::Hud;
    if (argc >= 2 && argv[1]) {
        if (_stricmp(argv[1], "inventory") == 0 || _stricmp(argv[1], "inv") == 0 || _stricmp(argv[1], "barter") == 0) {
            mode = giltui::LayoutMode::Inventory;
        } else if (_stricmp(argv[1], "quickloot") == 0 || _stricmp(argv[1], "loot") == 0) {
            mode = giltui::LayoutMode::QuickLoot;
        }
    }
    open_layout_editor(mode, g.mcm.is_open());
}

void BLSE_CALL cmd_layout_save(int argc, const char* const* argv, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    std::string target = (argc >= 2 && argv[1] && argv[1][0]) ? argv[1] : g.layout_cfg.active_preset;
    if (target.empty() || _stricmp(target.c_str(), "Default") == 0) target = "Preset 1";
    g.layout_cfg.active_preset = giltui::layout_sanitize_preset_name(target);
    giltui::layout_save_preset(detect_loader_dir(), g.layout_cfg.active_preset, g.layout_cfg);
    g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME);
    if (g.host && g.host->console_print) {
        std::string msg = "GiltUI: saved layout preset \"" + g.layout_cfg.active_preset + "\"\n";
        g.host->console_print(g.host->context, msg.c_str());
    }
}

void BLSE_CALL cmd_layout_reset(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.layout_cfg.reset_all();
    g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME);
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, "GiltUI: reset all layouts to default\n");
    }
}

void BLSE_CALL cmd_pause_blur(int, const char* const*, const char*, void*) {
    if (!g.bridge.is_screen_active()) return;
    g.pause_blur = !g.pause_blur;
    if (g.host && BLSE_HOST_HAS(g.host, ini_set) && g.host->ini_set) {
        g.host->ini_set(g.host->context, GILTUI_NAME, "FrontEnd", "pause_blur", g.pause_blur ? "1" : "0");
    }
    if (!g.pause_blur) {
        sync_pause_blur_fx(false);
        if (g.backdrops_set && g.menu_backdrop_transparent && front_available()) {
            g.menu_backdrop_transparent = false;
            g.host->menu_backdrop(g.host->context, "game_menu", kMenuPicture);
        }
    }
    if (g.host && g.host->console_print) {
        g.host->console_print(g.host->context, g.pause_blur
            ? "GiltUI pause backdrop: ON (blurred live world + corner vignette)\n"
            : "GiltUI pause backdrop: OFF (menu artwork)\n");
    }
}

void BLSE_CALL cmd_status(int, const char* const*, const char*, void*) {
    if (!g.host || !g.host->console_print) return;
    const char* role_name = "single";
    if (g.bridge.split_role() == BLSE_SPLIT_WORLD) role_name = "world";
    else if (g.bridge.split_role() == BLSE_SPLIT_SCREEN) role_name = "screen";

    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "GiltUI %s | role=%s linked=%d enabled=%d menu=%d open=%d hud_parts=0x%X fonts=%u elements=%u last_updates=%u\n",
                  GILTUI_VERSION_STR, role_name, g.bridge.split_linked() ? 1 : 0,
                  g.enabled ? 1 : 0, g.menu_enabled ? 1 : 0, g.menu.is_open() ? 1 : 0,
                  static_cast<unsigned>(g.applied_hud_mask),
                  static_cast<unsigned>(g.registered_fonts.size()),
                  static_cast<unsigned>(g.canvas.active_element_count()),
                  static_cast<unsigned>(g.canvas.last_frame_updates()));
    g.host->console_print(g.host->context, buf);
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hmodule = hinst;
        DisableThreadLibraryCalls(hinst);
    } else if (reason == DLL_PROCESS_DETACH) {
        unload_bundled_fonts();
    }
    return TRUE;
}

extern "C" BLSE_EXPORT int BLSE_CALL BLSE_PluginLoad(const BLSE_HostAPI* host) {
    if (!host || host->api_version != BLSE_API_VERSION) return 0;
    if (!BLSE_HOST_HAS(host, hud_cursor_pos)) {
        if (host->log) host->log("GiltUI requires BLSE 0.8+ (D3D9 AA HUD primitives missing).");
        return 0;
    }

    g.host = host;
    int role = (BLSE_HOST_HAS(host, split_role) && host->split_role)
        ? host->split_role(host->context)
        : BLSE_SPLIT_NONE;

    g.bridge.init(host, role, [](const giltui::HudToastMsg& msg) {
        g.hud.push_toast(msg);
    });
    g.canvas.attach(host);
    g.mcm.set_apply_callback(apply_mcm_event);
    g.console.set_callbacks(
        [](const std::string& cmd) {
            if (g.host && g.host->publish && !cmd.empty()) {
                g.host->publish(g.host->context, "console_ui.exec", cmd.c_str(), cmd.size() + 1);
                g.console_still_retake[0] = 0.12f;
                g.console_still_retake[1] = 0.60f;
            }
        },
        [](const std::string& prefix) {
            if (g.host && g.host->publish) {
                g.host->publish(g.host->context, "console_ui.complete_req", prefix.c_str(), prefix.size() + 1);
            }
        },
        [](bool open) {
            if (g.host && g.host->publish) {
                const char flag = open ? '1' : '0';
                g.host->publish(g.host->context, "console_ui.state", &flag, 1);
            }
            sync_console_pause_and_cursor(open);
        });
    g.menu_world.init(host, role, on_deferred_menu_snapshot);
    g.menu.init(host, dispatch_menu_request, open_vanilla_character_handoff);
    g.barter.init(host, &g.menu.catalog(), [](int act, int ent) {
        if (g.host && BLSE_HOST_HAS(g.host, barter_action) && g.host->barter_action) {
            g.host->barter_action(g.host->context, act, ent);
        }
    });
    g.hud.set_layout(&g.layout_cfg);
    g.menu.set_layout(&g.layout_cfg);
    g.barter.set_layout(&g.layout_cfg);
    g.layout_editor.init(
        host, &g.menu.catalog(), &g.layout_cfg,
        []() { g.layout_cfg.save_to_host_ini(g.host, GILTUI_NAME); },
        []() {
            const bool back = g.layout_editor.should_return_to_mcm();
            if (back && g.front_drawing && g.front_view.mode == giltui::FrontView::Mode::Menu) {
                open_mcm();
                g.mcm.select_mod_and_page(GILTUI_NAME, "Layout Editor");
            } else {
                sync_mcm_esc_block(g.mcm.is_open());
            }
        });
    load_settings();
    if (g.bridge.is_screen_active() && !BLSE_HOST_HAS(host, hide_game_hud_parts) && host->log) {
        host->log("GiltUI: BLSE hide_game_hud_parts not available; update BLSE to hide vanilla HUD parts safely.");
    }

    if (g.bridge.is_screen_active()) {
        load_bundled_fonts();
        sync_custom_cursor(g.enabled);
    }

    host->subscribe(host->context, BLSE_MSG_POST_LOAD, on_post_load, nullptr);
    host->subscribe(host->context, BLSE_MSG_GAME_FRAME, on_game_frame, nullptr);
    host->subscribe(host->context, BLSE_MSG_LEVEL_INIT, on_level_init, nullptr);
    host->subscribe(host->context, BLSE_MSG_ENGINE_RESTART, on_engine_restart, nullptr);
    host->subscribe(host->context, BLSE_MSG_LEVEL_SHUTDOWN, on_level_shutdown, nullptr);
    host->subscribe(host->context, BLSE_MSG_BEFORE_LOAD, on_before_load, nullptr);
    host->subscribe(host->context, BLSE_MSG_TRANSITION_REQUEST, on_transition_request, nullptr);
    host->subscribe(host->context, kTopicMcmRegister, on_mcm_register, nullptr);
    if (g.enabled && g.front_enabled) sync_transition_defer(true);
    sync_menu_blocks(); // for the first loading screen
    if (g.bridge.is_screen_active()) {
        host->subscribe(host->context, BLSE_MSG_MENU_OPENED, on_menu_opened, nullptr);
        host->subscribe(host->context, BLSE_MSG_UI_FRAME, on_ui_frame, nullptr);
        host->subscribe(host->context, BLSE_MSG_MENU_CLOSED, on_menu_closed, nullptr);
        host->subscribe(host->context, BLSE_MSG_MENU_BLOCKED, on_menu_blocked, nullptr);
        host->subscribe(host->context, BLSE_MSG_KEY_DOWN, on_key_down, nullptr);
        host->subscribe(host->context, BLSE_MSG_HUD_CLICK, on_hud_click, nullptr);
        host->subscribe(host->context, BLSE_MSG_HUD_HOVER, on_hud_hover, nullptr);
        host->subscribe(host->context, BLSE_MSG_HUD_TEXT_CHANGED, on_text_changed, nullptr);
        host->subscribe(host->context, BLSE_MSG_HUD_TEXT_SUBMIT, on_text_submit, nullptr);
        host->subscribe(host->context, BLSE_MSG_HUD_TEXT_CANCEL, on_text_cancel, nullptr);
        for (const char* t : {BLSE_MSG_CHARGEN_STARTED, BLSE_MSG_CHARGEN_STEP, BLSE_MSG_CHARGEN_ANSWER, BLSE_MSG_CHARGEN_GENDER,
                              BLSE_MSG_CHARGEN_CLAN, BLSE_MSG_CHARGEN_HISTORY, BLSE_MSG_CHARGEN_POINTS, BLSE_MSG_CHARGEN_AUTOLEVEL,
                              BLSE_MSG_CHARGEN_FINISHED, BLSE_MSG_CHARGEN_CANCELLED})
            host->subscribe(host->context, t, on_chargen_event, nullptr);
        host->subscribe(host->context, kTopicFromAcc, on_acc_creation, nullptr);
        host->subscribe(host->context, "blse.console.toggle", on_console_toggle, nullptr);
        host->subscribe(host->context, "blse.console.line", on_console_line, nullptr);
        host->subscribe(host->context, "blse.console.clear", on_console_clear, nullptr);
        host->subscribe(host->context, "blse.console.key", on_console_key, nullptr);
        host->subscribe(host->context, "blse.console.char", on_console_char, nullptr);
        host->subscribe(host->context, "blse.console.complete_res", on_console_complete_res, nullptr);
        sync_console_overhaul();
    }
    if (role != BLSE_SPLIT_NONE) {
        host->subscribe(host->context, BLSE_MSG_SPLIT_LINK, on_split_link, nullptr);
    }

    if (role != BLSE_SPLIT_SCREEN || !g.bridge.split_linked()) {
        if (BLSE_HOST_HAS(host, set_inventory_cap) && host->set_inventory_cap) {
            const int total = host->set_inventory_cap(host->context, 256);
            if (total > 224) {
                g.inv_cap_applied = true;
                if (host->log) {
                    char msg[128];
                    std::snprintf(msg, sizeof(msg), "GiltUI: expanded engine inventory capacity to %d slots (256 per section)", total);
                    host->log(msg);
                }
            }
        }
        host->subscribe(host->context, BLSE_MSG_GAME_LOADED, on_game_loaded, nullptr);
        host->subscribe(host->context, BLSE_MSG_NEW_GAME, on_new_game, nullptr);
        host->subscribe(host->context, BLSE_MSG_BEFORE_SAVE, on_before_save, nullptr);
        host->subscribe(host->context, BLSE_MSG_CHARGEN_FINISHED, on_chargen_finished, nullptr);
        host->subscribe(host->context, BLSE_MSG_STAT_CHANGE, on_stat_change, nullptr);
        host->subscribe(host->context, "blse.infobar_event", on_infobar_event, nullptr);
        host->subscribe(host->context, BLSE_MSG_DISCIPLINE_ACTIVATED, on_disc_on, nullptr);
        host->subscribe(host->context, BLSE_MSG_DISCIPLINE_ENDED, on_disc_off, nullptr);
        host->subscribe(host->context, BLSE_MSG_STEALTH_CHANGED, on_stealth, nullptr);
        host->subscribe(host->context, BLSE_MSG_COMBAT_STATE, on_combat, nullptr);
        host->subscribe(host->context, BLSE_MSG_ITEM_EQUIPPED, on_equip, nullptr);
        host->subscribe(host->context, BLSE_MSG_ITEM_UNEQUIPPED, on_unequip, nullptr);
        host->subscribe(host->context, BLSE_MSG_ITEM_ADDED, on_item_add, nullptr);
        host->subscribe(host->context, BLSE_MSG_QUEST_CHANGED, on_quest, nullptr);
        host->subscribe(host->context, BLSE_MSG_LOOK_TARGET_CHANGED, on_look, nullptr);
        host->subscribe(host->context, BLSE_MSG_ATTACK, on_attack, nullptr);
    }

    if (role == BLSE_SPLIT_WORLD) {
        host->subscribe(host->context, kTopicCcQuery, on_cc_query, nullptr);
        host->subscribe(host->context, giltui::kTopicMenuReq, on_remote_menu_req, nullptr);
        host->subscribe(host->context, kTopicTrGo, on_remote_tr_go, nullptr);
        host->subscribe(host->context, kTopicMcmSyncChg, on_remote_mcm_chg, nullptr);
        host->subscribe(host->context, kTopicMcmSyncCmd, on_remote_mcm_cmd, nullptr);
        host->subscribe(host->context, kTopicMcmSyncPy, on_remote_mcm_py, nullptr);
    }
    if (role == BLSE_SPLIT_SCREEN) {
        host->subscribe(host->context, kTopicCcValues, on_cc_values, nullptr);
        host->subscribe(host->context, giltui::kTopicHudState, on_remote_state, nullptr);
        host->subscribe(host->context, giltui::kTopicToast, on_remote_toast, nullptr);
        host->subscribe(host->context, giltui::kTopicMenuSnap, on_remote_menu_snap, nullptr);
        host->subscribe(host->context, kTopicQuestEvt, on_remote_quest_evt, nullptr);
        host->subscribe(host->context, kTopicTrReq, on_remote_tr_req, nullptr);
        host->subscribe(host->context, kTopicMcmSyncReg, on_remote_mcm_reg, nullptr);
    }

    if (host->add_command) {
        host->add_command(host->context, "giltui_toggle", "Toggle GiltUI HUD on or off", cmd_toggle, nullptr);
        host->add_command(host->context, "giltui_demo", "Toggle GiltUI live HUD demo preview", cmd_demo, nullptr);
        host->add_command(host->context, "giltui_menu", "Open GiltUI unified menu [inv|char|journal]", cmd_menu_open, nullptr);
        host->add_command(host->context, "giltui_menu_toggle", "Toggle GiltUI unified menu suite on or off", cmd_menu_toggle, nullptr);
        host->add_command(host->context, "giltui_pause_blur", "Toggle blurred live-world pause menu backdrop on or off", cmd_pause_blur, nullptr);
        host->add_command(host->context, "giltui_mcm", "Open or close GiltUI Mod Configuration Menu (MCM)", cmd_mcm, nullptr);
        host->add_command(host->context, "giltui_layout", "Open GiltUI visual Layout Editor [hud|inventory|quickloot]", cmd_layout, nullptr);
        host->add_command(host->context, "giltui_layout_save", "Save current GiltUI layout to a preset [name]", cmd_layout_save, nullptr);
        host->add_command(host->context, "giltui_layout_reset", "Reset all GiltUI layouts to default", cmd_layout_reset, nullptr);
        host->add_command(host->context, "giltui_cc", "Click an element of GiltUI's character creation by id (tests)", cmd_cc, nullptr);
        host->add_command(host->context, "giltui_status", "Show GiltUI runtime and split-mode status", cmd_status, nullptr);
        host->add_command(host->context, "giltui_dialog_demo", "Show a sample conversation in GiltUI's dialogue box", cmd_dialog_demo, nullptr);
    }

    if (host->log) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "GiltUI %s loaded (split_role=%d)", GILTUI_VERSION_STR, role);
        host->log(msg);
    }
    return 1;
}
