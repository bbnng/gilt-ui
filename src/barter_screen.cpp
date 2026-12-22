#include "barter_screen.h"
#include "item_atlas.h"
#include "menu_chrome.h"
#include "ui_kit.h"
#include "weapon_icons.h"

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

constexpr const char* kBarterBlockedKeys[] = {
    "w", "a", "s", "d", "q", "e", "r", "f", "i", "c", "l", "j", "k", "m",
    "SPACE", "ENTER", "KP_ENTER", "TAB", "ESCAPE",
    "UPARROW", "DOWNARROW", "LEFTARROW", "RIGHTARROW", "PGUP", "PGDN", "/"
};

constexpr const char* kHoverQuickLootKeys[] = {
    "q", "r", "MWHEELUP", "MWHEELDOWN"
};

constexpr int kBarterVisibleRows = 15;
constexpr int kQuickLootVisibleRows = 7;
constexpr float kEmptiedMashSeconds = 0.8f;  // E pressed again this soon on a container just emptied is ignored
constexpr float kBarterSpinDegPerSec = 7.0f;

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

std::string format_money(int dollars) {
    const bool neg = dollars < 0;
    const int abs_v = neg ? -dollars : dollars;
    char raw[32];
    std::snprintf(raw, sizeof(raw), "%d", abs_v);
    std::string s(raw);
    std::string out = neg ? "-$" : "$";
    const int rem = static_cast<int>(s.size()) % 3;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i > 0 && static_cast<int>(i) % 3 == rem) out.push_back(',');
        out.push_back(s[i]);
    }
    return out;
}

const chrome::AtlasUv& cat_icon_uv(ItemCategory cat) {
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

const char* cat_title(ItemCategory cat, bool selling, bool is_loot) {
    switch (cat) {
        case ItemCategory::All:
            if (is_loot) return selling ? "YOUR ITEMS" : "CONTAINER CONTENTS";
            return selling ? "YOUR ITEMS" : "MERCHANT STOCK";
        case ItemCategory::Melee:    return "MELEE";
        case ItemCategory::Firearms: return "FIREARMS & AMMO";
        case ItemCategory::Armor:    return "ARMOR";
        case ItemCategory::Blood:    return "BLOOD";
        case ItemCategory::Occult:   return "OCCULT";
        case ItemCategory::Papers:   return "MISCELLANEOUS";
        case ItemCategory::Keys:     return "KEYS";
        default:                     return is_loot ? "CONTAINER" : "BARTER";
    }
}

void draw_item_pic(UiCanvas& canvas, const MenuFrame& mf, const char* id, const ItemAtlasEntry& atl,
                   float cx, float cy, float box_w, float box_h, uint32_t tint, int z,
                   const ClipRect& clip = {}) {
    const float cw = static_cast<float>(std::max(1, atl.content_w));
    const float ch = static_cast<float>(std::max(1, atl.content_h));
    const float s = std::min(box_w / cw, box_h / ch);
    const float w = cw * s, h = ch * s;
    canvas.sprite(id, kItemAtlasPath, cx - mf.dw(w * 0.5f), cy - mf.dh(h * 0.5f), mf.dw(w), mf.dh(h),
                  tint, z, 0.0f, false, atl.cu0, atl.cv0, atl.cu1, atl.cv1, clip);
}

std::string prettify_merchant_name(const char* raw, bool is_loot) {
    if (!raw || !raw[0]) return is_loot ? "Container" : "Merchant";
    std::string s(raw);
    if (!is_loot) {
        std::string low = lower_copy(s);
        if (low == "trip") return "Trip's Pawnshop";
        if (low == "fat larry" || low == "fat_larry" || low == "larry") return "Fat Larry";
        if (low == "mercurio") return "Mercurio";
        if (low == "vandal") return "Vandal";
        if (low == "flynn") return "Flynn";
        if (low == "tseng") return "Tseng's Herbal";
        if (low == "lu fang" || low == "lu_fang") return "Lu Fang";
        if (low == "white cloud" || low == "ox") return "White Cloud";
        if (low == "hunterv") return "Armory";
    }
    for (char& c : s) {
        if (c == '_') c = ' ';
    }
    return s;
}

} // namespace

void BarterScreen::init(const BLSE_HostAPI* host, MenuCatalog* catalog, ActionFn run_action) {
    host_ = host;
    catalog_ = catalog;
    run_action_ = std::move(run_action);
}

void BarterScreen::set_fonts(const char* display_face, const char* detail_face,
                             const char* text_face, const char* caps_face) {
    if (display_face && display_face[0]) font_display_ = display_face;
    if (detail_face && detail_face[0]) font_detail_ = detail_face;
    font_text_ = (text_face && text_face[0]) ? text_face : font_detail_;
    font_caps_ = (caps_face && caps_face[0]) ? caps_face : font_display_;
    font_detail_ = font_text_;
    cols_valid_ = false;
}

void BarterScreen::sync_blur(bool want_blur) {
    if (preview_mode_ || !host_ || !BLSE_HOST_HAS(host_, screen_effect) || !host_->screen_effect) {
        return;
    }
    if (!want_blur || blur_strength_ <= 0.001f) {
        if (blur_active_) {
            host_->screen_effect(host_->context, "giltui_barter_blur", nullptr, 0.0f, 0.0f, 0.0f, 0, 0, 0);
            blur_active_ = false;
        }
        return;
    }
    if (BLSE_HOST_HAS(host_, fx_available) && host_->fx_available) {
        char why[128] = {};
        size_t sz = 0;
        if (!host_->fx_available(host_->context, BLSE_FX_OVERLAY, why, sizeof(why), &sz)) return;
    }
    const float blur_rad = 0.0005f + blur_strength_ * 0.0065f;
    const float blur_alpha = clampf(0.42f + blur_strength_ * 0.54f, 0.0f, 0.96f);
    if (host_->screen_effect(host_->context, "giltui_barter_blur", "giltui/menu_blur",
                             blur_alpha, blur_rad, 0.0f, 0xA8A8A8u, BLSE_FX_FRAME_FULL, 50)) {
        blur_active_ = true;
    }
}

void BarterScreen::set_blur_strength(float strength) {
    blur_strength_ = clampf(strength, 0.0f, 1.0f);
    if (session_acquired_) {
        sync_blur(is_fullscreen_mode());
    }
}

void BarterScreen::set_player_name(const std::string& name) {
    if (!name.empty()) player_name_ = name;
}

void BarterScreen::play_sound(const char* wav) const {
    if (preview_mode_ || !host_ || !wav || !wav[0]) return;
    if (BLSE_HOST_HAS(host_, play_ui_sound) && host_->play_ui_sound) {
        host_->play_ui_sound(host_->context, wav, 0.55f, 100);
    }
}

void BarterScreen::sync_hover_key_blocks(bool block) {
    if (preview_mode_ || !host_ || !BLSE_HOST_HAS(host_, block_key) || !host_->block_key) {
        hover_keys_blocked_ = false;
        return;
    }
    if (hover_keys_blocked_ == block) return;
    hover_keys_blocked_ = block;
    for (const char* k : kHoverQuickLootKeys) {
        host_->block_key(host_->context, k, block ? 1 : 0);
    }
}

void BarterScreen::acquire_session(bool with_blur) {
    if (preview_mode_ || !host_) return;
    sync_hover_key_blocks(false);
    if (!session_acquired_) {
        session_acquired_ = true;
        if (BLSE_HOST_HAS(host_, hud_cursor) && host_->hud_cursor) {
            host_->hud_cursor(host_->context, 1);
        }
        if (BLSE_HOST_HAS(host_, menu_block) && host_->menu_block) {
            host_->menu_block(host_->context, "game_menu", 1);
        }
        if (BLSE_HOST_HAS(host_, block_key) && host_->block_key) {
            for (const char* k : kBarterBlockedKeys) {
                host_->block_key(host_->context, k, 1);
            }
        }
        if (BLSE_HOST_HAS(host_, menu_block_key) && host_->menu_block_key) {
            host_->menu_block_key(host_->context, "ESCAPE", 1);
        }
    }
    sync_blur(with_blur);
}

void BarterScreen::release_session() {
    clear_3d_scene();
    sync_hover_key_blocks(false);
    if (!host_) {
        session_acquired_ = false;
        blur_active_ = false;
        return;
    }
    sync_blur(false);
    if (!session_acquired_) return;
    session_acquired_ = false;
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
        for (const char* k : kBarterBlockedKeys) {
            host_->block_key(host_->context, k, 0);
        }
    }
    if (BLSE_HOST_HAS(host_, menu_block_key) && host_->menu_block_key) {
        host_->menu_block_key(host_->context, "ESCAPE", 0);
    }
}

int BarterScreen::visible_row_limit() const {
    if (is_quickloot()) return kQuickLootVisibleRows;
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    layout_inv_list_bounds(layout_, x0, y0, x1, y1);
    const float switcher_y = y1 - 90.0f;
    return std::clamp(static_cast<int>((switcher_y - 24.0f - 266.0f) / 38.0f), 5, 20);
}

namespace {
bool barter_state_equals(const BLSE_BarterState& a, const BLSE_BarterState& b) {
    if (a.active != b.active || a.mode != b.mode || a.target_entity != b.target_entity ||
        a.player_money != b.player_money || a.merchant_count != b.merchant_count ||
        a.player_count != b.player_count) {
        return false;
    }
    if (std::strcmp(a.merchant_name, b.merchant_name) != 0) return false;
    const int mc = std::clamp(a.merchant_count, 0, BLSE_BARTER_MAX_ITEMS);
    for (int i = 0; i < mc; ++i) {
        const auto& x = a.merchant_items[i];
        const auto& y = b.merchant_items[i];
        if (x.entity_index != y.entity_index || x.price != y.price || x.count != y.count ||
            x.max_count != y.max_count || x.ammo_have != y.ammo_have || x.flags != y.flags ||
            std::strcmp(x.classname, y.classname) != 0 || std::strcmp(x.name, y.name) != 0) {
            return false;
        }
    }
    const int pc = std::clamp(a.player_count, 0, BLSE_BARTER_MAX_ITEMS);
    for (int i = 0; i < pc; ++i) {
        const auto& x = a.player_items[i];
        const auto& y = b.player_items[i];
        if (x.entity_index != y.entity_index || x.price != y.price || x.count != y.count ||
            x.max_count != y.max_count || x.ammo_have != y.ammo_have || x.flags != y.flags ||
            std::strcmp(x.classname, y.classname) != 0 || std::strcmp(x.name, y.name) != 0) {
            return false;
        }
    }
    return true;
}
} // namespace

