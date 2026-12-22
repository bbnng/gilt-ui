#include "menu_suite.h"
#include "ui_kit.h"
#include "item_atlas.h"
#include "menu_chrome.h"
#include "vial_housing.h"
#include "weapon_icons.h"
#include "world_state.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {

namespace {

constexpr const char* kBlockedKeys[] = {
    "w", "a", "s", "d", "q", "e", "r", "f",
    "c", "i", "l", "j", "k", "m", "v", "x", "z", "g", "h", "u",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "SHIFT", "RSHIFT", "CTRL", "RCTRL", "ALT", "RALT", "MOUSE2",
    "SPACE", "ENTER", "KP_ENTER",
    "UPARROW", "DOWNARROW", "LEFTARROW", "RIGHTARROW",
    "PGUP", "PGDN", "/"
};

constexpr const char* kHubFilterNames[] = {
    "All", "Santa Monica", "Downtown", "Hollywood", "Chinatown"
};

// High-contrast (>= 7:1 over obsidian #0E090B) warm parchment tones for secondary labels.
constexpr uint32_t kReadableMuted = 0xC8BCAAFFu;
constexpr uint32_t kFooterPrompt  = 0xC4B8A8FFu;

constexpr int kInvVisibleRows = 18;
// Self-turn speed of the 3D item preview.
constexpr float kSceneSpinDegPerSec = 7.0f;
constexpr int kJourVisibleRows = 12;

const char* skyui_category_title(ItemCategory cat) {
    switch (cat) {
        case ItemCategory::All:      return "INVENTORY";
        case ItemCategory::Melee:    return "MELEE";
        case ItemCategory::Firearms: return "FIREARMS";
        case ItemCategory::Armor:    return "ARMOR";
        case ItemCategory::Blood:    return "BLOOD";
        case ItemCategory::Occult:   return "OCCULT";
        case ItemCategory::Papers:   return "PAPERS";
        case ItemCategory::Keys:     return "KEYS";
        default:                     return "INVENTORY";
    }
}

std::string lower_copy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string upper_copy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string upper_tracked(const std::string& s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (size_t i = 0; i < s.size(); ++i) {
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
        out.push_back(c);
        if (i + 1 < s.size() && c != ' ') out.push_back(' ');
    }
    return out;
}

std::string format_money(int dollars) {
    char raw[32];
    std::snprintf(raw, sizeof(raw), "%d", std::max(0, dollars));
    std::string s(raw);
    std::string out = "$";
    int rem = static_cast<int>(s.size()) % 3;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && static_cast<int>(i) % 3 == rem) out.push_back(',');
        out.push_back(s[i]);
    }
    return out;
}

const chrome::AtlasUv& category_icon_uv(ItemCategory cat) {
    switch (cat) {
        case ItemCategory::All:      return chrome::k_cat_all;
        case ItemCategory::Melee:    return chrome::k_cat_melee;
        case ItemCategory::Firearms: return chrome::k_cat_firearms;
        case ItemCategory::Armor:    return chrome::k_cat_armor;
        case ItemCategory::Blood:    return chrome::k_cat_blood;
        case ItemCategory::Occult:   return chrome::k_cat_occult;
        case ItemCategory::Papers:   return chrome::k_cat_papers;
        case ItemCategory::Keys:     return chrome::k_cat_keys;
        default:                     return chrome::k_cat_all;
    }
}

int xp_cost_for_next(const StatMetaInfo& def, int current) {
    if (current >= 5) return 0;
    if (current <= 0) return def.cost_new;
    return current * def.cost_mult;
}

} // namespace

void MenuSuite::init(const BLSE_HostAPI* host, ActionSender send_action, VanillaCharOpener open_vanilla_char) {
    host_ = host;
    send_action_ = std::move(send_action);
    open_vanilla_char_ = std::move(open_vanilla_char);
    catalog_.init(host);
}

void MenuSuite::set_fonts(const char* display_face, const char* detail_face,
                          const char* text_face, const char* caps_face) {
    if (display_face && display_face[0]) font_display_ = display_face;
    if (detail_face && detail_face[0]) font_detail_ = detail_face;
    font_text_ = (text_face && text_face[0]) ? text_face : font_detail_;
    font_caps_ = (caps_face && caps_face[0]) ? caps_face : font_display_;
    font_detail_ = font_text_;  // the same Cormorant, but with lining digits ("Stage 1", not "Stage ı")
    inv_cols_valid_ = false;
}

int MenuSuite::hud_parts_mask_while_open() const {
    return BLSE_HUD_PART_HEALTH | BLSE_HUD_PART_WEAPON | BLSE_HUD_PART_BLOOD |
           BLSE_HUD_PART_STEALTH | BLSE_HUD_PART_DISCIPLINE | BLSE_HUD_PART_AREA |
           BLSE_HUD_PART_AMMO | BLSE_HUD_PART_USE_ICON | BLSE_HUD_PART_INFO |
           BLSE_HUD_PART_INFO_BAR | BLSE_HUD_PART_TIMER | BLSE_HUD_PART_PHYSICS_HAND |
           BLSE_HUD_PART_TARGET | BLSE_HUD_PART_WEAPON_LIST | BLSE_HUD_PART_SUBTITLES;
}

void MenuSuite::play_sound(UiSound sound) const {
    if (!preview_mode_) play_ui(host_, sound);
}

void MenuSuite::send_world_freeze(bool frozen) {
    if (preview_mode_ || !send_action_) return;
    MenuRequestMsg req;
    req.seq = next_seq_++;
    req.op = static_cast<int32_t>(MenuOp::SetFreeze);
    req.count = frozen ? 1 : 0;
    send_action_(req);
}

void MenuSuite::set_blur_strength(float strength) {
    blur_strength_ = clampf(strength, 0.0f, 1.0f);
    if (!input_acquired_ || preview_mode_ || !host_ ||
        !BLSE_HOST_HAS(host_, screen_effect) || !host_->screen_effect) {
        return;
    }
    if (blur_strength_ <= 0.001f) {
        if (blur_active_) {
            host_->screen_effect(host_->context, "giltui_menu_blur", nullptr, 0.0f, 0.0f, 0.0f, 0, 0, 0);
            blur_active_ = false;
        }
        return;
    }
    const float blur_rad = 0.0005f + blur_strength_ * 0.0065f;
    const float blur_alpha = clampf(0.42f + blur_strength_ * 0.54f, 0.0f, 0.96f);
    if (host_->screen_effect(host_->context, "giltui_menu_blur", "giltui/menu_blur",
                             blur_alpha, blur_rad, 0.0f, 0xA8A8A8u, BLSE_FX_FRAME_FULL, 50)) {
        blur_active_ = true;
    }
}

void MenuSuite::acquire_input_and_world_freeze() {
    if (preview_mode_ || !host_ || input_acquired_) return;
    input_acquired_ = true;

    if (BLSE_HOST_HAS(host_, hud_cursor) && host_->hud_cursor) {
        host_->hud_cursor(host_->context, 1);
    }
    if (BLSE_HOST_HAS(host_, menu_block) && host_->menu_block) {
        host_->menu_block(host_->context, "game_menu", 1);
    }
    if (BLSE_HOST_HAS(host_, block_key) && host_->block_key) {
        for (const char* k : kBlockedKeys) {
            host_->block_key(host_->context, k, 1);
        }
    }
    if (BLSE_HOST_HAS(host_, time_scale) && host_->time_scale) {
        host_->time_scale(host_->context, 0.001f);
    }
    send_world_freeze(true);
    if (blur_strength_ > 0.001f &&
        BLSE_HOST_HAS(host_, fx_available) && host_->fx_available &&
        BLSE_HOST_HAS(host_, screen_effect) && host_->screen_effect) {
        char why[128] = {};
        size_t sz = 0;
        if (host_->fx_available(host_->context, BLSE_FX_OVERLAY, why, sizeof(why), &sz)) {
            const float blur_rad = 0.0005f + blur_strength_ * 0.0065f;
            const float blur_alpha = clampf(0.42f + blur_strength_ * 0.54f, 0.0f, 0.96f);
            if (host_->screen_effect(host_->context, "giltui_menu_blur", "giltui/menu_blur",
                                     blur_alpha, blur_rad, 0.0f, 0xA8A8A8u, BLSE_FX_FRAME_FULL, 50)) {
                blur_active_ = true;
            }
        }
    }
}

void MenuSuite::release_input_and_world_freeze() {
    clear_3d_scene();
    if (!host_) {
        input_acquired_ = false;
        blur_active_ = false;
        return;
    }
    if (blur_active_ && BLSE_HOST_HAS(host_, screen_effect) && host_->screen_effect) {
        host_->screen_effect(host_->context, "giltui_menu_blur", nullptr, 0.0f, 0.0f, 0.0f, 0, 0, 0);
        blur_active_ = false;
    }
    if (!input_acquired_) return;
    input_acquired_ = false;

    if (BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus) {
        host_->hud_focus(host_->context, nullptr);
    }
    if (BLSE_HOST_HAS(host_, hud_cursor) && host_->hud_cursor) {
        host_->hud_cursor(host_->context, 0);
    }
    if (BLSE_HOST_HAS(host_, menu_block) && host_->menu_block) {
        host_->menu_block(host_->context, "game_menu", 0);
    }
    if (BLSE_HOST_HAS(host_, block_key) && host_->block_key) {
        for (const char* k : kBlockedKeys) {
            host_->block_key(host_->context, k, 0);
        }
    }
    if (BLSE_HOST_HAS(host_, time_scale) && host_->time_scale) {
        host_->time_scale(host_->context, 1.0f);
    }
    send_world_freeze(false);
}

void MenuSuite::request_snapshot() {
    if (!send_action_) return;
    MenuRequestMsg req;
    req.seq = next_seq_++;
    req.op = static_cast<int32_t>(MenuOp::Snapshot);
    send_action_(req);
}

void MenuSuite::send_op(MenuOp op, const char* classname) {
    if (!send_action_ || !classname || !classname[0]) return;
    MenuRequestMsg req;
    req.seq = next_seq_++;
    req.op = static_cast<int32_t>(op);
    std::strncpy(req.classname, classname, sizeof(req.classname) - 1);
    pending_item_cls_ = lower_copy(classname);
    send_action_(req);
}

void MenuSuite::open(MenuTab tab) {
    catalog_.ensure_loaded();
    const bool was_open = open_;
    open_ = true;
    preview_mode_ = false;
    modal_ = ModalKind::None;
    search_focused_ = false;
    if (!was_open) {
        list_shown_ = false;
        tab_ = tab;
        pending_tab_ = tab;
        switching_tab_ = false;
        open_anim_ = 0.0f;
        tab_anim_ = 1.0f;
        rose_.open();
        rose_over_shell_ = false;
        if (tab == MenuTab::Tween) {
            tween_sel_ = -1;
            for (int i = 0; i < 4; ++i) tween_hover_[i] = 0.0f;
        }
        reset_staged_upgrades();
        acquire_input_and_world_freeze();
        play_sound(UiSound::Open);
        request_snapshot();
    } else if (tab != tab_) {
        switch_tab(tab);
    }
    rebuild_inventory_view();
    rebuild_journal_view();
}

void MenuSuite::close() {
    if (!open_) return;
    open_ = false;
    preview_mode_ = false;
    modal_ = ModalKind::None;
    search_focused_ = false;
    text_cancel_cooldown_frames_ = 0;
    switching_tab_ = false;
    inv_search_.clear();
    j_search_.clear();
    inv_search_dirty_override_ = true;
    j_search_dirty_override_ = true;
    reset_staged_upgrades();
    release_input_and_world_freeze();
    play_sound(UiSound::Close);
}

void MenuSuite::force_close_for_game_event() {
    if (!open_ && !input_acquired_ && !scene_active_ && !blur_active_) return;
    open_ = false;
    modal_ = ModalKind::None;
    search_focused_ = false;
    text_cancel_cooldown_frames_ = 0;
    switching_tab_ = false;
    inv_search_.clear();
    j_search_.clear();
    inv_search_dirty_override_ = true;
    j_search_dirty_override_ = true;
    reset_staged_upgrades();
    release_input_and_world_freeze();
}

void MenuSuite::toggle_or_switch(MenuTab tab) {
    if (!open_) {
        open(tab);
    } else if (tab_ == tab && !switching_tab_) {
        close();
    } else {
        switch_tab(tab);
    }
}

void MenuSuite::switch_tab(MenuTab next) {
    if (next == tab_ && !switching_tab_) return;
    pending_tab_ = next;
    if (next == MenuTab::Tween) {
        tween_sel_ = -1;
        for (int i = 0; i < 4; ++i) tween_hover_[i] = 0.0f;
    }
    reset_staged_upgrades();
    if (preview_mode_) {
        tab_ = next;
        switching_tab_ = false;
        rebuild_inventory_view();
        rebuild_journal_view();
    } else {
        switching_tab_ = true;
    }
    modal_ = ModalKind::None;
    search_focused_ = false;
    inv_search_dirty_override_ = true;
    j_search_dirty_override_ = true;
    if (host_ && BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus) {
        host_->hud_focus(host_->context, nullptr);
    }
    clear_3d_scene();
    play_sound(UiSound::Page);
}

void MenuSuite::set_rose_sheet(bool on) {
    if (on && !rose_on_) rose_.open();
    rose_on_ = on;
}

void MenuSuite::set_open_for_preview(MenuTab tab) {
    rose_.open();
    preview_mode_ = true;
    open_ = true;
    tab_ = tab;
    pending_tab_ = tab;
    switching_tab_ = false;
    open_anim_ = 1.0f;
    tab_anim_ = 1.0f;
    modal_ = ModalKind::None;
    search_focused_ = false;
    search_hotkey_just_focused_ = false;
    if (tab == MenuTab::Tween) {
        tween_sel_ = -1;
        for (int i = 0; i < 4; ++i) tween_hover_[i] = 0.0f;
    }
    rebuild_inventory_view();
    rebuild_journal_view();
}

void MenuSuite::activate_tween_dir(int dir) {
    switch (dir) {
        case 0: // UP: Native GiltUI Upgrades Screen
            switch_tab(MenuTab::Upgrades);
            break;
        case 1: // RIGHT: Items (Inventory)
            switch_tab(MenuTab::Inventory);
            break;
        case 2: // DOWN: Journal
            switch_tab(MenuTab::Journal);
            break;
        case 3: // LEFT: Character Sheet
            switch_tab(MenuTab::Character);
            break;
        default:
            break;
    }
}

std::vector<int> MenuSuite::visible_upgrade_disciplines() const {
    bool show[kNumDisciplines] = {};
    for (int i = 0; i < kNumDisciplines; ++i) {
        if (snap_.disciplines[i] > 0 || staged_disc_[i] > 0) show[i] = true;
    }
    // Add the player's 3 native clan disciplines (even if currently rank 0).
    // Indices in kDisciplineDefs: 0=Ani, 1=Aus, 2=Cel, 3=Dem, 4=Dom, 5=For, 6=Obf, 7=Pot, 8=Pre, 9=Pro, 10=Tha
    switch (snap_.clan_id) {
        case 2: show[2] = show[7] = show[8] = true; break;   // Brujah
        case 3: show[0] = show[5] = show[9] = true; break;   // Gangrel
        case 4: show[1] = show[3] = show[6] = true; break;   // Malkavian
        case 5: show[0] = show[6] = show[7] = true; break;   // Nosferatu
        case 6: show[1] = show[2] = show[8] = true; break;   // Toreador
        case 7: show[1] = show[4] = show[10] = true; break;  // Tremere
        case 8: show[4] = show[5] = show[8] = true; break;   // Ventrue
        default: break;
    }
    std::vector<int> out;
    for (int i = 0; i < kNumDisciplines; ++i) {
        if (show[i]) out.push_back(i);
    }
    // The page has room for six (a player never has more without cheats): the keys must not reach hidden ones.
    if (out.size() > 6) out.resize(6);
    return out;
}

int MenuSuite::stat_base_value(int kind, int idx) const {
    if (kind == 0 && idx >= 0 && idx < kNumAttributes) return snap_.attributes[idx];
    if (kind == 1 && idx >= 0 && idx < kNumAbilities) return snap_.abilities[idx];
    if (kind == 2 && idx >= 0 && idx < kNumDisciplines) return snap_.disciplines[idx];
    if (kind == 3) return std::clamp(snap_.humanity, 0, 10);
    return 0;
}

int MenuSuite::stat_staged_value(int kind, int idx) const {
    if (kind == 0 && idx >= 0 && idx < kNumAttributes) return staged_attr_[idx];
    if (kind == 1 && idx >= 0 && idx < kNumAbilities) return staged_abl_[idx];
    if (kind == 2 && idx >= 0 && idx < kNumDisciplines) return staged_disc_[idx];
    if (kind == 3) return staged_humanity_;
    return 0;
}

int MenuSuite::stat_max_value(int kind, int idx) const {
    if (kind == 0 && idx == 5 && snap_.clan_id == 5) return 0; // Nosferatu Appearance locked at 0
    if (kind == 3) return 10;
    return 5;
}

int MenuSuite::staged_xp_spent() const {
    int total = 0;
    for (int i = 0; i < kNumAttributes; ++i) {
        for (int s = 0; s < staged_attr_[i]; ++s) total += stat_upgrade_cost(0, snap_.attributes[i] + s);
    }
    for (int i = 0; i < kNumAbilities; ++i) {
        for (int s = 0; s < staged_abl_[i]; ++s) total += stat_upgrade_cost(1, snap_.abilities[i] + s);
    }
    for (int i = 0; i < kNumDisciplines; ++i) {
        for (int s = 0; s < staged_disc_[i]; ++s) total += stat_upgrade_cost(2, snap_.disciplines[i] + s);
    }
    for (int s = 0; s < staged_humanity_; ++s) {
        total += stat_upgrade_cost(3, std::clamp(snap_.humanity, 0, 10) + s);
    }
    return total;
}

int MenuSuite::remaining_xp() const {
    return std::max(0, snap_.xp - staged_xp_spent());
}

bool MenuSuite::can_stage_upgrade(int kind, int idx, int delta) const {
    if (delta == 0) return false;
    const int base = stat_base_value(kind, idx);
    const int staged = stat_staged_value(kind, idx);
    const int max_v = stat_max_value(kind, idx);
    if (delta < 0) return staged > 0;
    const int cur = base + staged;
    if (cur >= max_v) return false;
    const int cost = stat_upgrade_cost(kind, cur);
    return cost > 0 && remaining_xp() >= cost;
}

bool MenuSuite::stage_upgrade(int kind, int idx, int delta) {
    if (!can_stage_upgrade(kind, idx, delta)) return false;
    uint8_t* slot = nullptr;
    if (kind == 0 && idx >= 0 && idx < kNumAttributes) slot = &staged_attr_[idx];
    else if (kind == 1 && idx >= 0 && idx < kNumAbilities) slot = &staged_abl_[idx];
    else if (kind == 2 && idx >= 0 && idx < kNumDisciplines) slot = &staged_disc_[idx];
    else if (kind == 3) slot = &staged_humanity_;
    if (!slot) return false;
    if (delta > 0) *slot = static_cast<uint8_t>(*slot + 1);
    else if (*slot > 0) *slot = static_cast<uint8_t>(*slot - 1);
    return true;
}

void MenuSuite::reset_staged_upgrades() {
    std::memset(staged_attr_, 0, sizeof(staged_attr_));
    std::memset(staged_abl_, 0, sizeof(staged_abl_));
    std::memset(staged_disc_, 0, sizeof(staged_disc_));
    staged_humanity_ = 0;
}

void MenuSuite::apply_staged_upgrades() {
    if (staged_xp_spent() <= 0) return;
    auto dispatch_stat = [&](const char* internal_name, int count) {
        if (!send_action_ || !internal_name || !internal_name[0] || count <= 0) return;
        MenuRequestMsg req;
        req.seq = next_seq_++;
        req.op = static_cast<int32_t>(MenuOp::UpgradeStat);
        std::strncpy(req.classname, internal_name, sizeof(req.classname) - 1);
        req.count = count;
        send_action_(req);
    };
    for (int i = 0; i < kNumAttributes; ++i) {
        if (staged_attr_[i] > 0) dispatch_stat(kAttributeDefs[i].internal_name, staged_attr_[i]);
    }
    for (int i = 0; i < kNumAbilities; ++i) {
        if (staged_abl_[i] > 0) dispatch_stat(kAbilityDefs[i].internal_name, staged_abl_[i]);
    }
    for (int i = 0; i < kNumDisciplines; ++i) {
        if (staged_disc_[i] > 0) dispatch_stat(kDisciplineDefs[i].internal_name, staged_disc_[i]);
    }
    if (staged_humanity_ > 0) {
        dispatch_stat("humanity", staged_humanity_);
    }
    reset_staged_upgrades();
    play_sound(UiSound::Confirm);
}

int MenuSuite::tween_dir_from_cursor(float rx, float ry) const {
    constexpr float kCx = 960.0f;
    constexpr float kCy = 520.0f;
    constexpr float kDeadzone = 46.0f;
    const float dx = rx - kCx;
    const float dy = ry - kCy;
    if (dx * dx + dy * dy < kDeadzone * kDeadzone) return -1;
    if (std::fabs(dy) >= std::fabs(dx)) return (dy < 0.0f) ? 0 : 2;
    return (dx > 0.0f) ? 1 : 3;
}

void MenuSuite::open_inspect_modal_for_selected(bool play_sfx) {
    if (inv_selected_ < 0 || inv_selected_ >= static_cast<int>(filtered_items_.size())) return;
    const auto& r = filtered_items_[static_cast<size_t>(inv_selected_)];
    if (!r.meta) return;
    modal_ = ModalKind::Inspect;
    modal_item_cls_ = r.meta->classname;
    modal_item_name_ = r.meta->display_name;
    if (r.meta->is_readable) record_read_letter(r.meta->classname.c_str());
    if (play_sfx) play_sound(r.meta->is_readable ? UiSound::Page : UiSound::Open);
}

void MenuSuite::open_inspect_modal_for_preview() {
    open_inspect_modal_for_selected(false);
}

void MenuSuite::apply_snapshot(const MenuSnapshot& snap) {
    snap_ = snap;
    pending_item_cls_.clear();
    // Drop any staged deltas that would now exceed available XP or max rank.
    if (staged_xp_spent() > snap_.xp) {
        reset_staged_upgrades();
    } else {
        for (int i = 0; i < kNumAttributes; ++i) {
            const int cap = std::max(0, stat_max_value(0, i) - static_cast<int>(snap_.attributes[i]));
            if (staged_attr_[i] > cap) staged_attr_[i] = static_cast<uint8_t>(cap);
        }
        for (int i = 0; i < kNumAbilities; ++i) {
            const int cap = std::max(0, 5 - static_cast<int>(snap_.abilities[i]));
            if (staged_abl_[i] > cap) staged_abl_[i] = static_cast<uint8_t>(cap);
        }
        for (int i = 0; i < kNumDisciplines; ++i) {
            const int cap = std::max(0, 5 - static_cast<int>(snap_.disciplines[i]));
            if (staged_disc_[i] > cap) staged_disc_[i] = static_cast<uint8_t>(cap);
        }
        const int hcap = std::max(0, 10 - std::clamp(snap_.humanity, 0, 10));
        if (staged_humanity_ > hcap) staged_humanity_ = static_cast<uint8_t>(hcap);
    }
    for (int i = 0; i < snap_.quest_count; ++i) {
        const MenuQuestState& qs = snap_.quests[i];
        if (!qs.title[0]) continue;
        int n = std::min<int>(static_cast<int>(qs.history_count), kMaxQuestHistory);
        for (int hi = 0; hi < n; ++hi) {
            if (qs.history[hi] > 0) record_quest_stage(qs.title, qs.history[hi]);
        }
        if (qs.state > 0) record_quest_stage(qs.title, qs.state);
    }
    if (!snap.ack_ok && snap.error[0]) {
        footer_error_ = snap.error;
        footer_error_timer_ = 4.0f;
    }
    rebuild_inventory_view();
    rebuild_journal_view();
}

void MenuSuite::record_quest_stage(const char* quest_title, int state_id) {
    if (!quest_title || !quest_title[0] || state_id <= 0) return;
    std::string key = lower_copy(quest_title);
    auto& stages = quest_history_[key];
    if (std::find(stages.begin(), stages.end(), state_id) == stages.end()) {
        stages.push_back(state_id);
    }
}

void MenuSuite::record_read_letter(const char* classname) {
    if (!classname || !classname[0]) return;
    std::string key = lower_copy(classname);
    if (std::find(read_letters_.begin(), read_letters_.end(), key) == read_letters_.end()) {
        read_letters_.push_back(key);
    }
}

void MenuSuite::set_active_weapon_ammo(const char* weapon_class, int clip, int clip_size, int reserve) {
    const char* wc = weapon_class ? weapon_class : "";
    const bool same_weapon = (hand_weapon_.size() == std::strlen(wc) && _stricmp(hand_weapon_.c_str(), wc) == 0);
    if (same_weapon && hand_clip_ == clip && hand_clip_size_ == clip_size && hand_reserve_ == reserve) {
        return;
    }
    if (!same_weapon) hand_weapon_ = wc[0] ? lower_copy(wc) : std::string();
    hand_clip_ = clip;
    hand_clip_size_ = clip_size;
    hand_reserve_ = reserve;
    ++inv_ammo_version_;
}

MenuSuite::GunAmmo MenuSuite::gun_ammo(const char* classname) const {
    GunAmmo a;
    if (!classname || !classname[0]) return a;
    if (host_ && BLSE_HOST_HAS(host_, weapon_ammo) && host_->weapon_ammo) {
        BLSE_WeaponAmmo wa{};
        wa.struct_size = sizeof(wa);
        if (host_->weapon_ammo(host_->context, classname, &wa)) {
            a.clip = wa.clip;
            a.clip_size = wa.clip_size;
            a.reserve = wa.reserve;
            return a;
        }
    }
    if (!hand_weapon_.empty() && hand_clip_ >= 0 && lower_copy(classname) == hand_weapon_) {
        a.clip = hand_clip_;
        a.clip_size = hand_clip_size_;
        a.reserve = std::max(0, hand_reserve_);
    }
    return a;
}