void BarterScreen::sync_state(const BLSE_BarterState& st) {
    // Only display hover preview when container items are actually replicated (otherwise let
    // the normal interact prompt show cleanly until the player presses E to open QuickLoot).
    int incoming_mode = st.active ? st.mode : BLSE_BARTER_MODE_NONE;
    if (incoming_mode == BLSE_BARTER_MODE_NONE && st.active) {
        incoming_mode = BLSE_BARTER_MODE_SHOP;
    }
    if (incoming_mode == BLSE_BARTER_MODE_HOVER_LOOT && st.merchant_count <= 0) {
        incoming_mode = BLSE_BARTER_MODE_NONE;
    }

    const bool was_active = active_;
    const int prev_mode = mode_;
    const int prev_target = target_entity_;

    if (incoming_mode == BLSE_BARTER_MODE_NONE) {
        if (was_active && quick_take_hold_timer_ > 0.0f && !loot_search_expanded_ && !rows_.empty()) {
            // Bridge the 1-3 frame gap after VBarterUI::Hide while hover loot & HideHud settle:
            // keep the remaining items visible with zero blank frame.
            if (session_acquired_) release_session();
            mode_ = BLSE_BARTER_MODE_HOVER_LOOT;
            auto_close_armed_ = false;
            auto_close_timer_ = 0.0f;
            open_anim_ = 1.0f;
            sync_hover_key_blocks(true);
            return;
        }
        state_ = st;
        if (was_active) {
            active_ = false;
            mode_ = BLSE_BARTER_MODE_NONE;
            target_entity_ = 0;
            loot_search_expanded_ = false;
            loot_had_items_ = false;
            take_all_active_ = false;
            auto_close_armed_ = false;
            quick_take_hold_timer_ = 0.0f;
            quick_take_hold_target_ = 0;
            quick_take_pending_ = false;
            quick_take_initial_units_ = 0;
            search_.clear();
            search_focused_ = false;
            search_dirty_override_ = true;
            release_session();
        }
        return;
    }

    const bool mode_changed = (!was_active || prev_mode != incoming_mode);
    const bool target_changed = (prev_target != st.target_entity && st.target_entity != 0);
    const bool state_unchanged = !mode_changed && !target_changed && !preview_mode_ && barter_state_equals(state_, st);
    if (state_unchanged) {
        if (mode_ == BLSE_BARTER_MODE_HOVER_LOOT) {
            last_hover_target_ = target_entity_;
            last_hover_time_ = clock_;
        }
        return;
    }

    state_ = st;
    if (catalog_) catalog_->ensure_loaded();
    active_ = true;
    mode_ = incoming_mode;
    target_entity_ = st.target_entity;
    preview_mode_ = false;

    if (target_changed && target_entity_ != quick_take_hold_target_) {
        quick_take_hold_timer_ = 0.0f;
        quick_take_hold_target_ = 0;
    }

    if (mode_ == BLSE_BARTER_MODE_HOVER_LOOT) {
        if (session_acquired_) release_session();
        sync_hover_key_blocks(true);
        last_hover_target_ = target_entity_;
        last_hover_time_ = clock_;
        loot_search_expanded_ = false;
        selling_ = false;
        category_ = ItemCategory::All;
        search_.clear();
        const bool returning_from_same_loot = (prev_mode == BLSE_BARTER_MODE_LOOT && prev_target == target_entity_);
        const bool holding_same_target = (quick_take_hold_timer_ > 0.0f && target_entity_ == quick_take_hold_target_);
        if ((mode_changed || target_changed) && !returning_from_same_loot && !holding_same_target) {
            selected_ = 0;
            scroll_ = 0;
            open_anim_ = 0.0f;
            feedback_msg_.clear();
            feedback_timer_ = 0.0f;
        } else if (returning_from_same_loot || holding_same_target) {
            open_anim_ = 1.0f; // seamless zero-blink return after Quick-Take E
        }
        rebuild_rows();
        if (rows_.empty()) {
            active_ = false;
            mode_ = BLSE_BARTER_MODE_NONE;
            target_entity_ = 0;
            quick_take_hold_timer_ = 0.0f;
            quick_take_hold_target_ = 0;
            sync_hover_key_blocks(false);
        }
        return;
    }

    // Modal modes: BLSE_BARTER_MODE_SHOP or BLSE_BARTER_MODE_LOOT
    if (mode_changed) {
        selling_ = false;
        category_ = ItemCategory::All;
        sort_col_ = SortColumn::Name;
        sort_asc_ = true;
        loot_search_expanded_ = false;
        loot_had_items_ = (st.merchant_count > 0);
        take_all_active_ = false;
        take_all_cooldown_ = 0.0f;
        auto_close_armed_ = false;
        auto_close_timer_ = 0.0f;
        quick_take_pending_ = false;
        quick_take_initial_units_ = 0;
        const bool from_same_hover =
            (prev_mode == BLSE_BARTER_MODE_HOVER_LOOT && prev_target == target_entity_) ||
            (quick_take_hold_timer_ > 0.0f && target_entity_ == quick_take_hold_target_) ||
            (target_entity_ != 0 && target_entity_ == last_hover_target_ && (clock_ - last_hover_time_) < 1.2f);
        if (from_same_hover) {
            open_anim_ = 1.0f; // seamless zero-blink transition from Hover QuickLoot
        } else {
            selected_ = 0;
            scroll_ = 0;
            open_anim_ = 0.0f;
        }
        search_.clear();
        search_focused_ = false;
        search_dirty_override_ = true;
        feedback_msg_.clear();
        feedback_timer_ = 0.0f;

        // Honor any pending action triggered from Hover QuickLoot (e.g. R Take All, Q Search, E Quick Take)
        PendingHoverOp pend = PendingHoverOp::None;
        int pend_ent = -1;
        std::string pend_cls;
        bool pend_ammo = false;
        if (mode_ == BLSE_BARTER_MODE_LOOT && pending_hover_op_ != PendingHoverOp::None &&
            pending_hover_ttl_ > 0.0f &&
            (pending_hover_target_ == 0 || pending_hover_target_ == target_entity_)) {
            pend = pending_hover_op_;
            pend_ent = pending_hover_entity_;
            pend_cls = pending_hover_cls_;
            pend_ammo = pending_hover_is_ammo_;
        }
        pending_hover_op_ = PendingHoverOp::None;
        pending_hover_ttl_ = 0.0f;
        pending_hover_cls_.clear();

        // Guard against race frames where E opened a hovered QuickLoot container before on_key_down("e")
        // recorded PendingHoverOp::TakeSelected (or during a rapid double-tap across auto_close_armed_):
        // never hand over mouse cursor control unless the player explicitly pressed Q (OpenSearch).
        bool from_recent_hover = false;
        if (mode_ == BLSE_BARTER_MODE_LOOT && pend == PendingHoverOp::None) {
            from_recent_hover =
                (prev_mode == BLSE_BARTER_MODE_HOVER_LOOT && prev_target == target_entity_) ||
                (quick_take_hold_timer_ > 0.0f && target_entity_ == quick_take_hold_target_) ||
                (target_entity_ != 0 && target_entity_ == last_hover_target_ && (clock_ - last_hover_time_) < 1.2f);
            if (from_recent_hover) {
                pend = PendingHoverOp::TakeSelected;
            }
        }

        // E still being mashed right after the last item went: close VBarterUI silently (no flash).
        // Once the presses stop for a moment, E opens the empty container like any other.
        if (mode_ == BLSE_BARTER_MODE_LOOT && st.merchant_count == 0 && pend != PendingHoverOp::OpenSearch) {
            const bool was_emptied =
                from_recent_hover ||
                pend == PendingHoverOp::TakeSelected ||
                pend == PendingHoverOp::TakeAll ||
                (target_entity_ != 0 && target_entity_ == last_emptied_target_ &&
                 (clock_ - last_emptied_time_) < kEmptiedMashSeconds);
            if (was_emptied) {
                last_emptied_target_ = target_entity_;
                last_emptied_time_ = clock_;
                active_ = false;
                mode_ = BLSE_BARTER_MODE_NONE;
                target_entity_ = 0;
                quick_take_hold_timer_ = 0.0f;
                quick_take_hold_target_ = 0;
                auto_close_armed_ = false;
                auto_close_timer_ = 0.0f;
                release_session();  // the hover keys were still blocked
                if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
                return;
            }
        }
        if (st.merchant_count > 0 && target_entity_ != 0 && target_entity_ == last_emptied_target_) {
            last_emptied_target_ = 0;
        }

        // Nothing to loot quickly: an empty container opens as the full menu, where items can be stored.
        if (pend == PendingHoverOp::OpenSearch ||
            (mode_ == BLSE_BARTER_MODE_LOOT && st.merchant_count == 0)) {
            loot_search_expanded_ = true;
        }
        // For silent background Quick-Take (E) or Take All (R) from Hover QuickLoot, do NOT acquire
        // cursor_mode (avoids a 2-frame cursor flicker / blink while returning straight to FPS movement).
        const bool silent_quick_op = (pend == PendingHoverOp::TakeSelected || pend == PendingHoverOp::TakeAll);
        if (!silent_quick_op) {
            acquire_session(is_fullscreen_mode());
            play_sound("interface/bubble_click_on.wav");
        }
        rebuild_rows();

        if (pend == PendingHoverOp::TakeAll) {
            begin_take_all();
        } else if (pend == PendingHoverOp::TakeSelected) {
            bool matched = false;
            if (!pend_cls.empty()) {
                for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
                    if (rows_[static_cast<size_t>(i)].classname == pend_cls &&
                        (((rows_[static_cast<size_t>(i)].flags & BLSE_BARTER_ITEM_AMMO) != 0) == pend_ammo)) {
                        selected_ = i;
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched && pend_ent >= 0) {
                for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
                    if (rows_[static_cast<size_t>(i)].entity_index == pend_ent) {
                        selected_ = i;
                        break;
                    }
                }
            }
            bool has_remaining = false;
            bool started_take = false;
            int initial_units = 0;
            const int mcnt = std::clamp(st.merchant_count, 0, BLSE_BARTER_MAX_ITEMS);
            for (int i = 0; i < mcnt; ++i) {
                initial_units += std::max(1, st.merchant_items[i].count);
            }
            if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
                const BarterRow& taken_row = rows_[static_cast<size_t>(selected_)];
                const bool can_trade = (taken_row.flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0;
                const bool stack_remains = (taken_row.count > 1);
                has_remaining = !can_trade || (rows_.size() > 1) || stack_remains;
                started_take = can_trade;
                execute_trade_selected();
            }
            // Hold QuickLoot seamlessly across VBarterUI::Hide + HideHud settle without hiding real items
            // by slot index (VTMB shifts m_hMyWeapons slot indices immediately after vbarter take).
            quick_take_hold_target_ = target_entity_;
            quick_take_hold_timer_ = has_remaining ? 0.50f : 0.0f;
            if (!has_remaining && target_entity_ != 0) {
                last_emptied_target_ = target_entity_;
                last_emptied_time_ = clock_;
            }
            // Wait for the server to confirm the item count actually dropped (up to 0.45s fallback in
            // split-process mode) before closing VBarterUI so barterend never cancels vbarter take.
            quick_take_pending_ = started_take;
            quick_take_initial_units_ = initial_units;
            auto_close_armed_ = true;
            auto_close_timer_ = started_take ? 0.45f : 0.08f;
        }
        return;
    }

    if (mode_ == BLSE_BARTER_MODE_LOOT && st.merchant_count > 0) {
        loot_had_items_ = true;
        if (target_entity_ != 0 && target_entity_ == last_emptied_target_) {
            last_emptied_target_ = 0;
        }
    }
    if (mode_ == BLSE_BARTER_MODE_LOOT && quick_take_pending_) {
        int cur_units = 0;
        const int mcnt = std::clamp(st.merchant_count, 0, BLSE_BARTER_MAX_ITEMS);
        for (int i = 0; i < mcnt; ++i) {
            cur_units += std::max(1, st.merchant_items[i].count);
        }
        if (cur_units < quick_take_initial_units_) {
            // Server confirmed the item was removed from the container: close VBarterUI right away.
            quick_take_pending_ = false;
            quick_take_hold_timer_ = (cur_units > 0) ? 0.45f : 0.0f;
            if (cur_units == 0 && target_entity_ != 0) {
                last_emptied_target_ = target_entity_;
                last_emptied_time_ = clock_;
            }
            if (auto_close_armed_ && auto_close_timer_ > 0.005f) {
                auto_close_timer_ = 0.005f;
            }
        }
    }
    rebuild_rows();

    // In compact QuickLoot, once the player takes the last item (either via E or Take All),
    // clear any quick-take hold and close the container smoothly so gameplay resumes immediately.
    if (mode_ == BLSE_BARTER_MODE_LOOT && !loot_search_expanded_ && loot_had_items_ &&
        st.merchant_count == 0) {
        take_all_active_ = false;
        quick_take_hold_timer_ = 0.0f;
        quick_take_hold_target_ = 0;
        if (target_entity_ != 0) {
            last_emptied_target_ = target_entity_;
            last_emptied_time_ = clock_;
        }
        if (!auto_close_armed_) {
            auto_close_armed_ = true;
            auto_close_timer_ = 0.06f;
        }
    }
}

void BarterScreen::force_close() {
    pending_hover_op_ = PendingHoverOp::None;
    pending_hover_ttl_ = 0.0f;
    pending_hover_cls_.clear();
    quick_take_hold_timer_ = 0.0f;
    quick_take_hold_target_ = 0;
    quick_take_pending_ = false;
    quick_take_initial_units_ = 0;
    if (!active_ && !session_acquired_ && !hover_keys_blocked_ && !blur_active_ && !scene_active_) return;
    active_ = false;
    mode_ = BLSE_BARTER_MODE_NONE;
    target_entity_ = 0;
    loot_search_expanded_ = false;
    loot_had_items_ = false;
    take_all_active_ = false;
    auto_close_armed_ = false;
    preview_mode_ = false;
    search_.clear();
    search_focused_ = false;
    search_dirty_override_ = true;
    release_session();
}

void BarterScreen::reset_for_level() {
    force_close();
    last_hover_target_ = 0;
    last_emptied_target_ = 0;
}

void BarterScreen::set_preview_state(const BLSE_BarterState& st, const std::string& player_name) {
    preview_mode_ = true;
    active_ = (st.active != 0);
    mode_ = st.active ? (st.mode != BLSE_BARTER_MODE_NONE ? st.mode : BLSE_BARTER_MODE_SHOP) : BLSE_BARTER_MODE_NONE;
    target_entity_ = st.target_entity;
    state_ = st;
    if (!player_name.empty()) player_name_ = player_name;
    open_anim_ = 1.0f;
    selling_ = false;
    loot_search_expanded_ = false;
    loot_had_items_ = (st.merchant_count > 0);
    take_all_active_ = false;
    auto_close_armed_ = false;
    category_ = ItemCategory::All;
    selected_ = 0;
    scroll_ = 0;
    search_.clear();
    search_focused_ = false;
    rebuild_rows();
}

void BarterScreen::set_selling(bool sell) {
    if (selling_ == sell) return;
    selling_ = sell;
    category_ = ItemCategory::All;
    selected_ = 0;
    scroll_ = 0;
    search_.clear();
    search_dirty_override_ = true;
    clear_3d_scene();
    rebuild_rows();
    play_sound("interface/highlight_sound.wav");
}

void BarterScreen::set_loot_search_expanded(bool expanded) {
    if (mode_ != BLSE_BARTER_MODE_LOOT) return;
    if (loot_search_expanded_ == expanded) return;
    loot_search_expanded_ = expanded;
    auto_close_armed_ = false;
    take_all_active_ = false;
    if (!expanded) {
        selling_ = false;
        category_ = ItemCategory::All;
        search_.clear();
        search_focused_ = false;
        clear_3d_scene();
    }
    selected_ = 0;
    scroll_ = 0;
    if (expanded && !session_acquired_) acquire_session(true);
    else if (session_acquired_) sync_blur(is_fullscreen_mode());
    rebuild_rows();
    play_sound("interface/highlight_sound.wav");
}

void BarterScreen::set_category(ItemCategory cat) {
    category_ = cat;
    selected_ = 0;
    scroll_ = 0;
    rebuild_rows();
}

void BarterScreen::set_search_query(const std::string& q) {
    search_ = q;
    selected_ = 0;
    scroll_ = 0;
    rebuild_rows();
}

void BarterScreen::set_one_melee_each(bool on) {
    if (one_melee_each_ == on) return;
    one_melee_each_ = on;
    if (active_) rebuild_rows();
}

bool BarterScreen::already_carried(const BLSE_BarterItem& item, const ItemCatalogMeta* meta) const {
    if (!one_melee_each_ || mode_ != BLSE_BARTER_MODE_SHOP || selling_ || !meta || meta->type_raw != "weapon_melee" ||
        (item.flags & BLSE_BARTER_ITEM_AMMO) != 0) return false;
    for (int i = 0; i < std::clamp(state_.player_count, 0, BLSE_BARTER_MAX_ITEMS); ++i) {
        if (_stricmp(state_.player_items[i].classname, item.classname) == 0) return true;
    }
    return false;
}

void BarterScreen::rebuild_rows() {
    std::string prev_cls;
    int prev_ent = -1;
    bool prev_ammo = false;
    if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
        prev_cls = rows_[static_cast<size_t>(selected_)].classname;
        prev_ent = rows_[static_cast<size_t>(selected_)].entity_index;
        prev_ammo = (rows_[static_cast<size_t>(selected_)].flags & BLSE_BARTER_ITEM_AMMO) != 0;
    }

    rows_.clear();
    std::memset(cat_counts_, 0, sizeof(cat_counts_));
    ++rows_version_;
    const bool quick = is_quickloot();
    const std::string q = quick ? std::string() : lower_copy(search_);
    const bool use_player = !quick && selling_;
    const int raw_n = use_player ? std::clamp(state_.player_count, 0, BLSE_BARTER_MAX_ITEMS)
                                 : std::clamp(state_.merchant_count, 0, BLSE_BARTER_MAX_ITEMS);
    const BLSE_BarterItem* src = use_player ? state_.player_items : state_.merchant_items;

    for (int i = 0; i < raw_n; ++i) {
        const BLSE_BarterItem& it = src[i];
        if (!it.classname[0]) continue;
        const ItemCatalogMeta* meta = catalog_ ? &catalog_->item_meta(it.classname) : nullptr;
        if (meta && meta->is_hidden) continue;

        const ItemCategory icat = meta ? meta->category : classify_item(it.classname, "");
        cat_counts_[0]++;
        const int cidx = static_cast<int>(icat);
        if (cidx >= 0 && cidx < static_cast<int>(ItemCategory::Count)) cat_counts_[cidx]++;
        if (!quick && category_ != ItemCategory::All && icat != category_) continue;

        const bool is_ammo = (it.flags & BLSE_BARTER_ITEM_AMMO) != 0;
        std::string dname;
        if (it.name[0]) {
            dname = it.name;
        } else if (meta) {
            dname = (is_ammo && !meta->ammo_name.empty()) ? meta->ammo_name : meta->display_name;
        } else {
            dname = it.classname;
        }
        if (is_ammo) {
            const std::string low_d = lower_copy(dname);
            if (low_d.find("ammo") == std::string::npos &&
                low_d.find("round") == std::string::npos &&
                low_d.find("shell") == std::string::npos &&
                low_d.find("bolt") == std::string::npos &&
                low_d.find("clip") == std::string::npos) {
                dname += " Ammo";
            }
        }

        if (!q.empty()) {
            const std::string dn = lower_copy(dname);
            const std::string tl = meta ? lower_copy(meta->type_label) : std::string();
            if (dn.find(q) == std::string::npos && tl.find(q) == std::string::npos) continue;
        }

        BarterRow row;
        row.raw_index = i;
        row.entity_index = it.entity_index;
        row.classname = it.classname;
        row.display_name = std::move(dname);
        row.meta = meta;
        row.price = std::max(0, it.price);
        row.count = std::max(1, it.count);
        row.max_count = std::max(1, it.max_count);
        row.ammo_have = std::max(0, it.ammo_have);
        row.flags = it.flags;
        row.carried = already_carried(it, meta);
        if (row.carried) row.flags &= ~static_cast<unsigned int>(BLSE_BARTER_ITEM_CAN_TRADE);
        rows_.push_back(std::move(row));
    }

    if (quick) {
        // QuickLoot: highest value / notable items first (stable so stacked items never jump order)
        std::stable_sort(rows_.begin(), rows_.end(), [](const BarterRow& a, const BarterRow& b) {
            if (a.price != b.price) return a.price > b.price;
            const int nc = _stricmp(a.display_name.c_str(), b.display_name.c_str());
            if (nc != 0) return nc < 0;
            return a.entity_index < b.entity_index;
        });
    } else {
        auto cmp = [&](const BarterRow& a, const BarterRow& b) {
            int d = 0;
            switch (sort_col_) {
                case SortColumn::Name:
                    d = _stricmp(a.display_name.c_str(), b.display_name.c_str());
                    break;
                case SortColumn::Type: {
                    const char* ta = (a.flags & BLSE_BARTER_ITEM_AMMO) ? "Ammo" : (a.meta ? a.meta->type_label.c_str() : "");
                    const char* tb = (b.flags & BLSE_BARTER_ITEM_AMMO) ? "Ammo" : (b.meta ? b.meta->type_label.c_str() : "");
                    d = std::strcmp(ta, tb);
                    break;
                }
                case SortColumn::Effect: {
                    const int ea = a.meta ? (a.meta->dmg_num * 100 + a.meta->armor_rating * 10 + a.meta->blood_restored) : 0;
                    const int eb = b.meta ? (b.meta->dmg_num * 100 + b.meta->armor_rating * 10 + b.meta->blood_restored) : 0;
                    d = (ea < eb) ? -1 : (ea > eb ? 1 : 0);
                    break;
                }
                case SortColumn::Value:
                    d = (a.price < b.price) ? -1 : (a.price > b.price ? 1 : 0);
                    break;
                default:
                    break;
            }
            if (d == 0) d = _stricmp(a.display_name.c_str(), b.display_name.c_str());
            return sort_asc_ ? (d < 0) : (d > 0);
        };
        std::sort(rows_.begin(), rows_.end(), cmp);
    }

    if (rows_.empty()) {
        selected_ = 0;
        scroll_ = 0;
        return;
    }
    if (prev_ent >= 0 || !prev_cls.empty()) {
        // Match by (classname, is_ammo) first so VTMB's shifting m_hMyWeapons slot indices never
        // move selection onto the wrong row when looting or stacking ammo.
        bool matched = false;
        if (!prev_cls.empty()) {
            for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
                if (rows_[static_cast<size_t>(i)].classname == prev_cls &&
                    (((rows_[static_cast<size_t>(i)].flags & BLSE_BARTER_ITEM_AMMO) != 0) == prev_ammo)) {
                    selected_ = i;
                    matched = true;
                    break;
                }
            }
        }
        if (!matched && prev_ent >= 0) {
            for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
                if (rows_[static_cast<size_t>(i)].entity_index == prev_ent) {
                    selected_ = i;
                    break;
                }
            }
        }
    }
    const int vis = visible_row_limit();
    selected_ = std::clamp(selected_, 0, static_cast<int>(rows_.size()) - 1);
    const int max_scroll = std::max(0, static_cast<int>(rows_.size()) - vis);
    scroll_ = std::clamp(scroll_, 0, max_scroll);
    if (selected_ < scroll_) scroll_ = selected_;
    if (selected_ >= scroll_ + vis) scroll_ = selected_ - vis + 1;
}

void BarterScreen::execute_trade_selected() {
    if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) return;
    const BarterRow& row = rows_[static_cast<size_t>(selected_)];

    if (mode_ == BLSE_BARTER_MODE_HOVER_LOOT) {
        pending_hover_op_ = PendingHoverOp::TakeSelected;
        pending_hover_target_ = target_entity_;
        pending_hover_entity_ = row.entity_index;
        pending_hover_cls_ = row.classname;
        pending_hover_is_ammo_ = (row.flags & BLSE_BARTER_ITEM_AMMO) != 0;
        pending_hover_ttl_ = 2.5f;
        if (run_action_) run_action_(BLSE_BARTER_ACTION_USE, 0);
        return;
    }

    const bool is_loot = (mode_ == BLSE_BARTER_MODE_LOOT);
    // A quick second press, before the game shows the first one among the player's items.
    const bool melee_buy = one_melee_each_ && !is_loot && !selling_ && row.meta && row.meta->type_raw == "weapon_melee";
    const bool carried = row.carried || (melee_buy && row.classname == bought_cls_ && clock_ - bought_time_ < 1.0f);
    const bool can_trade = !carried && (row.flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0;
    const bool is_full   = (row.flags & BLSE_BARTER_ITEM_FULL) != 0;
    const bool is_ammo   = (row.flags & BLSE_BARTER_ITEM_AMMO) != 0;
    const bool is_eq     = (row.flags & BLSE_BARTER_ITEM_EQUIPPED) != 0;

    if (!can_trade) {
        if (is_loot) {
            if (!selling_ && is_full) {
                feedback_msg_ = is_ammo ? "Your ammo for this weapon is full." : "You cannot carry any more of this.";
            } else {
                feedback_msg_ = is_eq ? "Unequip this item before storing it." : "Cannot store this item.";
            }
        } else if (!selling_) {
            feedback_msg_ = carried ? "You already carry this weapon."
                          : is_full ? "You cannot carry any more of this." : "Not enough money.";
        } else {
            feedback_msg_ = is_eq ? "Unequip this item before selling it." : "This merchant will not buy this item.";
        }
        feedback_is_error_ = true;
        feedback_timer_ = 3.0f;
        play_sound("interface/error.wav");
        return;
    }

    if (run_action_) {
        int act = BLSE_BARTER_ACTION_BUY;
        if (is_loot) {
            act = (!is_quickloot() && selling_) ? BLSE_BARTER_ACTION_GIVE : BLSE_BARTER_ACTION_TAKE;
        } else {
            act = selling_ ? BLSE_BARTER_ACTION_SELL : BLSE_BARTER_ACTION_BUY;
        }
        run_action_(act, row.entity_index);
    }
    if (melee_buy) {
        bought_cls_ = row.classname;
        bought_time_ = clock_;
    }

    if (is_loot) {
        const bool storing = (!is_quickloot() && selling_);
        feedback_msg_ = (storing ? "Stored " : "Taken ") + row.display_name;
    } else {
        feedback_msg_ = (selling_ ? "Sold " : "Purchased ") + row.display_name + " (" + format_money(row.price) + ")";
    }
    feedback_is_error_ = false;
    feedback_timer_ = 2.4f;
    play_sound("interface/bubble_click_on.wav");
}

void BarterScreen::begin_take_all() {
    if (mode_ == BLSE_BARTER_MODE_HOVER_LOOT) {
        pending_hover_op_ = PendingHoverOp::TakeAll;
        pending_hover_target_ = target_entity_;
        pending_hover_entity_ = -1;
        pending_hover_ttl_ = 2.5f;
        quick_take_hold_target_ = target_entity_;
        quick_take_hold_timer_ = 0.65f;
        if (run_action_) run_action_(BLSE_BARTER_ACTION_USE, 0);
        return;
    }
    if (mode_ != BLSE_BARTER_MODE_LOOT || state_.merchant_count <= 0) return;
    take_all_active_ = true;
    take_all_cooldown_ = 0.0f;
    take_all_units_ = -1;
    take_all_stall_ = 0.0f;
    // Immediately take the first item on the triggering keypress so response is instant
    step_take_all(0.0f);
}