void MenuSuite::set_category(ItemCategory cat) {
    category_ = cat;
    if (cat != ItemCategory::Firearms && sort_col_ == SortColumn::Ammo) { // that column is gone
        sort_col_ = SortColumn::Name;
        sort_asc_ = true;
    }
    inv_selected_ = 0;
    inv_scroll_ = 0;
    rebuild_inventory_view();
}

void MenuSuite::set_sort(SortColumn col, bool ascending) {
    sort_col_ = col;
    sort_asc_ = ascending;
    rebuild_inventory_view();
}

void MenuSuite::set_search_query(const std::string& q) {
    if (tab_ == MenuTab::Journal) {
        j_search_ = q;
        j_selected_ = 0;
        j_scroll_ = 0;
        rebuild_journal_view();
    } else {
        inv_search_ = q;
        inv_selected_ = 0;
        inv_scroll_ = 0;
        rebuild_inventory_view();
    }
}

void MenuSuite::set_journal_filter(JournalFilter f) {
    j_filter_ = f;
    j_selected_ = 0;
    j_scroll_ = 0;
    rebuild_journal_view();
}

void MenuSuite::set_selected_row(int idx) {
    if (tab_ == MenuTab::Journal) {
        if (journal_rows_.empty()) j_selected_ = 0;
        else j_selected_ = std::clamp(idx, 0, static_cast<int>(journal_rows_.size()) - 1);
    } else {
        if (filtered_items_.empty()) inv_selected_ = 0;
        else inv_selected_ = std::clamp(idx, 0, static_cast<int>(filtered_items_.size()) - 1);
    }
}

int MenuSuite::inv_visible_rows() const {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    layout_inv_list_bounds(layout_, x0, y0, x1, y1);
    return std::clamp(static_cast<int>((y1 - 22.0f - 266.0f) / 38.0f), 6, 22);
}

void MenuSuite::rebuild_inventory_view() {
    filtered_items_.clear();
    std::memset(inv_cat_counts_, 0, sizeof(inv_cat_counts_));
    ++inv_rows_version_;
    const std::string q = lower_copy(inv_search_);

    for (int i = 0; i < snap_.item_count; ++i) {
        const MenuItemEntry& ent = snap_.items[i];
        if (!ent.classname[0]) continue;
        const ItemCatalogMeta& meta = catalog_.item_meta(ent.classname);
        if (meta.is_hidden) continue;

        inv_cat_counts_[0]++;
        const int cidx = static_cast<int>(meta.category);
        if (cidx >= 0 && cidx < static_cast<int>(ItemCategory::Count)) inv_cat_counts_[cidx]++;

        if (category_ != ItemCategory::All && meta.category != category_) continue;
        if (!q.empty()) {
            const std::string dn = lower_copy(meta.display_name);
            const std::string tl = lower_copy(meta.type_label);
            if (dn.find(q) == std::string::npos && tl.find(q) == std::string::npos) continue;
        }

        DisplayItemRow row;
        row.snap_index = i;
        row.meta = &meta;
        row.count = std::max(1, ent.count);
        row.flags = ent.flags;
        if (!hand_weapon_.empty() && _stricmp(ent.classname, hand_weapon_.c_str()) == 0) {
            row.flags |= kItemFlagEquipped;
        }
        if (!pending_item_cls_.empty() && _stricmp(ent.classname, pending_item_cls_.c_str()) == 0) {
            row.flags |= kItemFlagPending;
        }
        if (sort_col_ == SortColumn::Ammo) {
            const GunAmmo ga = gun_ammo(ent.classname);
            row.rounds = ga.known() ? std::max(0, ga.clip) + std::max(0, ga.reserve) : -1;
        }
        filtered_items_.push_back(row);
    }

    auto cmp = [&](const DisplayItemRow& a, const DisplayItemRow& b) {
        int d = 0;
        switch (sort_col_) {
            case SortColumn::Name:
                d = _stricmp(a.meta->display_name.c_str(), b.meta->display_name.c_str());
                break;
            case SortColumn::Type:
                d = a.meta->type_label.compare(b.meta->type_label);
                break;
            case SortColumn::Effect: {
                int ea = a.meta->dmg_num * 100 + a.meta->armor_rating * 10 + a.meta->blood_restored;
                int eb = b.meta->dmg_num * 100 + b.meta->armor_rating * 10 + b.meta->blood_restored;
                d = (ea < eb) ? -1 : (ea > eb ? 1 : 0);
                break;
            }
            case SortColumn::Value:
                d = (a.meta->worth < b.meta->worth) ? -1 : (a.meta->worth > b.meta->worth ? 1 : 0);
                break;
            case SortColumn::Qty:
                d = (a.count < b.count) ? -1 : (a.count > b.count ? 1 : 0);
                break;
            case SortColumn::Ammo:
                d = (a.rounds < b.rounds) ? -1 : (a.rounds > b.rounds ? 1 : 0);
                break;
        }
        if (d == 0) d = _stricmp(a.meta->display_name.c_str(), b.meta->display_name.c_str());
        return sort_asc_ ? (d < 0) : (d > 0);
    };
    std::sort(filtered_items_.begin(), filtered_items_.end(), cmp);

    if (filtered_items_.empty()) {
        inv_selected_ = 0;
        inv_scroll_ = 0;
    } else {
        const int vis_rows = inv_visible_rows();
        inv_selected_ = std::clamp(inv_selected_, 0, static_cast<int>(filtered_items_.size()) - 1);
        int max_scroll = std::max(0, static_cast<int>(filtered_items_.size()) - vis_rows);
        inv_scroll_ = std::clamp(inv_scroll_, 0, max_scroll);
        if (inv_selected_ < inv_scroll_) inv_scroll_ = inv_selected_;
        if (inv_selected_ >= inv_scroll_ + vis_rows) inv_scroll_ = inv_selected_ - vis_rows + 1;
    }
}

void MenuSuite::rebuild_journal_view() {
    journal_rows_.clear();
    const std::string q = lower_copy(j_search_);

    if (j_filter_ == JournalFilter::Letters) {
        std::vector<std::string> seen;
        for (int i = 0; i < snap_.item_count; ++i) {
            if (!snap_.items[i].classname[0]) continue;
            const ItemCatalogMeta& meta = catalog_.item_meta(snap_.items[i].classname);
            if (!meta.is_readable) continue;
            if (!q.empty() && lower_copy(meta.display_name).find(q) == std::string::npos) continue;
            DisplayJournalRow r;
            r.is_letter = true;
            r.key = meta.classname;
            r.display_name = meta.display_name;
            r.hub = "Carried";
            r.imeta = &meta;
            journal_rows_.push_back(std::move(r));
            seen.push_back(meta.classname);
        }
        for (const auto& cls : read_letters_) {
            if (std::find(seen.begin(), seen.end(), cls) != seen.end()) continue;
            const ItemCatalogMeta& meta = catalog_.item_meta(cls);
            if (!q.empty() && lower_copy(meta.display_name).find(q) == std::string::npos) continue;
            DisplayJournalRow r;
            r.is_letter = true;
            r.key = meta.classname;
            r.display_name = meta.display_name;
            r.hub = "Archive";
            r.imeta = &meta;
            journal_rows_.push_back(std::move(r));
        }
    } else {
        const int want_type = (j_filter_ == JournalFilter::Completed) ? 1
                            : (j_filter_ == JournalFilter::Failed ? 2 : 0);
        const char* want_hub = (j_hub_filter_ > 0 && j_hub_filter_ < 5) ? kHubFilterNames[j_hub_filter_] : nullptr;

        for (int i = 0; i < snap_.quest_count; ++i) {
            const MenuQuestState& qs = snap_.quests[i];
            if (qs.state <= 0 || !qs.title[0]) continue;
            const QuestDef* qd = catalog_.find_quest(qs.title);
            const QuestStageDef* st = qd ? qd->find_stage(qs.state) : nullptr;
            int stype = st ? st->status_type : 0;
            if (stype != want_type) continue;

            std::string hub = qd ? qd->hub : std::string("Other");
            if (want_hub && hub != want_hub) continue;
            std::string dname = (qd && !qd->display_name.empty()) ? qd->display_name : std::string(qs.title);
            if (!q.empty() && lower_copy(dname).find(q) == std::string::npos) continue;

            DisplayJournalRow r;
            r.is_letter = false;
            r.key = qs.title;
            r.display_name = dname;
            r.hub = hub;
            r.state_id = qs.state;
            r.status_type = stype;
            r.qdef = qd;
            journal_rows_.push_back(std::move(r));
        }

        std::sort(journal_rows_.begin(), journal_rows_.end(),
                  [](const DisplayJournalRow& a, const DisplayJournalRow& b) {
                      if (a.hub != b.hub) return a.hub < b.hub;
                      return a.display_name < b.display_name;
                  });
    }

    if (journal_rows_.empty()) {
        j_selected_ = 0;
        j_scroll_ = 0;
    } else {
        j_selected_ = std::clamp(j_selected_, 0, static_cast<int>(journal_rows_.size()) - 1);
        int max_scroll = std::max(0, static_cast<int>(journal_rows_.size()) - kJourVisibleRows);
        j_scroll_ = std::clamp(j_scroll_, 0, max_scroll);
        if (j_selected_ < j_scroll_) j_scroll_ = j_selected_;
        if (j_selected_ >= j_scroll_ + kJourVisibleRows) j_scroll_ = j_selected_ - kJourVisibleRows + 1;
    }
}

void MenuSuite::run_primary_inventory_action() {
    if (inv_selected_ < 0 || inv_selected_ >= static_cast<int>(filtered_items_.size())) return;
    const DisplayItemRow& row = filtered_items_[static_cast<size_t>(inv_selected_)];
    if (!row.meta) return;

    if (row.meta->is_readable) {
        open_inspect_modal_for_selected(true);
        return;
    }
    if (row.meta->is_consumable) {
        send_op(MenuOp::Use, row.meta->classname.c_str());
        play_sound(UiSound::Blood);
        return;
    }
    if (row.meta->category == ItemCategory::Melee ||
        row.meta->category == ItemCategory::Firearms ||
        row.meta->category == ItemCategory::Armor) {
        if ((row.flags & (kItemFlagEquipped | kItemFlagWorn)) != 0) {
            return;
        }
        send_op(MenuOp::Equip, row.meta->classname.c_str());
        play_sound(UiSound::Item);
        return;
    }
    open_inspect_modal_for_selected(true);
}

void MenuSuite::begin_drop_action() {
    if (inv_selected_ < 0 || inv_selected_ >= static_cast<int>(filtered_items_.size())) return;
    const DisplayItemRow& row = filtered_items_[static_cast<size_t>(inv_selected_)];
    if (!row.meta || !row.meta->is_droppable || row.meta->is_quest) {
        footer_error_ = "This item cannot be dropped.";
        footer_error_timer_ = 3.0f;
        play_sound(UiSound::Denied);
        return;
    }
    send_op(MenuOp::Drop, row.meta->classname.c_str());
    play_sound(UiSound::Drop);
}

// ---------------------------------------------------------------------------
// Input Handlers (B2: I/C/L & custom binds work while open; B1: ref-space mouse)
// ---------------------------------------------------------------------------

bool MenuSuite::try_handle_menu_hotkey(const std::string& key_low) {
    // 1. Respect the player's custom VTMB key bindings via BLSE key_binding
    if (host_ && BLSE_HOST_HAS(host_, key_binding) && host_->key_binding) {
        char bind_buf[128] = {};
        size_t bsz = 0;
        if (host_->key_binding(host_->context, key_low.c_str(), bind_buf, sizeof(bind_buf) - 1, &bsz) && bind_buf[0]) {
            std::string b = lower_copy(bind_buf);
            if (b.find("showinventory") != std::string::npos || b == "slot6") {
                toggle_or_switch(MenuTab::Inventory);
                return true;
            }
            if (b.find("chareditor") != std::string::npos) {
                toggle_or_switch(MenuTab::Character);
                return true;
            }
            if (b.find("questlog") != std::string::npos) {
                toggle_or_switch(MenuTab::Journal);
                return true;
            }
        }
    }
    // 2. Fallback to standard VTMB menu hotkeys
    if (key_low == "i") { toggle_or_switch(MenuTab::Inventory); return true; }
    if (key_low == "c") { toggle_or_switch(MenuTab::Character); return true; }
    if (key_low == "l" || key_low == "j") { toggle_or_switch(MenuTab::Journal); return true; }
    return false;
}

void MenuSuite::on_key_down(const char* key_name, const char* context) {
    if (!open_ || !key_name) return;
    const std::string k = lower_copy(key_name);
    const bool in_text = (context && std::strcmp(context, "text") == 0);

    if (k == "escape") {
        if (in_text || search_focused_ || text_cancel_cooldown_frames_ > 0) {
            search_focused_ = false;
            text_cancel_cooldown_frames_ = 0;
            if (host_ && BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus) {
                host_->hud_focus(host_->context, nullptr);
            }
            return;
        }
        if (modal_ != ModalKind::None) {
            modal_ = ModalKind::None;
            play_sound(UiSound::Close);
            return;
        }
        close();
        return;
    }

    if (in_text || search_focused_) return;

    if (modal_ == ModalKind::Inspect) {
        if (k == "f" || k == "enter" || k == "space") {
            modal_ = ModalKind::None;
            play_sound(UiSound::Close);
        }
        return;
    }

    // TAB: closes the Tween Menu, and the pages too unless the player turned that off (then back to the Tween Menu).
    if (k == "tab") {
        if (tab_closes_menus_ || (tab_ == MenuTab::Tween && !switching_tab_)) close();
        else switch_tab(MenuTab::Tween);
        return;
    }
    if (try_handle_menu_hotkey(k)) {
        return;
    }

    // Skyrim-style 4-way Tween Menu navigation (WASD / Arrows highlight; second press or E/Enter/Space opens).
    if (tab_ == MenuTab::Tween) {
        int dir = -1;
        if (k == "w" || k == "uparrow") dir = 0;
        else if (k == "d" || k == "rightarrow") dir = 1;
        else if (k == "s" || k == "downarrow") dir = 2;
        else if (k == "a" || k == "leftarrow") dir = 3;
        if (dir >= 0) {
            if (tween_sel_ == dir) {
                activate_tween_dir(dir);
            } else {
                tween_sel_ = dir;
                play_sound(UiSound::Move);
            }
            return;
        }
        if ((k == "e" || k == "enter" || k == "kp_enter" || k == "space") &&
            tween_sel_ >= 0 && tween_sel_ < 4) {
            activate_tween_dir(tween_sel_);
        }
        return;
    }

    // Q / E: cycle categories in standalone Inventory; flip Character <-> Journal in the dossier
    if ((k == "q" || k == "e") && tab_ != MenuTab::Upgrades) {
        if (tab_ == MenuTab::Inventory) {
            const int n = static_cast<int>(ItemCategory::Count);
            const int delta = (k == "q") ? (n - 1) : 1;
            set_category(static_cast<ItemCategory>((static_cast<int>(category_) + delta) % n));
            play_sound(UiSound::Move);
        } else {
            switch_tab(tab_ == MenuTab::Character ? MenuTab::Journal : MenuTab::Character);
        }
        return;
    }

    // Focus inventory search box (flag prevents stray '/' char typed on the same keystroke from polluting search)
    if (k == "/" && tab_ == MenuTab::Inventory) {
        if (host_ && BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus &&
            host_->hud_focus(host_->context, "ms.inv.srch") != 0) {
            search_focused_ = true;
            search_hotkey_just_focused_ = true;
        }
        return;
    }

    if (tab_ == MenuTab::Inventory) {
        if (k == "w" || k == "uparrow") {
            if (inv_selected_ > 0) { --inv_selected_; rebuild_inventory_view(); play_sound(UiSound::Move); }
        } else if (k == "s" || k == "downarrow") {
            if (inv_selected_ + 1 < static_cast<int>(filtered_items_.size())) { ++inv_selected_; rebuild_inventory_view(); play_sound(UiSound::Move); }
        } else if (k == "pgup") {
            inv_selected_ = std::max(0, inv_selected_ - 10); rebuild_inventory_view();
        } else if (k == "pgdn") {
            inv_selected_ = std::min(std::max(0, static_cast<int>(filtered_items_.size()) - 1), inv_selected_ + 10); rebuild_inventory_view();
        } else if (k == "a" || k == "leftarrow") {
            int c = (static_cast<int>(category_) + static_cast<int>(ItemCategory::Count) - 1) % static_cast<int>(ItemCategory::Count);
            set_category(static_cast<ItemCategory>(c));
            play_sound(UiSound::Page);
        } else if (k == "d" || k == "rightarrow") {
            int c = (static_cast<int>(category_) + 1) % static_cast<int>(ItemCategory::Count);
            set_category(static_cast<ItemCategory>(c));
            play_sound(UiSound::Page);
        } else if (k.size() == 1 && k[0] >= '1' && k[0] <= (category_ == ItemCategory::Firearms ? '5' : '4')) {
            // The columns from left to right (Firearms: Ammo is the 4th, Value the 5th)
            SortColumn sc = static_cast<SortColumn>(k[0] - '1');
            if (category_ == ItemCategory::Firearms && k[0] == '4') sc = SortColumn::Ammo;
            else if (k[0] == '5') sc = SortColumn::Value;
            if (sort_col_ == sc) sort_asc_ = !sort_asc_;
            else { sort_col_ = sc; sort_asc_ = (sc == SortColumn::Name || sc == SortColumn::Type); }
            rebuild_inventory_view();
            play_sound(UiSound::Page);
        } else if (k == "enter" || k == "kp_enter" || k == "space") {
            run_primary_inventory_action();
        } else if (k == "r") {
            begin_drop_action();
        } else if (k == "f") {
            open_inspect_modal_for_selected(true);
        }
    } else if (tab_ == MenuTab::Journal) {
        if (k == "w" || k == "uparrow") {
            if (j_selected_ > 0) { --j_selected_; rebuild_journal_view(); play_sound(UiSound::Move); }
        } else if (k == "s" || k == "downarrow") {
            if (j_selected_ + 1 < static_cast<int>(journal_rows_.size())) { ++j_selected_; rebuild_journal_view(); play_sound(UiSound::Move); }
        } else if (k == "a" || k == "leftarrow") {
            set_journal_filter(static_cast<JournalFilter>((static_cast<int>(j_filter_) + 3) % 4));
            play_sound(UiSound::Page);
        } else if (k == "d" || k == "rightarrow") {
            set_journal_filter(static_cast<JournalFilter>((static_cast<int>(j_filter_) + 1) % 4));
            play_sound(UiSound::Page);
        } else if ((k == "z" || k == "x") && j_filter_ != JournalFilter::Letters) {
            j_hub_filter_ = (j_hub_filter_ + (k == "z" ? 4 : 1)) % 5;
            j_selected_ = 0;
            j_scroll_ = 0;
            rebuild_journal_view();
            play_sound(UiSound::Page);
        }
    } else if (tab_ == MenuTab::Upgrades) {
        const std::vector<int> discs = visible_upgrade_disciplines();
        auto move_sound = [&]() { play_sound(UiSound::Move); };
        if (k == "e" || k == "enter" || k == "kp_enter" || k == "space" || k == "=" || k == "kp_plus") {
            if (stage_upgrade(upg_hover_kind_, upg_hover_idx_, +1)) play_sound(UiSound::Confirm);
            else play_sound(UiSound::Denied);
        } else if (k == "r" || k == "backspace" || k == "-" || k == "kp_minus") {
            if (stage_upgrade(upg_hover_kind_, upg_hover_idx_, -1)) play_sound(UiSound::Close);
        } else if (k == "f") {
            if (staged_xp_spent() > 0) apply_staged_upgrades();
        } else if (k == "w" || k == "uparrow") {
            if (upg_hover_kind_ == 0) {
                int col = upg_hover_idx_ / 3, row = upg_hover_idx_ % 3;
                if (row > 0) { upg_hover_idx_ = col * 3 + (row - 1); move_sound(); }
            } else if (upg_hover_kind_ == 1) {
                int col = upg_hover_idx_ / 4, row = upg_hover_idx_ % 4;
                if (row > 0) upg_hover_idx_ = col * 4 + (row - 1);
                else { upg_hover_kind_ = 0; upg_hover_idx_ = col * 3 + 2; }
                move_sound();
            } else if (upg_hover_kind_ == 2) {
                auto it = std::find(discs.begin(), discs.end(), upg_hover_idx_);
                int pos = (it != discs.end()) ? static_cast<int>(it - discs.begin()) : 0;
                if (pos >= 3) upg_hover_idx_ = discs[static_cast<size_t>(pos - 3)];
                else { upg_hover_kind_ = 1; upg_hover_idx_ = std::min(2, pos) * 4 + 3; }
                move_sound();
            } else if (upg_hover_kind_ == 3) {
                if (!discs.empty()) { upg_hover_kind_ = 2; upg_hover_idx_ = discs.back(); }
                else { upg_hover_kind_ = 1; upg_hover_idx_ = 3; }
                move_sound();
            }
        } else if (k == "s" || k == "downarrow") {
            if (upg_hover_kind_ == 0) {
                int col = upg_hover_idx_ / 3, row = upg_hover_idx_ % 3;
                if (row < 2) upg_hover_idx_ = col * 3 + (row + 1);
                else { upg_hover_kind_ = 1; upg_hover_idx_ = col * 4; }
                move_sound();
            } else if (upg_hover_kind_ == 1) {
                int col = upg_hover_idx_ / 4, row = upg_hover_idx_ % 4;
                if (row < 3) upg_hover_idx_ = col * 4 + (row + 1);
                else if (!discs.empty()) {
                    upg_hover_kind_ = 2;
                    upg_hover_idx_ = discs[static_cast<size_t>(std::min<int>(col, static_cast<int>(discs.size()) - 1))];
                } else {
                    upg_hover_kind_ = 3; upg_hover_idx_ = 0;
                }
                move_sound();
            } else if (upg_hover_kind_ == 2) {
                auto it = std::find(discs.begin(), discs.end(), upg_hover_idx_);
                int pos = (it != discs.end()) ? static_cast<int>(it - discs.begin()) : 0;
                if (pos + 3 < static_cast<int>(discs.size())) upg_hover_idx_ = discs[static_cast<size_t>(pos + 3)];
                else { upg_hover_kind_ = 3; upg_hover_idx_ = 0; }
                move_sound();
            }
        } else if (k == "a" || k == "leftarrow") {
            if (upg_hover_kind_ == 0) {
                int col = upg_hover_idx_ / 3, row = upg_hover_idx_ % 3;
                if (col > 0) { upg_hover_idx_ = (col - 1) * 3 + row; move_sound(); }
            } else if (upg_hover_kind_ == 1) {
                int col = upg_hover_idx_ / 4, row = upg_hover_idx_ % 4;
                if (col > 0) { upg_hover_idx_ = (col - 1) * 4 + row; move_sound(); }
            } else if (upg_hover_kind_ == 2 && !discs.empty()) {
                auto it = std::find(discs.begin(), discs.end(), upg_hover_idx_);
                if (it != discs.end() && it != discs.begin()) { upg_hover_idx_ = *(--it); move_sound(); }
            }
        } else if (k == "d" || k == "rightarrow") {
            if (upg_hover_kind_ == 0) {
                int col = upg_hover_idx_ / 3, row = upg_hover_idx_ % 3;
                if (col < 2) { upg_hover_idx_ = (col + 1) * 3 + row; move_sound(); }
            } else if (upg_hover_kind_ == 1) {
                int col = upg_hover_idx_ / 4, row = upg_hover_idx_ % 4;
                if (col < 2) { upg_hover_idx_ = (col + 1) * 4 + row; move_sound(); }
            } else if (upg_hover_kind_ == 2 && !discs.empty()) {
                auto it = std::find(discs.begin(), discs.end(), upg_hover_idx_);
                if (it != discs.end() && (it + 1) != discs.end()) { upg_hover_idx_ = *(it + 1); move_sound(); }
            }
        }
    } else if (tab_ == MenuTab::Character && rose_on_) {
        const char dir = (k == "w" || k == "uparrow") ? 'w' : (k == "s" || k == "downarrow") ? 's'
                       : (k == "a" || k == "leftarrow") ? 'a' : (k == "d" || k == "rightarrow") ? 'd' : 0;
        if (dir && rose_.move(snap_, dir)) play_sound(UiSound::Move);
    } else if (tab_ == MenuTab::Character) {
        std::vector<int> owned_discs;
        for (int i = 0; i < kNumDisciplines; ++i) {
            if (snap_.disciplines[i] > 0) owned_discs.push_back(i);
        }
        if (k == "w" || k == "uparrow") {
            if (char_hover_kind_ == 0) {
                int col = char_hover_idx_ / 3, row = char_hover_idx_ % 3;
                if (row > 0) char_hover_idx_ = col * 3 + (row - 1);
            } else if (char_hover_kind_ == 1) {
                int col = char_hover_idx_ / 4, row = char_hover_idx_ % 4;
                if (row > 0) char_hover_idx_ = col * 4 + (row - 1);
                else { char_hover_kind_ = 0; char_hover_idx_ = col * 3 + 2; }
            } else if (!owned_discs.empty()) {
                auto it = std::find(owned_discs.begin(), owned_discs.end(), char_hover_idx_);
                if (it != owned_discs.end() && it != owned_discs.begin()) char_hover_idx_ = *(--it);
            }
            play_sound(UiSound::Move);
        } else if (k == "s" || k == "downarrow") {
            if (char_hover_kind_ == 0) {
                int col = char_hover_idx_ / 3, row = char_hover_idx_ % 3;
                if (row < 2) char_hover_idx_ = col * 3 + (row + 1);
                else { char_hover_kind_ = 1; char_hover_idx_ = col * 4; }
            } else if (char_hover_kind_ == 1) {
                int col = char_hover_idx_ / 4, row = char_hover_idx_ % 4;
                if (row < 3) char_hover_idx_ = col * 4 + (row + 1);
            } else if (!owned_discs.empty()) {
                auto it = std::find(owned_discs.begin(), owned_discs.end(), char_hover_idx_);
                if (it != owned_discs.end() && (it + 1) != owned_discs.end()) char_hover_idx_ = *(it + 1);
            }
            play_sound(UiSound::Move);
        } else if (k == "a" || k == "leftarrow") {
            if (char_hover_kind_ == 0) {
                int col = char_hover_idx_ / 3, row = char_hover_idx_ % 3;
                if (col > 0) char_hover_idx_ = (col - 1) * 3 + row;
            } else if (char_hover_kind_ == 1) {
                int col = char_hover_idx_ / 4, row = char_hover_idx_ % 4;
                if (col > 0) char_hover_idx_ = (col - 1) * 4 + row;
            } else {
                char_hover_kind_ = 0;
                char_hover_idx_ = 6;
            }
            play_sound(UiSound::Move);
        } else if (k == "d" || k == "rightarrow") {
            if (char_hover_kind_ == 0) {
                int col = char_hover_idx_ / 3, row = char_hover_idx_ % 3;
                if (col < 2) char_hover_idx_ = (col + 1) * 3 + row;
                else if (!owned_discs.empty()) { char_hover_kind_ = 2; char_hover_idx_ = owned_discs[0]; }
            } else if (char_hover_kind_ == 1) {
                int col = char_hover_idx_ / 4, row = char_hover_idx_ % 4;
                if (col < 2) char_hover_idx_ = (col + 1) * 4 + row;
                else if (!owned_discs.empty()) { char_hover_kind_ = 2; char_hover_idx_ = owned_discs[0]; }
            }
            play_sound(UiSound::Move);
        }
    }
}