void BarterScreen::step_take_all(float dt) {
    if (!take_all_active_) return;
    if (mode_ != BLSE_BARTER_MODE_LOOT) {
        take_all_active_ = false;
        return;
    }
    if (state_.merchant_count <= 0) {
        take_all_active_ = false;
        if (!loot_search_expanded_ && !auto_close_armed_) {
            auto_close_armed_ = true;
            auto_close_timer_ = 0.12f;
        }
        return;
    }
    // The game may refuse an item it lists as tradeable: stop when nothing has moved for a while.
    int units = 0;
    for (int i = 0; i < std::clamp(state_.merchant_count, 0, BLSE_BARTER_MAX_ITEMS); ++i) {
        units += std::max(1, state_.merchant_items[i].count);
    }
    if (units != take_all_units_) {
        take_all_units_ = units;
        take_all_stall_ = 0.0f;
    } else {
        take_all_stall_ += dt;
    }
    const bool stalled = take_all_stall_ > 2.0f;
    take_all_cooldown_ -= dt;
    if (take_all_cooldown_ > 0.0f && !stalled) return;

    // Pick first takeable container item (skip items that are already at max carried / full ammo)
    int target_ent = -1;
    for (int i = 0; !stalled && i < std::clamp(state_.merchant_count, 0, BLSE_BARTER_MAX_ITEMS); ++i) {
        if (state_.merchant_items[i].entity_index >= 0 &&
            (state_.merchant_items[i].flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0) {
            target_ent = state_.merchant_items[i].entity_index;
            break;
        }
    }
    if (target_ent < 0) {
        take_all_active_ = false;
        if (state_.merchant_count > 0) {
            feedback_msg_ = "You cannot carry any more of the remaining items.";
            feedback_is_error_ = true;
            feedback_timer_ = 2.6f;
            play_sound("interface/error.wav");
        }
        if (!session_acquired_ && !loot_search_expanded_ && !auto_close_armed_) {
            quick_take_hold_target_ = target_entity_;
            quick_take_hold_timer_ = (state_.merchant_count > 0) ? 0.35f : 0.0f;
            auto_close_armed_ = true;
            auto_close_timer_ = 0.05f;
        }
        return;
    }
    if (run_action_) run_action_(BLSE_BARTER_ACTION_TAKE, target_ent);
    play_sound("interface/bubble_click_on.wav");
    take_all_cooldown_ = 0.085f; // paced so VTMB server processes stacked items cleanly in split mode
}

void BarterScreen::on_key_down(const char* key_name, const char* context) {
    if (!active_ || !key_name) return;
    const std::string k = lower_copy(key_name);
    const bool in_text = (context && std::strcmp(context, "text") == 0);

    // Non-blocking Hover QuickLoot keys (scroll wheel, R Take All, Q Search, E records selected item)
    if (mode_ == BLSE_BARTER_MODE_HOVER_LOOT) {
        if (k == "mwheelup") {
            if (selected_ > 0) {
                --selected_;
                if (selected_ < scroll_) scroll_ = selected_;
                play_sound("interface/highlight_sound.wav");
            }
        } else if (k == "mwheeldown") {
            if (selected_ + 1 < static_cast<int>(rows_.size())) {
                ++selected_;
                if (selected_ >= scroll_ + kQuickLootVisibleRows) scroll_ = selected_ - kQuickLootVisibleRows + 1;
                play_sound("interface/highlight_sound.wav");
            }
        } else if (k == "e") {
            // Native +use is about to open the container; remember the highlighted item for instant Quick Take
            // and arm the zero-blink hold immediately so any transient frame before showloot never hides QuickLoot.
            pending_hover_op_ = PendingHoverOp::TakeSelected;
            pending_hover_target_ = target_entity_;
            pending_hover_ttl_ = 2.5f;
            quick_take_hold_target_ = target_entity_;
            quick_take_hold_timer_ = 0.65f;
            if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
                const BarterRow& r = rows_[static_cast<size_t>(selected_)];
                pending_hover_entity_ = r.entity_index;
                pending_hover_cls_ = r.classname;
                pending_hover_is_ammo_ = (r.flags & BLSE_BARTER_ITEM_AMMO) != 0;
            } else {
                pending_hover_entity_ = -1;
                pending_hover_cls_.clear();
                pending_hover_is_ammo_ = false;
            }
        } else if (k == "r") {
            begin_take_all();
        } else if (k == "q") {
            pending_hover_op_ = PendingHoverOp::OpenSearch;
            pending_hover_target_ = target_entity_;
            pending_hover_entity_ = -1;
            pending_hover_ttl_ = 2.5f;
            if (run_action_) run_action_(BLSE_BARTER_ACTION_USE, 0);
        }
        return;
    }

    if (k == "escape") {
        if (in_text || search_focused_ || text_cancel_cooldown_ > 0) {
            search_focused_ = false;
            text_cancel_cooldown_ = 0;
            if (host_ && BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus) {
                host_->hud_focus(host_->context, nullptr);
            }
            return;
        }
        take_all_active_ = false;
        play_sound("interface/bubble_click_off.wav");
        if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
        return;
    }

    if (in_text || search_focused_) return;

    // Compact Open QuickLoot keys
    if (is_quickloot()) {
        if (k == "w" || k == "uparrow") {
            if (selected_ > 0) {
                --selected_;
                if (selected_ < scroll_) scroll_ = selected_;
                play_sound("interface/highlight_sound.wav");
            }
        } else if (k == "s" || k == "downarrow") {
            if (selected_ + 1 < static_cast<int>(rows_.size())) {
                ++selected_;
                if (selected_ >= scroll_ + kQuickLootVisibleRows) scroll_ = selected_ - kQuickLootVisibleRows + 1;
                play_sound("interface/highlight_sound.wav");
            }
        } else if (k == "e" || k == "enter" || k == "kp_enter" || k == "space") {
            execute_trade_selected();
        } else if (k == "r") {
            begin_take_all();
        } else if (k == "q" || k == "tab") {
            set_loot_search_expanded(true);
        }
        return;
    }

    // Full SkyUI Shop OR Expanded Loot Search/Store keys
    if (k == "tab" || k == "q") {
        set_selling(!selling_);
        return;
    }
    if (k == "r" && mode_ == BLSE_BARTER_MODE_LOOT && !selling_) {
        begin_take_all();
        return;
    }
    if (k == "/") {
        if (host_ && BLSE_HOST_HAS(host_, hud_focus) && host_->hud_focus &&
            host_->hud_focus(host_->context, "br.srch") != 0) {
            search_focused_ = true;
            search_hotkey_just_focused_ = true;
        }
        return;
    }
    if (k == "w" || k == "uparrow") {
        if (selected_ > 0) {
            --selected_;
            if (selected_ < scroll_) scroll_ = selected_;
            play_sound("interface/highlight_sound.wav");
        }
    } else if (k == "s" || k == "downarrow") {
        const int vis_rows = visible_row_limit();
        if (selected_ + 1 < static_cast<int>(rows_.size())) {
            ++selected_;
            if (selected_ >= scroll_ + vis_rows) scroll_ = selected_ - vis_rows + 1;
            play_sound("interface/highlight_sound.wav");
        }
    } else if (k == "pgup") {
        selected_ = std::max(0, selected_ - 8);
        if (selected_ < scroll_) scroll_ = selected_;
    } else if (k == "pgdn") {
        const int vis_rows = visible_row_limit();
        selected_ = std::min(std::max(0, static_cast<int>(rows_.size()) - 1), selected_ + 8);
        if (selected_ >= scroll_ + vis_rows) scroll_ = selected_ - vis_rows + 1;
    } else if (k == "a" || k == "leftarrow") {
        const int n = static_cast<int>(ItemCategory::Count);
        set_category(static_cast<ItemCategory>((static_cast<int>(category_) + n - 1) % n));
        play_sound("interface/highlight_sound.wav");
    } else if (k == "d" || k == "rightarrow") {
        const int n = static_cast<int>(ItemCategory::Count);
        set_category(static_cast<ItemCategory>((static_cast<int>(category_) + 1) % n));
        play_sound("interface/highlight_sound.wav");
    } else if (k == "e" || k == "enter" || k == "kp_enter" || k == "space") {
        execute_trade_selected();
    }
}

void BarterScreen::on_hud_click(const char* id, const char* button, float x, float y) {
    if (!active_ || mode_ == BLSE_BARTER_MODE_HOVER_LOOT || !button) return;
    const MenuFrame mf(last_vp_);
    const float rx = mf.to_ref_x(x);
    const float ry = mf.to_ref_y(y);
    const std::string btn = lower_copy(button);
    const std::string eid = id ? std::string(id) : std::string();

    if (btn == "mwheelup" || btn == "mwheeldown") {
        const int delta = (btn == "mwheelup") ? -1 : 1;
        if (is_quickloot()) {
            if (!rows_.empty()) {
                selected_ = std::clamp(selected_ + delta, 0, static_cast<int>(rows_.size()) - 1);
                if (selected_ < scroll_) scroll_ = selected_;
                if (selected_ >= scroll_ + kQuickLootVisibleRows) scroll_ = selected_ - kQuickLootVisibleRows + 1;
                play_sound("interface/highlight_sound.wav");
            }
            return;
        }
        if (point_over_scene(rx, ry)) {
            scene_zoom_ = clampf(scene_zoom_ - static_cast<float>(delta) * 0.12f, 0.85f, 1.75f);
            scene_manual_ = true;
            return;
        }
        bool over_list = (rx >= 64.0f && rx <= 864.0f && ry >= 140.0f && ry <= 910.0f);
        if (layout_) {
            const LayoutScreenRect lr = layout_slot_rect(LayoutSlot::InvList, last_vp_, *layout_);
            over_list = (x >= lr.x && x <= lr.x + lr.w && y >= lr.y && y <= lr.y + lr.h);
        }
        if (over_list) {
            const int vis_rows = visible_row_limit();
            const int max_s = std::max(0, static_cast<int>(rows_.size()) - vis_rows);
            scroll_ = std::clamp(scroll_ + delta * 2, 0, max_s);
        }
        return;
    }

    if (btn == "mouse2" && is_quickloot()) {
        take_all_active_ = false;
        play_sound("interface/bubble_click_off.wav");
        if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
        return;
    }

    if (btn != "mouse1") return;

    if (is_quickloot()) {
        if (eid == "ql.act.take") { execute_trade_selected(); return; }
        if (eid == "ql.act.all")  { begin_take_all(); return; }
        if (eid == "ql.act.srch") { set_loot_search_expanded(true); return; }
        if (eid == "ql.act.exit") {
            take_all_active_ = false;
            play_sound("interface/bubble_click_off.wav");
            if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
            return;
        }
        if (eid.rfind("ql.row.", 0) == 0) {
            const int slot = std::atoi(eid.c_str() + 7);
            const int idx = scroll_ + slot;
            if (idx >= 0 && idx < static_cast<int>(rows_.size())) {
                selected_ = idx;
                execute_trade_selected(); // single click in QuickLoot immediately takes.
            }
            return;
        }
        return;
    }

    if (point_over_scene(rx, ry)) {
        scene_manual_ = true;
        scene_dragging_ = true;
    }

    last_click_id_ = eid;
    last_click_time_ = clock_;

    if (eid == "br.side.0") { set_selling(false); return; }
    if (eid == "br.side.1") { set_selling(true);  return; }
    if (eid == "br.act.trade") { execute_trade_selected(); return; }
    if (eid == "br.act.all") { begin_take_all(); return; }
    if (eid == "br.act.sw") { set_selling(!selling_); return; }
    if (eid == "br.act.exit") {
        take_all_active_ = false;
        play_sound("interface/bubble_click_off.wav");
        if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
        return;
    }
    if (eid == "br.srch") { search_focused_ = true; search_hotkey_just_focused_ = false; return; }

    if (eid.rfind("br.cat.", 0) == 0) {
        const int c = std::atoi(eid.c_str() + 7);
        if (c >= 0 && c < static_cast<int>(ItemCategory::Count)) {
            set_category(static_cast<ItemCategory>(c));
            play_sound("interface/highlight_sound.wav");
        }
        return;
    }
    if (eid.rfind("br.col.", 0) == 0) {
        const int col = std::atoi(eid.c_str() + 7);
        if (col >= 0 && col <= 3) {
            const SortColumn sc = static_cast<SortColumn>(col);
            if (sort_col_ == sc) sort_asc_ = !sort_asc_;
            else { sort_col_ = sc; sort_asc_ = (sc == SortColumn::Name || sc == SortColumn::Type); }
            rebuild_rows();
            play_sound("interface/highlight_sound.wav");
        }
        return;
    }
    if (eid.rfind("br.row.", 0) == 0) {
        const int slot = std::atoi(eid.c_str() + 7);
        const int idx = scroll_ + slot;
        if (idx >= 0 && idx < static_cast<int>(rows_.size())) {
            selected_ = idx;
            execute_trade_selected();
        }
        return;
    }
}

void BarterScreen::on_hud_hover(const char* id) {
    if (!active_) return;
    hovered_id_ = id ? std::string(id) : std::string();
    // Moving the cursor over a QuickLoot or full Container/Shop item smoothly tracks selection
    if ((mode_ == BLSE_BARTER_MODE_LOOT && !loot_search_expanded_ && hovered_id_.rfind("ql.row.", 0) == 0) ||
        (is_fullscreen_mode() && hovered_id_.rfind("br.row.", 0) == 0)) {
        const int slot = std::atoi(hovered_id_.c_str() + 7);
        const int idx = scroll_ + slot;
        if (idx >= 0 && idx < static_cast<int>(rows_.size()) && idx != selected_) {
            selected_ = idx;
            play_sound("interface/highlight_sound.wav");
        }
    }
}

void BarterScreen::on_mouse_move(float dx, float dy, float /*x*/, float /*y*/) {
    if (!active_ || !scene_active_ || !scene_dragging_) return;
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

void BarterScreen::on_text_changed(const char* id, const char* text) {
    if (!active_ || !id || std::strcmp(id, "br.srch") != 0) return;
    std::string cleaned = text ? std::string(text) : std::string();
    if (search_hotkey_just_focused_) {
        search_hotkey_just_focused_ = false;
        if (cleaned == "/") {
            cleaned.clear();
            search_dirty_override_ = true;
        }
    }
    search_ = cleaned;
    selected_ = 0;
    scroll_ = 0;
    rebuild_rows();
}

void BarterScreen::on_text_submit(const char* id) {
    if (!active_ || !id || std::strcmp(id, "br.srch") != 0) return;
    search_focused_ = false;
    search_hotkey_just_focused_ = false;
}

void BarterScreen::on_text_cancel(const char* id) {
    if (!active_ || !id || std::strcmp(id, "br.srch") != 0) return;
    search_focused_ = false;
    search_hotkey_just_focused_ = false;
    text_cancel_cooldown_ = 2;
}

void BarterScreen::clear_3d_scene() {
    if (scene_active_ && host_ && BLSE_HOST_HAS(host_, scene_remove) && host_->scene_remove) {
        host_->scene_remove(host_->context, "br.scn", nullptr);
    }
    scene_active_ = false;
    scene_model_path_.clear();
    scene_dragging_ = false;
}

bool BarterScreen::point_over_scene(float rx, float ry) const {
    if (!is_fullscreen_mode()) return false;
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

void BarterScreen::update_3d_scene(const UiViewport& vp, const ItemCatalogMeta* meta, bool is_ammo, float dt, float alpha) {
    const std::string& mdl = (meta && is_ammo && !meta->ammo_infomodel.empty())
        ? meta->ammo_infomodel
        : (meta ? meta->infomodel : std::string());
    if (preview_mode_ || !is_fullscreen_mode() || !host_ || !BLSE_HOST_HAS(host_, scene_set) || !host_->scene_set ||
        !host_->scene_model || mdl.empty() || mdl.find("w_null") != std::string::npos) {
        clear_3d_scene();
        return;
    }

    const MenuFrame mf(vp);
    float base_sx = mf.x(920.0f);
    float base_sy = mf.y(124.0f);
    float base_sw = mf.dw(920.0f);
    float base_sh = mf.dh(496.0f);
    if (layout_ && !layout_->get(LayoutSlot::InvStage).is_default()) {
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

    if (!scene_active_ || scene_model_path_ != mdl) {
        clear_3d_scene();
        scene_zoom_ = 1.0f;
        scene_yaw_ = 32.0f;
        scene_pitch_ = 10.0f;
        scene_manual_ = false;
        scene_dragging_ = false;
        if (!host_->scene_set(host_->context, "br.scn", base_sx, base_sy, base_sw, base_sh)) return;
        host_->scene_color(host_->context, "br.scn", BLSE_SCENE_CLEAR_OFF, 0);
        host_->scene_color(host_->context, "br.scn", BLSE_SCENE_AMBIENT, 0x1E1E20FFu);
        host_->scene_color(host_->context, "br.scn", BLSE_SCENE_TINT, tint_rgba);
        host_->scene_projection(host_->context, "br.scn", 32.0f, 0.0f, 1.0f, 4096.0f);
        const float key_pos[3] = {-32.0f, -44.0f, 38.0f};
        const float rim_pos[3] = {36.0f, 32.0f, 14.0f};
        host_->scene_light(host_->context, "br.scn", 0, key_pos, 0xFFF0DCFFu, 0.0f, 1.35f);
        host_->scene_light(host_->context, "br.scn", 1, rim_pos, 0xC8D0E0FFu, 0.0f, 0.65f);
        const float origin[3] = {0.0f, 0.0f, 0.0f};
        const float angles[3] = {scene_pitch_, scene_yaw_, 0.0f};
        if (!host_->scene_model(host_->context, "br.scn", "item", mdl.c_str(), origin, angles, 1.0f)) {
            host_->scene_remove(host_->context, "br.scn", nullptr);
            return;
        }
        // Freeze the infomodel's baked turntable animation so scene_yaw_/scene_pitch_ has sole control.
        if (BLSE_HOST_HAS(host_, scene_animate) && host_->scene_animate) {
            host_->scene_animate(host_->context, "br.scn", "item", nullptr, 0.0f, 0.0f, BLSE_SCENE_HOLD);
        }
        host_->scene_camera(host_->context, "br.scn", nullptr, nullptr);
        if (BLSE_HOST_HAS(host_, hud_z) && host_->hud_z) {
            host_->hud_z(host_->context, "br.scn", theme::kZMenuBase + 35);
        }
        if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
            host_->hud_clip(host_->context, "br.scn", base_sx, base_sy, base_sw, base_sh);
        }
        scene_active_ = true;
        scene_model_path_ = mdl;
    } else {
        if (!scene_manual_) scene_yaw_ = std::fmod(scene_yaw_ + dt * kBarterSpinDegPerSec, 360.0f);
        host_->scene_set(host_->context, "br.scn", sx, sy, sw, sh);
        host_->scene_color(host_->context, "br.scn", BLSE_SCENE_TINT, tint_rgba);
        if (BLSE_HOST_HAS(host_, hud_clip) && host_->hud_clip) {
            host_->hud_clip(host_->context, "br.scn", base_sx, base_sy, base_sw, base_sh);
        }
        const float angles[3] = {scene_pitch_, scene_yaw_, 0.0f};
        host_->scene_model(host_->context, "br.scn", "item", nullptr, nullptr, angles, 0.0f);
    }
}

void BarterScreen::update_and_draw(UiCanvas& canvas, float dt) {
    if (pending_hover_ttl_ > 0.0f) {
        pending_hover_ttl_ = std::max(0.0f, pending_hover_ttl_ - dt);
        if (pending_hover_ttl_ <= 0.0f) {
            pending_hover_op_ = PendingHoverOp::None;
            pending_hover_cls_.clear();
        }
    }
    if (quick_take_hold_timer_ > 0.0f && !(mode_ == BLSE_BARTER_MODE_LOOT && auto_close_armed_)) {
        quick_take_hold_timer_ = std::max(0.0f, quick_take_hold_timer_ - dt);
        if (quick_take_hold_timer_ <= 0.0f) quick_take_hold_target_ = 0;
    }
    if (!active_) return;

    struct OpticalScope {
        UiCanvas& c;
        explicit OpticalScope(UiCanvas& cv) : c(cv) { c.set_optical_center(true); }
        ~OpticalScope() { c.set_optical_center(false); }
        OpticalScope(const OpticalScope&) = delete;
        OpticalScope& operator=(const OpticalScope&) = delete;
    } optical_scope(canvas);

    last_vp_ = canvas.viewport();
    clock_ += dt;
    if (text_cancel_cooldown_ > 0) --text_cancel_cooldown_;
    if (feedback_timer_ > 0.0f) {
        feedback_timer_ = std::max(0.0f, feedback_timer_ - dt);
        if (feedback_timer_ <= 0.0f) feedback_msg_.clear();
    }
    open_anim_ = preview_mode_ ? 1.0f : exp_lerp(open_anim_, 1.0f, 18.0f, dt);

    step_take_all(dt);
    if (auto_close_armed_) {
        auto_close_timer_ -= dt;
        if (auto_close_timer_ <= 0.0f) {
            auto_close_armed_ = false;
            if (quick_take_pending_) {
                // Server did not confirm removal (e.g. inventory category full or ammo cap reached)
                quick_take_pending_ = false;
                feedback_msg_ = "Could not carry this item.";
                feedback_is_error_ = true;
                feedback_timer_ = 2.4f;
                play_sound("interface/error.wav");
            }
            if (run_action_) run_action_(BLSE_BARTER_ACTION_CLOSE, 0);
            if (quick_take_hold_timer_ <= 0.0f || rows_.empty()) return;
            // Seamless Quick-Take close: keep drawing remaining items on this frame so there is zero blink.
        }
    }

    const float alpha = clampf(open_anim_, 0.0f, 1.0f);
    if (is_quickloot()) {
        clear_3d_scene();
        draw_quickloot(canvas, dt, alpha);
    } else {
        draw_full_barter(canvas, dt, alpha);
    }
}

void BarterScreen::draw_quickloot(UiCanvas& canvas, float /*dt*/, float alpha) {
    // Never flash an empty QuickLoot card while auto-closing after taking the final item.
    if (auto_close_armed_ && rows_.empty()) return;
    LayoutTransformScope ql_lsc(canvas, LayoutSlot::QuickLoot, layout_);
    const MenuFrame mf(last_vp_);
    const bool fx = layout_ ? layout_->get(LayoutSlot::QuickLoot).flip_x : false;
    const bool fy = layout_ ? layout_->get(LayoutSlot::QuickLoot).flip_y : false;
    const int Z = theme::kZMenuBase + 20;
    const char* caps = font_caps_.c_str();
    const char* text = font_text_.c_str();
    const float y_slide = (1.0f - alpha) * mf.dh(6.0f);
    auto Y = [&](float ref_y) { return mf.y(ref_y) + y_slide; };

    // Fallout 4 / Skyrim QuickLoot card anchored cleanly right of crosshair
    constexpr float kBoxX = 1044.0f;
    constexpr float kBoxW = 472.0f;
    constexpr float kBoxR = kBoxX + kBoxW;
    constexpr float kHdrH = 30.0f;
    constexpr float kRowH = 38.0f;
    constexpr float kPadX = 18.0f;

    const int n_rows = static_cast<int>(rows_.size());
    const int shown_slots = std::clamp(n_rows, 1, kQuickLootVisibleRows);
    const float list_h = static_cast<float>(shown_slots) * kRowH + 12.0f;
    const float body_h = kHdrH + list_h + 18.0f;
    const float box_y = 540.0f - body_h * 0.5f - 10.0f;
    const float box_b = box_y + body_h;

    const std::string title = prettify_merchant_name(state_.merchant_name, true);
    const uint32_t kInkName    = theme::kBone;
    const uint32_t kInkNameSel = 0xFFF5E4FFu;
    const uint32_t kInkThird   = 0x8C8174FFu;

    // 1. Floating Container Title above the card (or below when flip_y)
    const float ttl_y = fy ? (box_b + 26.0f) : (box_y - 26.0f);
    const float cnt_y = fy ? (box_b + 24.0f) : (box_y - 24.0f);
    canvas.text("ql.ttl", title.c_str(), mf.x(fx ? (kBoxR - 6.0f) : (kBoxX + 6.0f)), Y(ttl_y),
                mul_alpha(0xF5EBD8FFu, alpha), mf.font(24.0f), caps, 700, 0, fx ? 2 : 0, 1, Z + 8);
    {
        char cbuf[32];
        if (n_rows == 0) std::snprintf(cbuf, sizeof(cbuf), "EMPTY");
        else std::snprintf(cbuf, sizeof(cbuf), "%d %s", n_rows, n_rows == 1 ? "ITEM" : "ITEMS");
        canvas.text("ql.cnt", cbuf, mf.x(fx ? (kBoxX + 6.0f) : (kBoxR - 6.0f)), Y(cnt_y),
                    mul_alpha(theme::kGiltCaption, alpha * 0.85f), mf.font(12.0f), caps, 700, 0, fx ? 0 : 2, 1, Z + 8);
    }

    // 2. Smoked-obsidian card with single aged-brass hairline border and ornate gilded corner clasps
    draw_panel_frame(canvas, mf, "ql.frm", mf.x(kBoxX), Y(box_y), mf.dw(kBoxW), mf.dh(body_h),
                     alpha, Z + 1, 42.0f);

    // 3. Column header row ("ITEM" / "VAL")
    const float col_y = box_y + 16.0f;
    canvas.text("ql.ch.n", "ITEM", mf.x(fx ? (kBoxR - kPadX - 34.0f) : (kBoxX + kPadX + 34.0f)), Y(col_y),
                mul_alpha(theme::kGiltCaption, alpha * 0.70f), mf.font(11.0f), caps, 700, 0, fx ? 2 : 0, 1, Z + 6);
    canvas.text("ql.ch.v", "VAL", mf.x(fx ? (kBoxX + kPadX) : (kBoxR - kPadX)), Y(col_y),
                mul_alpha(theme::kGiltCaption, alpha * 0.70f), mf.font(11.0f), caps, 700, 0, fx ? 0 : 2, 1, Z + 6);
    canvas.box("ql.hr", mf.x(kBoxX + 12.0f), Y(box_y + kHdrH), mf.dw(kBoxW - 24.0f), mf.dh(1.0f),
               mul_alpha(0xC9A35C3Au, alpha), 0, Z + 5);

    // 4. Compact item rows
    const float rows_y0 = box_y + kHdrH + 6.0f;
    const ClipRect list_clip{true, mf.x(kBoxX + 4.0f), Y(rows_y0), mf.dw(kBoxW - 8.0f), mf.dh(static_cast<float>(shown_slots) * kRowH)};

    if (rows_.empty()) {
        canvas.text("ql.emp", "Empty", mf.x(kBoxX + kBoxW * 0.5f), Y(rows_y0 + kRowH * 0.5f),
                    mul_alpha(kInkThird, alpha), mf.font(18.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 6);
    } else {
        const int name_px = mf.font(18.5f);
        const int val_px  = mf.font(16.5f);
        for (int slot = 0; slot < kQuickLootVisibleRows; ++slot) {
            const int idx = scroll_ + slot;
            if (idx >= n_rows) break;
            const BarterRow& row = rows_[static_cast<size_t>(idx)];
            const bool sel = (idx == selected_);
            const float ry = rows_y0 + static_cast<float>(slot) * kRowH;
            const float rcy = Y(ry + kRowH * 0.5f);

            char id[32];
            std::snprintf(id, sizeof(id), "ql.row.%d", slot);
            const bool hov = (hovered_id_ == id);
            uint32_t c0 = 0, c1 = 0;
            if (sel)      { c0 = fx ? 0xC9A35C0Au : 0xC9A35C36u; c1 = fx ? 0xC9A35C36u : 0xC9A35C0Au; }
            else if (hov) { c0 = fx ? 0xC9A35C04u : 0xC9A35C18u; c1 = fx ? 0xC9A35C18u : 0xC9A35C04u; }

            canvas.box(id, mf.x(kBoxX + 4.0f), Y(ry + 1.0f), mf.dw(kBoxW - 8.0f), mf.dh(kRowH - 2.0f),
                       mul_alpha(c0, alpha), 0, Z + 4, 0.0f, mul_alpha(c1, alpha),
                       (sel || hov) ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE, false, list_clip);
            if (mode_ == BLSE_BARTER_MODE_LOOT && session_acquired_) canvas.clickable(id, true);

            if (sel) {
                const float bar_x = fx ? (kBoxR - 6.5f) : (kBoxX + 4.0f);
                const uint32_t gl0 = fx ? 0xC9A35C00u : 0xE2C0785Eu;
                const uint32_t gl1 = fx ? 0xE2C0785Eu : 0xC9A35C00u;
                canvas.box("ql.rsel", mf.x(bar_x), Y(ry + 1.0f), mf.dw(2.5f), mf.dh(kRowH - 2.0f),
                           mul_alpha(0xE2C078F0u, alpha), 0, Z + 8, 0.0f, 0, BLSE_GRADIENT_NONE, false, list_clip);
                canvas.box("ql.rht", mf.x(kBoxX + 4.0f), Y(ry + 1.0f), mf.dw(kBoxW - 8.0f), mf.dh(1.0f),
                           mul_alpha(gl0, alpha), 0, Z + 8, 0.0f, mul_alpha(gl1, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
                canvas.box("ql.rhb", mf.x(kBoxX + 4.0f), Y(ry + kRowH - 2.0f), mf.dw(kBoxW - 8.0f), mf.dh(1.0f),
                           mul_alpha(gl0, alpha), 0, Z + 8, 0.0f, mul_alpha(gl1, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
            }

            const bool is_ammo = (row.flags & BLSE_BARTER_ITEM_AMMO) != 0;
            const bool is_full = (row.flags & BLSE_BARTER_ITEM_FULL) != 0;
            const float row_dim = is_full ? 0.56f : 1.0f;

            std::snprintf(id, sizeof(id), "ql.ric%d", slot);
            const float icx = mf.x(fx ? (kBoxR - kPadX - 12.0f) : (kBoxX + kPadX + 12.0f));
            const bool is_weapon_icon = (find_weapon_meta(row.classname.c_str()) != nullptr);
            const uint32_t ic_tint = is_ammo ? 0xDFB974FFu
                                   : (is_weapon_icon ? (sel ? 0xE6C47AFFu : 0xCCA65CFFu) : 0xF4EADAFFu);
            if (const ItemAtlasEntry* atl = find_item_atlas_uv(row.classname.c_str())) {
                draw_item_pic(canvas, mf, id, *atl, icx, rcy, 34.0f, 22.0f,
                              mul_alpha(ic_tint, alpha * (sel ? 1.0f : 0.78f) * row_dim), Z + 6, list_clip);
            } else {
                const ItemCategory ic = row.meta ? row.meta->category : ItemCategory::Papers;
                draw_chrome(canvas, id, cat_icon_uv(ic),
                            icx - mf.dw(9.0f), rcy - mf.dh(9.0f), mf.dw(18.0f), mf.dh(18.0f),
                            mul_alpha(ic_tint, alpha * (sel ? 0.95f : 0.62f) * row_dim), Z + 6, false, false, list_clip);
            }

            std::string nm_s = row.display_name;
            if (row.count > 1) nm_s += " (" + std::to_string(row.count) + ")";
            std::snprintf(id, sizeof(id), "ql.rnm%d", slot);
            canvas.text(id, nm_s.c_str(), mf.x(fx ? (kBoxR - kPadX - 34.0f) : (kBoxX + kPadX + 34.0f)), rcy,
                        mul_alpha(sel ? kInkNameSel : kInkName, alpha * row_dim),
                        name_px, text, 400, 0, fx ? 2 : 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            std::string val_s = is_full ? std::string("FULL")
                                        : ((row.price > 0) ? format_money(row.price) : std::string("\xE2\x80\x94"));
            const uint32_t val_col = is_full ? 0xC85A5AFFu : (row.price > 0 ? theme::kGiltCaption : kInkThird);
            std::snprintf(id, sizeof(id), "ql.rvl%d", slot);
            canvas.text(id, val_s.c_str(), mf.x(fx ? (kBoxX + kPadX) : (kBoxR - kPadX)), rcy,
                        mul_alpha(val_col, alpha),
                        val_px, text, 700, 0, fx ? 0 : 2, 1, Z + 7, 0.0f, 1.0f, false, list_clip);
        }
    }

    // Subtle scroll chevrons when more items exist above or below
    if (scroll_ > 0) {
        draw_chrome(canvas, "ql.sc.up", chrome::k_sort_chevron, mf.x(kBoxX + kBoxW * 0.5f - 5.0f), Y(box_y + kHdrH + 1.0f),
                    mf.dw(10.0f), mf.dh(10.0f), mul_alpha(0xE2C078C0u, alpha), Z + 9, false, true);
    }
    if (scroll_ + kQuickLootVisibleRows < n_rows) {
        draw_chrome(canvas, "ql.sc.dn", chrome::k_sort_chevron, mf.x(kBoxX + kBoxW * 0.5f - 5.0f), Y(box_b - 13.0f),
                    mf.dw(10.0f), mf.dh(10.0f), mul_alpha(0xE2C078C0u, alpha), Z + 9, false, false);
    }

    // 5. Key prompts right under the QuickLoot box (or above when flip_y)
    const float pr_cy = Y(fy ? (box_y - 26.0f) : (box_b + 28.0f));
    const bool has_items = !rows_.empty();
    const bool clickable = (mode_ == BLSE_BARTER_MODE_LOOT && session_acquired_);
    float px = kBoxX + 4.0f;
    px = draw_key_prompt(canvas, mf, "ql.k1", clickable ? "ql.act.take" : nullptr, "E", "Take",
                         px, pr_cy, alpha, has_items, hovered_id_ == "ql.act.take", text, Z + 10);
    px = draw_key_prompt(canvas, mf, "ql.k2", clickable ? "ql.act.all" : nullptr, "R", "Take All",
                         px, pr_cy, alpha, has_items, hovered_id_ == "ql.act.all", text, Z + 10);
    px = draw_key_prompt(canvas, mf, "ql.k3", clickable ? "ql.act.srch" : nullptr, "Q",
                         has_items ? "Search" : "Store",
                         px, pr_cy, alpha, true, hovered_id_ == "ql.act.srch", text, Z + 10);
    if (clickable) {
        draw_key_prompt(canvas, mf, "ql.k4", "ql.act.exit", "Esc", "Close",
                        px, pr_cy, alpha * 0.88f, true, hovered_id_ == "ql.act.exit", text, Z + 10);
    }
    if (feedback_timer_ > 0.0f && !feedback_msg_.empty()) {
        const float fb_a = alpha * clampf(feedback_timer_ / 0.45f, 0.0f, 1.0f);
        canvas.text("ql.fb", feedback_msg_.c_str(), mf.x(kBoxX + 6.0f), Y(box_b + 50.0f),
                    mul_alpha(feedback_is_error_ ? 0xD46868FFu : theme::kGilt, fb_a),
                    mf.font(15.5f), text, 400, BLSE_FONT_ITALIC, 0, 1, Z + 10);
    }
}

void BarterScreen::draw_full_barter(UiCanvas& canvas, float dt, float alpha) {
    const MenuFrame mf(last_vp_);
    const float y_off = (1.0f - alpha) * mf.dh(8.0f);
    const int Z = theme::kZMenuBase;
    const char* caps = font_caps_.c_str();
    const char* text = font_text_.c_str();
    auto Y = [&](float ref_y) { return mf.y(ref_y) + y_off; };

    const bool is_loot = (mode_ == BLSE_BARTER_MODE_LOOT);

    float kPanelX = 64.0f, kPanelY = 64.0f, kPanelR = 864.0f, kPanelB = 976.0f;
    layout_inv_list_bounds(layout_, kPanelX, kPanelY, kPanelR, kPanelB);
    const float kPadL = kPanelX + 28.0f, kPadR = kPanelR - 28.0f;
    constexpr float kRowsY = 266.0f, kRowH = 38.0f;
    const float kRowX0 = kPanelX + 8.0f, kRowX1 = kPanelR - 8.0f;
    const float content_w = kPadR - kPadL;
    const float kColIcon = kPanelX + 60.0f, kColName = kPanelX + 98.0f;
    const int hdr_px = mf.font(12.0f), name_px = mf.font(19.0f), sub_px = mf.font(17.0f);
    const char* price_hdr = is_loot ? "VALUE" : (selling_ ? "SELL" : "PRICE");
    enum { kName, kType, kEffect, kPrice, kColumns };
    const auto row_name = [](const BarterRow& r) {
        return r.count > 1 ? r.display_name + "  (" + std::to_string(r.count) + ")" : r.display_name;
    };
    const auto row_type = [](const BarterRow& r) {
        return (r.flags & BLSE_BARTER_ITEM_AMMO) ? "Ammo" : (r.meta ? r.meta->type_label.c_str() : "Item");
    };
    const auto row_effect = [](const BarterRow& r) -> std::string {
        return !(r.flags & BLSE_BARTER_ITEM_AMMO) && r.meta && !r.meta->effect_summary.empty() ? r.meta->effect_summary : "\xE2\x80\x94";
    };
    const int list_id = static_cast<int>(category_) + (selling_ ? 100 : 0) + (is_loot ? 200 : 0);
    const bool searching = !search_.empty();
    if (!cols_valid_ || cols_rows_ver_ != rows_version_ || cols_list_id_ != list_id ||
        cols_searching_ != searching || cols_fit_ != mf.fit || cols_x0_ != kColName ||
        cols_x1_ != kPadR || cols_vp_w_ != last_vp_.width || cols_vp_h_ != last_vp_.height) {
        columns_.begin(list_id, searching);
        const char* const headers[kColumns] = {"NAME", "TYPE", "EFFECT", price_hdr};
        for (int c = 0; c < kColumns; ++c) columns_.fit(c, canvas, mf, headers[c], hdr_px, caps, 700);
        for (const BarterRow& row : rows_) {
            columns_.fit(kName, canvas, mf, row_name(row).c_str(), name_px, text);
            columns_.fit(kType, canvas, mf, row_type(row), sub_px, text);
            columns_.fit(kEffect, canvas, mf, row_effect(row).c_str(), sub_px, text);
            if (row.price > 0) columns_.fit(kPrice, canvas, mf, format_money(row.price).c_str(), sub_px, text, 700);
        }
        columns_.place(kColumns, kColName, kPadR);
        cols_valid_ = columns_.measured();
        cols_rows_ver_ = rows_version_;
        cols_list_id_ = list_id;
        cols_searching_ = searching;
        cols_fit_ = mf.fit;
        cols_x0_ = kColName;
        cols_x1_ = kPadR;
        cols_vp_w_ = last_vp_.width;
        cols_vp_h_ = last_vp_.height;
    }
    const float kColType = columns_.left(kType), kColEffect = columns_.left(kEffect);
    const float search_w = clampf(content_w * 0.29f, 140.0f, 236.0f);
    constexpr float kStageCx = 1380.0f;
    const float kSwitcherY = kPanelB - 90.0f;
    const int vis_rows = visible_row_limit();

    const uint32_t kInkName    = theme::kBone;
    const uint32_t kInkNameSel = 0xFFF5E4FFu;
    const uint32_t kInkSecond  = 0xB4A897FFu;
    const uint32_t kInkThird   = 0x8C8174FFu;
    const uint32_t kInkBlood   = 0xD4706CFFu;
    const uint32_t kInkGreen   = 0x86D490FFu;
    const uint32_t kLabel      = theme::kGiltCaption;

    // 1. Soft backdrop keeping the blurred merchant/container visible on the right
    if (!blur_active_) {
        canvas.box("br.bg.fb", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x05030448u, alpha), 0, Z - 12);
    }
    draw_chrome(canvas, "br.bg.vig", chrome::k_vignette, 0.0f, 0.0f, 1.0f, 1.0f,
                mul_alpha(0xFFFFFFFFu, alpha * 0.72f), Z - 10);

    // 2. Left smoked-obsidian list panel
    {
    LayoutTransformScope list_lsc(canvas, LayoutSlot::InvList, layout_);
    draw_panel_frame(canvas, mf, "br.win", mf.x(kPanelX), Y(kPanelY), mf.dw(kPanelR - kPanelX),
                     mf.dh(kPanelB - kPanelY), alpha, Z);

    const char* title = cat_title(category_, selling_, is_loot);
    const int title_px = mf.font(21.0f);
    canvas.text("br.ttl", title, mf.x(kPadL), Y(108.0f), mul_alpha(theme::kBone, alpha),
                title_px, caps, 700, 0, 0, 1, Z + 8);
    {
        const int n = static_cast<int>(rows_.size());
        char cnt[32];
        std::snprintf(cnt, sizeof(cnt), "%d %s", n, n == 1 ? "item" : "items");
        canvas.text("br.cnt", cnt, mf.x(kPadL + text_w_ref(canvas, mf, title, title_px, caps, 700) + 14.0f),
                    Y(109.0f), mul_alpha(kInkThird, alpha), mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 0, 1, Z + 8);
    }
    canvas.input("br.srch", mf.x(kPadR - search_w), Y(91.0f), mf.dw(search_w), mf.dh(34.0f),
                 search_dirty_override_ ? search_.c_str() : nullptr,
                 mf.font(17.0f), 40,
                 mul_alpha(0x0503048Cu, alpha),
                 mul_alpha(search_focused_ ? 0xE6C47CFFu : 0xC9A35C44u, alpha),
                 mul_alpha(theme::kBone, alpha),
                 "", Z + 10, false, text, 400, 0);
    search_dirty_override_ = false;
    canvas.clickable("br.srch", true);
    if (search_.empty() && !search_focused_) {
        canvas.text("br.sh", "Search", mf.x(kPadR - search_w * 0.5f), Y(108.0f), mul_alpha(kInkThird, alpha),
                    mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 11);
    }

    // 3. Category icon strip
    const float cell_w = (kPadR - kPadL) / static_cast<float>(ItemCategory::Count);
    for (int c = 0; c < static_cast<int>(ItemCategory::Count); ++c) {
        const bool active = (static_cast<int>(category_) == c);
        const float ccx = kPadL + (static_cast<float>(c) + 0.5f) * cell_w;
        char id[32];
        std::snprintf(id, sizeof(id), "br.cat.%d", c);
        const bool hov = (hovered_id_ == id);
        canvas.box(id, mf.x(ccx - cell_w * 0.5f + 4.0f), Y(146.0f), mf.dw(cell_w - 8.0f), mf.dh(62.0f),
                   0x00000000u, 0, Z + 4, 0.0f);
        canvas.clickable(id, true);
        const uint32_t tint = mul_alpha(0xFFFFFFFFu, active ? 1.0f : (hov ? 0.92f : (cat_counts_[c] > 0 ? 0.50f : 0.18f)));
        std::snprintf(id, sizeof(id), "br.cat.i%d", c);
        draw_chrome(canvas, id, cat_icon_uv(static_cast<ItemCategory>(c)),
                    mf.x(ccx - 16.0f), Y(156.0f), mf.dw(32.0f), mf.dh(32.0f), mul_alpha(tint, alpha), Z + 6);
        if (active) {
            canvas.box("br.cat.bar", mf.x(ccx - 13.0f), Y(198.0f), mf.dw(26.0f), mf.dh(2.0f),
                       mul_alpha(theme::kGilt, alpha), 0, Z + 8);
        }
    }

    // 4. Sortable column headers
    struct ColDef { const char* label; float x; bool right; };
    const ColDef cols[kColumns] = {
        {"NAME",   kColName,   false},
        {"TYPE",   kColType,   false},
        {"EFFECT", kColEffect, false},
        {price_hdr, kPadR,     true},
    };
    for (int i = 0; i < kColumns; ++i) {
        const bool active = (static_cast<int>(sort_col_) == i);
        char id[32];
        std::snprintf(id, sizeof(id), "br.col.%d", i);
        const bool hov = (hovered_id_ == id);
        const float reach = columns_.gap() * 0.5f; // each header takes clicks up to halfway to the next
        const float hit_x0 = i == kName ? kColName - 64.0f : columns_.left(i) - reach;
        const float hit_x1 = i == kPrice ? kPadR + 8.0f : columns_.right(i) + reach;
        canvas.box(id, mf.x(hit_x0), Y(222.0f), mf.dw(hit_x1 - hit_x0), mf.dh(28.0f),
                   0x00000000u, 0, Z + 5);
        canvas.clickable(id, true);
        const uint32_t col = active ? theme::kBone : (hov ? theme::kGiltCaption : mul_alpha(kLabel, 0.72f));
        std::snprintf(id, sizeof(id), "br.col.t%d", i);
        canvas.text(id, cols[i].label, mf.x(cols[i].x), Y(237.0f), mul_alpha(col, alpha),
                    hdr_px, caps, 700, 0, cols[i].right ? 2 : 0, 1, Z + 6);
        if (active) {
            const float lw = text_w_ref(canvas, mf, cols[i].label, hdr_px, caps, 700);
            const float ax = cols[i].right ? (cols[i].x - lw - 15.0f) : (cols[i].x + lw + 5.0f);
            draw_chrome(canvas, "br.col.ch", chrome::k_sort_chevron, mf.x(ax), Y(232.0f), mf.dw(10.0f), mf.dh(10.0f),
                        mul_alpha(0xFFFFFFFFu, alpha), Z + 7, false, sort_asc_);
        }
    }
    canvas.box("br.rl", mf.x(kPadL - 20.0f), Y(255.0f), mf.dw(kPadR - kPadL + 40.0f), mf.dh(1.0f),
               mul_alpha(0xC9A35C44u, alpha), 0, Z + 5);

    // 5. Item Rows (dynamic visible row count adapts to resized height)
    const float vp_y0 = Y(kRowsY);
    const float vp_h  = mf.dh(static_cast<float>(vis_rows) * kRowH);
    const ClipRect list_clip{true, mf.x(kRowX0), vp_y0, mf.dw(kRowX1 - kRowX0), vp_h};

    if (rows_.empty()) {
        const char* emp = !search_.empty() ? "No matching items."
                        : (is_loot ? (selling_ ? "No items to store in this category." : "This container is empty.")
                                   : (selling_ ? "No items to sell in this category." : "Nothing for sale in this category."));
        canvas.text("br.emp", emp, mf.x((kPadL + kPadR) * 0.5f), vp_y0 + vp_h * 0.5f,
                    mul_alpha(kInkThird, alpha), mf.font(19.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 6);
    } else {
        for (int slot = 0; slot < vis_rows; ++slot) {
            const int idx = scroll_ + slot;
            if (idx >= static_cast<int>(rows_.size())) break;
            const BarterRow& row = rows_[static_cast<size_t>(idx)];
            const bool sel = (idx == selected_);
            const bool can_trade = (row.flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0;
            const bool is_ammo = (row.flags & BLSE_BARTER_ITEM_AMMO) != 0;
            const bool is_eq = (row.flags & BLSE_BARTER_ITEM_EQUIPPED) != 0;
            const float ry = kRowsY + static_cast<float>(slot) * kRowH;
            const float rcy = Y(ry + kRowH * 0.5f);

            char id[32];
            std::snprintf(id, sizeof(id), "br.row.%d", slot);
            const bool hov = (hovered_id_ == id);
            uint32_t c0 = 0, c1 = 0;
            if (sel)      { c0 = 0xC9A35C30u; c1 = 0xC9A35C06u; }
            else if (hov) { c0 = 0xC9A35C16u; c1 = 0xC9A35C02u; }
            canvas.box(id, mf.x(kRowX0), Y(ry + 1.0f), mf.dw(kRowX1 - kRowX0), mf.dh(kRowH - 2.0f),
                       mul_alpha(c0, alpha), 0, Z + 3, 0.0f, mul_alpha(c1, alpha),
                       (sel || hov) ? BLSE_GRADIENT_HORIZONTAL : BLSE_GRADIENT_NONE, false, list_clip);
            canvas.clickable(id, true);
            if (sel) {
                canvas.box("br.rsel", mf.x(kRowX0), Y(ry + 1.0f), mf.dw(2.0f), mf.dh(kRowH - 2.0f),
                           mul_alpha(0xD9B46BE8u, alpha), 0, Z + 8, 0.0f, 0, BLSE_GRADIENT_NONE, false, list_clip);
                canvas.box("br.rht", mf.x(kRowX0), Y(ry + 1.0f), mf.dw(kRowX1 - kRowX0), mf.dh(1.0f),
                           mul_alpha(0xE2C0785Eu, alpha), 0, Z + 8, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
                canvas.box("br.rhb", mf.x(kRowX0), Y(ry + kRowH - 2.0f), mf.dw(kRowX1 - kRowX0), mf.dh(1.0f),
                           mul_alpha(0xE2C0785Eu, alpha), 0, Z + 8, 0.0f, mul_alpha(0xC9A35C00u, alpha),
                           BLSE_GRADIENT_HORIZONTAL, false, list_clip);
            }

            if (is_eq) {
                std::snprintf(id, sizeof(id), "br.req%d", slot);
                canvas.diamond(id, mf.x(86.0f), rcy, mf.dh(4.0f), mul_alpha(0xE2C078F0u, alpha), 0, Z + 8);
            }

            const float row_dim = can_trade ? 1.0f : 0.56f;
            std::snprintf(id, sizeof(id), "br.ric%d", slot);
            if (const ItemAtlasEntry* atl = find_item_atlas_uv(row.classname.c_str())) {
                const bool is_weapon_icon = (find_weapon_meta(row.classname.c_str()) != nullptr);
                const uint32_t br_tint = is_weapon_icon ? (sel ? 0xE6C47AFFu : 0xCCA65CFFu) : 0xF4EADAFFu;
                draw_item_pic(canvas, mf, id, *atl, mf.x(kColIcon), rcy, 44.0f, 24.0f,
                              mul_alpha(br_tint, alpha * (sel ? 1.0f : 0.80f) * row_dim), Z + 6, list_clip);
            } else {
                const ItemCategory ic = row.meta ? row.meta->category : ItemCategory::Papers;
                draw_chrome(canvas, id, cat_icon_uv(ic),
                            mf.x(kColIcon - 10.0f), rcy - mf.dh(10.0f), mf.dw(20.0f), mf.dh(20.0f),
                            mul_alpha(0xFFFFFFFFu, alpha * (sel ? 0.95f : 0.62f) * row_dim), Z + 6, false, false, list_clip);
            }

            const std::string nm_s = row_name(row);
            std::snprintf(id, sizeof(id), "br.rnm%d", slot);
            canvas.text(id, nm_s.c_str(), mf.x(kColName), rcy,
                        mul_alpha(sel ? kInkNameSel : kInkName, alpha * row_dim),
                        name_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            const char* tlbl = row_type(row);
            std::snprintf(id, sizeof(id), "br.rtp%d", slot);
            canvas.text(id, tlbl, mf.x(kColType), rcy, mul_alpha(kInkSecond, alpha * 0.85f * row_dim),
                        sub_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            const std::string eff_s = row_effect(row);
            const bool no_eff = (eff_s == "\xE2\x80\x94");
            const bool blood_eff = (!is_ammo && row.meta && row.meta->blood_restored > 0);
            std::snprintf(id, sizeof(id), "br.ref%d", slot);
            canvas.text(id, eff_s.c_str(), mf.x(kColEffect), rcy,
                        mul_alpha(blood_eff ? kInkBlood : (no_eff ? kInkThird : kInkSecond), alpha * row_dim),
                        sub_px, text, 400, 0, 0, 1, Z + 7, 0.0f, 1.0f, false, list_clip);

            std::string price_s = (row.price > 0) ? format_money(row.price) : std::string("\xE2\x80\x94");
            uint32_t price_col = theme::kGiltCaption;
            if (!is_loot && !selling_ && row.price > state_.player_money) price_col = kInkBlood;
            else if (!can_trade) price_col = kInkThird;
            std::snprintf(id, sizeof(id), "br.rvl%d", slot);
            canvas.text(id, price_s.c_str(), mf.x(kPadR), rcy,
                        mul_alpha(price_col, alpha), sub_px, text, 700, 0, 2, 1, Z + 7, 0.0f, 1.0f, false, list_clip);
        }
    }

    if (static_cast<int>(rows_.size()) > vis_rows) {
        const float sb_x = mf.x(kRowX1 + 2.0f);
        canvas.box("br.sb.tr", sb_x, vp_y0, mf.dw(2.0f), vp_h, mul_alpha(0xC9A35C1Cu, alpha), 0, Z + 8);
        const float ratio = static_cast<float>(vis_rows) / static_cast<float>(rows_.size());
        const float th = std::max(mf.dh(32.0f), vp_h * ratio);
        const int max_s = std::max(1, static_cast<int>(rows_.size()) - vis_rows);
        const float ty = vp_y0 + (vp_h - th) * (static_cast<float>(scroll_) / static_cast<float>(max_s));
        canvas.box("br.sb.th", sb_x, ty, mf.dw(2.0f), th, mul_alpha(0xC9A35CA0u, alpha), 0, Z + 9);
    }

    // 6. Signature SkyUI 2-way Switcher at bottom of left panel (Merchant/Container <> Player)
    const float sw_top = Y(kSwitcherY);
    const float sw_h   = mf.dh(kPanelB - kSwitcherY);
    const float sw_cy  = sw_top + sw_h * 0.50f;
    const float mid_x  = (kPanelX + kPanelR) * 0.5f;
    canvas.box("br.sw.hr", mf.x(kPanelX + 12.0f), sw_top, mf.dw(kPanelR - kPanelX - 24.0f), mf.dh(1.0f),
               mul_alpha(0xC9A35C4Cu, alpha), 0, Z + 8);
    canvas.line("br.sw.vd", mf.x(mid_x), sw_top + mf.dh(14.0f), mf.x(mid_x), sw_top + sw_h - mf.dh(14.0f),
                mul_alpha(0xC9A35C44u, alpha), 1, Z + 8);
    canvas.diamond("br.sw.dm", mf.x(mid_x), sw_cy, mf.dh(5.5f),
                   mul_alpha(0x160E10F0u, alpha), mul_alpha(theme::kGilt, alpha), Z + 10);

    const std::string merch_title = upper_copy(prettify_merchant_name(state_.merchant_name, is_loot));
    const std::string play_title  = upper_copy(player_name_.empty() ? "Fledgling" : player_name_);

    struct SwitchSide { const char* id; const char* tid; const char* sid; const char* bar;
                        float x0; float x1; bool active; const char* name; const char* sub; };
    const SwitchSide sides[2] = {
        {"br.side.0", "br.s0.t", "br.s0.s", "br.s0.b", kPanelX + 8.0f, mid_x - 8.0f, !selling_, merch_title.c_str(),
         is_loot ? "TAKE FROM CONTAINER" : "BUY FROM MERCHANT"},
        {"br.side.1", "br.s1.t", "br.s1.s", "br.s1.b", mid_x + 8.0f,   kPanelR - 8.0f, selling_, play_title.c_str(),
         is_loot ? "STORE IN CONTAINER" : "SELL YOUR ITEMS"},
    };
    for (int i = 0; i < 2; ++i) {
        const auto& sd = sides[i];
        const bool hov = (hovered_id_ == sd.id);
        const float cx_ref = (sd.x0 + sd.x1) * 0.5f;
        canvas.box(sd.id, mf.x(sd.x0), sw_top + mf.dh(4.0f), mf.dw(sd.x1 - sd.x0), sw_h - mf.dh(8.0f),
                   sd.active ? mul_alpha(0xC9A35C22u, alpha) : (hov ? mul_alpha(0xC9A35C10u, alpha) : 0x00000000u),
                   0, Z + 7, mf.dh(2.0f));
        canvas.clickable(sd.id, true);

        const uint32_t tc = sd.active ? 0xFFF5E4FFu : (hov ? theme::kGiltCaption : mul_alpha(kInkSecond, 0.62f));
        const uint32_t sc = sd.active ? theme::kGilt : mul_alpha(kInkThird, 0.68f);
        canvas.text(sd.tid, sd.name, mf.x(cx_ref), sw_cy - mf.dh(8.0f), mul_alpha(tc, alpha),
                    mf.font(18.0f), caps, 700, 0, 1, 1, Z + 9);
        canvas.text(sd.sid, sd.sub, mf.x(cx_ref), sw_cy + mf.dh(14.0f), mul_alpha(sc, alpha),
                    mf.font(10.5f), caps, 700, 0, 1, 1, Z + 9);
        if (sd.active) {
            canvas.box(sd.bar, mf.x(cx_ref - 68.0f), sw_top + sw_h - mf.dh(4.0f), mf.dw(136.0f), mf.dh(2.0f),
                       mul_alpha(theme::kGilt, alpha), 0, Z + 10);
        }
    }
    } // end LayoutSlot::InvList

    // 7. Right Side: Live 3D Item Turntable + Smoked-Obsidian Item Detail Card
    const BarterRow* sel_row = (selected_ >= 0 && selected_ < static_cast<int>(rows_.size()))
        ? &rows_[static_cast<size_t>(selected_)] : nullptr;
    const ItemCatalogMeta* sm = sel_row ? sel_row->meta : nullptr;

    update_3d_scene(canvas.viewport(), sm, sel_row && (sel_row->flags & BLSE_BARTER_ITEM_AMMO) != 0, dt, alpha);

    if (sel_row) {
        if (!scene_active_) {
            LayoutTransformScope stage_lsc(canvas, LayoutSlot::InvStage, layout_);
            draw_chrome(canvas, "br.ins.bl", chrome::k_backlight,
                        mf.x(kStageCx - 230.0f), Y(150.0f), mf.dw(460.0f), mf.dh(360.0f),
                        mul_alpha(0xFFFFFFFFu, alpha * 0.55f), Z + 2);
            if (const ItemAtlasEntry* atl = find_item_atlas_uv(sel_row->classname.c_str())) {
                const uint32_t card_tint = (find_weapon_meta(sel_row->classname.c_str()) != nullptr) ? 0xE6C47AFFu : 0xF5EBD8FFu;
                draw_item_pic(canvas, mf, "br.ins.ic", *atl, mf.x(kStageCx), Y(322.0f), 340.0f, 170.0f,
                              mul_alpha(card_tint, alpha), Z + 6);
            } else {
                const ItemCategory ic = sm ? sm->category : ItemCategory::Papers;
                draw_chrome(canvas, "br.ins.ic", cat_icon_uv(ic),
                            mf.x(kStageCx - 64.0f), Y(258.0f), mf.dw(128.0f), mf.dh(128.0f),
                            mul_alpha(0xFFFFFFFFu, alpha * 0.85f), Z + 6);
            }
        }

        const bool is_ammo = (sel_row->flags & BLSE_BARTER_ITEM_AMMO) != 0;
        const bool can_trade = (sel_row->flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0;
        const bool is_full = (sel_row->flags & BLSE_BARTER_ITEM_FULL) != 0;
        const bool is_eq = (sel_row->flags & BLSE_BARTER_ITEM_EQUIPPED) != 0;

        struct StatCol { const char* label; std::string val; uint32_t col; };
        std::vector<StatCol> stats;
        if (is_ammo) {
            stats.push_back({"TYPE", "Ammunition", theme::kBone});
            if (sel_row->max_count > 0) {
                char ab[32];
                std::snprintf(ab, sizeof(ab), "%d / %d", sel_row->ammo_have, sel_row->max_count);
                stats.push_back({"CARRIED", ab, is_full ? kInkBlood : theme::kBone});
            }
        } else if (sm && sm->dmg_num > 0) {
            stats.push_back({"DAMAGE", std::to_string(sm->dmg_num) + " " + (sm->dmg_type.empty() ? "Lethal" : sm->dmg_type),
                             theme::kBone});
            if (sm->range_ft > 0) stats.push_back({"RANGE", std::to_string(sm->range_ft), theme::kBone});
            else if (sm->attack_rate > 0.0f) {
                char rbuf[16];
                std::snprintf(rbuf, sizeof(rbuf), "%.2fs", sm->attack_rate);
                stats.push_back({"RATE", rbuf, theme::kBone});
            }
        } else if (sm && sm->armor_rating > 0) {
            stats.push_back({"ARMOR", "+" + std::to_string(sm->armor_rating), theme::kBone});
            stats.push_back({"DEXTERITY", sm->dex_penalty < 0 ? std::to_string(sm->dex_penalty) : "0",
                             sm->dex_penalty < 0 ? kInkBlood : theme::kBone});
        } else if (sm && sm->blood_restored > 0) {
            stats.push_back({"RESTORES", "+" + std::to_string(sm->blood_restored) + " Blood", kInkBlood});
        } else if (sm) {
            stats.push_back({"TYPE", sm->type_label, theme::kBone});
        }

        const uint32_t pcol = (!is_loot && !selling_ && sel_row->price > state_.player_money)
            ? kInkBlood : (can_trade ? theme::kGilt : kInkThird);
        stats.push_back({is_loot ? "VALUE" : (selling_ ? "SELL VALUE" : "PRICE"),
                         sel_row->price > 0 ? format_money(sel_row->price) : std::string("\xE2\x80\x94"),
                         pcol});
        const int n_stats = std::min<int>(static_cast<int>(stats.size()), 4);

        const char* status = nullptr;
        uint32_t status_col = theme::kGiltCaption;
        if (is_loot) {
            if (!selling_ && is_full) { status = "Maximum Carried"; status_col = kInkBlood; }
            else if (selling_ && is_eq) { status = "Equipped \xE2\x80\x94 Unequip to Store"; status_col = kInkBlood; }
            else if (selling_ && !can_trade) { status = "Cannot Be Stored"; status_col = kInkBlood; }
        } else if (!selling_) {
            if (sel_row->carried) { status = "Already Carried"; status_col = kInkBlood; }
            else if (is_full) { status = "Maximum Carried"; status_col = kInkBlood; }
            else if (sel_row->price > state_.player_money) { status = "Cannot Afford"; status_col = kInkBlood; }
            else if (sel_row->count > 1) { status = "In Stock"; }
        } else {
            if (is_eq) { status = "Equipped \xE2\x80\x94 Unequip to Sell"; status_col = kInkBlood; }
            else if (!can_trade) { status = "Merchant Will Not Buy"; status_col = kInkBlood; }
        }

        constexpr float kCardW = 700.0f;
        const float card_x0 = kStageCx - kCardW * 0.5f;
        const float pad = 28.0f;
        const float title_h = 30.0f;
        const float status_h = status ? 22.0f : 0.0f;
        const float rule_gap = 22.0f;
        const float stats_h = n_stats > 0 ? 64.0f : 0.0f;
        const int desc_px = mf.font(18.0f);
        const float desc_ls = 1.12f;
        const float desc_wrap = kCardW - 88.0f;
        const char* desc_txt = (sm && is_ammo && !sm->ammo_description.empty())
            ? sm->ammo_description.c_str()
            : ((sm && !sm->description.empty()) ? sm->description.c_str() : "No description available.");
        float desc_h = 0.0f;
        if (show_item_descriptions_) {
            desc_h = 3.0f * 24.0f;
            float w = 0.0f, h = 0.0f;
            if (canvas.measure_text(desc_txt, desc_px, text, 400, 0, w, h, mf.dw(desc_wrap), desc_ls) && h > 0.0f) {
                desc_h = h * mf.h / mf.fit;
            }
            const float desc_max = 4.0f * 18.0f * MenuFrame::kEmToCell * desc_ls;
            desc_h = std::min(desc_h, desc_max);
        }
        const float desc_block = show_item_descriptions_ ? (14.0f + desc_h) : 0.0f;
        const float card_h = pad + title_h + status_h + rule_gap + stats_h + desc_block + pad;
        const float card_y0 = kPanelB - card_h;

        LayoutTransformScope detail_lsc(canvas, LayoutSlot::InvDetail, layout_);
        draw_panel_frame(canvas, mf, "br.card", mf.x(card_x0), Y(card_y0), mf.dw(kCardW), mf.dh(card_h), alpha, Z + 2, 64.0f);

        std::string card_title = upper_copy(sel_row->display_name);
        if (sel_row->count > 1) card_title += "  (" + std::to_string(sel_row->count) + ")";
        float cy = card_y0 + pad + title_h * 0.5f;
        canvas.text("br.ins.nm", card_title.c_str(), mf.x(kStageCx), Y(cy), mul_alpha(theme::kBone, alpha),
                    mf.font(24.0f), caps, 700, 0, 1, 1, Z + 8);
        cy += title_h * 0.5f;
        if (status) {
            canvas.text("br.ins.stt", status, mf.x(kStageCx), Y(cy + 11.0f), mul_alpha(status_col, alpha * 0.92f),
                        mf.font(17.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 8);
            cy += status_h;
        }
        cy += rule_gap * 0.5f;
        canvas.needle_rule("br.ins.rl", mf.x(kStageCx), Y(cy), mf.dw(120.0f), mf.dw(200.0f), alpha, theme::kGilt, Z + 7);
        cy += rule_gap * 0.5f;

        if (n_stats > 0) {
            const float col_w = std::min(164.0f, (kCardW - 80.0f) / static_cast<float>(n_stats));
            const float start_x = kStageCx - col_w * static_cast<float>(n_stats) * 0.5f;
            for (int i = 0; i < n_stats; ++i) {
                const StatCol& st = stats[static_cast<size_t>(i)];
                const float scx = start_x + (static_cast<float>(i) + 0.5f) * col_w;
                char id[32];
                std::snprintf(id, sizeof(id), "br.st.l%d", i);
                canvas.text(id, st.label, mf.x(scx), Y(cy + 16.0f), mul_alpha(kLabel, alpha * 0.78f),
                            mf.font(11.5f), caps, 700, 0, 1, 1, Z + 7);
                std::snprintf(id, sizeof(id), "br.st.v%d", i);
                canvas.text(id, st.val.c_str(), mf.x(scx), Y(cy + 43.0f), mul_alpha(st.col, alpha),
                            mf.font(st.val.size() > 10 ? 19.0f : 22.0f), text, 700, 0, 1, 1, Z + 7);
            }
            cy += stats_h;
        }
        if (show_item_descriptions_) {
            cy += 14.0f;
            const ClipRect desc_clip{true, mf.x(card_x0 + 40.0f), Y(cy - 2.0f), mf.dw(kCardW - 80.0f), mf.dh(desc_h + 4.0f)};
            canvas.text("br.ins.ds", desc_txt, mf.x(card_x0 + 44.0f), Y(cy),
                        mul_alpha(theme::kToastDetail, alpha * 0.92f), desc_px,
                        text, 400, 0, 0, 0, Z + 7, mf.dw(desc_wrap), desc_ls, false, desc_clip);
        }
    }

    // 8. Bottom Bar: Action prompts on left, trade feedback center, Money (+ live Delta in Shop) on right
    const float bar_y = mf.y(1012.0f);
    const float bar_cy = mf.y(1046.0f);
    canvas.box("br.bar.bg", 0.0f, bar_y, 1.0f, 1.0f - bar_y, mul_alpha(0x070506E4u, alpha), 0, Z + 12);
    canvas.box("br.bar.ln", 0.0f, bar_y, 1.0f, mf.dh(1.0f), mul_alpha(0xC9A35C30u, alpha), 0, Z + 13);

    const bool can_act = sel_row && ((sel_row->flags & BLSE_BARTER_ITEM_CAN_TRADE) != 0);
    float px = 64.0f;
    const char* primary_lbl = is_loot ? (selling_ ? "Store" : "Take") : (selling_ ? "Sell" : "Buy");
    px = draw_key_prompt(canvas, mf, "br.ka1", "br.act.trade", "E", primary_lbl, px, bar_cy, alpha,
                         can_act, hovered_id_ == "br.act.trade", text, Z + 14);
    if (is_loot && !selling_) {
        px = draw_key_prompt(canvas, mf, "br.ka1b", "br.act.all", "R", "Take All", px, bar_cy, alpha,
                             state_.merchant_count > 0, hovered_id_ == "br.act.all", text, Z + 14);
    }
    const char* switch_lbl = is_loot
        ? (selling_ ? "Switch to Container" : "Switch to Store")
        : (selling_ ? "Switch to Buy" : "Switch to Sell");
    px = draw_key_prompt(canvas, mf, "br.ka2", "br.act.sw", "Tab", switch_lbl,
                         px, bar_cy, alpha, true, hovered_id_ == "br.act.sw", text, Z + 14);
    px = draw_key_prompt(canvas, mf, "br.ka3", nullptr, "A/D", "Category", px, bar_cy, alpha * 0.82f,
                         true, false, text, Z + 14);
    draw_key_prompt(canvas, mf, "br.ka4", "br.act.exit", "Esc", "Exit", px, bar_cy, alpha * 0.90f,
                    true, hovered_id_ == "br.act.exit", text, Z + 14);

    if (!feedback_msg_.empty() && feedback_timer_ > 0.0f) {
        canvas.text("br.fb", feedback_msg_.c_str(), mf.x(1080.0f), bar_cy,
                    mul_alpha(feedback_is_error_ ? kInkBlood : theme::kGilt, alpha),
                    mf.font(18.0f), text, 400, BLSE_FONT_ITALIC, 1, 1, Z + 16);
    }

    const int lbl_px = mf.font(12.0f);
    const int val_px = mf.font(21.0f);
    float rx = 1856.0f;
    if (!is_loot && sel_row && sel_row->price > 0) {
        const std::string delta_s = selling_
            ? ("(+" + format_money(sel_row->price) + ")")
            : ("(-" + format_money(sel_row->price) + ")");
        const uint32_t dcol = selling_
            ? (can_act ? kInkGreen : kInkThird)
            : (can_act ? theme::kGiltCaption : kInkBlood);
        canvas.text("br.ft.dl", delta_s.c_str(), mf.x(rx), bar_cy, mul_alpha(dcol, alpha),
                    mf.font(18.0f), text, 700, 0, 2, 1, Z + 16);
        rx -= text_w_ref(canvas, mf, delta_s.c_str(), mf.font(18.0f), text, 700) + 12.0f;
    }
    const std::string money_s = format_money(state_.player_money);
    canvas.text("br.ft.mn", money_s.c_str(), mf.x(rx), bar_cy, mul_alpha(theme::kGilt, alpha),
                val_px, text, 700, 0, 2, 1, Z + 16);
    rx -= text_w_ref(canvas, mf, money_s.c_str(), val_px, text, 700) + 10.0f;
    canvas.text("br.ft.ml", "MONEY", mf.x(rx), bar_cy, mul_alpha(kLabel, alpha * 0.78f),
                lbl_px, caps, 700, 0, 2, 1, Z + 16);
}

} // namespace giltui