void MenuSuite::on_hud_click(const char* id, const char* button, float x, float y) {
    if (!open_ || !button) return;
    cursor_x_ = x;
    cursor_y_ = y;
    const MenuFrame mf(last_vp_);
    const float rx = mf.to_ref_x(x);
    const float ry = mf.to_ref_y(y);
    const std::string btn = lower_copy(button);
    const std::string eid = id ? std::string(id) : std::string();

    // Aspect-ratio-safe mouse wheel hit-testing in 1920x1080 reference pixels
    if (btn == "mwheelup" || btn == "mwheeldown") {
        const int delta = (btn == "mwheelup") ? -1 : 1;
        if (point_over_scene(rx, ry)) {
            scene_zoom_ = clampf(scene_zoom_ - static_cast<float>(delta) * 0.12f, 0.85f, 1.75f);
            scene_manual_ = true;
            return;
        }
        if (modal_ != ModalKind::None) return;
        if (tab_ == MenuTab::Inventory) {
            bool over_list = (rx >= 64.0f && rx <= 864.0f && ry >= 140.0f && ry <= 976.0f);
            if (layout_) {
                const LayoutScreenRect lr = layout_slot_rect(LayoutSlot::InvList, last_vp_, *layout_);
                over_list = (x >= lr.x && x <= lr.x + lr.w && y >= lr.y && y <= lr.y + lr.h);
            }
            if (over_list) {
                const int vis_rows = inv_visible_rows();
                int max_scroll = std::max(0, static_cast<int>(filtered_items_.size()) - vis_rows);
                inv_scroll_ = std::clamp(inv_scroll_ + delta * 2, 0, max_scroll);
            }
        } else if (tab_ == MenuTab::Journal) {
            if (rx >= 148.0f && rx <= 764.0f && ry >= 260.0f && ry <= 910.0f) {
                int max_scroll = std::max(0, static_cast<int>(journal_rows_.size()) - kJourVisibleRows);
                j_scroll_ = std::clamp(j_scroll_ + delta * 2, 0, max_scroll);
            }
        }
        return;
    }

    if (btn != "mouse1") return;

    // Clicking the model hands it to the player: it stops turning by itself and follows drags.
    if (point_over_scene(rx, ry)) {
        scene_manual_ = true;
        scene_dragging_ = true;
    }

    bool is_dbl = (!eid.empty() && eid == last_click_id_ && (clock_ - last_click_time_) < 0.35f);
    last_click_id_ = eid;
    last_click_time_ = clock_;

    // Modal clicks (including clicking outside the modal card to dismiss)
    if (modal_ == ModalKind::Inspect) {
        if (eid == "ms.mod.cl" || eid == "ms.mod.dim") { modal_ = ModalKind::None; play_sound(UiSound::Close); return; }
        return;
    }

    // Tween Menu clicks (label hitboxes or clicking anywhere in the active quadrant)
    if (tab_ == MenuTab::Tween) {
        if (eid.rfind("ms.tw.", 0) == 0 && eid.size() > 6 && std::isdigit(static_cast<unsigned char>(eid[6]))) {
            const int dir = std::atoi(eid.c_str() + 6);
            if (dir >= 0 && dir < 4) { activate_tween_dir(dir); return; }
        }
        if (ry < 956.0f) {
            const int qdir = tween_dir_from_cursor(rx, ry);
            if (qdir >= 0) { activate_tween_dir(qdir); return; }
        }
        return;
    }

    // Header tabs & Q/E caps (Character <-> Journal dossier)
    if (eid == "ms.tab.1") { switch_tab(MenuTab::Character); return; }
    if (eid == "ms.tab.2") { switch_tab(MenuTab::Journal); return; }
    if (eid == "ms.rs.tab2" || eid == "ms.rs.kq.kc" || eid == "ms.rs.ke.kc") { switch_tab(MenuTab::Journal); return; }
    if (eid == "ms.kq.kc" || eid == "ms.ke.kc") {
        switch_tab(tab_ == MenuTab::Character ? MenuTab::Journal : MenuTab::Character);
        return;
    }

    // Inventory clicks
    if (eid.rfind("ms.cat.", 0) == 0) {
        int c = std::atoi(eid.c_str() + 7);
        if (c >= 0 && c < static_cast<int>(ItemCategory::Count)) {
            set_category(static_cast<ItemCategory>(c));
            play_sound(UiSound::Page);
        }
        return;
    }
    if (eid.rfind("ms.col.", 0) == 0) {
        int col = std::atoi(eid.c_str() + 7);
        if ((col >= 0 && col <= 3) || (col == static_cast<int>(SortColumn::Ammo) && category_ == ItemCategory::Firearms)) {
            SortColumn sc = static_cast<SortColumn>(col);
            if (sort_col_ == sc) sort_asc_ = !sort_asc_;
            else { sort_col_ = sc; sort_asc_ = (sc == SortColumn::Name || sc == SortColumn::Type); }
            rebuild_inventory_view();
            play_sound(UiSound::Page);
        }
        return;
    }
    if (eid.rfind("ms.row.", 0) == 0) {
        int slot = std::atoi(eid.c_str() + 7);
        int idx = inv_scroll_ + slot;
        if (idx >= 0 && idx < static_cast<int>(filtered_items_.size())) {
            inv_selected_ = idx;
            run_primary_inventory_action();
        }
        return;
    }
    if (eid == "ms.act.1") { run_primary_inventory_action(); return; }
    if (eid == "ms.act.2") { begin_drop_action(); return; }
    if (eid == "ms.act.3") { open_inspect_modal_for_selected(true); return; }
    if (eid == "ms.inv.srch") { search_focused_ = true; search_hotkey_just_focused_ = false; return; }

    // Native Upgrades tab clicks
    if (tab_ == MenuTab::Upgrades) {
        if (eid == "ms.up.apply") {
            apply_staged_upgrades();
            return;
        }
        if (eid == "ms.up.reset") {
            if (staged_xp_spent() > 0) {
                reset_staged_upgrades();
                play_sound(UiSound::Close);
            }
            return;
        }
        auto parse_up_id = [&](const char* pfx, int kind, int limit, int delta, bool focus_only) -> bool {
            const size_t n = std::strlen(pfx);
            if (eid.rfind(pfx, 0) != 0) return false;
            int idx = 0;
            if (limit > 1) {
                if (eid.size() <= n || !std::isdigit(static_cast<unsigned char>(eid[n]))) return false;
                idx = std::atoi(eid.c_str() + n);
                if (idx < 0 || idx >= limit) return false;
            }
            upg_hover_kind_ = kind;
            upg_hover_idx_ = idx;
            if (!focus_only || is_dbl) {
                const int d = focus_only ? +1 : delta;
                if (stage_upgrade(kind, idx, d)) {
                    play_sound(d > 0 ? UiSound::Confirm : UiSound::Close);
                } else if (d > 0) {
                    play_sound(UiSound::Denied);
                }
            } else {
                play_sound(UiSound::Move);
            }
            return true;
        };
        if (parse_up_id("ms.up.pa", 0, kNumAttributes, +1, false)) return;
        if (parse_up_id("ms.up.ma", 0, kNumAttributes, -1, false)) return;
        if (parse_up_id("ms.up.pb", 1, kNumAbilities,  +1, false)) return;
        if (parse_up_id("ms.up.mb", 1, kNumAbilities,  -1, false)) return;
        if (parse_up_id("ms.up.pd", 2, kNumDisciplines,+1, false)) return;
        if (parse_up_id("ms.up.md", 2, kNumDisciplines,-1, false)) return;
        if (parse_up_id("ms.up.ph", 3, 1,              +1, false)) return;
        if (parse_up_id("ms.up.mh", 3, 1,              -1, false)) return;
        if (parse_up_id("ms.up.a",  0, kNumAttributes,  0, true))  return;
        if (parse_up_id("ms.up.b",  1, kNumAbilities,   0, true))  return;
        if (parse_up_id("ms.up.d",  2, kNumDisciplines, 0, true))  return;
        if (eid == "ms.up.h") {
            upg_hover_kind_ = 3;
            upg_hover_idx_ = 0;
            if (is_dbl && stage_upgrade(3, 0, +1)) play_sound(UiSound::Confirm);
            else play_sound(UiSound::Move);
            return;
        }
        return;
    }

    // Character clicks
    if (tab_ == MenuTab::Character && rose_on_) {
        const MenuFrame page(RoseSheet::frame(last_vp_));
        if (rose_.point_at(snap_, page.to_ref_x(x), page.to_ref_y(y))) play_sound(UiSound::Move);
        return;
    }
    if (eid.rfind("ms.ch.a", 0) == 0 && eid.size() > 7 && std::isdigit(static_cast<unsigned char>(eid[7]))) {
        int idx = std::atoi(eid.c_str() + 7);
        if (idx >= 0 && idx < kNumAttributes) { char_hover_kind_ = 0; char_hover_idx_ = idx; }
        return;
    }
    if (eid.rfind("ms.ch.b", 0) == 0 && eid.size() > 7 && std::isdigit(static_cast<unsigned char>(eid[7]))) {
        int idx = std::atoi(eid.c_str() + 7);
        if (idx >= 0 && idx < kNumAbilities) { char_hover_kind_ = 1; char_hover_idx_ = idx; }
        return;
    }
    if (eid.rfind("ms.ch.d", 0) == 0 && eid.size() > 7 && std::isdigit(static_cast<unsigned char>(eid[7]))) {
        int idx = std::atoi(eid.c_str() + 7);
        if (idx >= 0 && idx < kNumDisciplines) { char_hover_kind_ = 2; char_hover_idx_ = idx; }
        return;
    }

    // Journal clicks
    if (eid.rfind("ms.jf.", 0) == 0) {
        int f = std::atoi(eid.c_str() + 6);
        if (f >= 0 && f <= 3) { set_journal_filter(static_cast<JournalFilter>(f)); play_sound(UiSound::Page); }
        return;
    }
    if (eid.rfind("ms.jh.", 0) == 0) {
        int h = std::atoi(eid.c_str() + 6);
        if (h >= 0 && h < 5) { j_hub_filter_ = h; j_selected_ = 0; j_scroll_ = 0; rebuild_journal_view(); play_sound(UiSound::Page); }
        return;
    }
    if (eid.rfind("ms.jr.", 0) == 0) {
        int slot = std::atoi(eid.c_str() + 6);
        int idx = j_scroll_ + slot;
        if (idx >= 0 && idx < static_cast<int>(journal_rows_.size())) {
            j_selected_ = idx;
            play_sound(UiSound::Move);
        }
        return;
    }
    if (eid == "ms.j.srch") { search_focused_ = true; return; }
}

void MenuSuite::on_hud_hover(const char* id) {
    if (!open_) return;
    hovered_id_ = id ? std::string(id) : std::string();
    if (tab_ == MenuTab::Tween) {
        if (hovered_id_.rfind("ms.tw.", 0) == 0 && hovered_id_.size() > 6 &&
            std::isdigit(static_cast<unsigned char>(hovered_id_[6]))) {
            const int dir = std::atoi(hovered_id_.c_str() + 6);
            if (dir >= 0 && dir < 4 && dir != tween_sel_) {
                tween_sel_ = dir;
                play_sound(UiSound::Move);
            }
        }
        return;
    }
    if (tab_ == MenuTab::Upgrades) {
        auto try_up_hover = [&](const char* pfx, int kind, int limit) -> bool {
            const size_t n = std::strlen(pfx);
            if (hovered_id_.rfind(pfx, 0) != 0) return false;
            if (limit == 1) { upg_hover_kind_ = kind; upg_hover_idx_ = 0; return true; }
            if (hovered_id_.size() > n && std::isdigit(static_cast<unsigned char>(hovered_id_[n]))) {
                upg_hover_kind_ = kind;
                upg_hover_idx_ = std::clamp(std::atoi(hovered_id_.c_str() + n), 0, limit - 1);
                return true;
            }
            return false;
        };
        if (try_up_hover("ms.up.pa", 0, kNumAttributes) || try_up_hover("ms.up.ma", 0, kNumAttributes) || try_up_hover("ms.up.a", 0, kNumAttributes)) return;
        if (try_up_hover("ms.up.pb", 1, kNumAbilities)  || try_up_hover("ms.up.mb", 1, kNumAbilities)  || try_up_hover("ms.up.b", 1, kNumAbilities))  return;
        if (try_up_hover("ms.up.pd", 2, kNumDisciplines)|| try_up_hover("ms.up.md", 2, kNumDisciplines)|| try_up_hover("ms.up.d", 2, kNumDisciplines))return;
        if (hovered_id_ == "ms.up.h" || hovered_id_ == "ms.up.ph" || hovered_id_ == "ms.up.mh") {
            upg_hover_kind_ = 3;
            upg_hover_idx_ = 0;
        }
        return;
    }
    if (tab_ == MenuTab::Inventory && modal_ == ModalKind::None && !scene_dragging_) {
        if (hovered_id_.rfind("ms.row.", 0) == 0) {
            const int slot = std::atoi(hovered_id_.c_str() + 7);
            const int idx = inv_scroll_ + slot;
            if (idx >= 0 && idx < static_cast<int>(filtered_items_.size()) && idx != inv_selected_) {
                inv_selected_ = idx;
                play_sound(UiSound::Move);
            }
        }
        return;
    }
    if (tab_ == MenuTab::Character) {
        if (hovered_id_.rfind("ms.ch.a", 0) == 0) {
            char_hover_kind_ = 0;
            char_hover_idx_ = std::clamp(std::atoi(hovered_id_.c_str() + 7), 0, kNumAttributes - 1);
        } else if (hovered_id_.rfind("ms.ch.b", 0) == 0) {
            char_hover_kind_ = 1;
            char_hover_idx_ = std::clamp(std::atoi(hovered_id_.c_str() + 7), 0, kNumAbilities - 1);
        } else if (hovered_id_.rfind("ms.ch.d", 0) == 0) {
            char_hover_kind_ = 2;
            char_hover_idx_ = std::clamp(std::atoi(hovered_id_.c_str() + 7), 0, kNumDisciplines - 1);
        }
    }
}

void MenuSuite::on_mouse_move(float dx, float dy, float x, float y) {
    if (!open_) return;
    cursor_x_ = x;
    cursor_y_ = y;
    if (tab_ == MenuTab::Tween && modal_ == ModalKind::None) {
        const MenuFrame mf(last_vp_);
        const float rx = mf.to_ref_x(x);
        const float ry = mf.to_ref_y(y);
        if (ry < 956.0f) {
            const int qdir = tween_dir_from_cursor(rx, ry);
            if (qdir >= 0 && qdir != tween_sel_) {
                tween_sel_ = qdir;
                play_sound(UiSound::Move);
            }
        }
        return;
    }
    if (tab_ == MenuTab::Character && rose_on_ && modal_ == ModalKind::None) {
        const MenuFrame mf(RoseSheet::frame(last_vp_));
        if (rose_.point_at(snap_, mf.to_ref_x(x), mf.to_ref_y(y))) play_sound(UiSound::Move);
        return;
    }
    if (!scene_active_ || !scene_dragging_) return;
    // The drag started on the model; keep turning it until the physical primary mouse button is released.
#ifdef _WIN32
    if (!preview_mode_) {
        const int primary_vk = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        if ((GetAsyncKeyState(primary_vk) & 0x8000) == 0) {
            scene_dragging_ = false;
            return;
        }
    }
#else
    if (host_ && BLSE_HOST_HAS(host_, key_state) && host_->key_state &&
        host_->key_state(host_->context, "MOUSE1") != 1) {
        scene_dragging_ = false;
        return;
    }
#endif
    scene_manual_ = true;
    scene_yaw_ = std::fmod(scene_yaw_ + dx * 0.45f, 360.0f);
    scene_pitch_ = clampf(scene_pitch_ + dy * 0.30f, -45.0f, 55.0f);
}

bool MenuSuite::point_over_scene(float rx, float ry) const {
    if (!scene_active_) return false;
    if (modal_ == ModalKind::Inspect) return rx >= 400.0f && rx <= 1520.0f && ry >= 140.0f && ry <= 650.0f;
    if (modal_ != ModalKind::None || tab_ != MenuTab::Inventory) return false;
    float x0 = 870.0f, x1 = 1900.0f, y0 = 40.0f, y1 = 700.0f;
    if (layout_ && !layout_->get(LayoutSlot::InvStage).is_default()) {
        const auto& tr = layout_->get(LayoutSlot::InvStage);
        constexpr float ax = 1380.0f, ay = 372.0f;
        x0 = ax + (x0 - ax) * tr.scale + tr.dx;
        x1 = ax + (x1 - ax) * tr.scale + tr.dx;
        y0 = ay + (y0 - ay) * tr.scale + tr.dy;
        y1 = ay + (y1 - ay) * tr.scale + tr.dy;
    }
    return rx >= x0 && rx <= x1 && ry >= y0 && ry <= y1;
}

void MenuSuite::on_text_changed(const char* id, const char* text) {
    if (!open_ || !id || !text) return;
    std::string cleaned = text;
    bool stripped = false;
    const bool is_inv = (std::strcmp(id, "ms.inv.srch") == 0);
    const bool is_j   = (std::strcmp(id, "ms.j.srch") == 0);
    if (search_hotkey_just_focused_ && (is_inv || is_j)) {
        search_hotkey_just_focused_ = false;
        const std::string& prev = is_inv ? inv_search_ : j_search_;
        if (cleaned == prev + "/") {
            cleaned = prev;
            stripped = true;
        } else if (!cleaned.empty() && cleaned[0] == '/' && prev.empty()) {
            cleaned.erase(0, 1);
            stripped = true;
        }
    }
    if (is_inv) {
        inv_search_ = cleaned;
        if (stripped) inv_search_dirty_override_ = true;
        inv_selected_ = 0;
        inv_scroll_ = 0;
        rebuild_inventory_view();
    } else if (is_j) {
        j_search_ = cleaned;
        if (stripped) j_search_dirty_override_ = true;
        j_selected_ = 0;
        j_scroll_ = 0;
        rebuild_journal_view();
    }
}

void MenuSuite::on_text_submit(const char*) {
    search_focused_ = false;
    search_hotkey_just_focused_ = false;
}
void MenuSuite::on_text_cancel(const char*) {
    search_focused_ = false;
    search_hotkey_just_focused_ = false;
    text_cancel_cooldown_frames_ = 2;
}

// ---------------------------------------------------------------------------
// 3D Live Item Turntable (BLSE scene_*)
// ---------------------------------------------------------------------------

void MenuSuite::clear_3d_scene() {
    if (scene_active_ && host_ && BLSE_HOST_HAS(host_, scene_remove) && host_->scene_remove) {
        host_->scene_remove(host_->context, "ms.scn", nullptr);
    }
    scene_active_ = false;
    scene_enlarged_ = false;
    scene_model_path_.clear();
}

void MenuSuite::update_3d_scene(const UiViewport& vp, const ItemCatalogMeta* meta, float dt, float alpha, bool enlarged) {
    if (preview_mode_ || !host_ || !BLSE_HOST_HAS(host_, scene_set) || !host_->scene_set ||
        !host_->scene_model || !meta || meta->infomodel.empty() ||
        meta->infomodel.find("w_null") != std::string::npos) {
        clear_3d_scene();
        return;
    }

    const MenuFrame mf(vp);
    float base_sx = enlarged ? mf.x(480.0f) : mf.x(920.0f);
    float base_sy = enlarged ? mf.y(196.0f) : mf.y(124.0f);
    float base_sw = enlarged ? mf.dw(960.0f) : mf.dw(920.0f);
    float base_sh = enlarged ? mf.dh(440.0f) : mf.dh(496.0f);
    if (!enlarged && layout_ && !layout_->get(LayoutSlot::InvStage).is_default()) {
        const LayoutScreenRect sr = layout_slot_rect(LayoutSlot::InvStage, vp, *layout_);
        base_sx = sr.x;
        base_sy = sr.y;
        base_sw = sr.w;
        base_sh = sr.h;
    }

    const float z = clampf(scene_zoom_, 0.85f, 1.75f);
    const float sw = base_sw * z;
    const float sh = base_sh * z;
    const float sx = base_sx + (base_sw - sw) * 0.5f;
    const float sy = base_sy + (base_sh - sh) * 0.5f;

    const uint32_t tint_rgba = mul_alpha(0xFFFFFFFFu, alpha);

    if (!scene_active_ || scene_model_path_ != meta->infomodel) {
        clear_3d_scene();
        scene_zoom_ = 1.0f;
        // A newly shown item starts from the standard angle and turns by itself again.
        scene_yaw_ = 32.0f;
        scene_pitch_ = 10.0f;
        scene_manual_ = false;
        scene_dragging_ = false;
        if (!host_->scene_set(host_->context, "ms.scn", base_sx, base_sy, base_sw, base_sh)) return;
        host_->scene_color(host_->context, "ms.scn", BLSE_SCENE_CLEAR_OFF, 0);
        host_->scene_color(host_->context, "ms.scn", BLSE_SCENE_AMBIENT, 0x1E1E20FFu);
        host_->scene_color(host_->context, "ms.scn", BLSE_SCENE_TINT, tint_rgba);
        host_->scene_projection(host_->context, "ms.scn", 32.0f, 0.0f, 1.0f, 4096.0f);
        const float key_pos[3] = {-32.0f, -44.0f, 38.0f};
        const float rim_pos[3] = {36.0f, 32.0f, 14.0f};
        // Neutral studio light (warm-white key, cool-white rim): the item shows its own colours.
        host_->scene_light(host_->context, "ms.scn", 0, key_pos, 0xFFF0DCFFu, 0.0f, 1.35f);
        host_->scene_light(host_->context, "ms.scn", 1, rim_pos, 0xC8D0E0FFu, 0.0f, 0.65f);
        const float origin[3] = {0.0f, 0.0f, 0.0f};
        const float angles[3] = {scene_pitch_, scene_yaw_, 0.0f};
        if (!host_->scene_model(host_->context, "ms.scn", "item", meta->infomodel.c_str(), origin, angles, 1.0f)) {
            host_->scene_remove(host_->context, "ms.scn", nullptr);
            return;
        }
        // VTMB infomodels have a baked 360-degree turntable spin in sequence 0; freeze it so our
        // scene_yaw_/scene_pitch_ has sole control and grabbing the item stops rotation completely.
        if (BLSE_HOST_HAS(host_, scene_animate) && host_->scene_animate) {
            host_->scene_animate(host_->context, "ms.scn", "item", nullptr, 0.0f, 0.0f, BLSE_SCENE_HOLD);
        }
        host_->scene_camera(host_->context, "ms.scn", nullptr, nullptr);
        if (BLSE_HOST_HAS(host_, hud_z) && host_->hud_z) {
            host_->hud_z(host_->context, "ms.scn", enlarged ? theme::kZMenuBase + 225 : theme::kZMenuBase + 35);
        }
        if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
            host_->hud_clip(host_->context, "ms.scn", base_sx, base_sy, base_sw, base_sh);
        }
        scene_active_ = true;
        scene_enlarged_ = enlarged;
        scene_model_path_ = meta->infomodel;
    } else {
        if (!scene_manual_) scene_yaw_ = std::fmod(scene_yaw_ + dt * kSceneSpinDegPerSec, 360.0f);

        host_->scene_set(host_->context, "ms.scn", sx, sy, sw, sh);
        host_->scene_color(host_->context, "ms.scn", BLSE_SCENE_TINT, tint_rgba);
        if (enlarged != scene_enlarged_) {
            scene_enlarged_ = enlarged;
            if (BLSE_HOST_HAS(host_, hud_z) && host_->hud_z) {
                host_->hud_z(host_->context, "ms.scn", enlarged ? theme::kZMenuBase + 225 : theme::kZMenuBase + 35);
            }
        }
        if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
            host_->hud_clip(host_->context, "ms.scn", base_sx, base_sy, base_sw, base_sh);
        }
        const float angles[3] = {scene_pitch_, scene_yaw_, 0.0f};
        host_->scene_model(host_->context, "ms.scn", "item", nullptr, nullptr, angles, 0.0f);
    }
}

// ---------------------------------------------------------------------------
// Main Update & Draw
// ---------------------------------------------------------------------------

void MenuSuite::update_and_draw(UiCanvas& canvas, float dt) {
    if (!open_) return;
    // Menu text is centred on its letters (the HUD keeps its own tuned placement).
    struct OpticalScope {
        UiCanvas& c;
        explicit OpticalScope(UiCanvas& cv) : c(cv) { c.set_optical_center(true); }
        ~OpticalScope() { c.set_optical_center(false); }
        OpticalScope(const OpticalScope&) = delete;
        OpticalScope& operator=(const OpticalScope&) = delete;
    } optical_scope(canvas);

    last_vp_ = canvas.viewport();
    clock_ += dt;
    if (text_cancel_cooldown_frames_ > 0) --text_cancel_cooldown_frames_;
    if (footer_error_timer_ > 0.0f) {
        footer_error_timer_ = std::max(0.0f, footer_error_timer_ - dt);
        if (footer_error_timer_ <= 0.0f) footer_error_.clear();
    }

    if (preview_mode_) {
        open_anim_ = 1.0f;
        tab_anim_ = 1.0f;
    } else {
        open_anim_ = exp_lerp(open_anim_, 1.0f, 16.0f, dt);
        if (switching_tab_) {
            tab_anim_ = std::max(0.0f, tab_anim_ - dt / 0.08f);
            if (tab_anim_ <= 0.001f) {
                rose_over_shell_ = tab_ == MenuTab::Journal || tab_ == MenuTab::Upgrades;
                if (pending_tab_ == MenuTab::Character) rose_.open();
                tab_ = pending_tab_;
                switching_tab_ = false;
                rebuild_inventory_view();
                rebuild_journal_view();
            }
        } else if (tab_anim_ < 1.0f) {
            tab_anim_ = std::min(1.0f, tab_anim_ + dt / 0.12f);
        }
    }

    const MenuFrame mf(last_vp_);
    const float alpha = clampf(open_anim_, 0.0f, 1.0f);
    const float y_off = (1.0f - alpha) * mf.dh(8.0f);

    const float body_a = alpha * tab_anim_;
    if (tab_ == MenuTab::Tween) {
        clear_3d_scene();
        if (body_a > 0.01f) {
            draw_tween_menu(canvas, body_a, y_off, dt);
        }
    } else if (tab_ == MenuTab::Inventory) {
        if (body_a > 0.01f) {
            draw_inventory_tab(canvas, body_a, y_off, dt);
        } else {
            clear_3d_scene();
        }
    } else if (tab_ == MenuTab::Character && rose_on_) {
        // Its wall covers the whole screen; next to the journal the journal's frame is under it while they swap.
        const bool shell = switching_tab_ ? (pending_tab_ == MenuTab::Journal || pending_tab_ == MenuTab::Upgrades) : rose_over_shell_;
        if (tab_anim_ < 1.0f && shell) draw_shell(canvas, alpha, y_off);
        clear_3d_scene();
        if (body_a > 0.01f) draw_rose_sheet(canvas, body_a, dt);
    } else {
        draw_shell(canvas, alpha, y_off);
        if (body_a > 0.01f) {
            clear_3d_scene();
            if (tab_ == MenuTab::Character) {
                draw_character_tab(canvas, body_a, y_off);
            } else if (tab_ == MenuTab::Upgrades) {
                draw_upgrades_tab(canvas, body_a, y_off);
            } else {
                draw_journal_tab(canvas, body_a, y_off);
            }
        } else {
            clear_3d_scene();
        }
    }

    if (modal_ != ModalKind::None) {
        draw_modal(canvas, alpha);
    }
}

namespace {

// Draws an atlas item picture fitted (by its real shape, not its cell) into a box centred on cx, cy.
void draw_item_picture(UiCanvas& canvas, const MenuFrame& mf, const char* id, const ItemAtlasEntry& atl,
                       float cx, float cy, float box_w, float box_h, uint32_t tint, int z,
                       const ClipRect& clip = {}) {
    const float cw = static_cast<float>(std::max(1, atl.content_w));
    const float ch = static_cast<float>(std::max(1, atl.content_h));
    const float s = std::min(box_w / cw, box_h / ch);
    const float w = cw * s, h = ch * s;
    canvas.sprite(id, kItemAtlasPath, cx - mf.dw(w * 0.5f), cy - mf.dh(h * 0.5f), mf.dw(w), mf.dh(h),
                  tint, z, 0.0f, false, atl.cu0, atl.cv0, atl.cu1, atl.cv1, clip);
}

} // namespace

// ---------------------------------------------------------------------------
// Shared Character / Journal Dossier Shell (2 Tabs: CHARACTER | JOURNAL)
// ---------------------------------------------------------------------------

// The district the character is in: "Santa Monica (Pier)" is the Pier, "Santa Monica (Hub)" Santa Monica.
std::string MenuSuite::place_name() const {
    std::string area = catalog_.localized_map_name(snap_.map_name);
    {
        const size_t open_p = area.find('(');
        const size_t close_p = area.rfind(')');
        if (open_p != std::string::npos && close_p != std::string::npos && close_p > open_p + 1) {
            std::string place = area.substr(open_p + 1, close_p - open_p - 1);
            // "Santa Monica (Hub)": the street itself, so the district says more than "Hub".
            if (place == "Hub") {
                place = area.substr(0, open_p);
                while (!place.empty() && place.back() == ' ') place.pop_back();
            }
            area = place;
        }
    }
    return area;
}

void MenuSuite::draw_shell(UiCanvas& canvas, float alpha, float y_off) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase;

    // 1. Full-screen smoked backdrop vignette
    if (!blur_active_) {
        canvas.box("ms.bg.fb", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x050304B8u, alpha), 0, Z - 12);
    }
    draw_chrome(canvas, "ms.bg.vig", chrome::k_vignette, 0.0f, 0.0f, 1.0f, 1.0f,
                mul_alpha(0xFFFFFFFFu, alpha), Z - 10);

    // 2. Main smoked-obsidian flat window (ref 120..1800, 84..996)
    const float wx = mf.x(120.0f);
    const float wy = mf.y(84.0f) + y_off;
    const float ww = mf.dw(1680.0f);
    const float wh = mf.dh(912.0f);

    canvas.soft_shadow("ms.sh", wx, wy, ww, wh, mf.dh(36.0f), 0.58f, alpha, Z - 5);
    canvas.box("ms.win", wx, wy, ww, wh,
               mul_alpha(0x120C0EEEu, alpha), mul_alpha(0xC9A35C50u, alpha),
               Z, mf.dh(4.0f), mul_alpha(0x070506F6u, alpha), BLSE_GRADIENT_VERTICAL);

    // 4 corner ornaments, placed so their straight lines lie on the window border (the fleur pokes out).
    const float cw = mf.dw(96.0f), ch = mf.dh(96.0f);
    const float ox = cw * kCornerLineFrac, oy = ch * kCornerLineFrac;
    const uint32_t clasp_col = mul_alpha(0xFFFFFFFFu, alpha);
    draw_chrome(canvas, "ms.cl.tl", chrome::k_corner_clasp, wx - ox, wy - oy, cw, ch, clasp_col, Z + 20, false, false);
    draw_chrome(canvas, "ms.cl.tr", chrome::k_corner_clasp, wx + ww + ox - cw, wy - oy, cw, ch, clasp_col, Z + 20, true, false);
    draw_chrome(canvas, "ms.cl.bl", chrome::k_corner_clasp, wx - ox, wy + wh + oy - ch, cw, ch, clasp_col, Z + 20, false, true);
    draw_chrome(canvas, "ms.cl.br", chrome::k_corner_clasp, wx + ww + ox - cw, wy + wh + oy - ch, cw, ch, clasp_col, Z + 20, true, true);

    // 3. Header (ref y 84..154) — centered UPGRADES title or 2-tab Character | Journal pair
    const float hdr_cy = wy + mf.dh(34.0f);
    if (tab_ == MenuTab::Upgrades) {
        const float cx = mf.x(960.0f);
        std::string tracked = upper_tracked("UPGRADES");
        canvas.text("ms.tab.tu", tracked.c_str(), cx, hdr_cy, mul_alpha(theme::kBone, alpha),
                    mf.font(22.0f), font_display_.c_str(), 700, 0, 1, 1, Z + 14);
        draw_chrome(canvas, "ms.tab.gl", chrome::k_tab_glow,
                    cx - mf.dw(136.0f), wy + mf.dh(34.0f), mf.dw(272.0f), mf.dh(32.0f),
                    mul_alpha(0xFFFFFFFFu, alpha), Z + 10);
        draw_chrome(canvas, "ms.tab.fn", chrome::k_gem_complete,
                    cx - mf.dw(6.0f), wy + mf.dh(56.0f), mf.dw(12.0f), mf.dh(12.0f),
                    mul_alpha(0xFFFFFFFFu, alpha), Z + 18);
    } else {
        struct DossierTab { MenuTab tab; int id_idx; const char* name; float x; };
        const DossierTab dtabs[2] = {
            {MenuTab::Character, 1, "CHARACTER", mf.x(816.0f)},
            {MenuTab::Journal,   2, "JOURNAL",   mf.x(1104.0f)},
        };

        draw_keycap(canvas, mf, "ms.kq", "Q", mf.x(652.0f), hdr_cy, 28.0f, alpha, Z + 12, font_display_.c_str(), true);
        draw_keycap(canvas, mf, "ms.ke", "E", mf.x(1268.0f), hdr_cy, 28.0f, alpha, Z + 12, font_display_.c_str(), true);

        for (int i = 0; i < 2; ++i) {
            const bool active = (tab_ == dtabs[i].tab);
            char id[32];
            std::snprintf(id, sizeof(id), "ms.tab.%d", dtabs[i].id_idx);
            const bool hov = (hovered_id_ == id);
            canvas.box(id, dtabs[i].x - mf.dw(120.0f), wy + mf.dh(12.0f), mf.dw(240.0f), mf.dh(46.0f),
                       0x00000000u, 0, Z + 8, mf.dh(3.0f));
            canvas.clickable(id, true);

            std::string tracked = upper_tracked(dtabs[i].name);
            std::snprintf(id, sizeof(id), "ms.tab.t%d", dtabs[i].id_idx);
            uint32_t tc = active ? theme::kBone : (hov ? theme::kGiltCaption : mul_alpha(kReadableMuted, 0.78f));
            canvas.text(id, tracked.c_str(), dtabs[i].x, hdr_cy, mul_alpha(tc, alpha),
                        mf.font(21.0f), font_display_.c_str(), 700, 0, 1, 1, Z + 14);

            if (active) {
                draw_chrome(canvas, "ms.tab.gl", chrome::k_tab_glow,
                            dtabs[i].x - mf.dw(124.0f), wy + mf.dh(34.0f), mf.dw(248.0f), mf.dh(32.0f),
                            mul_alpha(0xFFFFFFFFu, alpha), Z + 10);
                draw_chrome(canvas, "ms.tab.fn", chrome::k_gem_complete,
                            dtabs[i].x - mf.dw(6.0f), wy + mf.dh(56.0f), mf.dw(12.0f), mf.dh(12.0f),
                            mul_alpha(0xFFFFFFFFu, alpha), Z + 18);
            }
        }
    }

    char ident[96];
    std::snprintf(ident, sizeof(ident), "%s  \xC2\xB7  %s",
                  snap_.char_name[0] ? snap_.char_name : "Fledgling",
                  snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id));
    canvas.text("ms.hdr.id", ident, mf.x(156.0f), hdr_cy, mul_alpha(kReadableMuted, alpha),
                mf.font(18.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 0, 1, Z + 14);

    const std::string area = place_name();
    canvas.text("ms.hdr.ar", area.c_str(), mf.x(1764.0f), hdr_cy, mul_alpha(kReadableMuted, alpha),
                mf.font(18.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 2, 1, Z + 14);

    draw_flat_rail(canvas, mf, "ms.hr", wx + mf.dw(16.0f), wx + ww - mf.dw(16.0f),
                   wy + mf.dh(66.0f), 10.0f, true, alpha, Z + 14);

    // 4. Calm, Decluttered Footer (ref y 932..996) — 4 quick-glance vitals + concise key hints
    const float ftr_y = wy + mf.dh(848.0f);
    const float ftr_cy = ftr_y + mf.dh(32.0f);
    draw_flat_rail(canvas, mf, "ms.fr", wx + mf.dw(16.0f), wx + ww - mf.dw(16.0f),
                   ftr_y, 6.0f, false, alpha, Z + 14);

    // Vitals on the left, the same style as the inventory's bar: small capital label, the value in
    // the text face (lining digits).
    const char* caps = font_caps_.c_str();
    const char* text = font_text_.c_str();
    const int lbl_px = mf.font(12.0f);
    const int val_px = mf.font(20.0f);
    const uint32_t lbl_c = mul_alpha(theme::kGiltCaption, alpha * 0.74f);
    float vx = 156.0f;
    auto vital = [&](const char* lid, const char* label, const char* vid, const char* value, uint32_t vcol) {
        canvas.text(lid, label, mf.x(vx), ftr_cy, lbl_c, lbl_px, caps, 700, 0, 0, 1, Z + 14);
        vx += text_w_ref(canvas, mf, label, lbl_px, caps, 700) + 9.0f;
        canvas.text(vid, value, mf.x(vx), ftr_cy, mul_alpha(vcol, alpha), val_px, text, 700, 0, 0, 1, Z + 14);
        vx += text_w_ref(canvas, mf, value, val_px, text, 700) + 36.0f;
    };
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d / %d", snap_.blood, std::max(1, snap_.max_blood));
    vital("ms.ft.bl", "BLOOD", "ms.ft.bv", buf, theme::kBone);
    const int hp_pct = (snap_.max_health > 0) ? (snap_.health * 100) / snap_.max_health : 100;
    std::snprintf(buf, sizeof(buf), "%d%%", std::clamp(hp_pct, 0, 100));
    vital("ms.ft.hl", "HEALTH", "ms.ft.hv", buf, theme::kBone);
    const std::string money_s = format_money(snap_.money);
    vital("ms.ft.ml", "MONEY", "ms.ft.mn", money_s.c_str(), theme::kGiltCaption);
    std::snprintf(buf, sizeof(buf), "%d", snap_.xp);
    vital("ms.ft.xl", "XP", "ms.ft.xv", buf, theme::kBone);

    // Right: an error for a moment, otherwise key prompts (key box + what it does), right-aligned.
    if (!footer_error_.empty() && footer_error_timer_ > 0.0f) {
        canvas.text("ms.ft.pr", footer_error_.c_str(), mf.x(1764.0f), ftr_cy,
                    mul_alpha(theme::kAlarm, alpha), mf.font(18.0f), text, 400, BLSE_FONT_ITALIC, 2, 1, Z + 14);
    } else {
        struct Prompt { const char* key; const char* label; };
        const char* tab_does = tab_closes_menus_ ? "Close" : "Back";
        const Prompt kCharPrompts[] = {{"WASD", "Browse"}, {"Q/E", "Switch"}, {"Tab", tab_does}, {"Esc", "Close"}};
        const Prompt kJourPrompts[] = {{"W/S", "Select"}, {"A/D", "Filter"}, {"Z/X", "District"}, {"Q/E", "Switch"}, {"Tab", tab_does}};
        const Prompt kUpgPrompts[]  = {{"WASD", "Select"}, {"E", "Add"}, {"R", "Undo"}, {"F", "Apply"}, {"Tab", tab_does}};
        const Prompt* ps = (tab_ == MenuTab::Journal) ? kJourPrompts
                         : (tab_ == MenuTab::Upgrades ? kUpgPrompts : kCharPrompts);
        // The Character page has two keys that close: Esc is named only while Tab goes back.
        const int n = (tab_ == MenuTab::Journal || tab_ == MenuTab::Upgrades) ? 5 : (tab_closes_menus_ ? 3 : 4);
        float total = 0.0f;
        for (int i = 0; i < n; ++i) {
            total += std::max(26.0f, text_w_ref(canvas, mf, ps[i].key, mf.font(14.0f), text, 700) + 14.0f) + 9.0f +
                     text_w_ref(canvas, mf, ps[i].label, mf.font(18.0f), text, 400) + (i + 1 < n ? 30.0f : 0.0f);
        }
        float px = 1764.0f - total;
        for (int i = 0; i < n; ++i) {
            char pid[24];
            std::snprintf(pid, sizeof(pid), "ms.fp%d", i);
            px = draw_key_prompt(canvas, mf, pid, nullptr, ps[i].key, ps[i].label, px, ftr_cy, alpha * 0.85f,
                                 true, false, text, Z + 14);
        }
    }
}


// ---------------------------------------------------------------------------
// Standalone SkyUI-Style Inventory (I / F4)
// Left list panel + the item turning on its own over the world + the item card under it + a bottom
// bar with key prompts and the player's armor, money and blood.
//
// Layout rules (1920x1080 reference pixels), so nothing sits "almost" in line:
//  - one outer margin (64) for the whole screen; the list panel and the item card end on the same line;
//  - inside the list every row element hangs on the same column lines as its header;
//  - two faces only: GiltUI Caps (tracked Cinzel) for small labels and titles, GiltUI Text (Cormorant
//    with lining digits) for everything you read, numbers included;
//  - one accent colour (gilt) for structure, bone for content; red only for blood.
// ---------------------------------------------------------------------------


namespace {
// Loaded / carried rounds; a gun without a clip shows only what is carried.
std::string ammo_text(int clip, int clip_size, int reserve) {
    if (clip < 0 && reserve < 0) return "\xE2\x80\x94";
    if (clip_size <= 0) return std::to_string(std::max(0, clip) + std::max(0, reserve));
    return std::to_string(std::max(0, clip)) + " / " + std::to_string(std::max(0, reserve));
}
std::string row_name(const ItemCatalogMeta& m, int count) {
    return count > 1 ? m.display_name + "  (" + std::to_string(count) + ")" : m.display_name;
}
bool ammo_empty(int clip, int reserve) { return (clip >= 0 || reserve >= 0) && clip <= 0 && reserve <= 0; }
} // namespace

void MenuSuite::draw_inventory_tab(UiCanvas& canvas, float alpha, float y_off, float dt) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase;
    const char* caps = font_caps_.c_str();
    const char* text = font_text_.c_str();
    auto Y = [&](float ref_y) { return mf.y(ref_y) + y_off; };

    float kPanelX = 64.0f, kPanelY = 64.0f, kPanelR = 864.0f, kPanelB = 976.0f;
    layout_inv_list_bounds(layout_, kPanelX, kPanelY, kPanelR, kPanelB);
    const float kPadL = kPanelX + 28.0f, kPadR = kPanelR - 28.0f;  // content edges inside the list panel
    constexpr float kRowsY = 266.0f, kRowH = 38.0f;
    const float kRowX0 = kPanelX + 8.0f, kRowX1 = kPanelR - 8.0f;
    const float content_w = kPadR - kPadL;
    const float kColIcon = kPanelX + 60.0f, kColName = kPanelX + 98.0f;
    // The guns' own column: loaded / carried rounds, right-aligned like the value next to it. The list has no
    // such column elsewhere: only guns have something to show in it.
    const bool show_ammo = (category_ == ItemCategory::Firearms);
    const int hdr_px = mf.font(12.0f), name_px = mf.font(19.0f), sub_px = mf.font(17.0f);
    enum { kName, kType, kEffect, kAmmo, kValue, kColumns };
    const bool searching = !inv_search_.empty();
    const UiViewport& cvp = canvas.viewport();
    if (!inv_cols_valid_ || inv_cols_rows_ver_ != inv_rows_version_ ||
        (show_ammo && inv_cols_ammo_ver_ != inv_ammo_version_) ||
        inv_cols_cat_ != category_ || inv_cols_searching_ != searching ||
        inv_cols_fit_ != mf.fit || inv_cols_x0_ != kColName || inv_cols_x1_ != kPadR ||
        inv_cols_vp_w_ != cvp.width || inv_cols_vp_h_ != cvp.height) {
        inv_cols_show_type_ = true;
        inv_columns_.begin(static_cast<int>(category_), searching);
        if (!show_ammo) inv_columns_.skip(kAmmo);
        const char* const headers[kColumns] = {"NAME", "TYPE", "EFFECT", "AMMO", "VALUE"};
        for (int c = 0; c < kColumns; ++c) inv_columns_.fit(c, canvas, mf, headers[c], hdr_px, caps, 700);
        for (const DisplayItemRow& row : filtered_items_) {
            const ItemCatalogMeta& m = *row.meta;
            inv_columns_.fit(kName, canvas, mf, row_name(m, row.count).c_str(), name_px, text);
            inv_columns_.fit(kType, canvas, mf, m.type_label.c_str(), sub_px, text);
            inv_columns_.fit(kEffect, canvas, mf, m.effect_summary.c_str(), sub_px, text);
            if (show_ammo) {
                const GunAmmo ga = gun_ammo(m.classname.c_str());
                inv_columns_.fit(kAmmo, canvas, mf, ammo_text(ga.clip, ga.clip_size, ga.reserve).c_str(), sub_px, text);
            }
            if (m.worth > 0) inv_columns_.fit(kValue, canvas, mf, format_money(m.worth).c_str(), sub_px, text);
        }
        // In a panel the player made narrow the names need the room; every row there says "Firearm" anyway.
        if (!inv_columns_.place(kColumns, kColName, kPadR) && show_ammo) {
            inv_cols_show_type_ = false;
            inv_columns_.skip(kType);
            inv_columns_.place(kColumns, kColName, kPadR);
        }
        inv_cols_valid_ = inv_columns_.measured();
        inv_cols_rows_ver_ = inv_rows_version_;
        inv_cols_ammo_ver_ = inv_ammo_version_;
        inv_cols_cat_ = category_;
        inv_cols_searching_ = searching;
        inv_cols_fit_ = mf.fit;
        inv_cols_x0_ = kColName;
        inv_cols_x1_ = kPadR;
        inv_cols_vp_w_ = cvp.width;
        inv_cols_vp_h_ = cvp.height;
    }
    const bool show_type = inv_cols_show_type_;
    const float kColType = inv_columns_.left(kType), kColEffect = inv_columns_.left(kEffect), kColAmmo = inv_columns_.right(kAmmo);
    const float search_w = clampf(content_w * 0.29f, 140.0f, 236.0f);
    const int vis_rows = inv_visible_rows();
    constexpr float kStageCx = 1380.0f;             // centre of the 3D item and of the card under it

    const uint32_t kInkName    = theme::kBone;
    const uint32_t kInkNameSel = 0xFFF5E4FFu;
    const uint32_t kInkSecond  = 0xB4A897FFu;      // type, effect, value
    const uint32_t kInkThird   = 0x8C8174FFu;      // dashes, counts
    const uint32_t kInkBlood   = 0xD4706CFFu;
    const uint32_t kLabel      = theme::kGiltCaption;

    // 1. Backdrop: keep the world visible on the right, deepen the corners.
    if (!blur_active_) {
        canvas.box("ms.bg.fb", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x05030448u, alpha), 0, Z - 12);
    }
    draw_chrome(canvas, "ms.bg.vig", chrome::k_vignette, 0.0f, 0.0f, 1.0f, 1.0f,
                mul_alpha(0xFFFFFFFFu, alpha * 0.72f), Z - 10);

    // 2. List panel
    {
    LayoutTransformScope list_lsc(canvas, LayoutSlot::InvList, layout_);
    draw_panel_frame(canvas, mf, "ms.win", mf.x(kPanelX), Y(kPanelY), mf.dw(kPanelR - kPanelX),
                     mf.dh(kPanelB - kPanelY), alpha, Z);

    // Title (category) with how many entries it holds, and the filter box on the same line.
    const char* title = skyui_category_title(category_);
    const int title_px = mf.font(22.0f);
    canvas.text("ms.inv.ttl", title, mf.x(kPadL), Y(108.0f), mul_alpha(theme::kBone, alpha),
                title_px, caps, 700, 0, 0, 1, Z + 8);
    {
        const int n = static_cast<int>(filtered_items_.size());
        char cnt[32];
        std::snprintf(cnt, sizeof(cnt), "%d %s", n, n == 1 ? "entry" : "entries");
        canvas.text("ms.inv.cnt", cnt, mf.x(kPadL + text_w_ref(canvas, mf, title, title_px, caps, 700) + 14.0f),
                    Y(109.0f), mul_alpha(kInkThird, alpha), mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 0, 1, Z + 8);
    }
    canvas.input("ms.inv.srch", mf.x(kPadR - search_w), Y(91.0f), mf.dw(search_w), mf.dh(34.0f),
                 inv_search_dirty_override_ ? inv_search_.c_str() : nullptr,
                 mf.font(17.0f), 40,
                 mul_alpha(0x0503048Cu, alpha),
                 mul_alpha(search_focused_ ? 0xE6C47CFFu : 0xC9A35C44u, alpha),
                 mul_alpha(theme::kBone, alpha),
                 "", Z + 10, false, text, 400, 0);
    inv_search_dirty_override_ = false;
    canvas.clickable("ms.inv.srch", true);
    if (inv_search_.empty() && !search_focused_) {  // our own hint, centred in the box
        canvas.text("ms.inv.sh", "Search", mf.x(kPadR - search_w * 0.5f), Y(108.0f), mul_alpha(kInkThird, alpha),
                    mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 11);
    }

    // 3. Category strip: eight equal cells across the content width; the chosen one is bright bone with
    // a short gilt bar under it, the others dim gilt, empty ones barely there.
    const float cell_w = (kPadR - kPadL) / static_cast<float>(ItemCategory::Count);
    for (int c = 0; c < static_cast<int>(ItemCategory::Count); ++c) {
        const bool active = (static_cast<int>(category_) == c);
        const float ccx = kPadL + (static_cast<float>(c) + 0.5f) * cell_w;
        char id[32];
        std::snprintf(id, sizeof(id), "ms.cat.%d", c);
        const bool hov = (hovered_id_ == id);
        canvas.box(id, mf.x(ccx - cell_w * 0.5f + 4.0f), Y(146.0f), mf.dw(cell_w - 8.0f), mf.dh(62.0f),
                   0x00000000u, 0, Z + 4, 0.0f);
        canvas.clickable(id, true);

        // The icons carry their own colours (gold, the blood drop red): only their strength changes.
        const uint32_t tint = mul_alpha(0xFFFFFFFFu, active ? 1.0f : (hov ? 0.92f : (inv_cat_counts_[c] > 0 ? 0.50f : 0.18f)));
        std::snprintf(id, sizeof(id), "ms.cat.i%d", c);
        draw_chrome(canvas, id, category_icon_uv(static_cast<ItemCategory>(c)),
                    mf.x(ccx - 16.0f), Y(156.0f), mf.dw(32.0f), mf.dh(32.0f), mul_alpha(tint, alpha), Z + 6);
        if (active) {
            canvas.box("ms.cat.bar", mf.x(ccx - 13.0f), Y(198.0f), mf.dw(26.0f), mf.dh(2.0f),
                       mul_alpha(theme::kGilt, alpha), 0, Z + 8);
        }
    }

    // 4. Column headers on the same lines as the row text; the sorted one is bone with a small arrow.
    struct ColDef { SortColumn sort; const char* label; float x; bool right; bool shown; };
    const ColDef cols[kColumns] = {
        {SortColumn::Name,   "NAME",   kColName,   false, true},
        {SortColumn::Type,   "TYPE",   kColType,   false, show_type},
        {SortColumn::Effect, "EFFECT", kColEffect, false, true},
        {SortColumn::Ammo,   "AMMO",   kColAmmo,   true,  show_ammo},
        {SortColumn::Value,  "VALUE",  kPadR,      true,  true},
    };
    for (int i = 0; i < kColumns; ++i) {
        if (!cols[i].shown) continue;
        const bool active = (sort_col_ == cols[i].sort);
        const int col_id = static_cast<int>(cols[i].sort);
        char id[32];
        std::snprintf(id, sizeof(id), "ms.col.%d", col_id);
        const bool hov = (hovered_id_ == id);
        const float reach = inv_columns_.gap() * 0.5f; // each header takes clicks up to halfway to the next
        const float hit_x0 = i == kName ? kColName - 64.0f : inv_columns_.left(i) - reach;
        const float hit_x1 = i == kValue ? kPadR + 8.0f : inv_columns_.right(i) + reach;
        canvas.box(id, mf.x(hit_x0), Y(222.0f), mf.dw(hit_x1 - hit_x0), mf.dh(28.0f),
                   0x00000000u, 0, Z + 5);
        canvas.clickable(id, true);

        const uint32_t col = active ? theme::kBone : (hov ? theme::kGiltCaption : mul_alpha(kLabel, 0.72f));
        std::snprintf(id, sizeof(id), "ms.col.t%d", col_id);
        canvas.text(id, cols[i].label, mf.x(cols[i].x), Y(237.0f), mul_alpha(col, alpha),
                    hdr_px, caps, 700, 0, cols[i].right ? 2 : 0, 1, Z + 6);
        if (active) {
            const float lw = text_w_ref(canvas, mf, cols[i].label, hdr_px, caps, 700);
            const float ax = cols[i].right ? (cols[i].x - lw - 15.0f) : (cols[i].x + lw + 5.0f);
            draw_chrome(canvas, "ms.col.ch", chrome::k_sort_chevron, mf.x(ax), Y(232.0f), mf.dw(10.0f), mf.dh(10.0f),
                        mul_alpha(0xFFFFFFFFu, alpha), Z + 7, false, sort_asc_);
        }
    }
    canvas.box("ms.inv.rl", mf.x(kPadL - 20.0f), Y(255.0f), mf.dw(kPadR - kPadL + 40.0f), mf.dh(1.0f),
               mul_alpha(0xC9A35C44u, alpha), 0, Z + 5);

    // 5. Rows
    const float vp_y0 = Y(kRowsY);
    const float vp_h  = mf.dh(static_cast<float>(vis_rows) * kRowH);
    const ClipRect list_clip{true, mf.x(kRowX0), vp_y0, mf.dw(kRowX1 - kRowX0), vp_h};

    if (filtered_items_.empty()) {
        const char* empty_msg = inv_search_.empty()
            ? "No items in this category."
            : "No matching items.";
        canvas.text("ms.inv.emp", empty_msg, mf.x((kPadL + kPadR) * 0.5f), vp_y0 + vp_h * 0.5f,
                    mul_alpha(kInkThird, alpha), mf.font(19.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 6);
    } else {
        for (int slot = 0; slot < vis_rows; ++slot) {
            const int idx = inv_scroll_ + slot;
            if (idx >= static_cast<int>(filtered_items_.size())) break;
            const DisplayItemRow& row = filtered_items_[static_cast<size_t>(idx)];
            const ItemCatalogMeta& m = *row.meta;
            const bool sel = (idx == inv_selected_);
            const float ry = kRowsY + static_cast<float>(slot) * kRowH;
            const float rcy = Y(ry + kRowH * 0.5f);

            char id[32];
            std::snprintf(id, sizeof(id), "ms.row.%d", slot);
            const bool hov = (hovered_id_ == id);
            // The chosen row: a warm band that fades out to the right, with a gilt edge on the left.
            uint32_t c0 = 0, c1 = 0;
            if (sel)      { c0 = 0xC9A35C30u; c1 = 0xC9A35C06u; }
            else if (hov) { c0 = 0xC9A35C16u; c1 = 0xC9A35C02u; }
            canvas.box(id, mf.x(kRowX0), Y(ry + 1.0f), mf.dw(kRowX1 - kRowX0), mf.dh(kRowH - 2.0f),
                       mul_alpha(c0, alpha), 0, Z + 3, 0.0f, mul_alpha(c1, alpha),
                       (sel || hov) ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE, false, list_clip);
            canvas.clickable(id, true);
            if (sel) {
                canvas.box("ms.rsel", mf.x(kRowX0), Y(ry + 1.0f), mf.dw(2.0f), mf.dh(kRowH - 2.0f),
                           mul_alpha(0xD9B46BE8u, alpha), 0, Z + 8, 0.0f, 0, BLSE_GRADIENT_NONE, false, list_clip);
                canvas.box("ms.rht", mf.x(kRowX0), Y(ry + 1.0f), mf.dw(kRowX1 - kRowX0), mf.dh(1.0f),
                           mul_alpha(0xE2C0785Eu, alpha), 0, Z + 8, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
                canvas.box("ms.rhb", mf.x(kRowX0), Y(ry + kRowH - 2.0f), mf.dw(kRowX1 - kRowX0), mf.dh(1.0f),
                           mul_alpha(0xE2C0785Eu, alpha), 0, Z + 8, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
            }

            // Equipped / worn: a small gilt diamond before the picture (amber while the game confirms).
            if (row.flags & (kItemFlagEquipped | kItemFlagWorn | kItemFlagPending)) {
                std::snprintf(id, sizeof(id), "ms.req%d", slot);
                canvas.diamond(id, mf.x(86.0f), rcy, mf.dh(4.0f),
                               mul_alpha((row.flags & kItemFlagPending) ? 0xFFB84DFFu : 0xE2C078F0u, alpha), 0, Z + 8);
            }

            std::snprintf(id, sizeof(id), "ms.ric%d", slot);
            if (const ItemAtlasEntry* atl = find_item_atlas_uv(m.classname.c_str())) {
                const bool is_weapon_icon = (find_weapon_meta(m.classname.c_str()) != nullptr);
                const uint32_t icon_tint = is_weapon_icon
                    ? (sel ? 0xE6C47AFFu : 0xCCA65CFFu)
                    : 0xF4EADAFFu;
                draw_item_picture(canvas, mf, id, *atl, mf.x(kColIcon), rcy, 44.0f, 24.0f,
                                  mul_alpha(icon_tint, alpha * (sel ? 1.0f : 0.80f)), Z + 6, list_clip);
            } else {
                draw_chrome(canvas, id, category_icon_uv(m.category),
                            mf.x(kColIcon - 10.0f), rcy - mf.dh(10.0f), mf.dw(20.0f), mf.dh(20.0f),
                            mul_alpha(0xFFFFFFFFu, alpha * (sel ? 0.95f : 0.62f)), Z + 6, false, false, list_clip);
            }

            const std::string nm_s = row_name(m, row.count);
            std::snprintf(id, sizeof(id), "ms.rnm%d", slot);
            canvas.text(id, nm_s.c_str(), mf.x(kColName), rcy, mul_alpha(sel ? kInkNameSel : kInkName, alpha),
                        name_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            if (show_type) {
                std::snprintf(id, sizeof(id), "ms.rtp%d", slot);
                canvas.text(id, m.type_label.c_str(), mf.x(kColType), rcy, mul_alpha(kInkSecond, alpha * 0.85f),
                            sub_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);
            }

            const bool no_effect = (m.effect_summary == "\xE2\x80\x94");
            std::snprintf(id, sizeof(id), "ms.ref%d", slot);
            canvas.text(id, m.effect_summary.c_str(), mf.x(kColEffect), rcy,
                        mul_alpha(m.blood_restored > 0 ? kInkBlood : (no_effect ? kInkThird : kInkSecond), alpha),
                        sub_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            if (show_ammo) {
                const GunAmmo ga = gun_ammo(m.classname.c_str());
                const std::string am = ammo_text(ga.clip, ga.clip_size, ga.reserve);
                std::snprintf(id, sizeof(id), "ms.ram%d", slot);
                canvas.text(id, am.c_str(), mf.x(kColAmmo), rcy,
                            mul_alpha(!ga.known() ? kInkThird : (ammo_empty(ga.clip, ga.reserve) ? kInkBlood : kInkSecond), alpha),
                            sub_px, text, 400, 0, 2, 1, Z + 7, 0.0f, 1.0f, false, list_clip);
            }

            std::string val_s = m.worth > 0 ? format_money(m.worth) : std::string("\xE2\x80\x94");
            std::snprintf(id, sizeof(id), "ms.rvl%d", slot);
            canvas.text(id, val_s.c_str(), mf.x(kPadR), rcy,
                        mul_alpha(m.worth > 0 ? kInkSecond : kInkThird, alpha),
                        sub_px, text, 400, 0, 2, 1, Z + 7, 0.0f, 1.0f, false, list_clip);
        }
    }

    // Scroll bar (only when the list is longer than the panel), in the gap right of the rows.
    if (static_cast<int>(filtered_items_.size()) > vis_rows) {
        const float sb_x = mf.x(kRowX1 + 2.0f);
        canvas.box("ms.sb.tr", sb_x, vp_y0, mf.dw(2.0f), vp_h, mul_alpha(0xC9A35C1Cu, alpha), 0, Z + 8);
        const float ratio = static_cast<float>(vis_rows) / static_cast<float>(filtered_items_.size());
        const float th = std::max(mf.dh(32.0f), vp_h * ratio);
        const int max_s = std::max(1, static_cast<int>(filtered_items_.size()) - vis_rows);
        const float ty = vp_y0 + (vp_h - th) * (static_cast<float>(inv_scroll_) / static_cast<float>(max_s));
        canvas.box("ms.sb.th", sb_x, ty, mf.dw(2.0f), th, mul_alpha(0xC9A35CA0u, alpha), 0, Z + 9);
    }
    } // end LayoutSlot::InvList

    // 6. Right side: the item itself, and its card underneath, bottom edge level with the list's.
    const DisplayItemRow* sel_row = (inv_selected_ >= 0 && inv_selected_ < static_cast<int>(filtered_items_.size()))
        ? &filtered_items_[static_cast<size_t>(inv_selected_)] : nullptr;
    const ItemCatalogMeta* sm = sel_row ? sel_row->meta : nullptr;

    update_3d_scene(canvas.viewport(), sm, dt, alpha, modal_ == ModalKind::Inspect);

    if (sm) {
        if (!scene_active_) {
            LayoutTransformScope stage_lsc(canvas, LayoutSlot::InvStage, layout_);
            // No 3D model for this item: its picture, large, on a soft warm glow.
            draw_chrome(canvas, "ms.ins.bl", chrome::k_backlight,
                        mf.x(kStageCx - 230.0f), Y(150.0f), mf.dw(460.0f), mf.dh(360.0f),
                        mul_alpha(0xFFFFFFFFu, alpha * 0.55f), Z + 2);
            if (const ItemAtlasEntry* atl = find_item_atlas_uv(sm->classname.c_str())) {
                const uint32_t card_tint = (find_weapon_meta(sm->classname.c_str()) != nullptr) ? 0xE6C47AFFu : 0xF5EBD8FFu;
                draw_item_picture(canvas, mf, "ms.ins.ic", *atl, mf.x(kStageCx), Y(322.0f), 340.0f, 170.0f,
                                  mul_alpha(card_tint, alpha), Z + 6);
            } else {
                draw_chrome(canvas, "ms.ins.ic", category_icon_uv(sm->category),
                            mf.x(kStageCx - 64.0f), Y(258.0f), mf.dw(128.0f), mf.dh(128.0f),
                            mul_alpha(0xFFFFFFFFu, alpha * 0.85f), Z + 6);
            }
        }

        const GunAmmo sel_ammo = sm->category == ItemCategory::Firearms ? gun_ammo(sm->classname.c_str()) : GunAmmo{};

        // What the stat row shows depends on the kind of item.
        struct StatCol { const char* label; std::string val; uint32_t col; };
        std::vector<StatCol> stats;
        if (sm->dmg_num > 0) {
            stats.push_back({"DAMAGE", std::to_string(sm->dmg_num) + " " + (sm->dmg_type.empty() ? "Lethal" : sm->dmg_type),
                             theme::kBone});
            if (sm->range_ft > 0) stats.push_back({"RANGE", std::to_string(sm->range_ft), theme::kBone});
            if (sm->attack_rate > 0.0f) {
                char rbuf[16];
                std::snprintf(rbuf, sizeof(rbuf), "%.2fs", sm->attack_rate);
                stats.push_back({"RATE", rbuf, theme::kBone});
            }
            if (sel_ammo.known())
                stats.push_back({"AMMO", ammo_text(sel_ammo.clip, sel_ammo.clip_size, sel_ammo.reserve),
                                 ammo_empty(sel_ammo.clip, sel_ammo.reserve) ? kInkBlood : theme::kBone});
        } else if (sm->armor_rating > 0) {
            stats.push_back({"ARMOR", "+" + std::to_string(sm->armor_rating), theme::kBone});
            stats.push_back({"DEXTERITY", sm->dex_penalty < 0 ? std::to_string(sm->dex_penalty) : "0",
                             sm->dex_penalty < 0 ? kInkBlood : theme::kBone});
        } else if (sm->blood_restored > 0) {
            stats.push_back({"RESTORES", "+" + std::to_string(sm->blood_restored) + " Blood", kInkBlood});
            stats.push_back({"CARRIED", std::to_string(sel_row->count), theme::kBone});
        } else if (sm->category == ItemCategory::Occult) {
            stats.push_back({"EFFECT", "Passive", theme::kBone});
        } else {
            stats.push_back({"TYPE", sm->type_label, theme::kBone});
        }
        if (sm->worth > 0) stats.push_back({"VALUE", format_money(sm->worth), theme::kGiltCaption});
        const int n_stats = std::min<int>(static_cast<int>(stats.size()), 5);

        const bool is_equippable = (sm->category == ItemCategory::Melee || sm->category == ItemCategory::Firearms ||
                                    sm->category == ItemCategory::Armor);
        std::string status;
        if (is_equippable && (sel_row->flags & kItemFlagPending)) status = "Equipping\xE2\x80\xA6";
        else if (is_equippable && (sel_row->flags & kItemFlagWorn)) status = "Worn";
        else if (is_equippable && (sel_row->flags & kItemFlagEquipped)) status = "In hand";
        // What the gun fires, next to it: the rounds are not items of their own in this game.
        if (sel_ammo.known() && !sm->ammo_name.empty()) status += (status.empty() ? "" : "  \xC2\xB7  ") + sm->ammo_name;

        // Card height follows its content: title, (status), rule, stats, description.
        constexpr float kCardW = 700.0f;
        const float card_x0 = kStageCx - kCardW * 0.5f;
        const float pad = 30.0f;
        const float title_h = 30.0f;
        const float status_h = !status.empty() ? 22.0f : 0.0f;
        const float rule_gap = 22.0f;
        const float stats_h = n_stats > 0 ? 64.0f : 0.0f;
        const int desc_px = mf.font(18.0f);
        const float desc_ls = 1.12f;
        const float desc_wrap = kCardW - 2.0f * 44.0f;
        const char* desc_txt = sm->description.empty() ? "No description available." : sm->description.c_str();
        float desc_h = 0.0f;
        bool desc_clipped = false;
        if (show_item_descriptions_) {
            desc_h = 3.0f * 24.0f;
            float w = 0.0f, h = 0.0f;
            if (canvas.measure_text(desc_txt, desc_px, text, 400, 0, w, h, mf.dw(desc_wrap), desc_ls) && h > 0.0f) {
                desc_h = h * mf.h / mf.fit;
            }
            const float desc_max = 4.0f * 18.0f * MenuFrame::kEmToCell * desc_ls;
            desc_clipped = desc_h > desc_max + 1.0f;
            desc_h = std::min(desc_h, desc_max);
        }
        const float desc_block = show_item_descriptions_ ? (16.0f + desc_h) : 0.0f;
        const float card_h = pad + title_h + status_h + rule_gap + stats_h + desc_block + pad;
        const float card_y0 = kPanelB - card_h;

        LayoutTransformScope detail_lsc(canvas, LayoutSlot::InvDetail, layout_);
        draw_panel_frame(canvas, mf, "ms.card", mf.x(card_x0), Y(card_y0), mf.dw(kCardW), mf.dh(card_h), alpha, Z + 2, 64.0f);

        std::string card_title = upper_copy(sm->display_name);
        if (sel_row->count > 1) card_title += "  (" + std::to_string(sel_row->count) + ")";
        float cy = card_y0 + pad + title_h * 0.5f;
        canvas.text("ms.ins.nm", card_title.c_str(), mf.x(kStageCx), Y(cy), mul_alpha(theme::kBone, alpha),
                    mf.font(24.0f), caps, 700, 0, 1, 1, Z + 8);
        cy += title_h * 0.5f;
        if (!status.empty()) {
            canvas.text("ms.ins.stt", status.c_str(), mf.x(kStageCx), Y(cy + 11.0f), mul_alpha(theme::kGiltCaption, alpha * 0.9f),
                        mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 8);
            cy += status_h;
        }
        cy += rule_gap * 0.5f;
        canvas.needle_rule("ms.ins.rl", mf.x(kStageCx), Y(cy), mf.dw(120.0f), mf.dw(200.0f), alpha, theme::kGilt, Z + 7);
        cy += rule_gap * 0.5f;

        if (n_stats > 0) {
            const float col_w = std::min(160.0f, (kCardW - 80.0f) / static_cast<float>(n_stats));
            const float start_x = kStageCx - col_w * static_cast<float>(n_stats) * 0.5f;
            for (int i = 0; i < n_stats; ++i) {
                const StatCol& st = stats[static_cast<size_t>(i)];
                const float scx = start_x + (static_cast<float>(i) + 0.5f) * col_w;
                char id[32];
                std::snprintf(id, sizeof(id), "ms.st.l%d", i);
                canvas.text(id, st.label, mf.x(scx), Y(cy + 16.0f), mul_alpha(kLabel, alpha * 0.78f),
                            mf.font(11.5f), caps, 700, 0, 1, 1, Z + 7);
                std::snprintf(id, sizeof(id), "ms.st.v%d", i);
                canvas.text(id, st.val.c_str(), mf.x(scx), Y(cy + 43.0f), mul_alpha(st.col, alpha),
                            mf.font(st.val.size() > 10 ? 19.0f : 22.0f), text, 700, 0, 1, 1, Z + 7);
            }
            cy += stats_h;
        }
        if (show_item_descriptions_) {
            cy += 16.0f;
            const ClipRect desc_clip{true, mf.x(card_x0 + 40.0f), Y(cy - 2.0f), mf.dw(kCardW - 80.0f), mf.dh(desc_h + 4.0f)};
            canvas.text("ms.ins.ds", desc_txt, mf.x(card_x0 + 44.0f), Y(cy),
                        mul_alpha(theme::kToastDetail, alpha * 0.92f), desc_px,
                        text, 400, 0, 0, 0, Z + 7, mf.dw(desc_wrap), desc_ls, false, desc_clip);
            if (desc_clipped) {
                canvas.box("ms.ins.df", mf.x(card_x0 + 40.0f), Y(cy + desc_h - 18.0f), mf.dw(kCardW - 80.0f), mf.dh(20.0f),
                           0x08060700u, 0, Z + 8, 0.0f, mul_alpha(0x080607F0u, alpha), BLSE_GRADIENT_VERTICAL);
            }
        }
    }

    // 7. Bottom bar: key prompts on the left, the player's armor, money and blood on the right.
    const float bar_y = mf.y(1012.0f);
    const float bar_cy = mf.y(1046.0f);
    canvas.box("ms.bar.bg", 0.0f, bar_y, 1.0f, 1.0f - bar_y, mul_alpha(0x070506E4u, alpha), 0, Z + 12);
    canvas.box("ms.bar.ln", 0.0f, bar_y, 1.0f, mf.dh(1.0f), mul_alpha(0xC9A35C30u, alpha), 0, Z + 13);

    const bool is_equippable = sm && (sm->category == ItemCategory::Melee ||
                                      sm->category == ItemCategory::Firearms ||
                                      sm->category == ItemCategory::Armor);
    const bool already_equipped = sel_row && is_equippable && ((sel_row->flags & (kItemFlagEquipped | kItemFlagWorn)) != 0);
    const char* act1_lbl = !sm ? "Equip"
                         : (sm->is_readable ? "Read"
                         : (sm->is_consumable ? "Drink"
                         : (is_equippable ? (sm->category == ItemCategory::Armor ? "Wear" : "Equip") : "Inspect")));
    const bool can_drop = sm && sm->is_droppable && !sm->is_quest;

    float px = 64.0f;
    px = draw_key_prompt(canvas, mf, "ms.ka1", "ms.act.1", "M1", act1_lbl, px, bar_cy, alpha,
                         sm && !already_equipped, hovered_id_ == "ms.act.1", text, Z + 14);
    px = draw_key_prompt(canvas, mf, "ms.ka2", "ms.act.2", "R", "Drop", px, bar_cy, alpha,
                         can_drop, hovered_id_ == "ms.act.2", text, Z + 14);
    px = draw_key_prompt(canvas, mf, "ms.ka3", "ms.act.3", "F", (sm && sm->is_readable) ? "Read in full" : "Inspect",
                         px, bar_cy, alpha, sm != nullptr, hovered_id_ == "ms.act.3", text, Z + 14);
    px += 14.0f;
    draw_key_prompt(canvas, mf, "ms.ka4", nullptr, "Tab", tab_closes_menus_ ? "Close" : "Back", px, bar_cy, alpha * 0.8f,
                    true, false, text, Z + 14);

    if (!footer_error_.empty() && footer_error_timer_ > 0.0f) {
        canvas.text("ms.ft.pr", footer_error_.c_str(), mf.x(1060.0f), bar_cy,
                    mul_alpha(kInkBlood, alpha), mf.font(18.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 16);
    }

    // Right side, laid out from the right margin inward so the groups keep even gaps at any length.
    const int lbl_px = mf.font(12.0f);
    const int val_px = mf.font(20.0f);
    const uint32_t lbl_c = mul_alpha(kLabel, alpha * 0.74f);
    float rx = 1856.0f;

    auto vital = [&](const char* lid, const char* label, const char* vid, const char* value, uint32_t vcol) {
        canvas.text(vid, value, mf.x(rx), bar_cy, mul_alpha(vcol, alpha), val_px, text, 700, 0, 2, 1, Z + 16);
        rx -= text_w_ref(canvas, mf, value, val_px, text, 700) + 9.0f;
        canvas.text(lid, label, mf.x(rx), bar_cy, lbl_c, lbl_px, caps, 700, 0, 2, 1, Z + 16);
        rx -= text_w_ref(canvas, mf, label, lbl_px, caps, 700) + 36.0f;
    };
    const std::string money_s = format_money(snap_.money);
    vital("ms.ft.ml", "MONEY", "ms.ft.mn", money_s.c_str(), theme::kGiltCaption);
    char abuf[32];
    std::snprintf(abuf, sizeof(abuf), "%d", snap_.armor_rating);
    vital("ms.ft.al", "ARMOR", "ms.ft.av", abuf, theme::kBone);
}

// ---------------------------------------------------------------------------
// Tab 2: Decluttered Character Sheet (Flat Wax Seal, Open Typography, 14 Feats)
// ---------------------------------------------------------------------------

void MenuSuite::draw_rose_sheet(UiCanvas& canvas, float alpha, float dt) {
    RoseSheet::Page p;
    p.snap = &snap_;
    p.catalog = &catalog_;
    p.clan = snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id);
    p.place = place_name();
    p.font_display = font_display_.c_str();
    p.font_text = font_text_.c_str();
    p.font_caps = font_caps_.c_str();
    p.tab_does = tab_closes_menus_ ? "Close" : "Back";
    p.hovered = &hovered_id_;
    p.still = preview_mode_;
    p.as_list = list_shown_ || (host_ && BLSE_HOST_HAS(host_, key_state) && host_->key_state &&
                                host_->key_state(host_->context, "ALT") == 1); // either Alt
    rose_.draw(canvas, p, alpha, dt);
}

void MenuSuite::draw_character_tab(UiCanvas& canvas, float alpha, float y_off) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase + 10;

    // 1. Left Identity Column (ref x 152..552)
    const float lx_mid = mf.x(352.0f);
    const char* clan_lbl = snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id);
    canvas.sprite("ms.ch.sl", clan_seal_path(clan_lbl, false),
                  lx_mid - mf.dw(56.0f), mf.y(216.0f) + y_off, mf.dw(112.0f), mf.dh(112.0f),
                  mul_alpha(0xFFFFFFFFu, alpha), Z + 4);

    canvas.text("ms.ch.nm", snap_.char_name[0] ? snap_.char_name : "Fledgling",
                lx_mid, mf.y(362.0f) + y_off, mul_alpha(theme::kBone, alpha),
                mf.font(32.0f), font_display_.c_str(), 700, 0, 1, 1, Z + 5);

    char sub[64];
    std::snprintf(sub, sizeof(sub), "%s  \xC2\xB7  Los Angeles",
                  snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id));
    canvas.text("ms.ch.cl", sub, lx_mid, mf.y(400.0f) + y_off, mul_alpha(theme::kGiltCaption, alpha),
                mf.font(20.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 1, 1, Z + 5);

    canvas.needle_rule("ms.ch.rl", lx_mid, mf.y(436.0f) + y_off, mf.dw(120.0f), mf.dw(168.0f),
                       alpha, theme::kGilt, Z + 4);

    char xp_s[16];
    std::snprintf(xp_s, sizeof(xp_s), "%d", snap_.xp);
    canvas.text("ms.ch.xp", xp_s, lx_mid, mf.y(496.0f) + y_off, mul_alpha(theme::kGilt, alpha),
                mf.font(48.0f), font_text_.c_str(), 700, 0, 1, 1, Z + 5);
    canvas.text("ms.ch.xpl", "EXPERIENCE TO SPEND", lx_mid, mf.y(540.0f) + y_off,
                mul_alpha(theme::kGiltCaption, alpha * 0.88f), mf.font(13.0f),
                font_display_.c_str(), 700, 0, 1, 1, Z + 5);

    // Open borderless Humanity, Masquerade & Armor section (thin top hairline instead of nested card box)
    canvas.line("ms.ch.hr1", mf.x(184.0f), mf.y(586.0f) + y_off, mf.x(520.0f), mf.y(586.0f) + y_off,
                mul_alpha(0xC9A35C34u, alpha), 1, Z + 3);

    canvas.text("ms.ch.hl", "HUMANITY", mf.x(188.0f), mf.y(626.0f) + y_off,
                mul_alpha(theme::kGiltCaption, alpha), mf.font(13.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    char hbuf[16];
    std::snprintf(hbuf, sizeof(hbuf), "%d / 10", std::clamp(snap_.humanity, 0, 10));
    canvas.text("ms.ch.hv", hbuf, mf.x(516.0f), mf.y(626.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(20.0f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);
    draw_pips(canvas, mf, "ms.ch.h1", mf.x(188.0f), mf.y(648.0f) + y_off, 18.0f,
              std::min(5, snap_.humanity), 5, alpha, Z + 5);
    draw_pips(canvas, mf, "ms.ch.h2", mf.x(288.0f), mf.y(648.0f) + y_off, 18.0f,
              std::max(0, snap_.humanity - 5), 5, alpha, Z + 5);

    canvas.text("ms.ch.ml", "MASQUERADE VIOLATIONS", mf.x(188.0f), mf.y(712.0f) + y_off,
                mul_alpha(theme::kGiltCaption, alpha), mf.font(13.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    for (int i = 0; i < 5; ++i) {
        const bool broken = (i < snap_.masquerade);
        const float mx = mf.x(186.0f + static_cast<float>(i) * 30.0f);
        const float my = mf.y(733.0f) + y_off;
        const float mw = mf.dw(22.0f);
        const float mh = mf.dh(22.0f);
        char id[32];
        if (broken) {
            std::snprintf(id, sizeof(id), "ms.ch.mq%d.sh", i);
            canvas.sprite(id, "materials/giltui/masquerade_mask.png",
                          mx + mf.dw(1.2f), my + mf.dh(1.5f), mw, mh,
                          mul_alpha(0x000000B8u, alpha), Z + 4);
        }
        std::snprintf(id, sizeof(id), "ms.ch.mq%d", i);
        const uint32_t mask_col = broken ? 0x9E1622FFu : 0x7A686264u;
        canvas.sprite(id, "materials/giltui/masquerade_mask.png",
                      mx, my, mw, mh, mul_alpha(mask_col, alpha), Z + 5);
    }

    canvas.text("ms.ch.arl", "ARMOR RATING", mf.x(188.0f), mf.y(804.0f) + y_off,
                mul_alpha(theme::kGiltCaption, alpha), mf.font(13.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    char abuf[16];
    std::snprintf(abuf, sizeof(abuf), "%d", snap_.armor_rating);
    canvas.text("ms.ch.ar", abuf, mf.x(516.0f), mf.y(804.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(22.0f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);

    canvas.line("ms.ch.d1", mf.x(564.0f), mf.y(176.0f) + y_off, mf.x(564.0f), mf.y(912.0f) + y_off,
                mul_alpha(theme::kGiltFaint, alpha), 1, Z + 2);

    // 2. Center: 3-Column Attributes & 3-Column Abilities
    const char* attr_groups[3] = {"PHYSICAL", "SOCIAL", "MENTAL"};
    const char* abl_groups[3]  = {"TALENTS", "SKILLS", "KNOWLEDGES"};

    canvas.text("ms.ch.ath", "ATTRIBUTES", mf.x(588.0f), mf.y(194.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(21.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    for (int g = 0; g < 3; ++g) {
        const float gx = mf.x(588.0f + static_cast<float>(g) * 262.0f);
        char hid[32];
        std::snprintf(hid, sizeof(hid), "ms.ch.ag%d", g);
        canvas.text(hid, attr_groups[g], gx, mf.y(232.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha * 0.90f), mf.font(13.0f),
                    font_display_.c_str(), 700, 0, 0, 1, Z + 5);

        for (int r = 0; r < 3; ++r) {
            const int idx = g * 3 + r;
            const float ry = mf.y(268.0f + static_cast<float>(r) * 44.0f) + y_off;
            const bool sel = (char_hover_kind_ == 0 && char_hover_idx_ == idx);
            char id[32];
            std::snprintf(id, sizeof(id), "ms.ch.a%d", idx);
            canvas.box(id, gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(248.0f), mf.dh(34.0f),
                       sel ? mul_alpha(0xC9A35C2Cu, alpha) : 0x00000000u, 0, Z + 3, 0.0f,
                       sel ? mul_alpha(0xC9A35C04u, alpha) : 0x00000000u,
                       sel ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE);
            canvas.clickable(id, true);
            if (sel) {
                canvas.box("ms.ch.asel", gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(2.0f), mf.dh(34.0f),
                           mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4);
                canvas.box("ms.ch.aht", gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(248.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL);
                canvas.box("ms.ch.ahb", gx - mf.dw(8.0f), ry + mf.dh(17.0f), mf.dw(248.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL);
            }

            std::snprintf(id, sizeof(id), "ms.ch.an%d", idx);
            canvas.text(id, kAttributeDefs[idx].display_name, gx, ry,
                        mul_alpha(sel ? 0xF5ECDCFFu : theme::kBone, alpha),
                        mf.font(21.0f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5);
            std::snprintf(id, sizeof(id), "ms.ch.ap%d", idx);
            draw_pips(canvas, mf, id, gx + mf.dw(142.0f), ry - mf.dh(9.0f), 18.0f,
                      snap_.attributes[idx], 5, alpha, Z + 5);
        }
    }

    canvas.needle_rule("ms.ch.mr", mf.x(978.0f), mf.y(418.0f) + y_off, mf.dw(320.0f), mf.dw(386.0f),
                       alpha, theme::kGilt, Z + 4);

    canvas.text("ms.ch.abh", "ABILITIES", mf.x(588.0f), mf.y(452.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(21.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    for (int g = 0; g < 3; ++g) {
        const float gx = mf.x(588.0f + static_cast<float>(g) * 262.0f);
        char hid[32];
        std::snprintf(hid, sizeof(hid), "ms.ch.bg%d", g);
        canvas.text(hid, abl_groups[g], gx, mf.y(490.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha * 0.90f), mf.font(13.0f),
                    font_display_.c_str(), 700, 0, 0, 1, Z + 5);

        for (int r = 0; r < 4; ++r) {
            const int idx = g * 4 + r;
            const float ry = mf.y(526.0f + static_cast<float>(r) * 44.0f) + y_off;
            const bool sel = (char_hover_kind_ == 1 && char_hover_idx_ == idx);
            char id[32];
            std::snprintf(id, sizeof(id), "ms.ch.b%d", idx);
            canvas.box(id, gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(248.0f), mf.dh(34.0f),
                       sel ? mul_alpha(0xC9A35C2Cu, alpha) : 0x00000000u, 0, Z + 3, 0.0f,
                       sel ? mul_alpha(0xC9A35C04u, alpha) : 0x00000000u,
                       sel ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE);
            canvas.clickable(id, true);
            if (sel) {
                canvas.box("ms.ch.bsel", gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(2.0f), mf.dh(34.0f),
                           mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4);
                canvas.box("ms.ch.bht", gx - mf.dw(8.0f), ry - mf.dh(16.0f), mf.dw(248.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL);
                canvas.box("ms.ch.bhb", gx - mf.dw(8.0f), ry + mf.dh(17.0f), mf.dw(248.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL);
            }

            std::snprintf(id, sizeof(id), "ms.ch.bn%d", idx);
            canvas.text(id, kAbilityDefs[idx].display_name, gx, ry,
                        mul_alpha(sel ? 0xF5ECDCFFu : theme::kBone, alpha),
                        mf.font(21.0f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5);
            std::snprintf(id, sizeof(id), "ms.ch.bp%d", idx);
            draw_pips(canvas, mf, id, gx + mf.dw(142.0f), ry - mf.dh(9.0f), 18.0f,
                      snap_.abilities[idx], 5, alpha, Z + 5);
        }
    }

    // Open borderless Selected Trait Detail section (top hairline divider instead of nested box)
    const StatMetaInfo* cur_def = &kAttributeDefs[0];
    int cur_val = 0;
    if (char_hover_kind_ == 0) {
        int i = std::clamp(char_hover_idx_, 0, kNumAttributes - 1);
        cur_def = &kAttributeDefs[i];
        cur_val = snap_.attributes[i];
    } else if (char_hover_kind_ == 1) {
        int i = std::clamp(char_hover_idx_, 0, kNumAbilities - 1);
        cur_def = &kAbilityDefs[i];
        cur_val = snap_.abilities[i];
    } else {
        int i = std::clamp(char_hover_idx_, 0, kNumDisciplines - 1);
        cur_def = &kDisciplineDefs[i];
        cur_val = snap_.disciplines[i];
    }

    canvas.line("ms.ch.dtl", mf.x(588.0f), mf.y(726.0f) + y_off, mf.x(1366.0f), mf.y(726.0f) + y_off,
                mul_alpha(0xC9A35C3Cu, alpha), 1, Z + 3);
    canvas.text("ms.ch.dtn", cur_def->display_name, mf.x(588.0f), mf.y(758.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(22.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    int next_cost = xp_cost_for_next(*cur_def, cur_val);
    char cbuf[64];
    if (cur_val >= 5) std::snprintf(cbuf, sizeof(cbuf), "MAXED  (5 / 5)");
    else std::snprintf(cbuf, sizeof(cbuf), "RAISE TO %d:  %d XP", cur_val + 1, next_cost);
    uint32_t cost_col = (cur_val >= 5) ? theme::kGiltCaption : (snap_.xp >= next_cost ? theme::kGilt : kReadableMuted);
    canvas.text("ms.ch.dtc", cbuf, mf.x(1366.0f), mf.y(758.0f) + y_off,
                mul_alpha(cost_col, alpha), mf.font(16.0f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);

    std::string help = catalog_.stat_help_text(cur_def->internal_name);
    const ClipRect hclip{true, mf.x(588.0f), mf.y(784.0f) + y_off, mf.dw(778.0f), mf.dh(116.0f)};
    canvas.text("ms.ch.dth", help.c_str(), mf.x(588.0f), mf.y(786.0f) + y_off,
                mul_alpha(theme::kToastDetail, alpha), mf.font(20.0f),
                font_detail_.c_str(), 400, 0, 0, 0, Z + 5, mf.dw(778.0f), 1.20f, false, hclip);

    canvas.line("ms.ch.d2", mf.x(1392.0f), mf.y(176.0f) + y_off, mf.x(1392.0f), mf.y(912.0f) + y_off,
                mul_alpha(theme::kGiltFaint, alpha), 1, Z + 2);

    // 3. Right Column: Flat Discipline Rows + Dynamic 14 Feats (supports 1..5 Disciplines without overlap)
    canvas.text("ms.ch.dsh", "DISCIPLINES", mf.x(1412.0f), mf.y(194.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(21.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    std::vector<int> owned_discs;
    for (int i = 0; i < kNumDisciplines; ++i) {
        if (snap_.disciplines[i] > 0) owned_discs.push_back(i);
    }
    const int disc_count = std::min<int>(static_cast<int>(owned_discs.size()), 5);
    const float disc_step = (disc_count >= 4) ? 58.0f : 68.0f;
    const float disc_h    = (disc_count >= 4) ? 52.0f : 60.0f;

    for (int d = 0; d < disc_count; ++d) {
        const int i = owned_discs[static_cast<size_t>(d)];
        const float dy_ref = 226.0f + static_cast<float>(d) * disc_step;
        const float dy = mf.y(dy_ref) + y_off;
        const bool sel = (char_hover_kind_ == 2 && char_hover_idx_ == i);
        char id[32];
        std::snprintf(id, sizeof(id), "ms.ch.d%d", i);
        // Borderless clean row (gothic gradient + gilt left bar on hover/select)
        canvas.box(id, mf.x(1408.0f), dy, mf.dw(364.0f), mf.dh(disc_h),
                   sel ? mul_alpha(0xC9A35C2Cu, alpha) : 0x00000000u, 0, Z + 3, 0.0f,
                   sel ? mul_alpha(0xC9A35C04u, alpha) : 0x00000000u,
                   sel ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE);
        canvas.clickable(id, true);
        if (sel) {
            canvas.box("ms.ch.dsel", mf.x(1408.0f), dy, mf.dw(2.0f), mf.dh(disc_h),
                       mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4);
            canvas.box("ms.ch.dht", mf.x(1408.0f), dy, mf.dw(364.0f), mf.dh(1.0f),
                       mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                       BLSE_GRADIENT_HORIZONTAL);
            canvas.box("ms.ch.dhb", mf.x(1408.0f), dy + mf.dh(disc_h - 1.0f), mf.dw(364.0f), mf.dh(1.0f),
                       mul_alpha(0xE2C07855u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                       BLSE_GRADIENT_HORIZONTAL);
        }

        const float tile_sz = (disc_count >= 4) ? 40.0f : 44.0f;
        const float tile_y = dy + mf.dh((disc_h - tile_sz) * 0.5f);
        std::snprintf(id, sizeof(id), "ms.ch.dt%d", i);
        canvas.box(id, mf.x(1414.0f), tile_y, mf.dw(tile_sz), mf.dh(tile_sz),
                   mul_alpha(0x110B0DE0u, alpha), mul_alpha(theme::kGiltFaint, alpha), Z + 4, mf.dh(4.0f));

        const DisciplineIconMeta* dm = find_discipline_meta(kDisciplineDefs[i].internal_name);
        if (dm && dm->sprite_path && dm->sprite_path[0]) {
            const float pad = 5.0f;
            std::snprintf(id, sizeof(id), "ms.ch.di%d", i);
            canvas.sprite(id, dm->sprite_path, mf.x(1414.0f + pad), tile_y + mf.dh(pad),
                          mf.dw(tile_sz - pad * 2.0f), mf.dh(tile_sz - pad * 2.0f),
                          mul_alpha(0xFFFFFFFFu, alpha * 0.96f), Z + 5);
        }

        std::snprintf(id, sizeof(id), "ms.ch.dn%d", i);
        canvas.text(id, kDisciplineDefs[i].display_name, mf.x(1474.0f), dy + mf.dh(disc_h * 0.34f),
                    mul_alpha(theme::kBone, alpha), mf.font(17.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
        std::snprintf(id, sizeof(id), "ms.ch.dp%d", i);
        draw_pips(canvas, mf, id, mf.x(1474.0f), dy + mf.dh(disc_h * 0.62f), 15.0f,
                  snap_.disciplines[i], 5, alpha, Z + 5);
    }

    // Dynamic FEATS top coordinate so 4-5 Disciplines never collide with FEATS.
    const float feat_top_ref = std::max(516.0f, 226.0f + static_cast<float>(disc_count) * disc_step + 24.0f);
    const float feat_row_step = std::min(40.0f, (904.0f - (feat_top_ref + 42.0f)) / 7.0f);
    canvas.line("ms.ch.fhr", mf.x(1412.0f), mf.y(feat_top_ref - 20.0f) + y_off,
                mf.x(1764.0f), mf.y(feat_top_ref - 20.0f) + y_off, mul_alpha(0xC9A35C34u, alpha), 1, Z + 3);
    canvas.text("ms.ch.fth", "FEATS", mf.x(1412.0f), mf.y(feat_top_ref) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(21.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    const auto& A = snap_.attributes;
    const auto& B = snap_.abilities;
    // Attr: 0 Str, 1 Dex, 2 Sta, 3 Cha, 4 Man, 5 App, 6 Per, 7 Int, 8 Wit
    // Abl:  0 Brw, 1 Ddg, 2 Intim, 3 Sub, 4 Fir, 5 Mel, 6 Sec, 7 Stl, 8 Cmp, 9 Fin, 10 Inv, 11 Aca
    // Disc: 5 Fortitude (contributes to Soak per real vdata/system/feats.txt)
    struct FeatRow { const char* name; int fallback; };
    const FeatRow feats[14] = {
        {"Unarmed",     A[0] + B[0]},
        {"Melee",       A[0] + B[5]},
        {"Ranged",      A[6] + B[4]},
        {"Defense",     A[8] + B[1]},
        {"Soak",        A[2] + snap_.armor_rating + snap_.disciplines[5]},
        {"Lockpicking", A[1] + B[6]},
        {"Sneaking",    A[1] + B[7]},
        {"Hacking",     A[8] + B[8]},
        {"Inspection",  A[6] + B[10]},
        {"Research",    A[7] + B[11]},
        {"Persuasion",  A[3] + B[11]},
        {"Seduction",   A[5] + B[3]},
        {"Intimidate",  A[7] + B[2]},
        {"Haggle",      A[4] + B[9]},
    };
    for (int i = 0; i < 14; ++i) {
        const int col = i / 7;
        const int row = i % 7;
        const float name_x = mf.x(col == 0 ? 1412.0f : 1600.0f);
        const float val_x  = mf.x(col == 0 ? 1566.0f : 1764.0f);
        const float fy = mf.y(feat_top_ref + 38.0f + static_cast<float>(row) * feat_row_step) + y_off;
        char id[32];
        std::snprintf(id, sizeof(id), "ms.ch.fn%d", i);
        canvas.text(id, feats[i].name, name_x, fy, mul_alpha(kReadableMuted, alpha),
                    mf.font(20.0f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5);
        const int live_val = (snap_.feats[i] >= 0) ? static_cast<int>(snap_.feats[i]) : feats[i].fallback;
        char vbuf[16];
        std::snprintf(vbuf, sizeof(vbuf), "%d", live_val);
        std::snprintf(id, sizeof(id), "ms.ch.fv%d", i);
        canvas.text(id, vbuf, val_x, fy, mul_alpha(theme::kBone, alpha),
                    mf.font(19.0f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);
    }
}

// ---------------------------------------------------------------------------
// Tab 3: Decluttered Editorial Journal & Letters (Flat Wax Seals, Underline Tabs)
// ---------------------------------------------------------------------------

void MenuSuite::draw_journal_tab(UiCanvas& canvas, float alpha, float y_off) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase + 10;

    // 1. Left Column (ref x 152..756): Clean Borderless Underline Tabs + Text Hub Links + Search + List
    const char* f_labels[4] = {"ACTIVE", "COMPLETED", "FAILED", "LETTERS"};
    for (int i = 0; i < 4; ++i) {
        const bool active = (static_cast<int>(j_filter_) == i);
        const float cx = mf.x(152.0f + static_cast<float>(i) * 151.0f);
        const float cy = mf.y(180.0f) + y_off;
        char id[32];
        std::snprintf(id, sizeof(id), "ms.jf.%d", i);
        const bool hov = (hovered_id_ == id);
        canvas.box(id, cx, cy, mf.dw(151.0f), mf.dh(34.0f), 0x00000000u, 0, Z + 4);
        canvas.clickable(id, true);
        std::snprintf(id, sizeof(id), "ms.jf.t%d", i);
        canvas.text(id, f_labels[i], cx + mf.dw(75.5f), cy + mf.dh(16.0f),
                    mul_alpha(active ? theme::kBone : (hov ? theme::kGiltCaption : kReadableMuted), alpha),
                    mf.font(13.5f), font_display_.c_str(), 700, 0, 1, 1, Z + 5);
        if (active) {
            canvas.line("ms.jf.ul", cx + mf.dw(18.0f), cy + mf.dh(33.0f),
                        cx + mf.dw(133.0f), cy + mf.dh(33.0f), mul_alpha(theme::kGilt, alpha), 2, Z + 6);
        }
    }
    canvas.line("ms.jf.bs", mf.x(152.0f), mf.y(214.0f) + y_off, mf.x(756.0f), mf.y(214.0f) + y_off,
                mul_alpha(0xC9A35C2Eu, alpha), 1, Z + 4);

    // Clean borderless Hub text links (hidden in Letters mode, exact span 152..756)
    if (j_filter_ != JournalFilter::Letters) {
        float hx_ref = 152.0f;
        const float hy = mf.y(222.0f) + y_off;
        const float hw[5] = {60.0f, 152.0f, 130.0f, 134.0f, 128.0f};
        for (int i = 0; i < 5; ++i) {
            const bool active = (j_hub_filter_ == i);
            char id[32];
            std::snprintf(id, sizeof(id), "ms.jh.%d", i);
            const bool hov = (hovered_id_ == id);
            canvas.box(id, mf.x(hx_ref), hy, mf.dw(hw[i]), mf.dh(28.0f), 0x00000000u, 0, Z + 4);
            canvas.clickable(id, true);
            const int hub_px = mf.font(16.0f);
            std::snprintf(id, sizeof(id), "ms.jh.t%d", i);
            canvas.text(id, kHubFilterNames[i], mf.x(hx_ref + hw[i] * 0.5f), hy + mf.dh(14.0f),
                        mul_alpha(active ? 0xE6C47CFFu : (hov ? theme::kBone : kReadableMuted), alpha),
                        hub_px, font_detail_.c_str(), 400, 0, 1, 1, Z + 5);
            hx_ref += hw[i];
        }
    }

    // Quest / Letter List (ref x 152..756, y 312..888)
    const float ly0 = mf.y(266.0f) + y_off;
    const float lh  = mf.dh(static_cast<float>(kJourVisibleRows) * 48.0f);
    const ClipRect lclip{true, mf.x(148.0f), ly0, mf.dw(612.0f), lh};

    if (journal_rows_.empty()) {
        const char* msg = (j_filter_ == JournalFilter::Letters)
            ? "No notes or documents."
            : "No quests in this category.";
        canvas.text("ms.j.emp", msg, mf.x(454.0f), ly0 + lh * 0.40f,
                    mul_alpha(kReadableMuted, alpha * 0.90f),
                    mf.font(21.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 1, 1, Z + 5);
    } else {
        for (int slot = 0; slot < kJourVisibleRows; ++slot) {
            const int idx = j_scroll_ + slot;
            if (idx >= static_cast<int>(journal_rows_.size())) break;
            const DisplayJournalRow& row = journal_rows_[static_cast<size_t>(idx)];
            const bool sel = (idx == j_selected_);
            const float ry = ly0 + mf.dh(static_cast<float>(slot) * 48.0f);
            const float rcy = ry + mf.dh(24.0f);

            char id[32];
            std::snprintf(id, sizeof(id), "ms.jr.%d", slot);
            const bool hov = (hovered_id_ == id);
            const uint32_t jc0 = sel ? 0xC9A35C30u : (hov ? 0xC9A35C18u : 0x00000000u);
            const uint32_t jc1 = sel ? 0xC9A35C04u : (hov ? 0xC9A35C02u : 0x00000000u);
            canvas.box(id, mf.x(152.0f), ry + mf.dh(2.0f), mf.dw(604.0f), mf.dh(44.0f),
                       mul_alpha(jc0, alpha), 0, Z + 3, 0.0f, mul_alpha(jc1, alpha),
                       (sel || hov) ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE, false, lclip);
            canvas.clickable(id, true);
            if (sel) {
                canvas.box("ms.jrsel", mf.x(152.0f), ry + mf.dh(2.0f), mf.dw(2.0f), mf.dh(44.0f),
                           mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4, 0.0f, 0, BLSE_GRADIENT_NONE, false, lclip);
                canvas.box("ms.jrht", mf.x(152.0f), ry + mf.dh(2.0f), mf.dw(604.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07862u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, lclip);
                canvas.box("ms.jrhb", mf.x(152.0f), ry + mf.dh(45.0f), mf.dw(604.0f), mf.dh(1.0f),
                           mul_alpha(0xE2C07862u, alpha), 0, Z + 4, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, lclip);
            }

            const auto& gem = row.is_letter ? chrome::k_cat_papers
                            : (row.status_type == 1 ? chrome::k_gem_complete
                            : (row.status_type == 2 ? chrome::k_gem_failed : chrome::k_gem_open));
            std::snprintf(id, sizeof(id), "ms.jr.g%d", slot);
            draw_chrome(canvas, id, gem, mf.x(166.0f), rcy - mf.dh(8.0f), mf.dw(16.0f), mf.dh(16.0f),
                        mul_alpha(0xFFFFFFFFu, alpha), Z + 5, false, false, lclip);

            std::snprintf(id, sizeof(id), "ms.jr.n%d", slot);
            canvas.text(id, row.display_name.c_str(), mf.x(194.0f), rcy,
                        mul_alpha(sel ? 0xF5ECDCFFu : theme::kBone, alpha),
                        mf.font(22.0f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5, 0.0f, 1.0f, false, lclip);

            std::string hub_up = upper_copy(row.hub);
            std::snprintf(id, sizeof(id), "ms.jr.h%d", slot);
            canvas.text(id, hub_up.c_str(), mf.x(744.0f), rcy,
                        mul_alpha(kReadableMuted, alpha * 0.90f),
                        mf.font(13.0f), font_display_.c_str(), 700, 0, 2, 1, Z + 5, 0.0f, 1.0f, false, lclip);
        }
    }

    canvas.line("ms.j.div", mf.x(776.0f), mf.y(176.0f) + y_off, mf.x(776.0f), mf.y(912.0f) + y_off,
                mul_alpha(theme::kGiltFaint, alpha), 1, Z + 2);

    // 2. Right Chronicle Pane (ref x 776..1800, horizontally centered at ref cx = 1288)
    if (j_selected_ < 0 || j_selected_ >= static_cast<int>(journal_rows_.size())) return;
    const DisplayJournalRow& sel = journal_rows_[static_cast<size_t>(j_selected_)];

    constexpr float kRightCenterX = 1288.0f;
    const float rcx = mf.x(kRightCenterX);

    canvas.text("ms.jc.tt", sel.display_name.c_str(), rcx, mf.y(198.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(32.0f), font_display_.c_str(), 700, 0, 1, 1, Z + 5);

    // Centered Hub + Status meta line (exact combined width centered on rcx)
    std::string hub_up = upper_copy(sel.hub);
    const int hub_meta_px = mf.font(14.0f);
    float hw_m = 0.0f, hh_m = 0.0f;
    const float hub_w = (canvas.measure_text(hub_up.c_str(), hub_meta_px, font_display_.c_str(), 700, 0, hw_m, hh_m) && hw_m > 0.0f)
        ? hw_m : mf.dw(static_cast<float>(hub_up.size()) * 9.2f);

    if (!sel.is_letter) {
        const char* status_lbl = (sel.status_type == 1) ? "Completed" : (sel.status_type == 2 ? "Failed" : "Active Investigation");
        char meta_buf[96];
        std::snprintf(meta_buf, sizeof(meta_buf), "\xC2\xB7  %s  \xC2\xB7  Stage %d", status_lbl, sel.state_id);
        const int meta_px = mf.font(18.0f);
        float mw_m = 0.0f, mh_m = 0.0f;
        const float meta_w = (canvas.measure_text(meta_buf, meta_px, font_detail_.c_str(), 400, BLSE_FONT_ITALIC, mw_m, mh_m) && mw_m > 0.0f)
            ? mw_m : mf.dw(static_cast<float>(std::strlen(meta_buf)) * 7.8f);
        const float gap = mf.dw(10.0f);
        const float total_w = hub_w + gap + meta_w;
        const float meta_start_x = rcx - total_w * 0.5f;
        canvas.text("ms.jc.ht", hub_up.c_str(), meta_start_x, mf.y(236.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha), hub_meta_px, font_display_.c_str(), 700, 0, 0, 1, Z + 5);
        canvas.text("ms.jc.mt", meta_buf, meta_start_x + hub_w + gap, mf.y(235.0f) + y_off,
                    mul_alpha(kReadableMuted, alpha), meta_px,
                    font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 0, 1, Z + 5);
    } else {
        canvas.text("ms.jc.ht", hub_up.c_str(), rcx, mf.y(236.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha), hub_meta_px, font_display_.c_str(), 700, 0, 1, 1, Z + 5);
    }

    // Custom per-clan Wax Seal (intact or cracked) on top-right for Completed / Failed quests
    if (!sel.is_letter && sel.status_type != 0) {
        const char* clan_lbl = snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id);
        canvas.sprite("ms.jc.sl", clan_seal_path(clan_lbl, sel.status_type != 1),
                      mf.x(1676.0f), mf.y(172.0f) + y_off, mf.dw(88.0f), mf.dh(88.0f),
                      mul_alpha(0xFFFFFFFFu, alpha), Z + 6);
    }

    // Centered gilt diamond needle rule directly under title & subtitle
    canvas.needle_rule("ms.jc.rl", rcx, mf.y(268.0f) + y_off, mf.dw(260.0f), mf.dw(400.0f),
                       alpha, theme::kGilt, Z + 4);

    if (sel.is_letter && sel.imeta) {
        const float letter_x = mf.x(kRightCenterX - 390.0f);
        const float letter_w = mf.dw(780.0f);
        const ClipRect rclip{true, letter_x - mf.dw(4.0f), mf.y(292.0f) + y_off, letter_w + mf.dw(8.0f), mf.dh(584.0f)};
        canvas.text("ms.jc.bd", sel.imeta->description.c_str(), letter_x, mf.y(296.0f) + y_off,
                    mul_alpha(theme::kBone, alpha), mf.font(23.0f), font_detail_.c_str(),
                    400, 0, 0, 0, Z + 5, letter_w, 1.28f, false, rclip);
        return;
    }

    // Centered quest chronicle entries (newest on top)
    std::vector<int> stage_ids;
    auto hit = quest_history_.find(lower_copy(sel.key));
    if (hit != quest_history_.end() && !hit->second.empty()) {
        stage_ids = hit->second;
    }
    if (std::find(stage_ids.begin(), stage_ids.end(), sel.state_id) == stage_ids.end()) {
        stage_ids.push_back(sel.state_id);
    }
    std::reverse(stage_ids.begin(), stage_ids.end());

    const float wrap_w = mf.dw(780.0f);
    const float clip_l = rcx - wrap_w * 0.5f - mf.dw(8.0f);
    const float start_y = mf.y(304.0f) + y_off;
    float cur_y = start_y;
    const float max_y = mf.y(844.0f) + y_off;

    int drawn = 0;
    for (size_t i = 0; i < stage_ids.size() && drawn < 5 && cur_y < max_y; ++i) {
        const QuestStageDef* st = sel.qdef ? sel.qdef->find_stage(stage_ids[i]) : nullptr;
        const std::string desc = (st && !st->description.empty()) ? st->description : "In progress.";
        const bool newest = (i == 0);

        char id[32];
        if (drawn > 0) {
            std::snprintf(id, sizeof(id), "ms.jc.g%d", drawn);
            draw_chrome(canvas, id, chrome::k_gem_open,
                        rcx - mf.dw(5.0f), cur_y - mf.dh(18.0f), mf.dw(10.0f), mf.dh(10.0f),
                        mul_alpha(0xFFFFFFFFu, alpha * 0.72f), Z + 6);
        }

        const ClipRect sclip{true, clip_l, cur_y, wrap_w + mf.dw(16.0f), max_y - cur_y};
        std::snprintf(id, sizeof(id), "ms.jc.s%d", drawn);
        canvas.text(id, desc.c_str(), rcx, cur_y,
                    mul_alpha(newest ? theme::kBone : kReadableMuted, alpha),
                    mf.font(23.0f), font_detail_.c_str(), 400, 0, 1, 0, Z + 5,
                    wrap_w, 1.30f, false, sclip);

        float mw = 0.0f, mh = 0.0f;
        float stage_h = 0.0f;
        if (canvas.measure_text(desc.c_str(), mf.font(23.0f), font_detail_.c_str(), 400, 0, mw, mh, wrap_w, 1.30f) && mh > 0.0f) {
            stage_h = mh;
        } else {
            int lines = std::max(1, static_cast<int>((desc.size() + 62) / 64));
            stage_h = mf.dh(static_cast<float>(lines) * 31.0f);
        }
        cur_y += stage_h + mf.dh(32.0f);
        ++drawn;
    }

    if (stage_ids.size() == 1 && sel.state_id > 1 && cur_y < max_y) {
        canvas.text("ms.jc.nt", "Earlier entries were not recorded before GiltUI was installed.",
                    rcx, cur_y, mul_alpha(kReadableMuted, alpha * 0.80f),
                    mf.font(18.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 1, 0, Z + 5);
        cur_y += mf.dh(30.0f);
    }

    // Centered Earned XP / Money accent line beneath the chronicle
    if (const QuestStageDef* cur_st = sel.qdef ? sel.qdef->find_stage(sel.state_id) : nullptr) {
        const int xp_val = catalog_.resolve_xp_award(cur_st->award_xp);
        const int money_val = cur_st->award_money;
        if (xp_val > 0 || money_val > 0) {
            std::string rew = "Earned   \xC2\xB7   ";
            if (xp_val > 0) rew += std::to_string(xp_val) + " XP";
            if (xp_val > 0 && money_val > 0) rew += "  \xC2\xB7  ";
            if (money_val > 0) rew += format_money(money_val);
            float ry = std::min(cur_y + mf.dh(8.0f), mf.y(884.0f) + y_off);
            canvas.text("ms.jc.rw", rew.c_str(), rcx, ry,
                        mul_alpha(theme::kGilt, alpha), mf.font(19.0f),
                        font_text_.c_str(), 700, BLSE_FONT_ITALIC, 1, 1, Z + 5);
        }
    }
}

// ---------------------------------------------------------------------------
// Skyrim-Style 4-Way Gothic Tween Menu (TAB)
// ---------------------------------------------------------------------------

void MenuSuite::draw_tween_menu(UiCanvas& canvas, float alpha, float y_off, float dt) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase;

    auto lerp_rgba = [](uint32_t a, uint32_t b, float t) -> uint32_t {
        t = clampf(t, 0.0f, 1.0f);
        uint32_t out = 0;
        for (int s = 0; s < 32; s += 8) {
            const float ca = static_cast<float>((a >> s) & 0xFFu);
            const float cb = static_cast<float>((b >> s) & 0xFFu);
            const uint32_t v = static_cast<uint32_t>(std::clamp(static_cast<int>(ca + (cb - ca) * t + 0.5f), 0, 255));
            out |= (v << s);
        }
        return out;
    };

    // 1. Atmospheric smoked wash + vignette directly over the blurred world (no heavy box)
    canvas.box("ms.tw.wash", 0.0f, 0.0f, 1.0f, 1.0f,
               mul_alpha(blur_active_ ? 0x06040554u : 0x050304C8u, alpha), 0, Z - 12);
    draw_chrome(canvas, "ms.tw.vig", chrome::k_vignette, 0.0f, 0.0f, 1.0f, 1.0f,
                mul_alpha(0xFFFFFFFFu, alpha * 0.92f), Z - 10);

    // 2. Update smooth arm hover/selection weights (finite 0.14s cubic ease-out: zero trailing 1px pixel-snap tail)
    for (int d = 0; d < 4; ++d) {
        const float target = (tween_sel_ == d) ? 1.0f : 0.0f;
        if (preview_mode_) {
            tween_hover_[d] = target;
        } else {
            const float step = dt / 0.14f;
            if (tween_hover_[d] < target) tween_hover_[d] = std::min(target, tween_hover_[d] + step);
            else if (tween_hover_[d] > target) tween_hover_[d] = std::max(target, tween_hover_[d] - step);
        }
    }

    constexpr float kCxRef = 960.0f;
    constexpr float kCyRef = 520.0f;
    const float cx = mf.x(kCxRef);
    const float cy = mf.y(kCyRef) + y_off;

    // Silky-smooth Gaussian radial drop shadow behind compass (no hard circular edge)
    draw_chrome(canvas, "ms.tw.sh", chrome::k_floor_shadow,
                mf.x(kCxRef - 270.0f), mf.y(kCyRef - 295.0f) + y_off,
                mf.dw(540.0f), mf.dh(590.0f), mul_alpha(0xFFFFFFFFu, alpha * 0.92f), Z - 4);

    // Ornate Victorian brass astrolabe rings — split into 4 clean arcs that stop before each petal
    // so no circle line ever crosses behind the semi-transparent compass needles.
    for (int q = 0; q < 4; ++q) {
        const float base_deg = static_cast<float>(q) * 90.0f;
        char rid[24];
        std::snprintf(rid, sizeof(rid), "ms.tw.r0.%d", q);
        canvas.ring(rid, cx, cy, mf.dh(105.0f), mf.dh(103.5f),
                    mul_alpha(0xC9A35C44u, alpha), 0, base_deg + 9.0f, base_deg + 81.0f, Z + 1);
        std::snprintf(rid, sizeof(rid), "ms.tw.r1.%d", q);
        canvas.ring(rid, cx, cy, mf.dh(69.0f), mf.dh(68.0f),
                    mul_alpha(0xC9A35C64u, alpha), 0, base_deg + 16.0f, base_deg + 74.0f, Z + 1);
    }

    // 4 subtle diagonal secondary needles (NE, SE, SW, NW), cleanly spaced from center
    constexpr float kDiag = 0.70710678f;
    const float diag_dx[4] = {+kDiag, +kDiag, -kDiag, -kDiag};
    const float diag_dy[4] = {-kDiag, +kDiag, +kDiag, -kDiag};
    for (int i = 0; i < 4; ++i) {
        char lid[24];
        std::snprintf(lid, sizeof(lid), "ms.tw.dg%d", i);
        canvas.line(lid,
                    mf.x(kCxRef + diag_dx[i] * 32.0f), mf.y(kCyRef + diag_dy[i] * 32.0f) + y_off,
                    mf.x(kCxRef + diag_dx[i] * 62.0f), mf.y(kCyRef + diag_dy[i] * 62.0f) + y_off,
                    mul_alpha(0xC9A35C4Cu, alpha), 1, Z + 2);
    }

    // 3. 4 Cardinal Tapered Compass Petals (4x-supersampled anti-aliased sprite, 0=Up, 1=Right, 2=Down, 3=Left)
    const float dir_vx[4] = { 0.0f,  1.0f,  0.0f, -1.0f};
    const float dir_vy[4] = {-1.0f,  0.0f,  1.0f,  0.0f};
    for (int d = 0; d < 4; ++d) {
        const float u = clampf(tween_hover_[d], 0.0f, 1.0f);
        const float t = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
        const float r_in = 34.0f;
        const float r_tip = 136.0f + 16.0f * t;
        const float vis_len = r_tip - r_in;
        const float vis_w = 24.0f + 4.0f * t;
        const float sp_h = vis_len / 0.88f;
        const float sp_w = vis_w / 0.72f;
        const float r_mid_c = (r_in + r_tip) * 0.5f;
        const float scx = kCxRef + dir_vx[d] * r_mid_c;
        const float scy = kCyRef + dir_vy[d] * r_mid_c;

        const uint32_t tint = lerp_rgba(0x9E7E488Cu, 0xF2D488FFu, t);
        char aid[24];
        std::snprintf(aid, sizeof(aid), "ms.tw.arm%d", d);
        canvas.sprite(aid, "materials/giltui/tween_petal.png",
                      mf.x(scx - sp_w * 0.5f), mf.y(scy - sp_h * 0.5f) + y_off,
                      mf.dw(sp_w), mf.dh(sp_h),
                      mul_alpha(tint, alpha), Z + 4, static_cast<float>(d) * 90.0f);
    }

    // Center crimson diamond medallion boss
    const float core_r = 18.0f;
    const float core_pts[8] = {
        mf.x(kCxRef),          mf.y(kCyRef - core_r) + y_off,
        mf.x(kCxRef + core_r), mf.y(kCyRef) + y_off,
        mf.x(kCxRef),          mf.y(kCyRef + core_r) + y_off,
        mf.x(kCxRef - core_r), mf.y(kCyRef) + y_off,
    };
    canvas.polygon("ms.tw.core", core_pts, 4, mul_alpha(0x460B13FFu, alpha), mul_alpha(0xE2C078FFu, alpha), false, Z + 6);
    const float ruby_r = 7.0f;
    const float ruby_pts[8] = {
        mf.x(kCxRef),          mf.y(kCyRef - ruby_r) + y_off,
        mf.x(kCxRef + ruby_r), mf.y(kCyRef) + y_off,
        mf.x(kCxRef),          mf.y(kCyRef + ruby_r) + y_off,
        mf.x(kCxRef - ruby_r), mf.y(kCyRef) + y_off,
    };
    canvas.polygon("ms.tw.ruby", ruby_pts, 4, mul_alpha(0xC82834FFu, alpha), 0, false, Z + 7);

    // 4. 4 Clean Cardinal Labels + Interactive Hitboxes (constant font size for 60-144 FPS silk glide)
    const char* clan_lbl = snap_.clan_name[0] ? snap_.clan_name : clan_name_from_id(snap_.clan_id);
    struct TweenSlot {
        int dir;
        const char* title;
        float tx, ty;
        int align;
        float hx, hy, hw, hh;
    };
    const TweenSlot slots[4] = {
        {0, "UPGRADES",   960.0f, 304.0f, 1, 770.0f, 250.0f, 380.0f, 110.0f},
        {1, "ITEMS",     1168.0f, 520.0f, 0,1130.0f, 456.0f, 360.0f, 128.0f},
        {2, "JOURNAL",    960.0f, 736.0f, 1, 770.0f, 680.0f, 380.0f, 110.0f},
        {3, "CHARACTER",  752.0f, 520.0f, 2, 430.0f, 456.0f, 360.0f, 128.0f},
    };

    const int title_px = mf.font(34.0f);
    for (int i = 0; i < 4; ++i) {
        const TweenSlot& sl = slots[i];
        const float u = clampf(tween_hover_[sl.dir], 0.0f, 1.0f);
        const float t = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
        const float shift_x = dir_vx[sl.dir] * (10.0f * t);
        const float shift_y = dir_vy[sl.dir] * (10.0f * t);

        char id[28];
        std::snprintf(id, sizeof(id), "ms.tw.%d", sl.dir);
        canvas.box(id, mf.x(sl.hx), mf.y(sl.hy) + y_off, mf.dw(sl.hw), mf.dh(sl.hh), 0x00000000u, 0, Z + 8);
        canvas.clickable(id, true);

        const std::string tracked = upper_tracked(sl.title);
        const uint32_t title_col = lerp_rgba(0xB8AFA0C0u, 0xFFF6E6FFu, t);
        std::snprintf(id, sizeof(id), "ms.tw.t%d", sl.dir);
        canvas.text(id, tracked.c_str(), mf.x(sl.tx + shift_x), mf.y(sl.ty + shift_y) + y_off,
                    mul_alpha(title_col, alpha), title_px, font_display_.c_str(),
                    700, 0, sl.align, 1, Z + 12);
    }

    // 5. Skyrim-style Bottom Status Strip (ref y 968..1080)
    canvas.box("ms.tw.fbg", 0.0f, mf.y(956.0f), 1.0f, mf.dh(124.0f),
               mul_alpha(0x06040500u, alpha), 0, Z + 2, 0.0f,
               mul_alpha(0x060405E0u, alpha), BLSE_GRADIENT_VERTICAL);
    draw_flat_rail(canvas, mf, "ms.tw.fr", mf.x(120.0f), mf.x(1800.0f), mf.y(972.0f), 6.0f, false, alpha, Z + 10);

    const float fcy = mf.y(1014.0f);
    const std::string area = place_name();
    char ident[128];
    if (!area.empty()) {
        std::snprintf(ident, sizeof(ident), "%s  \xC2\xB7  %s  \xC2\xB7  %s",
                      snap_.char_name[0] ? snap_.char_name : "Fledgling", clan_lbl, area.c_str());
    } else {
        std::snprintf(ident, sizeof(ident), "%s  \xC2\xB7  %s",
                      snap_.char_name[0] ? snap_.char_name : "Fledgling", clan_lbl);
    }
    canvas.text("ms.tw.id", ident, mf.x(156.0f), fcy, mul_alpha(kReadableMuted, alpha),
                mf.font(19.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 0, 1, Z + 12);

    // Center key hints
    const char* text = font_text_.c_str();
    const char* caps = font_caps_.c_str();
    struct Prompt { const char* key; const char* label; };
    static const Prompt kTweenPrompts[] = {{"WASD", "Select"}, {"E / Click", "Open"}, {"Tab", "Close"}};
    float p_total = 0.0f;
    for (int i = 0; i < 3; ++i) {
        p_total += std::max(26.0f, text_w_ref(canvas, mf, kTweenPrompts[i].key, mf.font(14.0f), text, 700) + 14.0f) + 9.0f +
                   text_w_ref(canvas, mf, kTweenPrompts[i].label, mf.font(18.0f), text, 400) + (i < 2 ? 28.0f : 0.0f);
    }
    float px = 960.0f - p_total * 0.5f;
    for (int i = 0; i < 3; ++i) {
        char pid[24];
        std::snprintf(pid, sizeof(pid), "ms.tw.p%d", i);
        px = draw_key_prompt(canvas, mf, pid, nullptr, kTweenPrompts[i].key, kTweenPrompts[i].label,
                             px, fcy, alpha * 0.85f, true, false, text, Z + 12);
    }

    // Right vitals strip
    const int lbl_px = mf.font(12.0f);
    const int val_px = mf.font(20.0f);
    const uint32_t lbl_c = mul_alpha(theme::kGiltCaption, alpha * 0.78f);
    char b_str[32], h_str[32], x_str[32];
    std::snprintf(b_str, sizeof(b_str), "%d / %d", snap_.blood, std::max(1, snap_.max_blood));
    const int hp_pct = (snap_.max_health > 0) ? (snap_.health * 100) / snap_.max_health : 100;
    std::snprintf(h_str, sizeof(h_str), "%d%%", std::clamp(hp_pct, 0, 100));
    const std::string m_str = format_money(snap_.money);
    std::snprintf(x_str, sizeof(x_str), "%d", snap_.xp);

    struct VitalItem { const char* lid; const char* lbl; const char* vid; const char* val; uint32_t col; };
    const VitalItem vitals[4] = {
        {"ms.tw.vbl", "BLOOD",  "ms.tw.vbv", b_str,         theme::kBone},
        {"ms.tw.vhl", "HEALTH", "ms.tw.vhv", h_str,         theme::kBone},
        {"ms.tw.vml", "MONEY",  "ms.tw.vmv", m_str.c_str(), theme::kGiltCaption},
        {"ms.tw.vxl", "XP",     "ms.tw.vxv", x_str,         snap_.xp > 0 ? 0xF0D284FFu : theme::kBone},
    };
    float v_total = 0.0f;
    for (int i = 0; i < 4; ++i) {
        v_total += text_w_ref(canvas, mf, vitals[i].lbl, lbl_px, caps, 700) + 9.0f +
                   text_w_ref(canvas, mf, vitals[i].val, val_px, text, 700) + (i < 3 ? 30.0f : 0.0f);
    }
    float vx = 1764.0f - v_total;
    for (int i = 0; i < 4; ++i) {
        canvas.text(vitals[i].lid, vitals[i].lbl, mf.x(vx), fcy, lbl_c, lbl_px, caps, 700, 0, 0, 1, Z + 12);
        vx += text_w_ref(canvas, mf, vitals[i].lbl, lbl_px, caps, 700) + 9.0f;
        canvas.text(vitals[i].vid, vitals[i].val, mf.x(vx), fcy, mul_alpha(vitals[i].col, alpha), val_px, text, 700, 0, 0, 1, Z + 12);
        vx += text_w_ref(canvas, mf, vitals[i].val, val_px, text, 700) + 30.0f;
    }
}

// ---------------------------------------------------------------------------
// Tab 4: Native GiltUI Upgrades Screen (Staged XP Spending & Live Feats)
// ---------------------------------------------------------------------------

void MenuSuite::draw_upgrades_tab(UiCanvas& canvas, float alpha, float y_off) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase + 10;
    const int spent_xp = staged_xp_spent();
    const int rem_xp = remaining_xp();

    // Helper: draw one upgradeable stat row inside a 352px column (or Discipline cell).
    auto draw_stat_row = [&](int kind, int idx, const char* name, float col_x_ref, float row_cy_ref,
                             const char* row_pfx, const char* plus_pfx, const char* minus_pfx,
                             const char* disc_icon_path) {
        const float rx = mf.x(col_x_ref);
        const float ry = mf.y(row_cy_ref) + y_off;
        const bool sel = (upg_hover_kind_ == kind && upg_hover_idx_ == idx);
        const int base = stat_base_value(kind, idx);
        const int staged = stat_staged_value(kind, idx);
        const int cur = base + staged;
        const int max_v = stat_max_value(kind, idx);
        const int next_cost = (cur < max_v) ? stat_upgrade_cost(kind, cur) : 0;
        const bool can_add = (max_v > 0 && cur < max_v && next_cost > 0 && rem_xp >= next_cost);
        const bool can_sub = (staged > 0);

        char id[32];
        std::snprintf(id, sizeof(id), "%s%d", row_pfx, idx);
        canvas.box(id, rx - mf.dw(6.0f), ry - mf.dh(16.0f), mf.dw(354.0f), mf.dh(34.0f),
                   sel ? mul_alpha(0xC9A35C2Cu, alpha) : (staged > 0 ? mul_alpha(0xC9A35C12u, alpha) : 0x00000000u),
                   0, Z + 3, 0.0f,
                   sel ? mul_alpha(0xC9A35C04u, alpha) : 0x00000000u,
                   sel ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE);
        canvas.clickable(id, true);
        if (sel) {
            canvas.box("ms.up.sel", rx - mf.dw(6.0f), ry - mf.dh(16.0f), mf.dw(2.0f), mf.dh(34.0f),
                       mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4);
        }

        float name_x = rx + mf.dw(2.0f);
        if (disc_icon_path && disc_icon_path[0]) {
            std::snprintf(id, sizeof(id), "ms.up.di%d", idx);
            canvas.sprite(id, disc_icon_path, rx, ry - mf.dh(10.0f), mf.dw(20.0f), mf.dh(20.0f),
                          mul_alpha(0xE8D6B4FFu, alpha * 0.90f), Z + 5);
            name_x = rx + mf.dw(26.0f);
        }

        std::snprintf(id, sizeof(id), "%sn%d", row_pfx, idx);
        const uint32_t name_col = (max_v == 0) ? mul_alpha(kReadableMuted, 0.50f)
                                : (staged > 0 ? 0xF5D98EFFu : (sel ? 0xF5ECDCFFu : theme::kBone));
        canvas.text(id, name, name_x, ry, mul_alpha(name_col, alpha),
                    mf.font(19.5f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5);

        std::snprintf(id, sizeof(id), "%sp%d", row_pfx, idx);
        draw_pips_staged(canvas, mf, id, rx + mf.dw(146.0f), ry - mf.dh(8.5f), 17.0f,
                         base, staged, 5, alpha * (max_v == 0 ? 0.38f : 1.0f), Z + 5);

        // Minus button (only drawn when staged > 0 to keep element budget lean and visual calm)
        if (can_sub) {
            std::snprintf(id, sizeof(id), "%s%d", minus_pfx, idx);
            const bool mhov = (hovered_id_ == id);
            draw_step_button(canvas, mf, id, false, rx + mf.dw(253.0f), ry, 22.0f, mul_alpha(mhov ? 0x3A1A1EE0u : 0x160C0ED8u, alpha),
                             mul_alpha(mhov ? theme::kGilt : theme::kGiltCaption, alpha), mul_alpha(theme::kBone, alpha),
                             mf.dh(3.0f), Z + 6);
            canvas.clickable(id, true);
        }

        // Plus button (drawn when affordable, or subtly when row is focused)
        if (can_add || (sel && max_v > 0 && cur < max_v)) {
            std::snprintf(id, sizeof(id), "%s%d", plus_pfx, idx);
            const bool phov = (hovered_id_ == id);
            const float pa = can_add ? alpha : alpha * 0.35f;
            draw_step_button(canvas, mf, id, true, rx + mf.dw(279.0f), ry, 22.0f,
                             mul_alpha(phov && can_add ? 0xC9A35C55u : (can_add ? 0x261B0ED8u : 0x100B0CB0u), pa),
                             mul_alpha(phov && can_add ? 0xF5D98EFFu : theme::kGilt, pa),
                             mul_alpha(can_add ? 0xF5ECDCFFu : kReadableMuted, pa), mf.dh(3.0f), Z + 6);
            canvas.clickable(id, can_add);
        }

        // Next XP cost label on the right edge of the column
        char cbuf[20];
        uint32_t ccol = mul_alpha(kReadableMuted, 0.58f);
        if (max_v == 0) {
            std::snprintf(cbuf, sizeof(cbuf), "LOCKED");
        } else if (cur >= max_v) {
            std::snprintf(cbuf, sizeof(cbuf), "MAX");
            ccol = mul_alpha(theme::kGiltCaption, 0.72f);
        } else {
            std::snprintf(cbuf, sizeof(cbuf), "%d XP", next_cost);
            ccol = can_add ? theme::kGilt : mul_alpha(kReadableMuted, 0.62f);
        }
        std::snprintf(id, sizeof(id), "%sc%d", row_pfx, idx);
        canvas.text(id, cbuf, rx + mf.dw(342.0f), ry, mul_alpha(ccol, alpha),
                    mf.font(13.5f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);
    };

    // 1. Left / Center Grid (ref x 152..1250)
    const char* attr_groups[3] = {"PHYSICAL", "SOCIAL", "MENTAL"};
    const char* abl_groups[3]  = {"TALENTS", "SKILLS", "KNOWLEDGES"};

    canvas.text("ms.up.ath", "ATTRIBUTES", mf.x(152.0f), mf.y(186.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(20.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    for (int g = 0; g < 3; ++g) {
        const float col_x = 152.0f + static_cast<float>(g) * 370.0f;
        char hid[24];
        std::snprintf(hid, sizeof(hid), "ms.up.ag%d", g);
        canvas.text(hid, attr_groups[g], mf.x(col_x), mf.y(216.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha * 0.90f), mf.font(12.5f),
                    font_display_.c_str(), 700, 0, 0, 1, Z + 5);
        for (int r = 0; r < 3; ++r) {
            const int idx = g * 3 + r;
            draw_stat_row(0, idx, kAttributeDefs[idx].display_name, col_x, 248.0f + static_cast<float>(r) * 38.0f,
                          "ms.up.a", "ms.up.pa", "ms.up.ma", nullptr);
        }
    }

    canvas.line("ms.up.hr1", mf.x(152.0f), mf.y(354.0f) + y_off, mf.x(1248.0f), mf.y(354.0f) + y_off,
                mul_alpha(0xC9A35C32u, alpha), 1, Z + 3);

    canvas.text("ms.up.abh", "ABILITIES", mf.x(152.0f), mf.y(380.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(20.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    for (int g = 0; g < 3; ++g) {
        const float col_x = 152.0f + static_cast<float>(g) * 370.0f;
        char hid[24];
        std::snprintf(hid, sizeof(hid), "ms.up.bg%d", g);
        canvas.text(hid, abl_groups[g], mf.x(col_x), mf.y(410.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, alpha * 0.90f), mf.font(12.5f),
                    font_display_.c_str(), 700, 0, 0, 1, Z + 5);
        for (int r = 0; r < 4; ++r) {
            const int idx = g * 4 + r;
            draw_stat_row(1, idx, kAbilityDefs[idx].display_name, col_x, 442.0f + static_cast<float>(r) * 38.0f,
                          "ms.up.b", "ms.up.pb", "ms.up.mb", nullptr);
        }
    }

    canvas.line("ms.up.hr2", mf.x(152.0f), mf.y(586.0f) + y_off, mf.x(1248.0f), mf.y(586.0f) + y_off,
                mul_alpha(0xC9A35C32u, alpha), 1, Z + 3);

    // Disciplines (up to 6 visible across 2 rows of 3 columns)
    canvas.text("ms.up.dsh", "DISCIPLINES", mf.x(152.0f), mf.y(612.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(20.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    const std::vector<int> discs = visible_upgrade_disciplines();
    const int disc_n = std::min<int>(static_cast<int>(discs.size()), 6);
    for (int d = 0; d < disc_n; ++d) {
        const int idx = discs[static_cast<size_t>(d)];
        const int col = d % 3;
        const int row = d / 3;
        const DisciplineIconMeta* dm = find_discipline_meta(kDisciplineDefs[idx].internal_name);
        draw_stat_row(2, idx, kDisciplineDefs[idx].display_name,
                      152.0f + static_cast<float>(col) * 370.0f,
                      648.0f + static_cast<float>(row) * 42.0f,
                      "ms.up.d", "ms.up.pd", "ms.up.md",
                      (dm && dm->sprite_path) ? dm->sprite_path : nullptr);
    }

    // Humanity upgrade bar (below Disciplines)
    const float hum_hr_y = (disc_n > 3) ? 726.0f : 706.0f;
    const float hum_cy   = hum_hr_y + 42.0f;
    canvas.line("ms.up.hr3", mf.x(152.0f), mf.y(hum_hr_y) + y_off, mf.x(1248.0f), mf.y(hum_hr_y) + y_off,
                mul_alpha(0xC9A35C32u, alpha), 1, Z + 3);

    {
        const bool hsel = (upg_hover_kind_ == 3);
        const int hbase = stat_base_value(3, 0);
        const int hstg  = stat_staged_value(3, 0);
        const int hcur  = hbase + hstg;
        const int hcost = (hcur < 10) ? stat_upgrade_cost(3, hcur) : 0;
        const bool hcan_add = (hcur < 10 && hcost > 0 && rem_xp >= hcost);
        const float hy = mf.y(hum_cy) + y_off;

        canvas.box("ms.up.h", mf.x(146.0f), hy - mf.dh(20.0f), mf.dw(1108.0f), mf.dh(42.0f),
                   hsel ? mul_alpha(0xC9A35C2Cu, alpha) : (hstg > 0 ? mul_alpha(0xC9A35C12u, alpha) : 0x00000000u),
                   0, Z + 3, 0.0f,
                   hsel ? mul_alpha(0xC9A35C04u, alpha) : 0x00000000u,
                   hsel ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE);
        canvas.clickable("ms.up.h", true);
        if (hsel) {
            canvas.box("ms.up.sel", mf.x(146.0f), hy - mf.dh(20.0f), mf.dw(2.0f), mf.dh(42.0f),
                       mul_alpha(0xD9B46BE8u, alpha), 0, Z + 4);
        }
        canvas.text("ms.up.hn", "HUMANITY", mf.x(156.0f), hy,
                    mul_alpha(hstg > 0 ? 0xF5D98EFFu : theme::kBone, alpha),
                    mf.font(18.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

        // Two 5-pip groups for 10 Humanity dots
        const int b1 = std::min(5, hbase);
        const int s1 = std::max(0, std::min(5, hcur) - b1);
        const int b2 = std::max(0, hbase - 5);
        const int s2 = std::max(0, (hcur - 5) - b2);
        draw_pips_staged(canvas, mf, "ms.up.hp1", mf.x(330.0f), hy - mf.dh(9.5f), 19.0f, b1, s1, 5, alpha, Z + 5);
        draw_pips_staged(canvas, mf, "ms.up.hp2", mf.x(438.0f), hy - mf.dh(9.5f), 19.0f, b2, s2, 5, alpha, Z + 5);

        char hv[24];
        if (hstg > 0) std::snprintf(hv, sizeof(hv), "%d \xE2\x86\x92 %d / 10", hbase, hcur);
        else std::snprintf(hv, sizeof(hv), "%d / 10", hbase);
        canvas.text("ms.up.hv", hv, mf.x(564.0f), hy, mul_alpha(hstg > 0 ? 0xF5D98EFFu : kReadableMuted, alpha),
                    mf.font(18.0f), font_text_.c_str(), 700, 0, 0, 1, Z + 5);

        if (hstg > 0) {
            const bool mhov = (hovered_id_ == "ms.up.mh");
            draw_step_button(canvas, mf, "ms.up.mh", false, mf.x(1110.0f), hy, 24.0f, mul_alpha(mhov ? 0x3A1A1EE0u : 0x160C0ED8u, alpha),
                             mul_alpha(mhov ? theme::kGilt : theme::kGiltCaption, alpha), mul_alpha(theme::kBone, alpha),
                             mf.dh(3.0f), Z + 6);
            canvas.clickable("ms.up.mh", true);
        }
        if (hcan_add || (hsel && hcur < 10)) {
            const bool phov = (hovered_id_ == "ms.up.ph");
            const float pa = hcan_add ? alpha : alpha * 0.35f;
            draw_step_button(canvas, mf, "ms.up.ph", true, mf.x(1140.0f), hy, 24.0f,
                             mul_alpha(phov && hcan_add ? 0xC9A35C55u : (hcan_add ? 0x261B0ED8u : 0x100B0CB0u), pa),
                             mul_alpha(phov && hcan_add ? 0xF5D98EFFu : theme::kGilt, pa),
                             mul_alpha(hcan_add ? 0xF5ECDCFFu : kReadableMuted, pa), mf.dh(3.0f), Z + 6);
            canvas.clickable("ms.up.ph", hcan_add);
        }
        char hcbuf[24];
        if (hcur >= 10) std::snprintf(hcbuf, sizeof(hcbuf), "MAX");
        else std::snprintf(hcbuf, sizeof(hcbuf), "%d XP", hcost);
        canvas.text("ms.up.hc", hcbuf, mf.x(1240.0f), hy,
                    mul_alpha(hcan_add ? theme::kGilt : mul_alpha(kReadableMuted, 0.65f), alpha),
                    mf.font(15.0f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);
    }

    // Staged summary / quick help note at bottom of left pane (ref y 820..908)
    const float note_y = mf.y(832.0f) + y_off;
    canvas.line("ms.up.hr4", mf.x(152.0f), note_y - mf.dh(14.0f), mf.x(1248.0f), note_y - mf.dh(14.0f),
                mul_alpha(0xC9A35C24u, alpha), 1, Z + 3);
    std::string summary;
    if (spent_xp > 0) {
        summary = "Staged: ";
        bool first = true;
        auto add_s = [&](const char* nm, int d) {
            if (d <= 0) return;
            if (!first) summary += ", ";
            first = false;
            summary += nm;
            summary += " +";
            summary += std::to_string(d);
        };
        for (int i = 0; i < kNumAttributes; ++i) add_s(kAttributeDefs[i].display_name, staged_attr_[i]);
        for (int i = 0; i < kNumAbilities; ++i) add_s(kAbilityDefs[i].display_name, staged_abl_[i]);
        for (int i = 0; i < kNumDisciplines; ++i) add_s(kDisciplineDefs[i].display_name, staged_disc_[i]);
        add_s("Humanity", staged_humanity_);
    } else {
        summary = "Select any trait and press + or E to stage upgrades. Changes are permanent once applied.";
    }
    const ClipRect sclip{true, mf.x(152.0f), note_y, mf.dw(1096.0f), mf.dh(76.0f)};
    canvas.text("ms.up.sum", summary.c_str(), mf.x(156.0f), note_y + mf.dh(8.0f),
                mul_alpha(spent_xp > 0 ? 0xEED084FFu : kReadableMuted, alpha * 0.92f),
                mf.font(18.5f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, 0, 0, Z + 5,
                mf.dw(1088.0f), 1.22f, false, sclip);

    // 2. Vertical Divider (ref x = 1272)
    canvas.line("ms.up.vd", mf.x(1272.0f), mf.y(176.0f) + y_off, mf.x(1272.0f), mf.y(912.0f) + y_off,
                mul_alpha(theme::kGiltFaint, alpha), 1, Z + 2);

    // 3. Right Column (ref x 1296..1764, center 1530): XP Pool, Inspector, Live Feats, Apply/Reset
    const float rcx = mf.x(1530.0f);
    char xp_buf[32];
    std::snprintf(xp_buf, sizeof(xp_buf), "%d", rem_xp);
    canvas.text("ms.up.xp", xp_buf, rcx, mf.y(206.0f) + y_off,
                mul_alpha(rem_xp > 0 ? theme::kGilt : kReadableMuted, alpha),
                mf.font(46.0f), font_text_.c_str(), 700, 0, 1, 1, Z + 5);
    canvas.text("ms.up.xpl", "EXPERIENCE TO SPEND", rcx, mf.y(246.0f) + y_off,
                mul_alpha(theme::kGiltCaption, alpha * 0.90f), mf.font(12.5f),
                font_display_.c_str(), 700, 0, 1, 1, Z + 5);
    if (spent_xp > 0) {
        char st_buf[48];
        std::snprintf(st_buf, sizeof(st_buf), "-%d XP STAGED  (OF %d)", spent_xp, snap_.xp);
        canvas.text("ms.up.xps", st_buf, rcx, mf.y(268.0f) + y_off,
                    mul_alpha(0xF5D98EFFu, alpha), mf.font(13.0f), font_text_.c_str(), 700, 0, 1, 1, Z + 5);
    }

    canvas.needle_rule("ms.up.rr1", rcx, mf.y(290.0f) + y_off, mf.dw(140.0f), mf.dw(210.0f),
                       alpha, theme::kGilt, Z + 4);

    // Selected Trait Inspector (ref y 306..464)
    const char* insp_name = "Strength";
    const char* insp_key  = "strength";
    if (upg_hover_kind_ == 0) {
        const int i = std::clamp(upg_hover_idx_, 0, kNumAttributes - 1);
        insp_name = kAttributeDefs[i].display_name;
        insp_key  = kAttributeDefs[i].internal_name;
    } else if (upg_hover_kind_ == 1) {
        const int i = std::clamp(upg_hover_idx_, 0, kNumAbilities - 1);
        insp_name = kAbilityDefs[i].display_name;
        insp_key  = kAbilityDefs[i].internal_name;
    } else if (upg_hover_kind_ == 2) {
        const int i = std::clamp(upg_hover_idx_, 0, kNumDisciplines - 1);
        insp_name = kDisciplineDefs[i].display_name;
        insp_key  = kDisciplineDefs[i].internal_name;
    } else {
        insp_name = "Humanity";
        insp_key  = "humanity";
    }
    const int ibase = stat_base_value(upg_hover_kind_, upg_hover_idx_);
    const int istg  = stat_staged_value(upg_hover_kind_, upg_hover_idx_);
    const int icur  = ibase + istg;
    const int imax  = stat_max_value(upg_hover_kind_, upg_hover_idx_);
    const int icost = (icur < imax) ? stat_upgrade_cost(upg_hover_kind_, icur) : 0;

    canvas.text("ms.up.it", insp_name, mf.x(1296.0f), mf.y(322.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(22.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);
    char irank[48];
    if (imax == 0) std::snprintf(irank, sizeof(irank), "CLAN LOCKED");
    else if (icur >= imax) std::snprintf(irank, sizeof(irank), "MAXED (%d/%d)", icur, imax);
    else if (istg > 0) std::snprintf(irank, sizeof(irank), "%d\xE2\x86\x92%d  \xC2\xB7  NEXT %d XP", ibase, icur, icost);
    else std::snprintf(irank, sizeof(irank), "NEXT RANK: %d XP", icost);
    canvas.text("ms.up.ic", irank, mf.x(1764.0f), mf.y(322.0f) + y_off,
                mul_alpha((imax > 0 && icur < imax && rem_xp >= icost) ? theme::kGilt : theme::kGiltCaption, alpha),
                mf.font(14.5f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);

    std::string help = catalog_.stat_help_text(insp_key);
    if (help.empty() && upg_hover_kind_ == 3) {
        help = "Measures your remaining connection to mortal conscience. Higher Humanity helps resist the Beast and Frenzy.";
    }
    const ClipRect iclip{true, mf.x(1296.0f), mf.y(344.0f) + y_off, mf.dw(468.0f), mf.dh(116.0f)};
    canvas.text("ms.up.id", help.c_str(), mf.x(1296.0f), mf.y(346.0f) + y_off,
                mul_alpha(theme::kToastDetail, alpha), mf.font(18.5f), font_detail_.c_str(),
                400, 0, 0, 0, Z + 5, mf.dw(468.0f), 1.18f, false, iclip);

    // Live 14-Feat Preview (ref y 472..810)
    canvas.line("ms.up.fhr", mf.x(1296.0f), mf.y(470.0f) + y_off, mf.x(1764.0f), mf.y(470.0f) + y_off,
                mul_alpha(0xC9A35C34u, alpha), 1, Z + 3);
    canvas.text("ms.up.fth", "FEATS PREVIEW", mf.x(1296.0f), mf.y(494.0f) + y_off,
                mul_alpha(theme::kBone, alpha), mf.font(18.0f), font_display_.c_str(), 700, 0, 0, 1, Z + 5);

    const auto& A0 = snap_.attributes;
    const auto& B0 = snap_.abilities;
    int A1[kNumAttributes], B1[kNumAbilities];
    for (int i = 0; i < kNumAttributes; ++i) A1[i] = A0[i] + staged_attr_[i];
    for (int i = 0; i < kNumAbilities; ++i)  B1[i] = B0[i] + staged_abl_[i];
    const int fort0 = snap_.disciplines[5];
    const int fort1 = fort0 + staged_disc_[5];

    struct FeatDiff { const char* name; int v0; int v1; };
    const FeatDiff feats[14] = {
        {"Unarmed",     A0[0] + B0[0],                      A1[0] + B1[0]},
        {"Melee",       A0[0] + B0[5],                      A1[0] + B1[5]},
        {"Ranged",      A0[6] + B0[4],                      A1[6] + B1[4]},
        {"Defense",     A0[8] + B0[1],                      A1[8] + B1[1]},
        {"Soak",        A0[2] + snap_.armor_rating + fort0, A1[2] + snap_.armor_rating + fort1},
        {"Lockpicking", A0[1] + B0[6],                      A1[1] + B1[6]},
        {"Sneaking",    A0[1] + B0[7],                      A1[1] + B1[7]},
        {"Hacking",     A0[8] + B0[8],                      A1[8] + B1[8]},
        {"Inspection",  A0[6] + B0[10],                     A1[6] + B1[10]},
        {"Research",    A0[7] + B0[11],                     A1[7] + B1[11]},
        {"Persuasion",  A0[3] + B0[11],                     A1[3] + B1[11]},
        {"Seduction",   A0[5] + B0[3],                      A1[5] + B1[3]},
        {"Intimidate",  A0[7] + B0[2],                      A1[7] + B1[2]},
        {"Haggle",      A0[4] + B0[9],                      A1[4] + B1[9]},
    };
    for (int i = 0; i < 14; ++i) {
        const int col = i / 7;
        const int row = i % 7;
        const float nx = mf.x(col == 0 ? 1296.0f : 1542.0f);
        const float vx = mf.x(col == 0 ? 1516.0f : 1764.0f);
        const float fy = mf.y(530.0f + static_cast<float>(row) * 38.0f) + y_off;
        const bool boosted = (feats[i].v1 > feats[i].v0);
        char id[24];
        std::snprintf(id, sizeof(id), "ms.up.fn%d", i);
        canvas.text(id, feats[i].name, nx, fy, mul_alpha(boosted ? theme::kBone : kReadableMuted, alpha),
                    mf.font(18.5f), font_detail_.c_str(), 400, 0, 0, 1, Z + 5);
        char vb[24];
        if (boosted) std::snprintf(vb, sizeof(vb), "%d \xE2\x86\x92 %d", feats[i].v0, feats[i].v1);
        else std::snprintf(vb, sizeof(vb), "%d", feats[i].v0);
        std::snprintf(id, sizeof(id), "ms.up.fv%d", i);
        canvas.text(id, vb, vx, fy, mul_alpha(boosted ? 0xF5D98EFFu : theme::kBone, alpha),
                    mf.font(17.5f), font_text_.c_str(), 700, 0, 2, 1, Z + 5);
    }

    // Apply & Reset Action Buttons (ref y 834..890)
    const bool has_staged = (spent_xp > 0);
    const float by = mf.y(836.0f) + y_off;
    const float bh = mf.dh(52.0f);
    {
        const bool hov = (hovered_id_ == "ms.up.apply");
        const float ba = has_staged ? alpha : alpha * 0.36f;
        const auto& uv = has_staged ? (hov ? chrome::k_btn_hover : chrome::k_btn_primary) : chrome::k_btn_normal;
        draw_chrome(canvas, "ms.up.apply", uv, mf.x(1296.0f), by, mf.dw(288.0f), bh,
                    mul_alpha(0xFFFFFFFFu, ba), Z + 6);
        canvas.clickable("ms.up.apply", has_staged);
        canvas.text("ms.up.aplt", "APPLY UPGRADES", mf.x(1440.0f), by + bh * 0.5f,
                    mul_alpha(has_staged ? theme::kBone : kReadableMuted, ba),
                    mf.font(15.5f), font_display_.c_str(), 700, 0, 1, 1, Z + 8);
    }
    {
        const bool hov = (hovered_id_ == "ms.up.reset");
        const float ba = has_staged ? alpha : alpha * 0.36f;
        const auto& uv = (has_staged && hov) ? chrome::k_btn_hover : chrome::k_btn_normal;
        draw_chrome(canvas, "ms.up.reset", uv, mf.x(1600.0f), by, mf.dw(164.0f), bh,
                    mul_alpha(0xFFFFFFFFu, ba), Z + 6);
        canvas.clickable("ms.up.reset", has_staged);
        canvas.text("ms.up.rstt", "RESET", mf.x(1682.0f), by + bh * 0.5f,
                    mul_alpha(has_staged ? theme::kBone : kReadableMuted, ba),
                    mf.font(15.5f), font_display_.c_str(), 700, 0, 1, 1, Z + 8);
    }
}

// ---------------------------------------------------------------------------
// Modals (Drop Confirmation & Full-Page Inspect/Reader with 2x Icon Fallback)
// ---------------------------------------------------------------------------

void MenuSuite::draw_modal(UiCanvas& canvas, float alpha) {
    const MenuFrame mf(canvas.viewport());
    const int Z = theme::kZMenuBase + 200;
    const char* caps = font_caps_.c_str();
    const char* text = font_text_.c_str();

    canvas.box("ms.mod.dim", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x040203CCu, alpha), 0, Z);
    canvas.clickable("ms.mod.dim", true);

    // Key prompts centred as a group on x = 960 (reference px).
    struct Prompt { const char* prefix; const char* hit; const char* key; const char* label; };
    auto centred_prompts = [&](const Prompt* ps, int n, float cy) {
        float total = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float kw = std::max(26.0f, text_w_ref(canvas, mf, ps[i].key, mf.font(14.0f), text, 700) + 14.0f);
            total += kw + 9.0f + text_w_ref(canvas, mf, ps[i].label, mf.font(18.0f), text, 400) + (i + 1 < n ? 30.0f : 0.0f);
        }
        float x = 960.0f - total * 0.5f;
        for (int i = 0; i < n; ++i) {
            x = draw_key_prompt(canvas, mf, ps[i].prefix, ps[i].hit, ps[i].key, ps[i].label, x, cy, alpha,
                                true, hovered_id_ == ps[i].hit, text, Z + 12);
        }
    };

    if (modal_ == ModalKind::Inspect) {
        const ItemCatalogMeta& meta = catalog_.item_meta(modal_item_cls_);
        const float x0 = 400.0f, y0 = 130.0f, w = 1120.0f, h = 820.0f;
        draw_panel_frame(canvas, mf, "ms.mod.bg", mf.x(x0), mf.y(y0), mf.dw(w), mf.dh(h), alpha, Z + 8, 72.0f);
        canvas.clickable("ms.mod.bg", true);
        const std::string title = upper_copy(meta.display_name);
        canvas.text("ms.mod.tt", title.c_str(), mf.x(960.0f), mf.y(y0 + 50.0f),
                    mul_alpha(theme::kBone, alpha), mf.font(28.0f), caps, 700, 0, 1, 1, Z + 12);
        canvas.needle_rule("ms.mod.rl", mf.x(960.0f), mf.y(y0 + 82.0f), mf.dw(260.0f), mf.dw(380.0f),
                           alpha, theme::kGilt, Z + 11);

        // The item on a soft glow (its 3D model when there is one; the picture otherwise). Documents skip
        // it and give the page to their text.
        if (!meta.is_readable) {
            draw_chrome(canvas, "ms.mod.bl", chrome::k_backlight,
                        mf.x(710.0f), mf.y(y0 + 104.0f), mf.dw(500.0f), mf.dh(410.0f),
                        mul_alpha(0xFFFFFFFFu, alpha), Z + 9);
            if (!scene_active_) {
                if (const ItemAtlasEntry* atl = find_item_atlas_uv(meta.classname.c_str())) {
                    const uint32_t mod_tint = (find_weapon_meta(meta.classname.c_str()) != nullptr) ? 0xE6C47AFFu : 0xF0E4CCFFu;
                    draw_item_picture(canvas, mf, "ms.mod.ic", *atl, mf.x(960.0f), mf.y(y0 + 310.0f), 380.0f, 190.0f,
                                      mul_alpha(mod_tint, alpha), Z + 10);
                } else {
                    draw_chrome(canvas, "ms.mod.ic", category_icon_uv(meta.category),
                                mf.x(896.0f), mf.y(y0 + 246.0f), mf.dw(128.0f), mf.dh(128.0f),
                                mul_alpha(0xFFFFFFFFu, alpha * 0.88f), Z + 10);
                }
            }
            if (!meta.effect_summary.empty() && meta.effect_summary != "\xE2\x80\x94") {
                std::string meta_sub = meta.type_label + "   \xC2\xB7   " + meta.effect_summary;
                if (meta.worth > 0) meta_sub += "   \xC2\xB7   " + format_money(meta.worth);
                canvas.text("ms.mod.sb", meta_sub.c_str(), mf.x(960.0f), mf.y(y0 + 538.0f),
                            mul_alpha(theme::kGiltCaption, alpha * 0.9f), mf.font(19.0f),
                            text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 11);
            }
            canvas.box("ms.mod.hr", mf.x(x0 + 64.0f), mf.y(y0 + 566.0f), mf.dw(w - 128.0f), mf.dh(1.0f),
                       mul_alpha(0xC9A35C30u, alpha), 0, Z + 10);
        }

        const float desc_top = meta.is_readable ? (y0 + 112.0f) : (y0 + 590.0f);
        const float desc_h   = meta.is_readable ? 610.0f : 150.0f;
        const ClipRect mclip{true, mf.x(x0 + 76.0f), mf.y(desc_top), mf.dw(w - 152.0f), mf.dh(desc_h)};
        canvas.text("ms.mod.tx", meta.description.c_str(), mf.x(x0 + 80.0f), mf.y(desc_top),
                    mul_alpha(theme::kToastDetail, alpha), mf.font(21.0f), text,
                    400, 0, 0, 0, Z + 11, mf.dw(w - 160.0f), 1.22f, false, mclip);

        const Prompt ps[1] = {{"ms.mod.k1", "ms.mod.cl", "Esc", "Close"}};
        centred_prompts(ps, 1, mf.y(y0 + h - 40.0f));
    }
}

} // namespace giltui
