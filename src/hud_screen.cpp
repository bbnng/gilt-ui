#include "hud_screen.h"
#include "lang.h"
#include "ui_kit.h"
#include "weapon_icon_bounds.h"
#include "weapon_icons.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {

namespace {

uint32_t toast_accent_color(ToastKind kind) {
    switch (kind) {
        case ToastKind::Quest:      return theme::kGiltCaption;
        case ToastKind::Experience: return theme::kGilt;
        case ToastKind::Masquerade: return theme::kAlarm;
        case ToastKind::Alert:      return theme::kAlarm;
        case ToastKind::Humanity:   return theme::kBone;
        case ToastKind::Item:       return theme::kGilt;
        default:                    return theme::kBoneDim;
    }
}

// Smooth fade-in (0.15s) and fade-out (fade_out_s) envelope for contextual timers.
float fade_in_out(float remaining, float total_dur, float fade_in_s, float fade_out_s) {
    if (remaining <= 0.0f) return 0.0f;
    float elapsed = total_dur - remaining;
    float a_in  = (fade_in_s > 0.0f) ? clampf(elapsed / fade_in_s, 0.0f, 1.0f) : 1.0f;
    float a_out = (fade_out_s > 0.0f) ? clampf(remaining / fade_out_s, 0.0f, 1.0f) : 1.0f;
    return std::min(a_in, a_out);
}

bool is_natural_weapon_class(const char* cls) {
    if (!cls || !cls[0]) return true;
    return std::strstr(cls, "unarmed") != nullptr ||
           std::strstr(cls, "fists") != nullptr ||
           std::strstr(cls, "claws") != nullptr ||
           std::strstr(cls, "zombie") != nullptr ||
           std::strstr(cls, "werewolf") != nullptr ||
           std::strstr(cls, "gargoyle") != nullptr;
}

bool is_weapon_sheathed(const char* cls) {
    if (!cls || !cls[0]) return true;
    return std::strcmp(cls, "item_w_unarmed") == 0 ||
           std::strcmp(cls, "item_w_hands") == 0;
}

// Where a weapon icon goes so every weapon looks the same size: its visible part gets the same area
// (target_px squared, in 1080p pixels), but never wider than max_w_px or taller than max_h_px. The
// visible part's right edge sits at `right` and its middle at `cy`.
struct IconPlacement {
    float x, y, w, h;   // the whole sprite
    float vis_w, vis_h; // its visible part
};
IconPlacement place_weapon_icon(const UiViewport& vp, const char* cls, float anchor_x, float cy,
                                float target_px, float max_w_px, float max_h_px, bool left_anchor = false) {
    constexpr float kIconW = 512.0f, kIconH = 256.0f;
    const WeaponIconBounds* b = find_weapon_bounds(cls);
    const float x0 = b ? b->x0 : 0.25f, y0 = b ? b->y0 : 0.1f;
    const float x1 = b ? b->x1 : 0.98f, y1 = b ? b->y1 : 0.9f;
    const float bw = (x1 - x0) * kIconW, bh = (y1 - y0) * kIconH;
    const float s = std::min({ target_px / std::sqrt(bw * bh), max_w_px / bw, max_h_px / bh });
    IconPlacement p;
    p.w = vp.rx(kIconW * s);
    p.h = vp.ry(kIconH * s);
    p.vis_w = vp.rx(bw * s);
    p.vis_h = vp.ry(bh * s);
    // When left_anchor (horizontally flipped UVs), visible content occupies [1 - x1, 1 - x0] of p.w.
    p.x = left_anchor ? (anchor_x - p.w * (1.0f - x1)) : (anchor_x - p.w * x1);
    p.y = cy - p.h * (y0 + y1) * 0.5f;
    return p;
}

void slot_flips(const LayoutConfig* cfg, LayoutSlot slot, bool& flip_x, bool& flip_y) {
    if (cfg) {
        const auto& tr = cfg->get(slot);
        flip_x = tr.flip_x;
        flip_y = tr.flip_y;
    } else {
        flip_x = false;
        flip_y = false;
    }
}

} // namespace

void HudScreen::glide_shadow(ShadowBox& shown, const ShadowBox& target) const {
    if (!target.valid) { shown.valid = false; return; }
    if (!shown.valid) { shown = target; return; }
    // Glide toward the content box; snap when within a fraction of a pixel so a calm HUD stays still.
    auto glide = [&](float& v, float t, float px) {
        v = exp_lerp(v, t, 14.0f, frame_dt_);
        if (std::fabs(v - t) < px) v = t;
    };
    const float px_x = 0.3f / 1920.0f, px_y = 0.3f / 1080.0f;
    glide(shown.x0, target.x0, px_x);
    glide(shown.x1, target.x1, px_x);
    glide(shown.y0, target.y0, px_y);
    glide(shown.y1, target.y1, px_y);
}

void HudScreen::reset() {
    initialized_ = false;
    clock_ = 0.0f;
    hp_smooth_ = 1.0f;
    hp_trail_ = 1.0f;
    blood_smooth_ = 1.0f;
    blood_trail_ = 1.0f;
    hp_slosh_ = 0.0f;
    blood_slosh_ = 0.0f;
    last_hp_ = -1;
    last_blood_ = -1;
    last_masq_ = -1;
    last_hum_ = -1;
    last_clip_ = -1;
    last_weapon_class_.clear();
    last_active_disc_.clear();
    last_selected_disc_.clear();
    calm_timer_ = 0.0f;
    hp_change_timer_ = 0.0f;
    blood_change_timer_ = 0.0f;
    masq_change_timer_ = 0.0f;
    hum_change_timer_ = 0.0f;
    weapon_switch_timer_ = 0.0f;
    weapon_name_timer_ = 0.0f;
    disc_end_timer_ = 0.0f;
    ending_disc_.clear();
    ending_disc_level_ = 0;
    hp_cluster_alpha_ = 1.0f;
    blood_cluster_alpha_ = 1.0f;
    weapon_cluster_alpha_ = 1.0f;
    dynamic_bars_alpha_ = 1.0f;
    dynamic_combat_alpha_ = 1.0f;
    ammo_alpha_ = 0.0f;
    disc_caption_alpha_ = 0.0f;
    disc_ready_alpha_ = 0.0f;
    stealth_alpha_ = 0.0f;
    stealth_open_ = 0.0f;
    stealth_detected_ = 0.0f;
    target_alpha_ = 0.0f;
    last_shown_clip_ = 0;
    last_shown_reserve_ = 0;
    last_shown_mag_ = 0;
    last_target_.clear();
    toasts_.clear();
    wlist_in_ = WeaponListView{};
    wlist_ = WeaponListView{};
    wlist_alpha_ = 0.0f;
    wlist_hl_pos_ = -1.0f;
    subs_ = SubtitleView{};
    sub_tracks_.clear();
    sub_cache_.clear();
    status_effects_.clear();
    tut_in_ = TutorialPopupView{};
    tut_shown_ = TutorialPopupView{};
    tut_alpha_ = 0.0f;
    interactable_in_ = false;
    stealth_kill_in_ = false;
    npc_target_in_ = false;
    aiming_in_ = false;
    note_open_in_ = false;
    crosshair_alpha_ = 1.0f;
    interact_ring_alpha_ = 0.0f;
    execute_alpha_ = 0.0f;
    pickup_in_ = PickupPromptView{};
    pickup_shown_ = PickupPromptView{};
    pickup_alpha_ = 0.0f;
    dynamic_bars_alpha_ = 1.0f;
    dynamic_combat_alpha_ = 1.0f;
    feed_in_ = FeedingBarView{};
    feed_alpha_ = 0.0f;
    feed_hold_timer_ = 0.0f;
    feed_smooth_ = 0.0f;
    feed_trail_ = 0.0f;
    feed_slosh_ = 0.0f;
    feed_max_shown_ = 10;
    feed_was_active_ = false;
    prog_in_ = ProgressBarView{};
    prog_shown_ = ProgressBarView{};
    prog_alpha_ = 0.0f;
    prog_smooth_ = 0.0f;
    prog_hold_timer_ = 0.0f;
    prog_was_active_ = false;
    prog_prev_live_ = false;
    prog_result_state_ = 0;
    quest_banners_.clear();
    humanity_lost_active_ = false;
    humanity_lost_first_frame_ = false;
    humanity_lost_age_ = 0.0f;
    vitals_shadow_ = ShadowBox{};
    combat_shadow_ = ShadowBox{};
    wlist_shadow_ = ShadowBox{};
}

void HudScreen::set_fonts(const char* display_face, const char* detail_face) {
    if (display_face && display_face[0]) font_display_ = display_face;
    if (detail_face && detail_face[0]) font_detail_ = detail_face;
}

void HudScreen::trigger_humanity_lost() {
    // Deduplicate stat_changed toast + snapshot diff arriving within the same half-second.
    if (humanity_lost_active_ && humanity_lost_age_ < 0.50f) return;
    humanity_lost_active_ = true;
    humanity_lost_first_frame_ = true;
    humanity_lost_age_ = 0.0f;
}

void HudScreen::push_toast(const HudToastMsg& msg) {
    const ToastKind kind = static_cast<ToastKind>(msg.kind);
    if (kind == ToastKind::Humanity) {
        std::string low = msg.title;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low.find("lost") != std::string::npos) {
            trigger_humanity_lost();
            return;
        }
    }
    // Refresh an identical active toast instead of stacking duplicates (e.g. tapping a locked door).
    for (auto& existing : toasts_) {
        if (existing.kind == kind && existing.title == msg.title && existing.detail == msg.detail) {
            existing.age = std::min(existing.age, 0.28f); // stay fully faded in and reset hold duration
            return;
        }
    }
    ActiveToast t;
    t.kind = kind;
    t.title = msg.title;
    t.detail = msg.detail;
    t.age = 0.0f;
    t.duration = (t.kind == ToastKind::Masquerade || t.kind == ToastKind::Humanity) ? 6.0f : 4.0f;
    toasts_.push_front(std::move(t));
    while (toasts_.size() > 3) {
        toasts_.pop_back();
    }
}

void HudScreen::push_quest_banner(QuestBannerKind kind, const std::string& title,
                                  const std::string& objective, const std::string& reward_text) {
    if (title.empty() && objective.empty()) return;
    if (!quest_banners_.empty()) {
        const auto& last = quest_banners_.back();
        if (last.kind == kind && last.title == title && last.objective == objective) return;
    }
    QuestBannerEntry e;
    e.kind = kind;
    e.title = title;
    e.objective = objective;
    e.reward_text = reward_text;
    e.age = 0.0f;
    quest_banners_.push_back(std::move(e));
    while (quest_banners_.size() > 8) {
        quest_banners_.pop_front();
    }
}

void HudScreen::set_demo_mode(bool enabled) {
    demo_mode_ = enabled;
    if (enabled) {
        HudToastMsg t1{};
        t1.kind = static_cast<int32_t>(ToastKind::Quest);
        std::strncpy(t1.title, "QUEST UPDATED", sizeof(t1.title) - 1);
        std::strncpy(t1.detail, "Surf's Up \xE2\x80\x93 Santa Monica", sizeof(t1.detail) - 1);
        push_toast(t1);

        HudToastMsg t2{};
        t2.kind = static_cast<int32_t>(ToastKind::Experience);
        std::strncpy(t2.title, "+2 EXPERIENCE", sizeof(t2.title) - 1);
        std::strncpy(t2.detail, "14 Total", sizeof(t2.detail) - 1);
        push_toast(t2);
    }
}

void HudScreen::build_demo_snapshot(HudSnapshot& out) const {
    out.in_level = 1;
    out.max_health = 100;
    out.health = 74;
    out.max_blood = 15;
    out.blood = 10;
    out.humanity = 7;
    out.masquerade_violations = 1;
    out.xp = 14;
    out.money = 340;
    float s = 0.5f + 0.5f * std::sin(clock_ * 0.9f);
    out.stealth_meter = static_cast<int32_t>(30.0f + s * 65.0f);
    out.stealth_level = (out.stealth_meter > 82) ? 2 : (out.stealth_meter > 45 ? 1 : 0);
    out.crouched = 1;
    out.combat_state = (out.stealth_level == 2) ? static_cast<int32_t>(CombatState::Combat)
                                                : static_cast<int32_t>(CombatState::Alert);
    std::strncpy(out.active_disc, "celerity", sizeof(out.active_disc) - 1);
    out.active_disc_level = 3;
    out.disc_duration = 12.0f;
    out.disc_remaining = 8.4f;
    out.is_melee = 0;
    out.ammo_clip = 5;
    out.ammo_mag_size = 5;
    out.ammo_reserve = 22;
    std::strncpy(out.weapon_class, "item_w_ithaca_m_37", sizeof(out.weapon_class) - 1);
    std::strncpy(out.weapon_name, "Ithaca M37", sizeof(out.weapon_name) - 1);
    std::strncpy(out.look_target, "Jeanette Voerman", sizeof(out.look_target) - 1);
}

void HudScreen::update_and_draw(UiCanvas& canvas, const HudSnapshot& live_snap, float dt,
                                bool paused_by_menu, bool suppressed_by_game) {
    dt = clampf(dt, 0.0f, 0.1f);
    clock_ += dt;
    frame_dt_ = dt;

    HudSnapshot snap = live_snap;
    if (demo_mode_) {
        build_demo_snapshot(snap);
    }
    if (!snap.in_level) {
        return;
    }

    float hp_target = snap.max_health > 0
        ? clampf(static_cast<float>(snap.health) / static_cast<float>(snap.max_health), 0.0f, 1.0f)
        : 0.0f;
    float blood_target = snap.max_blood > 0
        ? clampf(static_cast<float>(snap.blood) / static_cast<float>(snap.max_blood), 0.0f, 1.0f)
        : 0.0f;

    bool any_event = false;
    if (!initialized_) {
        hp_smooth_ = hp_trail_ = hp_target;
        blood_smooth_ = blood_trail_ = blood_target;
        last_hp_ = snap.health;
        last_blood_ = snap.blood;
        last_masq_ = snap.masquerade_violations;
        last_hum_ = snap.humanity;
        last_clip_ = snap.ammo_clip;
        last_weapon_class_ = snap.weapon_class;
        last_active_disc_ = snap.active_disc;
        last_selected_disc_ = snap.selected_disc;
        bool has_ammo_now = (snap.weapon_class[0] != '\0') && !snap.is_melee && (snap.ammo_clip >= 0 || snap.ammo_reserve >= 0);
        ammo_alpha_ = has_ammo_now ? 1.0f : 0.0f;
        if (has_ammo_now) {
            last_shown_clip_ = std::max(0, snap.ammo_clip);
            last_shown_reserve_ = std::max(0, snap.ammo_reserve);
            last_shown_mag_ = snap.ammo_mag_size;
        }
        disc_ready_alpha_ = (snap.selected_disc[0] != '\0') ? 0.92f : 0.0f;
        disc_caption_alpha_ = (snap.active_disc[0] != '\0' || snap.selected_disc[0] != '\0') ? 1.0f : 0.0f;
        calm_timer_ = 0.0f;
        initialized_ = true;
    } else {
        if (snap.health != last_hp_) {
            last_hp_ = snap.health;
            hp_change_timer_ = 3.25f; // 0.15s in + 2.5s hold + 0.6s out
            any_event = true;
        }
        if (snap.blood != last_blood_) {
            last_blood_ = snap.blood;
            blood_change_timer_ = 3.25f;
            any_event = true;
        }
        if (snap.masquerade_violations != last_masq_) {
            last_masq_ = snap.masquerade_violations;
            masq_change_timer_ = 6.15f;
            any_event = true;
        }
        if (snap.humanity != last_hum_) {
            last_hum_ = snap.humanity;
            hum_change_timer_ = 6.15f;
            any_event = true;
        }
        if (snap.ammo_clip != last_clip_) {
            last_clip_ = snap.ammo_clip;
            any_event = true;
        }
        if (last_weapon_class_ != snap.weapon_class) {
            last_weapon_class_ = snap.weapon_class;
            weapon_switch_timer_ = 0.25f;
            weapon_name_timer_ = (snap.weapon_name[0] != '\0') ? 2.85f : 0.0f; // 0.15s in + 2.2s hold + 0.5s out
            any_event = true;
        }
        if (last_active_disc_ != snap.active_disc) {
            if (!last_active_disc_.empty() && snap.active_disc[0] == '\0') {
                ending_disc_ = last_active_disc_;
                disc_end_timer_ = 0.35f;
            }
            last_active_disc_ = snap.active_disc;
            if (snap.active_disc_level > 0) ending_disc_level_ = snap.active_disc_level;
            any_event = true;
        }
        if (last_selected_disc_ != snap.selected_disc) {
            last_selected_disc_ = snap.selected_disc;
            any_event = true;
        }

        const float hp_before = hp_smooth_;
        const float blood_before = blood_smooth_;
        hp_smooth_ = exp_lerp(hp_smooth_, hp_target, 14.0f, dt);
        hp_trail_  = (hp_trail_ < hp_smooth_) ? hp_smooth_ : exp_lerp(hp_trail_, hp_smooth_, 3.5f, dt);

        blood_smooth_ = exp_lerp(blood_smooth_, blood_target, 12.0f, dt);
        blood_trail_  = (blood_trail_ < blood_smooth_) ? blood_smooth_ : exp_lerp(blood_trail_, blood_smooth_, 3.2f, dt);

        // Fluid slosh: kicked by how fast the level moves, then settles over ~1.5s.
        if (dt > 0.0f) {
            const float hp_dv = std::fabs(hp_smooth_ - hp_before);
            const float bp_dv = std::fabs(blood_smooth_ - blood_before);
            if (hp_slosh_ > 0.0f || blood_slosh_ > 0.0f || hp_dv > 0.0f || bp_dv > 0.0f) {
                const float decay = std::exp(-1.8f * dt);
                if (hp_slosh_ > 0.0f || hp_dv > 0.0f) {
                    hp_slosh_ = std::max(hp_slosh_ * decay, std::min(1.0f, hp_dv / dt * 0.6f));
                    if (hp_slosh_ < 0.0005f) hp_slosh_ = 0.0f;
                }
                if (blood_slosh_ > 0.0f || bp_dv > 0.0f) {
                    blood_slosh_ = std::max(blood_slosh_ * decay, std::min(1.0f, bp_dv / dt * 0.6f));
                    if (blood_slosh_ < 0.0005f) blood_slosh_ = 0.0f;
                }
            }
        }
    }

    hp_change_timer_     = std::max(0.0f, hp_change_timer_ - dt);
    blood_change_timer_  = std::max(0.0f, blood_change_timer_ - dt);
    masq_change_timer_   = std::max(0.0f, masq_change_timer_ - dt);
    hum_change_timer_    = std::max(0.0f, hum_change_timer_ - dt);
    weapon_switch_timer_ = std::max(0.0f, weapon_switch_timer_ - dt);
    weapon_name_timer_   = std::max(0.0f, weapon_name_timer_ - dt);
    disc_end_timer_      = std::max(0.0f, disc_end_timer_ - dt);

    bool is_alert_or_combat = (snap.combat_state != static_cast<int32_t>(CombatState::Normal)) ||
                              (snap.stealth_level > 0);
    bool is_low_vitals = (hp_target < 0.995f) || (snap.blood <= 2);
    if (any_event || is_alert_or_combat || is_low_vitals || demo_mode_) {
        calm_timer_ = 0.0f;
    } else {
        calm_timer_ += dt;
    }

    bool calm_dim = (calm_timer_ >= 6.0f);
    float speed_a = calm_dim ? 2.5f : 16.0f;
    hp_cluster_alpha_     = exp_lerp(hp_cluster_alpha_,     calm_dim ? 0.70f : 1.0f, speed_a, dt);
    blood_cluster_alpha_  = exp_lerp(blood_cluster_alpha_,  calm_dim ? 0.85f : 1.0f, speed_a, dt);
    weapon_cluster_alpha_ = exp_lerp(weapon_cluster_alpha_, calm_dim ? 0.60f : 1.0f, speed_a, dt);

    // Smooth ammo stack fade (no instant vanish on switching to melee)
    bool has_ammo_now = (snap.weapon_class[0] != '\0') && !snap.is_melee && (snap.ammo_clip >= 0 || snap.ammo_reserve >= 0);
    if (has_ammo_now) {
        last_shown_clip_ = std::max(0, snap.ammo_clip);
        last_shown_reserve_ = std::max(0, snap.ammo_reserve);
        last_shown_mag_ = snap.ammo_mag_size;
    }
    ammo_alpha_ = exp_lerp(ammo_alpha_, has_ammo_now ? 1.0f : 0.0f, 12.0f, dt);

    // Smooth medallion caption & ready-state crossfades (zero popping at 6s calm or disc end)
    bool disc_active_now = (snap.active_disc[0] != '\0' && snap.active_disc_level > 0);
    bool want_caption = disc_active_now || snap.selected_disc[0] != '\0'; // always shown
    disc_caption_alpha_ = exp_lerp(disc_caption_alpha_, want_caption ? 1.0f : 0.0f, want_caption ? 10.0f : 3.5f, dt);
    // Keep selected discipline ready even while another discipline is active so scroll-wheel switching shows immediately
    bool want_ready = (snap.selected_disc[0] != '\0');
    disc_ready_alpha_ = exp_lerp(disc_ready_alpha_, want_ready ? 0.92f : 0.0f, 12.0f, dt);

    // Sneak eye (Skyrim-style) around the crosshair: shown while crouched; closed slit while unseen,
    // opening smoothly across 0..100 stealth exposure, and turning crimson only when genuinely detected
    // (combat or >=92% meter at danger level, avoiding VTMB's premature level-2 flip at ~66% light).
    const bool crouched = snap.crouched != 0;
    stealth_alpha_ = exp_lerp(stealth_alpha_, crouched ? 1.0f : 0.0f, crouched ? 12.0f : 8.0f, dt);
    const bool in_combat = (snap.combat_state == static_cast<int32_t>(CombatState::Combat));
    float open_target = clampf(static_cast<float>(snap.stealth_meter) / 100.0f, 0.0f, 1.0f);
    if (in_combat) open_target = 1.0f;
    const bool truly_detected = in_combat || (snap.stealth_level >= 2 && snap.stealth_meter >= 92);
    stealth_open_ = exp_lerp(stealth_open_, open_target, 8.0f, dt);
    stealth_detected_ = exp_lerp(stealth_detected_, truly_detected ? 1.0f : 0.0f, 8.0f, dt);

    // Look-target fade (0.15s in, 0.30s out)
    if (snap.look_target[0]) {
        last_target_ = snap.look_target;
        target_alpha_ = exp_lerp(target_alpha_, 1.0f, 18.0f, dt);
    } else {
        target_alpha_ = exp_lerp(target_alpha_, 0.0f, 9.0f, dt);
    }

    // Advance toasts & Skyrim-style quest banners ONLY when no game menu is covering the HUD
    if (!paused_by_menu) {
        for (auto it = toasts_.begin(); it != toasts_.end();) {
            it->age += dt;
            if (it->age >= it->duration) it = toasts_.erase(it);
            else ++it;
        }
        if (!quest_banners_.empty()) {
            auto& qb = quest_banners_.front();
            qb.age += dt;
            float total_dur = 4.6f;
            if (qb.kind == QuestBannerKind::Started) {
                const float obj_extra = std::min(1.4f, static_cast<float>(qb.objective.size()) * 0.012f);
                total_dur = qb.objective.empty() ? 3.4f : (8.2f + obj_extra);
            } else if (qb.kind == QuestBannerKind::Updated) {
                total_dur = 4.8f + std::min(1.4f, static_cast<float>(qb.objective.size()) * 0.012f);
            } else {
                total_dur = 4.2f;
            }
            if (qb.age >= total_dur) {
                quest_banners_.pop_front();
            }
        }
        if (humanity_lost_active_) {
            if (humanity_lost_first_frame_) {
                // Guarantee the opening frame draws cleanly at t = 0 even after a dialogue/death frame hitch.
                humanity_lost_first_frame_ = false;
            } else {
                humanity_lost_age_ += std::min(dt, 0.033f);
            }
            if (humanity_lost_age_ >= 2.96f) {
                humanity_lost_active_ = false;
                humanity_lost_age_ = 0.0f;
            }
        }
    }

    // Smoothly track tutorial popup visibility (keep last shown text while fading out).
    if (tut_in_.active && !tut_in_.text.empty()) {
        tut_shown_ = tut_in_;
        const float target_a = clampf(tut_in_.alpha, 0.0f, 1.0f);
        tut_alpha_ = exp_lerp(tut_alpha_, target_a, 18.0f, dt);
    } else {
        tut_alpha_ = exp_lerp(tut_alpha_, 0.0f, 16.0f, dt);
        if (tut_alpha_ <= 0.005f) {
            tut_alpha_ = 0.0f;
            tut_shown_.active = false;
        }
    }

    // Dynamic HUD: smoothly fade out selected HUD groups when weapon is sheathed & out of combat.
    const bool sheathed = is_weapon_sheathed(snap.weapon_class);
    const bool dyn_quiet = dyn_cfg_.enabled && !demo_mode_ && sheathed && !in_combat;
    const bool show_bars   = !(dyn_quiet && dyn_cfg_.hide_bars);
    const bool show_combat = !(dyn_quiet && dyn_cfg_.hide_combat);
    dynamic_bars_alpha_   = exp_lerp(dynamic_bars_alpha_,   show_bars   ? 1.0f : 0.0f, show_bars   ? 12.0f : 5.0f, dt);
    dynamic_combat_alpha_ = exp_lerp(dynamic_combat_alpha_, show_combat ? 1.0f : 0.0f, show_combat ? 12.0f : 5.0f, dt);
    if (dynamic_bars_alpha_   < 0.005f) dynamic_bars_alpha_   = 0.0f;
    if (dynamic_combat_alpha_ < 0.005f) dynamic_combat_alpha_ = 0.0f;

    // Smoothly hide crosshair while aiming down iron sights / zoomed scope, reading a note, or when
    // Dynamic HUD's Hide Crosshair is active (respecting per-trigger exceptions).
    const bool xh_allowed = !aiming_in_ && !note_open_in_ && !paused_by_menu && !suppressed_by_game;
    const bool xh_hide_dyn = dyn_quiet && dyn_cfg_.hide_crosshair;
    const bool xh_except = (dyn_cfg_.xh_interact && interactable_in_) ||
                           (dyn_cfg_.xh_npc && (npc_target_in_ || (snap.look_target[0] != '\0'))) ||
                           (dyn_cfg_.xh_stealth && crouched);
    // In third person the middle of the screen is not where the player aims (above their head, mostly), and the game
    // has no crosshair there either. Sneaking, the dot is the pupil of the eye and stays with it.
    const bool dot_here = xh_on_ && (!third_person_in_ || xh_third_person_ || game_crosshair_in_);
    const bool show_xh = xh_allowed && (!xh_hide_dyn || xh_except) && (dot_here || crouched);
    crosshair_alpha_ = exp_lerp(crosshair_alpha_, show_xh ? 1.0f : 0.0f, show_xh ? 16.0f : (xh_allowed ? 7.0f : 28.0f), dt);
    if (crosshair_alpha_ < 0.005f) crosshair_alpha_ = 0.0f;

    // Smoothly track interactable crosshair ring (doors, chests, pickups, props; never talkable NPCs).
    const bool show_ring = interactable_in_ && show_xh && (dot_here || stealth_kill_in_);
    interact_ring_alpha_ = exp_lerp(interact_ring_alpha_, show_ring ? 1.0f : 0.0f, show_ring ? 18.0f : 14.0f, dt);
    if (interact_ring_alpha_ < 0.005f) interact_ring_alpha_ = 0.0f;

    const bool show_exec = stealth_kill_in_ && show_xh;
    execute_alpha_ = exp_lerp(execute_alpha_, show_exec ? 1.0f : 0.0f, show_exec ? 18.0f : 14.0f, dt);
    if (execute_alpha_ < 0.005f) execute_alpha_ = 0.0f;

    // Smoothly track World Pickup & Interactable Info prompt (mutually exclusive with NPC nameplates & progress bar).
    const bool pickup_type_ok = pickup_in_.is_item ||
                                (pickup_in_.is_grab ? pickup_cfg_.show_grab : pickup_cfg_.show_interact);
    const bool pickup_has_content = !pickup_in_.name.empty() || (!pickup_in_.is_item && !pickup_in_.action_verb.empty());
    const bool pickup_blocked = paused_by_menu || suppressed_by_game || note_open_in_ || aiming_in_ ||
                                prog_in_.active || (prog_alpha_ > 0.08f) || (snap.look_target[0] != '\0') || show_exec;
    const bool show_pickup = pickup_cfg_.enabled && pickup_in_.active && pickup_type_ok &&
                             pickup_has_content && !pickup_blocked;
    if (show_pickup) {
        pickup_shown_ = pickup_in_;
        pickup_alpha_ = exp_lerp(pickup_alpha_, 1.0f, 18.0f, dt);
    } else {
        pickup_alpha_ = exp_lerp(pickup_alpha_, 0.0f, pickup_blocked ? 24.0f : 11.0f, dt);
        if (pickup_alpha_ < 0.005f) {
            pickup_alpha_ = 0.0f;
            if (pickup_shown_.active) pickup_shown_ = PickupPromptView{};
        }
    }

    // Smoothly track feeding bar (top-center vessel replacing vanilla CFeedBar).
    const bool feed_live = !paused_by_menu && (feed_in_.is_feeding || feed_in_.active);
    const float feed_before = feed_smooth_;
    if (feed_live) {
        const float target_r = clampf(feed_in_.ratio, 0.0f, 1.0f);
        if (!feed_was_active_) {
            feed_smooth_ = target_r;
            feed_trail_ = target_r;
            feed_slosh_ = 0.0f;
        } else {
            feed_smooth_ = exp_lerp(feed_smooth_, target_r, 18.0f, dt);
            if (target_r > feed_trail_) feed_trail_ = target_r;
            else feed_trail_ = exp_lerp(feed_trail_, target_r, 4.0f, dt);
        }
        if (feed_in_.max_blood > 0) feed_max_shown_ = feed_in_.max_blood;
        if (feed_in_.is_feeding) feed_hold_timer_ = 0.65f;
        feed_was_active_ = true;
    } else {
        if (feed_hold_timer_ > 0.0f) {
            feed_hold_timer_ = std::max(0.0f, feed_hold_timer_ - dt);
        }
        feed_trail_ = exp_lerp(feed_trail_, feed_smooth_, 4.5f, dt);
    }
    if (dt > 0.0f) {
        const float feed_dv = std::fabs(feed_smooth_ - feed_before);
        if (feed_slosh_ > 0.0f || feed_dv > 0.0f) {
            const float decay = std::exp(-1.8f * dt);
            feed_slosh_ = std::max(feed_slosh_ * decay, std::min(1.0f, feed_dv / dt * 0.6f));
            if (feed_slosh_ < 0.0005f) feed_slosh_ = 0.0f;
        }
    }
    const bool feed_want_visible = feed_live || (feed_hold_timer_ > 0.0f && feed_was_active_);
    feed_alpha_ = exp_lerp(feed_alpha_, feed_want_visible ? 1.0f : 0.0f, feed_want_visible ? 16.0f : 6.5f, dt);
    if (feed_alpha_ < 0.005f) {
        feed_alpha_ = 0.0f;
        if (!feed_live) feed_was_active_ = false;
    }

    // Smoothly track lockpicking / action progress bar (lower-center pointed brass vial replacing vanilla CProgBar).
    const bool prog_live = !paused_by_menu && prog_in_.active;
    if (prog_live) {
        prog_shown_ = prog_in_;
        const float target_p = clampf(static_cast<float>(prog_in_.percent) / 100.0f, 0.0f, 1.0f);
        if (!prog_prev_live_) {
            prog_smooth_ = target_p;
            prog_result_state_ = 0;
        } else {
            prog_smooth_ = exp_lerp(prog_smooth_, target_p, 22.0f, dt);
        }
        prog_hold_timer_ = 0.0f;
        prog_was_active_ = true;
    } else {
        if (prog_prev_live_) {
            // Single falling edge when lockpicking/progress finishes: latch outcome once.
            // Match client.dll CProgBar::Paint priority: check success flags (0x08 / 0x40) BEFORE failed > 0.
            prog_shown_ = prog_in_;
            if ((prog_in_.flags & 0x08u) != 0u || (prog_in_.flags & 0x40u) != 0u) {
                prog_result_state_ = 1;
                prog_smooth_ = 1.0f;
                prog_hold_timer_ = 1.25f;
            } else if (prog_in_.failed > 0) {
                prog_result_state_ = 2;
                prog_hold_timer_ = 1.25f;
            } else {
                prog_result_state_ = 3;
                prog_hold_timer_ = 0.55f;
            }
        } else if (prog_hold_timer_ > 0.0f) {
            prog_hold_timer_ = std::max(0.0f, prog_hold_timer_ - dt);
        }
    }
    prog_prev_live_ = prog_live;
    const bool prog_want_visible = prog_live || (prog_hold_timer_ > 0.0f && prog_was_active_);
    prog_alpha_ = exp_lerp(prog_alpha_, prog_want_visible ? 1.0f : 0.0f, prog_want_visible ? 18.0f : 7.5f, dt);
    if (prog_alpha_ < 0.005f) {
        prog_alpha_ = 0.0f;
        if (!prog_live) {
            prog_was_active_ = false;
            prog_result_state_ = 0;
        }
    }

    if (suppressed_by_game && !demo_mode_) {
        draw_feeding_bar(canvas);
        draw_progress_bar(canvas);
        draw_subtitles(canvas);
        draw_quest_banner(canvas);
        draw_humanity_lost_emblem(canvas);
        draw_tutorial_popup(canvas);
        return;
    }

    if (dynamic_bars_alpha_ > 0.005f) {
        draw_vitals(canvas, snap);
    } else {
        vitals_shadow_.valid = false;
    }
    if (dynamic_combat_alpha_ > 0.005f) {
        draw_combat_cluster(canvas, snap);
    } else {
        combat_shadow_.valid = false;
    }
    draw_stealth_and_target(canvas, snap);
    draw_pickup_prompt(canvas);
    draw_feeding_bar(canvas);
    draw_progress_bar(canvas);
    draw_status_effects(canvas);
    draw_toasts(canvas);
    draw_subtitles(canvas);
    draw_quest_banner(canvas);
    draw_humanity_lost_emblem(canvas);
    draw_tutorial_popup(canvas);

    // Weapon list: fades in fast, out a little slower; the last open list stays drawn while fading.
    const bool list_open = wlist_in_.open && wlist_in_.count > 0 && wlist_in_.category >= 1 && wlist_in_.category <= 6;
    if (list_open) {
        if (!wlist_.open || wlist_.category != wlist_in_.category) wlist_hl_pos_ = static_cast<float>(wlist_in_.highlighted);
        wlist_ = wlist_in_;
    }
    wlist_alpha_ = exp_lerp(wlist_alpha_, list_open ? 1.0f : 0.0f, list_open ? 18.0f : 10.0f, dt);
    if (!list_open && wlist_alpha_ <= 0.0f) wlist_.open = 0;
    if (wlist_.highlighted >= 0) {
        if (wlist_hl_pos_ < 0.0f) wlist_hl_pos_ = static_cast<float>(wlist_.highlighted);
        wlist_hl_pos_ = exp_lerp(wlist_hl_pos_, static_cast<float>(wlist_.highlighted), 22.0f, dt);
    }
    draw_weapon_list(canvas);
}

void HudScreen::draw_weapon_list(UiCanvas& canvas) {
    if (wlist_alpha_ <= 0.01f || wlist_.count <= 0) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::WeaponList, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::WeaponList, fx, fy);
    const float a = wlist_alpha_;
    const int n = std::min(wlist_.count, 8);

    // A column above the weapon cluster at the bottom right, first weapon on top (or reversed when flip_y).
    const float right = vp.from_right(56.0f);
    const float left  = right - vp.rx(310.0f);
    const float row_h = vp.ry(50.0f);
    const float cell_w = vp.rx(100.0f);
    const float cell_h = vp.ry(50.0f);
    const float bottom = vp.from_bottom(168.0f);
    const float top = bottom - row_h * static_cast<float>(n);
    const float slide = (1.0f - a) * vp.rx(18.0f) * (fx ? -1.0f : 1.0f);

    ShadowBox content;
    content.add(left + slide, top + vp.ry(4.0f), right + slide, top + row_h * static_cast<float>(n));

    // Category caption over (or below when flip_y) the column
    static const char* const kCaptions[] = {"", "MELEE", "FIREARMS", "THROWN", "ARMOR", "", ""};
    const char* caption = (wlist_.category >= 1 && wlist_.category <= 6) ? kCaptions[wlist_.category] : "";
    if (caption[0]) {
        const float cap_x = fx ? (left + slide) : (right + slide);
        const int cap_align = fx ? 0 : 2;
        const float cap_y = fy ? (bottom + vp.ry(22.0f)) : (top - vp.ry(22.0f));
        const float ln_y  = fy ? (bottom + vp.ry(8.0f))  : (top - vp.ry(8.0f));
        const float ln_x0 = fx ? (left + slide) : (right - vp.rx(120.0f) + slide);
        const float ln_x1 = fx ? (left + vp.rx(120.0f) + slide) : (right + slide);
        canvas.text("hud.wl.cap", caption, cap_x, cap_y,
                    mul_alpha(theme::kGiltCaption, a), vp.font_px(13.0f), font_display_.c_str(), 700, 0, cap_align, 1,
                    theme::kZToast + 4);
        canvas.line("hud.wl.cl", ln_x0, ln_y, ln_x1, ln_y,
                    mul_alpha(with_alpha(theme::kGilt, 0x70), a), 1, theme::kZToast + 4);
        content.add(ln_x0, cap_y - vp.ry(8.0f), ln_x1, cap_y + vp.ry(8.0f));
    }

    // Highlight: a soft gilt-to-clear band gliding between rows, with a gilt diamond at its trailing end
    if (wlist_hl_pos_ >= 0.0f) {
        const float hl_slot = fy ? (static_cast<float>(n - 1) - wlist_hl_pos_) : wlist_hl_pos_;
        const float hy = top + row_h * hl_slot;
        const uint32_t c_left  = fx ? mul_alpha(0xC9A35C30u, a) : mul_alpha(0xC9A35C00u, a);
        const uint32_t c_right = fx ? mul_alpha(0xC9A35C00u, a) : mul_alpha(0xC9A35C30u, a);
        canvas.box("hud.wl.hl", left + slide, hy + vp.ry(4.0f), vp.rx(318.0f), row_h - vp.ry(8.0f),
                   c_left, 0, theme::kZToast, vp.ry(6.0f), c_right, BLSE_GRADIENT_HORIZONTAL);
        const float d_x = fx ? (left + vp.rx(324.0f) + slide) : (left - vp.rx(6.0f) + slide);
        canvas.diamond("hud.wl.hd", d_x, hy + row_h * 0.5f, vp.ry(3.2f),
                       mul_alpha(theme::kGilt, a), 0, theme::kZToast + 3);
    }

    char id[32];
    for (int i = 0; i < n; ++i) {
        const bool hl = (i == wlist_.highlighted);
        const int row_idx = fy ? (n - 1 - i) : i;
        const float y = top + row_h * static_cast<float>(row_idx);
        const float row_a = a * (hl ? 1.0f : 0.48f);
        const WeaponIconMeta* meta = find_weapon_meta(wlist_.classes[i]);
        const bool has_icon = meta && meta->sprite_path && meta->sprite_path[0];
        const float scale = hl ? 1.0f : 0.86f;
        const float anchor_x = fx ? (left + slide) : (right + slide);
        const IconPlacement ip = place_weapon_icon(vp, wlist_.classes[i], anchor_x, y + row_h * 0.5f,
                                                   52.0f * scale, 96.0f * scale, 42.0f * scale, fx);
        float vis_w = ip.vis_w;

        std::snprintf(id, sizeof(id), "hud.wl.i%d", i);
        if (has_icon) {
            canvas.sprite_shadowed(id, meta->sprite_path, ip.x, ip.y, ip.w, ip.h,
                                   hl ? theme::kBone : theme::kWeaponTint, row_a, 2.0f, 2.0f,
                                   theme::kZToast + 1, fx, false);
        } else if (!is_natural_weapon_class(wlist_.classes[i])) {
            const float iw = cell_w * scale, ih = cell_h * scale;
            const float dx = fx ? (left + slide) : (right - iw + slide);
            canvas.procedural_dagger(id, dx, y + (row_h - ih) * 0.5f, iw, ih,
                                     theme::kWeaponTint, row_a, theme::kZToast + 1);
            vis_w = cell_w * 0.6f;
        } else {
            vis_w = 0.0f;
        }

        char upper[128];
        format_upper_name(wlist_.names[i][0] ? wlist_.names[i] : wlist_.classes[i], upper, sizeof(upper));
        const float text_x = fx ? (left + vis_w + vp.rx(14.0f) + slide) : (right - vis_w - vp.rx(14.0f) + slide);
        const int name_px = vp.font_px(hl ? 15.0f : 13.0f);
        std::snprintf(id, sizeof(id), "hud.wl.n%d", i);
        canvas.text(id, upper, text_x, y + row_h * 0.5f,
                    mul_alpha(hl ? theme::kBone : theme::kBoneDim, row_a),
                    name_px, font_display_.c_str(), hl ? 700 : 400, 0, fx ? 0 : 2, 1,
                    theme::kZToast + 4);
        float tw = 0.0f, th = 0.0f;
        if (!canvas.measure_text(upper, name_px, font_display_.c_str(), hl ? 700 : 400, 0, tw, th)) {
            tw = vp.rx(9.0f * static_cast<float>(std::strlen(upper)));
        }
        if (fx) content.add(left + slide, y + vp.ry(6.0f), text_x + tw, y + row_h - vp.ry(6.0f));
        else    content.add(text_x - tw, y + vp.ry(6.0f), right + slide, y + row_h - vp.ry(6.0f));
    }

    glide_shadow(wlist_shadow_, content);
    canvas.soft_shadow("hud.wl.f", wlist_shadow_.x0, wlist_shadow_.y0,
                       wlist_shadow_.x1 - wlist_shadow_.x0, wlist_shadow_.y1 - wlist_shadow_.y0,
                       vp.ry(72.0f), 0.46f, a, theme::kZFeather);
}

void HudScreen::draw_vitals(UiCanvas& canvas, const HudSnapshot& snap) {
    LayoutTransformScope lsc(canvas, LayoutSlot::Vitals, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::Vitals, fx, fy);

    // Two glass tubes in pre-lit brass housings: 25px tall at the collars, the glass 16px;
    // the blood tube is ~70% of the health tube's length.
    // When flip_y is enabled, Blood sits on top and Health sits below.
    // When flip_x is enabled, both vials mirror right-to-left and right-align flush against the right end.
    const float y_top = vp.from_bottom(94.0f); // 986 at 1080p
    const float y_bot = vp.from_bottom(58.0f); // 1022 at 1080p
    const float yh = fy ? y_bot : y_top;
    const float yb = fy ? y_top : y_bot;
    constexpr float kVialX = 46.0f;
    const float hp_x_ref = kVialX;
    const float bp_x_ref = fx ? (kVialX + (kHealthHousing.length - kBloodHousing.length)) : kVialX;

    const float dyn_a = dynamic_bars_alpha_;
    const float hp_a = hp_cluster_alpha_ * dyn_a;
    const float bp_a = blood_cluster_alpha_ * dyn_a;

    // --- Health test tube ---
    const float low_hp_t = clampf((0.35f - hp_smooth_) / 0.35f, 0.0f, 1.0f);
    const float hp_pulse = (low_hp_t > 0.0f) ? (0.5f + 0.5f * std::sin(clock_ * 5.2f)) * low_hp_t : 0.0f;

    VialBarSpec hp_vial;
    hp_vial.x              = vp.rx(hp_x_ref);
    hp_vial.cy             = yh;
    hp_vial.housing        = &kHealthHousing;
    hp_vial.value          = hp_smooth_;
    hp_vial.trail          = hp_trail_;
    hp_vial.alpha          = hp_a;
    hp_vial.pulse          = hp_pulse;
    hp_vial.time           = clock_;
    hp_vial.slosh          = hp_slosh_;
    hp_vial.flip_x         = fx;
    hp_vial.flip_y         = fy;
    hp_vial.wave_px        = 1.1f;
    hp_vial.wave_speed     = 0.8f;
    hp_vial.bubbles        = 2;
    hp_vial.bubble_color   = lerp_color(theme::kHealthBubble, 0xD0605860u, low_hp_t);
    hp_vial.body_color     = lerp_color(theme::kHealthBody, theme::kHealthLowBody, low_hp_t);
    hp_vial.rim_color      = lerp_color(theme::kHealthRim, theme::kHealthLowRim, low_hp_t);
    hp_vial.shimmer_tint   = lerp_color(theme::kHealthShimmer, 0xE0605048u, low_hp_t);
    hp_vial.meniscus_color = lerp_color(theme::kHealthMeniscus, 0xD8504890u, low_hp_t);
    hp_vial.trail_color    = theme::kHealthTrail;
    hp_vial.cap_color      = theme::kGilt;
    hp_vial.z_base         = theme::kZHudBase;
    canvas.vial_bar("hud.hp", hp_vial);

    // --- Blood test tube ---
    const float low_bp_t = (snap.blood <= 2) ? 1.0f : clampf((0.30f - blood_smooth_) / 0.30f, 0.0f, 1.0f);
    const float bp_pulse = (low_bp_t > 0.0f) ? (0.5f + 0.5f * std::sin(clock_ * 6.0f)) * low_bp_t : 0.0f;

    VialBarSpec bp_vial;
    bp_vial.x              = vp.rx(bp_x_ref);
    bp_vial.cy             = yb;
    bp_vial.housing        = &kBloodHousing;
    bp_vial.value          = blood_smooth_;
    bp_vial.trail          = blood_trail_;
    bp_vial.alpha          = bp_a;
    bp_vial.pulse          = bp_pulse;
    bp_vial.time           = clock_ + 17.0f;
    bp_vial.slosh          = blood_slosh_;
    bp_vial.flip_x         = fx;
    bp_vial.flip_y         = fy;
    bp_vial.wave_px        = 1.4f;
    bp_vial.wave_speed     = 0.6f;
    bp_vial.bubbles        = 3;
    bp_vial.bubble_color   = 0xA8303A70u;
    bp_vial.body_color     = theme::kBloodBody;
    bp_vial.rim_color      = theme::kBloodRim;
    bp_vial.shimmer_tint   = 0xB8202C40u;
    bp_vial.meniscus_color = 0xB82A3498u;
    bp_vial.trail_color    = theme::kTrailBlood;
    bp_vial.cap_color      = theme::kGilt;
    bp_vial.z_base         = theme::kZHudBase;
    canvas.vial_bar("hud.bp", bp_vial);

    // --- Shared Status Rosary (above glass vials, or below when flip_y) ---
    const float rosary_y = fy ? vp.from_bottom(30.0f) : vp.from_bottom(122.0f);
    const float cur_x = fx ? vp.rx(kVialX + kHealthHousing.length - 10.0f) : vp.rx(kVialX + 10.0f);

    ShadowBox content;
    content.add(vp.rx(kVialX - 2.0f), y_top - vp.ry(kHealthHousing.height * 0.5f),
                vp.rx(kVialX + kHealthHousing.length), y_bot + vp.ry(kBloodHousing.height * 0.5f));

    const float hum_a = fade_in_out(hum_change_timer_, 6.15f, 0.15f, 0.60f) * dyn_a;
    if (hum_a > 0.01f) {
        const int hum = std::clamp(snap.humanity, 0, 10);
        const float pitch = vp.rx(9.5f) * (fx ? -1.0f : 1.0f);
        for (int i = 0; i < 10; ++i) {
            bool filled = (i < hum);
            char id[32];
            std::snprintf(id, sizeof(id), "hud.hum%d", i);
            canvas.circle(id, cur_x + pitch * static_cast<float>(i), rosary_y, vp.ry(2.6f),
                          filled ? mul_alpha(theme::kHumanityFilled, hum_a) : 0x00000000u,
                          mul_alpha(filled ? theme::kHumanityFilled : theme::kHumanityEmpty, hum_a),
                          theme::kZHudOrnament);
        }
        const float rx0 = std::min(cur_x, cur_x + pitch * 9.0f) - vp.rx(4.0f);
        const float rx1 = std::max(cur_x, cur_x + pitch * 9.0f) + vp.rx(4.0f);
        content.add(rx0, rosary_y - vp.ry(5.0f), rx1, rosary_y + vp.ry(5.0f));
    }

    // Calm dims the vitals to 0.70; the shadow stays at full strength so the tubes keep their contrast.
    const float shadow_alpha = clampf(std::max(hp_cluster_alpha_, blood_cluster_alpha_) / 0.70f, 0.0f, 1.0f) * dyn_a;
    glide_shadow(vitals_shadow_, content);
    canvas.soft_shadow("hud.vf", vitals_shadow_.x0, vitals_shadow_.y0,
                       vitals_shadow_.x1 - vitals_shadow_.x0, vitals_shadow_.y1 - vitals_shadow_.y0,
                       vp.ry(72.0f), 0.46f, shadow_alpha, theme::kZFeather);
}

void HudScreen::draw_combat_cluster(UiCanvas& canvas, const HudSnapshot& snap) {
    LayoutTransformScope lsc(canvas, LayoutSlot::Combat, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::Combat, fx, fy);

    const float right_edge = vp.from_right(56.0f);
    const float left_edge  = vp.from_right(404.0f);
    const float base_y     = vp.from_bottom(46.0f);

    const bool has_weapon = (snap.weapon_class[0] != '\0');

    const char* sel_canon = (snap.selected_disc[0] != '\0') ? canonical_discipline(snap.selected_disc) : nullptr;
    const char* act_canon = (snap.active_disc[0] != '\0' && snap.active_disc_level > 0)
        ? canonical_discipline(snap.active_disc) : nullptr;
    const bool same_disc = (sel_canon && act_canon && std::strcmp(sel_canon, act_canon) == 0);
    const bool show_secondary_active = (act_canon && sel_canon && !same_disc);

    const char* disc_id = nullptr;
    int disc_level = 0;
    bool disc_active = false;
    float disc_alpha_mul = 0.0f;
    float disc_scale = 1.0f;

    if (sel_canon && (same_disc || disc_ready_alpha_ > 0.01f)) {
        disc_id = sel_canon;
        disc_level = same_disc ? snap.active_disc_level : snap.selected_disc_level;
        disc_active = same_disc;
        disc_alpha_mul = same_disc ? 1.0f : disc_ready_alpha_;
    } else if (act_canon) {
        disc_id = act_canon;
        disc_level = snap.active_disc_level;
        disc_active = true;
        disc_alpha_mul = 1.0f;
    } else if (disc_end_timer_ > 0.01f && !ending_disc_.empty()) {
        disc_id = ending_disc_.c_str();
        disc_level = ending_disc_level_;
        disc_active = true;
        float t = clampf(disc_end_timer_ / 0.35f, 0.0f, 1.0f);
        disc_alpha_mul = t;
        disc_scale = 0.90f + 0.10f * t;
    }

    if (!has_weapon && !disc_id) { combat_shadow_.valid = false; return; }

    ShadowBox content;

    float weapon_vis_edge = fx ? left_edge : right_edge;
    bool weapon_drawn = false;

    const float dyn_a = dynamic_combat_alpha_;
    if (has_weapon) {
        float sw_t = (weapon_switch_timer_ > 0.0f) ? clampf(weapon_switch_timer_ / 0.25f, 0.0f, 1.0f) : 0.0f;
        float slide_x = sw_t * sw_t * vp.rx(12.0f) * (fx ? -1.0f : 1.0f);
        float w_alpha = weapon_cluster_alpha_ * (1.0f - sw_t * 0.65f) * dyn_a;

        const float cell_w = vp.rx(184.0f);
        const float cell_h = vp.ry(92.0f);
        const float icon_cy = base_y - cell_h * 0.5f;

        const WeaponIconMeta* meta = find_weapon_meta(snap.weapon_class);
        if (meta && meta->sprite_path && meta->sprite_path[0]) {
            const float anchor = (fx ? left_edge : right_edge) + slide_x;
            const IconPlacement ip = place_weapon_icon(vp, snap.weapon_class, anchor, icon_cy,
                                                       90.0f, 160.0f, 74.0f, fx);
            canvas.sprite_shadowed("hud.wpn", meta->sprite_path, ip.x, ip.y, ip.w, ip.h,
                                   theme::kWeaponTint, w_alpha, 2.0f, 2.0f, theme::kZHudOrnament, fx, false);
            if (fx) {
                weapon_vis_edge = left_edge + ip.vis_w;
                content.add(left_edge, icon_cy - ip.vis_h * 0.5f, weapon_vis_edge, icon_cy + ip.vis_h * 0.5f);
            } else {
                weapon_vis_edge = right_edge - ip.vis_w;
                content.add(weapon_vis_edge, icon_cy - ip.vis_h * 0.5f, right_edge, icon_cy + ip.vis_h * 0.5f);
            }
            weapon_drawn = true;
        } else if (!is_natural_weapon_class(snap.weapon_class)) {
            const float dx = fx ? (left_edge + slide_x) : (right_edge - cell_w + slide_x);
            canvas.procedural_dagger("hud.wpn", dx, base_y - cell_h, cell_w, cell_h,
                                     theme::kWeaponTint, w_alpha, theme::kZHudOrnament);
            if (fx) {
                weapon_vis_edge = left_edge + vp.rx(116.0f);
                content.add(left_edge, base_y - cell_h, weapon_vis_edge, base_y);
            } else {
                weapon_vis_edge = right_edge - vp.rx(116.0f);
                content.add(weapon_vis_edge, base_y - cell_h, right_edge, base_y);
            }
            weapon_drawn = true;
        }
    }

    // Stacked fraction ammo: 16px beside weapon's visible pixels, fixed 52px reserved slot so medallion never shifts
    float med_anchor = weapon_vis_edge;
    if (ammo_alpha_ > 0.01f) {
        const float ammo_x = fx ? (weapon_vis_edge + vp.rx(16.0f)) : (weapon_vis_edge - vp.rx(16.0f));
        const int ammo_align = fx ? 0 : 2;
        const float a_eff   = weapon_cluster_alpha_ * ammo_alpha_ * dyn_a;

        char clip_buf[16], res_buf[16];
        std::snprintf(clip_buf, sizeof(clip_buf), "%d", last_shown_clip_);
        std::snprintf(res_buf, sizeof(res_buf), "%d", last_shown_reserve_);

        bool empty_clip = (last_shown_clip_ == 0);
        bool low_clip   = (!empty_clip && last_shown_mag_ > 0 &&
                           (static_cast<float>(last_shown_clip_) / static_cast<float>(last_shown_mag_)) <= 0.25f);
        float empty_pulse = empty_clip ? (0.65f + 0.35f * std::sin(clock_ * 10.0f * 3.14159f)) : 1.0f;
        uint32_t clip_col = empty_clip ? theme::kAlarm : (low_clip ? theme::kStealthCaution : theme::kBone);

        const int clip_px = vp.font_px(32.0f);
        const int res_px  = vp.font_px(17.0f);
        const float clip_y = fy ? vp.from_bottom(58.0f) : vp.from_bottom(92.0f);
        const float res_y  = fy ? vp.from_bottom(96.0f) : vp.from_bottom(54.0f);
        const float rule_y = fy ? vp.from_bottom(79.0f) : vp.from_bottom(71.0f);

        canvas.text("hud.am.c", clip_buf, ammo_x, clip_y,
                    mul_alpha(clip_col, a_eff * empty_pulse),
                    clip_px, font_display_.c_str(), 700, 0, ammo_align, 1, theme::kZHudText);

        canvas.text("hud.am.r", res_buf, ammo_x, res_y,
                    mul_alpha(theme::kBoneDim, a_eff),
                    res_px, font_display_.c_str(), 400, 0, ammo_align, 1, theme::kZHudText);

        float cw = 0.0f, ch = 0.0f, rw = 0.0f, rh = 0.0f;
        bool m1 = canvas.measure_text(clip_buf, clip_px, font_display_.c_str(), 700, 0, cw, ch);
        bool m2 = canvas.measure_text(res_buf, res_px, font_display_.c_str(), 400, 0, rw, rh);
        float rule_w = (m1 || m2) ? std::max({ cw, rw, vp.rx(24.0f) }) : vp.rx(34.0f);
        const float ln_x0 = fx ? ammo_x : (ammo_x - rule_w);
        const float ln_x1 = fx ? (ammo_x + rule_w) : ammo_x;
        canvas.line("hud.am.ln", ln_x0, rule_y, ln_x1, rule_y,
                    mul_alpha(with_alpha(theme::kGilt, 0x88), a_eff), 1, theme::kZHudOrnament);
        if (ammo_alpha_ > 0.5f) content.add(ln_x0, vp.from_bottom(110.0f), ln_x1, vp.from_bottom(44.0f));

        med_anchor = fx ? (ammo_x + vp.rx(52.0f)) : (ammo_x - vp.rx(52.0f));
    }

    // --- Discipline Medallion ---
    if (disc_id && disc_alpha_mul > 0.01f) {
        disc_id = canonical_discipline(disc_id);
        const DisciplineIconMeta* dmeta = find_discipline_meta(disc_id);
        char caption[64] = {};
        if (std::strcmp(disc_id, "blood_healing") == 0) {
            std::strncpy(caption, "BLOODHEAL", sizeof(caption) - 1);
        } else if (std::strcmp(disc_id, "blood_buff") == 0) {
            std::strncpy(caption, "BLOODBUFF", sizeof(caption) - 1);
        } else {
            format_upper_name(disc_id, caption, sizeof(caption));
        }

        float mx = weapon_drawn
            ? (fx ? (med_anchor + vp.rx(58.0f)) : (med_anchor - vp.rx(58.0f)))
            : (fx ? (left_edge + vp.rx(36.0f))  : (right_edge - vp.rx(36.0f)));
        float my = fy ? vp.from_bottom(68.0f) : vp.from_bottom(100.0f);

        MedallionSpec ms;
        ms.cx           = mx;
        ms.cy           = my;
        ms.alpha        = disc_alpha_mul * dyn_a;
        ms.scale        = disc_scale;
        ms.active       = disc_active;
        ms.breath       = std::sin(clock_ * 3.14159f);
        ms.has_duration = (disc_active && snap.disc_duration > 0.01f && snap.disc_remaining >= 0.0f);
        ms.remaining    = ms.has_duration ? clampf(snap.disc_remaining / snap.disc_duration, 0.0f, 1.0f) : 0.0f;
        ms.level        = std::clamp(disc_level, 0, 5);
        ms.tint         = dmeta ? dmeta->tint_rgba : 0xE8D8B0FFu;
        ms.sprite_path  = dmeta ? dmeta->sprite_path : nullptr;
        ms.caption      = nullptr;
        ms.font_display = font_display_.c_str();
        ms.z_base       = theme::kZHudBase;
        canvas.medallion("hud.disc", ms);

        float cap_a = disc_alpha_mul * disc_caption_alpha_ * dyn_a;
        const float cap_y = fy ? (my - vp.ry(44.0f * disc_scale)) : (my + vp.ry(44.0f * disc_scale));
        if (cap_a > 0.01f && caption[0]) {
            canvas.text("hud.disc.cap", caption, mx, cap_y,
                        mul_alpha(theme::kGiltCaption, cap_a),
                        vp.font_px(13.0f), font_display_.c_str(), 700, 0, 1, 1, theme::kZHudBase + 8);
        }
        const float r = 34.0f * disc_scale;
        content.add(mx - vp.rx(r), my - vp.ry(r), mx + vp.rx(r), my + vp.ry(r));
        if (cap_a > 0.01f && caption[0]) {
            float tw = 0.0f, th = 0.0f;
            if (!canvas.measure_text(caption, vp.font_px(13.0f), font_display_.c_str(), 700, 0, tw, th)) {
                tw = vp.rx(9.0f * static_cast<float>(std::strlen(caption)));
            }
            content.add(mx - tw * 0.5f, cap_y - vp.ry(8.0f), mx + tw * 0.5f, cap_y + vp.ry(8.0f));
        }

        if (show_secondary_active) {
            const DisciplineIconMeta* ameta = find_discipline_meta(act_canon);
            const float amx = fx ? (mx + vp.rx(76.0f)) : (mx - vp.rx(76.0f));
            const float amy = my + vp.ry(fy ? -4.0f : 4.0f);
            const float asc = 0.66f;
            MedallionSpec ams;
            ams.cx           = amx;
            ams.cy           = amy;
            ams.alpha        = 0.96f * dyn_a;
            ams.scale        = asc;
            ams.active       = true;
            ams.breath       = std::sin(clock_ * 3.14159f);
            ams.has_duration = (snap.disc_duration > 0.01f && snap.disc_remaining >= 0.0f);
            ams.remaining    = ams.has_duration ? clampf(snap.disc_remaining / snap.disc_duration, 0.0f, 1.0f) : 0.0f;
            ams.level        = std::clamp(snap.active_disc_level, 0, 5);
            ams.tint         = ameta ? ameta->tint_rgba : 0xE8D8B0FFu;
            ams.sprite_path  = ameta ? ameta->sprite_path : nullptr;
            ams.caption      = nullptr;
            ams.font_display = font_display_.c_str();
            ams.z_base       = theme::kZHudBase;
            canvas.medallion("hud.disc.act", ams);
            const float ar = 34.0f * asc;
            content.add(amx - vp.rx(ar), amy - vp.ry(ar), amx + vp.rx(ar), amy + vp.ry(ar));
        }
    }

    const float cluster_alpha = (disc_id ? 1.0f : clampf(weapon_cluster_alpha_ / 0.60f, 0.0f, 1.0f)) * dyn_a;
    glide_shadow(combat_shadow_, content);
    if (combat_shadow_.valid) {
        canvas.soft_shadow("hud.cf", combat_shadow_.x0, combat_shadow_.y0,
                           combat_shadow_.x1 - combat_shadow_.x0, combat_shadow_.y1 - combat_shadow_.y0,
                           vp.ry(72.0f), 0.46f, cluster_alpha, theme::kZFeather);
    }
}

void HudScreen::draw_stealth_and_target(UiCanvas& canvas, const HudSnapshot& /*snap*/) {
    const UiViewport& vp = canvas.viewport();
    const float cx = 0.5f;

    // Crosshair: a small bone dot with a dark rim (the game's own crosshair belongs to the hidden
    // "target" part, which also drew the bottom-left weapon). While sneaking it is the pupil of the
    // sneak eye: a little larger, and crimson once detected.
    const float eye_det = stealth_detected_ * stealth_alpha_;
    if (crosshair_alpha_ > 0.01f) {
        const float xa = crosshair_alpha_;
        const float ra = interact_ring_alpha_ * xa;
        if (ra > 0.01f) {
            // Tight, thicker, silky anti-aliased ivory-gilt ring around the center dot (soft dark halo behind,
            // borderless AA fill on top so borders never muddy the stroke). Slightly tighter while sneaking.
            const float ease = ra * (2.0f - ra);
            const float sneak_scale = 1.0f - 0.18f * stealth_alpha_;
            const float outer_r = vp.ry((4.8f + 1.4f * ease) * sneak_scale);
            const float inner_r = std::max(vp.ry(1.0f), outer_r - vp.ry(1.95f * sneak_scale));
            const float halo_pad = vp.ry(0.85f);
            canvas.ring("hud.xh.rgs", cx, 0.5f, outer_r + halo_pad, std::max(vp.ry(0.8f), inner_r - halo_pad),
                        mul_alpha(0x00000062u, ra), 0, 0.0f, 360.0f, theme::kZHudText - 2);
            const uint32_t base_col = stealth_kill_in_
                ? theme::kEyeDetected // vivid crimson red for stealth-kill / assassination indicator inside the eye
                : theme::kBone;       // crisp bone-ivory for normal interactable circle
            const uint32_t ring_col = mul_alpha(base_col, ra * (stealth_kill_in_ ? 0.98f : 0.92f));
            canvas.ring("hud.xh.rg", cx, 0.5f, outer_r, inner_r, ring_col, 0, 0.0f, 360.0f, theme::kZHudText - 1);
        }
        canvas.circle("hud.xh", cx, 0.5f, vp.ry(2.0f + 0.6f * eye_det),
                      mul_alpha(lerp_color(theme::kEyeInk, theme::kEyeDetected, eye_det), xa),
                      mul_alpha(0x000000A0u, xa), theme::kZHudText);
        canvas.stealth_eye("hud.eye", cx, 0.5f, stealth_alpha_ * xa, stealth_open_, stealth_detected_, theme::kZHudText - 3);
    }

    // Look-Target Name close to crosshair (y = 612 at 1080p) with tapered gilt needle underline,
    // plus a crimson "EXECUTE" prompt beneath the rule when positioned for a stealth kill.
    const bool has_tgt = (target_alpha_ > 0.01f && !last_target_.empty());
    const bool has_exec = (execute_alpha_ > 0.01f);
    if ((has_tgt || has_exec) && pickup_alpha_ < 0.15f) {
        float half_in = vp.rx(56.0f);
        if (has_tgt) {
            const float ty = vp.ry(612.0f);
            const int sz = vp.font_px(17.0f);
            canvas.text("hud.tgt.nm", last_target_.c_str(), cx, ty,
                        mul_alpha(theme::kBone, target_alpha_),
                        sz, font_display_.c_str(), 400, 0, 1, 1, theme::kZHudText);

            float tw = 0.0f, th = 0.0f;
            half_in = canvas.measure_text(last_target_.c_str(), sz, font_display_.c_str(), 400, 0, tw, th)
                ? std::max(tw * 0.5f, vp.rx(40.0f))
                : vp.rx(64.0f);
        }
        const float rule_a = has_tgt ? target_alpha_ : execute_alpha_;
        canvas.needle_rule("hud.tgt.rl", cx, vp.ry(626.0f),
                           half_in, half_in + vp.rx(22.0f),
                           rule_a, theme::kGilt, theme::kZHudOrnament);
        if (has_exec) {
            const float ey = vp.ry(643.0f);
            const int esz = vp.font_px(13.0f);
            canvas.text("hud.tgt.exs", "EXECUTE", cx + vp.rx(1.0f), ey + vp.ry(1.2f),
                        mul_alpha(0x000000D0u, execute_alpha_),
                        esz, font_display_.c_str(), 700, 0, 1, 1, theme::kZHudText - 1);
            canvas.text("hud.tgt.ex", "EXECUTE", cx, ey,
                        mul_alpha(theme::kEyeDetected, execute_alpha_),
                        esz, font_display_.c_str(), 700, 0, 1, 1, theme::kZHudText);
        }
    }
}

void HudScreen::draw_pickup_prompt(UiCanvas& canvas) {
    if (pickup_alpha_ <= 0.01f || (pickup_shown_.name.empty() && pickup_shown_.action_verb.empty())) return;
    const UiViewport& vp = canvas.viewport();
    const float a = clampf(pickup_alpha_, 0.0f, 1.0f);
    const float cx = 0.5f;
    const float y_off = (1.0f - a) * vp.ry(5.0f);
    const int Z = theme::kZHudText;

    auto measure_w = [&](const char* str, int px, const char* face, int weight) -> float {
        if (!str || !str[0]) return 0.0f;
        float tw = 0.0f, th = 0.0f;
        if (canvas.measure_text(str, px, face, weight, 0, tw, th) && tw > 0.0f) return tw;
        return vp.rx(static_cast<float>(std::strlen(str)) * static_cast<float>(px) * 0.54f);
    };

    const bool has_title = !pickup_shown_.name.empty();
    char title_buf[192] = {};
    if (has_title) {
        if (pickup_shown_.count > 1) {
            std::snprintf(title_buf, sizeof(title_buf), "%s (%d)", pickup_shown_.name.c_str(), pickup_shown_.count);
        } else {
            std::snprintf(title_buf, sizeof(title_buf), "%s", pickup_shown_.name.c_str());
        }
    }

    // Build granular detail tokens strictly from enabled MCM toggles (zero Weight / V/W!).
    enum class TokKind { LabelValue, Highlight, Category, Status, ReadEye };
    struct DetailTok {
        TokKind kind = TokKind::LabelValue;
        const char* label = "";
        const char* value = "";
        uint32_t color = theme::kBone;
        float w = 0.0f;
        float lbl_w = 0.0f;
    };
    DetailTok toks[8];
    size_t tok_count = 0;
    char worth_buf[24] = {};
    const int lbl_px = vp.font_px(11.5f);
    const int val_px = vp.font_px(14.5f);
    const int tag_px = vp.font_px(12.5f);
    const int pill_px = vp.font_px(11.0f);
    const float lv_gap = vp.rx(6.0f);
    const float pill_pad_x = vp.rx(8.0f);
    const float pill_h = vp.ry(18.0f);

    auto push_lv = [&](const char* lbl, const char* val, uint32_t val_col) {
        if (!lbl || !lbl[0] || !val || !val[0] || tok_count >= 8) return;
        DetailTok& t = toks[tok_count++];
        t = DetailTok{};
        t.kind = TokKind::LabelValue;
        t.label = lbl;
        t.value = val;
        t.color = val_col;
        t.lbl_w = measure_w(lbl, lbl_px, font_display_.c_str(), 400);
        const float vw = measure_w(val, val_px, font_display_.c_str(), 700);
        t.w = t.lbl_w + lv_gap + vw;
    };
    auto push_tag = [&](TokKind k, const char* text, uint32_t col, int px, int weight) {
        if (!text || !text[0] || tok_count >= 8) return;
        DetailTok& t = toks[tok_count++];
        t = DetailTok{};
        t.kind = k;
        t.value = text;
        t.color = col;
        t.w = measure_w(text, px, font_display_.c_str(), weight);
        if (k == TokKind::Status) t.w += pill_pad_x * 2.0f;
    };

    if (has_title) {
        if (pickup_cfg_.show_stats) {
            if (!pickup_shown_.stat_label.empty() && !pickup_shown_.stat_value.empty()) {
                push_lv(pickup_shown_.stat_label.c_str(), pickup_shown_.stat_value.c_str(), theme::kBone);
            }
            if (!pickup_shown_.stat2_label.empty() && !pickup_shown_.stat2_value.empty()) {
                const bool is_penalty = !pickup_shown_.stat2_value.empty() && pickup_shown_.stat2_value[0] == '-';
                push_lv(pickup_shown_.stat2_label.c_str(), pickup_shown_.stat2_value.c_str(),
                        is_penalty ? theme::kEyeDetected : theme::kBone);
            }
        }
        if (pickup_cfg_.show_value && pickup_shown_.worth > 0) {
            std::snprintf(worth_buf, sizeof(worth_buf), "$%d", pickup_shown_.worth);
            push_lv("VALUE", worth_buf, theme::kBone);
        }
        if (pickup_cfg_.show_stats && !pickup_shown_.skill_book.empty()) {
            push_tag(TokKind::Highlight, pickup_shown_.skill_book.c_str(), theme::kGiltCaption, vp.font_px(13.5f), 700);
        }
        if (pickup_cfg_.show_category && !pickup_shown_.category.empty()) {
            push_tag(TokKind::Category, pickup_shown_.category.c_str(), 0xD8CCB6EAu, tag_px, 600);
        }
        if (pickup_cfg_.show_status) {
            if (pickup_shown_.is_full) {
                push_tag(TokKind::Status, "FULL", theme::kEyeDetected, pill_px, 700);
            } else if (pickup_shown_.is_owned) {
                push_tag(TokKind::Status, "OWNED", theme::kGiltCaption, pill_px, 700);
            }
            if (pickup_shown_.is_read && tok_count < 8) {
                DetailTok& eye = toks[tok_count++];
                eye = DetailTok{};
                eye.kind = TokKind::ReadEye;
                eye.w = vp.rx(18.0f);
            }
        }
    }

    const bool has_action = (pickup_cfg_.show_action || !has_title) && !pickup_shown_.action_verb.empty();
    const bool show_keycap = pickup_cfg_.show_action;
    const bool inline_read_eye = !has_title && pickup_shown_.is_read && pickup_cfg_.show_status;
    const bool has_strip  = (tok_count > 0);
    const bool has_rule   = has_title && pickup_cfg_.show_rule && (pickup_shown_.is_item || has_strip);

    const int title_px = vp.font_px(19.0f);
    const float title_w = has_title ? measure_w(title_buf, title_px, font_display_.c_str(), 400) : 0.0f;
    const float tok_gap = vp.rx(28.0f); // generous space for subtle gilded micro-diamond separator
    float strip_w = 0.0f;
    for (size_t i = 0; i < tok_count; ++i) {
        if (i > 0) strip_w += tok_gap;
        strip_w += toks[i].w;
    }

    const char* key_str = pickup_shown_.key_label.empty() ? "E" : pickup_shown_.key_label.c_str();
    const int key_px  = vp.font_px(12.5f);
    const int verb_px = vp.font_px(has_title ? 15.0f : 16.0f);
    const float kw = show_keycap
        ? std::max(vp.rx(21.0f), measure_w(key_str, key_px, font_display_.c_str(), 700) + vp.rx(11.0f))
        : 0.0f;
    const float kh = vp.ry(20.0f);
    const float vw = has_action ? measure_w(pickup_shown_.action_verb.c_str(), verb_px, font_display_.c_str(), 400) : 0.0f;
    const float key_gap = show_keycap ? vp.rx(8.0f) : 0.0f;
    const float eye_gap = inline_read_eye ? vp.rx(10.0f) : 0.0f;
    const float eye_w   = inline_read_eye ? vp.rx(18.0f) : 0.0f;
    const float action_w = has_action ? (kw + key_gap + vw + eye_gap + eye_w) : 0.0f;

    const float action_y = vp.ry(has_title ? 587.0f : 598.0f) + y_off;
    const float title_y  = vp.ry(has_action ? 615.0f : 604.0f) + y_off;
    const float rule_y   = title_y + vp.ry(16.0f);
    const float strip_y  = rule_y + vp.ry(16.0f);

    const float top_edge = has_action ? (action_y - vp.ry(14.0f)) : (title_y - vp.ry(14.0f));
    const float bot_edge = has_title
        ? (has_strip ? (strip_y + vp.ry(14.0f)) : (has_rule ? (rule_y + vp.ry(10.0f)) : (title_y + vp.ry(14.0f))))
        : (action_y + vp.ry(14.0f));
    const float content_w = std::max(action_w, std::max(title_w, strip_w));

    // Soft radial vignette underlay for crisp legibility over bright world geometry (zero boxy outline).
    const float sh_w = std::max(vp.rx(has_title ? 250.0f : 168.0f), content_w + vp.rx(has_title ? 156.0f : 112.0f));
    const float sh_h = (bot_edge - top_edge) + vp.ry(has_title ? 64.0f : 44.0f);
    canvas.sprite("hud.pk.sh", "materials/giltui/frontend/menu_shade.png",
                  cx - sh_w * 0.5f, (top_edge + bot_edge) * 0.5f - sh_h * 0.5f, sh_w, sh_h,
                  mul_alpha(0xFFFFFF82u, a), theme::kZFeather);

    const uint32_t accent = pickup_shown_.accent_crimson ? theme::kEyeDetected : theme::kGilt;

    auto draw_read_eye = [&](const char* prefix, float ex, float ey) {
        const float rx = vp.rx(8.2f);
        const float ry = vp.ry(4.8f);
        const float pts[16] = {
            ex - rx,        ey,
            ex - rx * 0.5f, ey - ry * 0.85f,
            ex,             ey - ry,
            ex + rx * 0.5f, ey - ry * 0.85f,
            ex + rx,        ey,
            ex + rx * 0.5f, ey + ry * 0.85f,
            ex,             ey + ry,
            ex - rx * 0.5f, ey + ry * 0.85f
        };
        char eid[48];
        std::snprintf(eid, sizeof(eid), "%s.eo", prefix);
        canvas.polygon(eid, pts, 8, mul_alpha(0x0A0608C8u, a), mul_alpha(theme::kBone, a), false, Z);
        std::snprintf(eid, sizeof(eid), "%s.ei", prefix);
        canvas.circle(eid, ex, ey, vp.ry(3.2f), mul_alpha(theme::kGiltCaption, a), 0, Z + 1);
        std::snprintf(eid, sizeof(eid), "%s.ep", prefix);
        canvas.circle(eid, ex, ey, vp.ry(1.35f), mul_alpha(0x0B0709F0u, a), 0, Z + 2);
    };

    // Row 1: [E] keycap + action verb (e.g. "[E] Take", "[E] Read", "[E] Open", "[E] Grab")
    if (has_action) {
        const float x0 = cx - action_w * 0.5f;
        if (show_keycap) {
            canvas.box("hud.pk.kc", x0, action_y - kh * 0.5f, kw, kh,
                       mul_alpha(0x0A0709CCu, a), mul_alpha(with_alpha(accent, 0xB8), a), Z - 1, vp.ry(3.0f));
            canvas.text("hud.pk.kt", key_str, x0 + kw * 0.5f, action_y,
                        mul_alpha(theme::kBone, a), key_px, font_display_.c_str(), 700, 0, 1, 1, Z);
        }
        const float vx = x0 + kw + key_gap;
        canvas.text("hud.pk.vs", pickup_shown_.action_verb.c_str(), vx + vp.rx(1.0f), action_y + vp.ry(1.2f),
                    mul_alpha(0x000000D0u, a), verb_px, font_display_.c_str(), 400, 0, 0, 1, Z - 1);
        canvas.text("hud.pk.v", pickup_shown_.action_verb.c_str(), vx, action_y,
                    mul_alpha(pickup_shown_.accent_crimson ? theme::kEyeDetected : theme::kBone, a),
                    verb_px, font_display_.c_str(), 400, 0, 0, 1, Z);
        if (inline_read_eye) {
            draw_read_eye("hud.pk.re", vx + vw + eye_gap + eye_w * 0.5f, action_y);
        }
    }

    // Row 2: Item Name (omitted for action-only world interactables & throwables)
    if (has_title) {
        canvas.text("hud.pk.nms", title_buf, cx + vp.rx(1.2f), title_y + vp.ry(1.4f),
                    mul_alpha(0x000000D8u, a), title_px, font_display_.c_str(), 400, 0, 1, 1, Z - 1);
        canvas.text("hud.pk.nm", title_buf, cx, title_y,
                    mul_alpha(theme::kBone, a), title_px, font_display_.c_str(), 400, 0, 1, 1, Z);
    }

    // Tapered GiltUI needle rule beneath the name
    if (has_rule) {
        const float half_in = std::max(vp.rx(44.0f), content_w * 0.5f + vp.rx(8.0f));
        canvas.needle_rule("hud.pk.rl", cx, rule_y,
                           half_in, half_in + vp.rx(22.0f),
                           a, accent, theme::kZHudOrnament);
    }

    // Row 3: Granular VTMB stat strip with gilded micro-diamond separators and framed status pills
    if (has_strip) {
        float x = cx - strip_w * 0.5f;
        char id[48];
        for (size_t i = 0; i < tok_count; ++i) {
            if (i > 0) {
                std::snprintf(id, sizeof(id), "hud.pk.d%u", static_cast<unsigned>(i));
                canvas.diamond(id, x - tok_gap * 0.5f, strip_y, vp.ry(2.1f),
                               mul_alpha(with_alpha(accent, 0x98), a), 0, theme::kZHudOrnament);
            }
            const DetailTok& t = toks[i];
            if (t.kind == TokKind::LabelValue) {
                std::snprintf(id, sizeof(id), "hud.pk.s%u.ls", static_cast<unsigned>(i));
                canvas.text(id, t.label, x + vp.rx(1.0f), strip_y + vp.ry(1.6f),
                            mul_alpha(0x000000D0u, a), lbl_px, font_display_.c_str(), 400, 0, 0, 1, Z - 1);
                std::snprintf(id, sizeof(id), "hud.pk.s%u.l", static_cast<unsigned>(i));
                canvas.text(id, t.label, x, strip_y + vp.ry(0.6f),
                            mul_alpha(theme::kBoneDim, a), lbl_px, font_display_.c_str(), 400, 0, 0, 1, Z);

                const float vx = x + t.lbl_w + lv_gap;
                std::snprintf(id, sizeof(id), "hud.pk.s%u.vs", static_cast<unsigned>(i));
                canvas.text(id, t.value, vx + vp.rx(1.0f), strip_y + vp.ry(1.2f),
                            mul_alpha(0x000000D8u, a), val_px, font_display_.c_str(), 700, 0, 0, 1, Z - 1);
                std::snprintf(id, sizeof(id), "hud.pk.s%u.v", static_cast<unsigned>(i));
                canvas.text(id, t.value, vx, strip_y,
                            mul_alpha(t.color, a), val_px, font_display_.c_str(), 700, 0, 0, 1, Z);
            } else if (t.kind == TokKind::Status) {
                // Distinct framed capsule badge so OWNED / FULL never merges visually with an adjacent category.
                std::snprintf(id, sizeof(id), "hud.pk.s%u.bg", static_cast<unsigned>(i));
                canvas.box(id, x, strip_y - pill_h * 0.5f, t.w, pill_h,
                           mul_alpha(0x0A0709C8u, a), mul_alpha(with_alpha(t.color, 0xB8), a), Z - 1, vp.ry(3.0f));
                std::snprintf(id, sizeof(id), "hud.pk.s%u.t", static_cast<unsigned>(i));
                canvas.text(id, t.value, x + t.w * 0.5f, strip_y,
                            mul_alpha(t.color, a), pill_px, font_display_.c_str(), 700, 0, 1, 1, Z);
            } else if (t.kind == TokKind::ReadEye) {
                std::snprintf(id, sizeof(id), "hud.pk.s%u", static_cast<unsigned>(i));
                draw_read_eye(id, x + t.w * 0.5f, strip_y);
            } else {
                const int px = (t.kind == TokKind::Highlight) ? vp.font_px(13.5f) : tag_px;
                const int wt = (t.kind == TokKind::Highlight) ? 700 : 600;
                std::snprintf(id, sizeof(id), "hud.pk.s%u.ts", static_cast<unsigned>(i));
                canvas.text(id, t.value, x + vp.rx(1.0f), strip_y + vp.ry(1.2f),
                            mul_alpha(0x000000D0u, a), px, font_display_.c_str(), wt, 0, 0, 1, Z - 1);
                std::snprintf(id, sizeof(id), "hud.pk.s%u.t", static_cast<unsigned>(i));
                canvas.text(id, t.value, x, strip_y,
                            mul_alpha(t.color, a), px, font_display_.c_str(), wt, 0, 0, 1, Z);
            }
            x += t.w + tok_gap;
        }
    }
}

void HudScreen::draw_toasts(UiCanvas& canvas) {
    if (toasts_.empty()) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::Toasts, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::Toasts, fx, fy);

    // Cardless toasts: right-anchored by default, left-anchored when flip_x; top-down or bottom-up when flip_y.
    const float needle_x = fx ? vp.from_right(408.0f) : vp.from_right(46.0f);
    const float text_x   = fx ? vp.from_right(392.0f) : vp.from_right(62.0f);
    const int text_align = fx ? 0 : 2;
    const float pitch_y  = vp.ry(66.0f);
    const float stack_h  = pitch_y * static_cast<float>(toasts_.size()) + vp.ry(16.0f);
    const float base_y   = fy ? vp.ry(134.0f) : vp.ry(48.0f);
    const float step_y   = fy ? -pitch_y : pitch_y;
    const float sh_y     = fy ? (base_y - pitch_y * static_cast<float>(toasts_.size() > 0 ? toasts_.size() - 1 : 0) - vp.ry(18.0f)) : vp.ry(30.0f);

    canvas.feather_underlay("hud.tf", vp.from_right(476.0f), sh_y,
                            vp.rx(476.0f), stack_h,
                            0.95f, fx, 3, 0x0000001Du, theme::kZToast - 5);

    float cur_y = base_y;
    for (size_t i = 0; i < toasts_.size(); ++i) {
        const ActiveToast& t = toasts_[i];
        float fade_in  = clampf(t.age / 0.28f, 0.0f, 1.0f);
        float fade_out = clampf((t.duration - t.age) / 0.50f, 0.0f, 1.0f);
        float ta = std::min(fade_in, fade_out);
        if (ta <= 0.005f) continue;

        float ease_in = 1.0f - (1.0f - fade_in) * (1.0f - fade_in);
        float slide = (1.0f - ease_in) * vp.rx(24.0f) * (fx ? -1.0f : 1.0f);
        uint32_t accent = toast_accent_color(t.kind);

        char id[48];
        float nx = needle_x + slide;
        float fy_pos = cur_y + vp.ry(16.0f);

        std::snprintf(id, sizeof(id), "hud.ts%u.nd", static_cast<unsigned>(i));
        canvas.line(id, nx, cur_y + vp.ry(25.0f), nx, cur_y + vp.ry(50.0f),
                    mul_alpha(with_alpha(accent, 0x88), ta), 1, theme::kZToast + 1);

        std::snprintf(id, sizeof(id), "hud.ts%u.fn", static_cast<unsigned>(i));
        if (t.kind == ToastKind::Quest) {
            canvas.diamond(id, nx, fy_pos, vp.ry(5.2f), 0x00000000u, mul_alpha(accent, ta), theme::kZToast + 2);
        } else if (t.kind == ToastKind::Masquerade) {
            canvas.diamond(id, nx, fy_pos, vp.ry(5.3f), mul_alpha(theme::kSealBrokenFill, ta),
                           mul_alpha(theme::kSealBrokenBorder, ta), theme::kZToast + 2);
            std::snprintf(id, sizeof(id), "hud.ts%u.cr", static_cast<unsigned>(i));
            float crx = vp.rx(4.1f), cry = vp.ry(4.1f);
            canvas.line(id, nx - crx, fy_pos + cry, nx + crx, fy_pos - cry, mul_alpha(0x0B0709E0u, ta), 1, theme::kZToast + 3);
        } else if (t.kind == ToastKind::Experience) {
            const float sx = vp.rx(1.0f), sy = vp.ry(1.0f);
            const float vpts[8] = { nx, fy_pos - 6.3f * sy, nx + 1.85f * sx, fy_pos, nx, fy_pos + 6.3f * sy, nx - 1.85f * sx, fy_pos };
            const float hpts[8] = { nx - 6.3f * sx, fy_pos, nx, fy_pos - 1.85f * sy, nx + 6.3f * sx, fy_pos, nx, fy_pos + 1.85f * sy };
            canvas.polygon(id, vpts, 4, mul_alpha(accent, ta), 0, false, theme::kZToast + 2);
            std::snprintf(id, sizeof(id), "hud.ts%u.f2", static_cast<unsigned>(i));
            canvas.polygon(id, hpts, 4, mul_alpha(accent, ta), 0, false, theme::kZToast + 2);
        } else if (t.kind == ToastKind::Alert) {
            canvas.diamond(id, nx, fy_pos, vp.ry(4.8f), mul_alpha(theme::kSealBrokenFill, ta),
                           mul_alpha(theme::kAlarm, ta), theme::kZToast + 2);
        } else {
            canvas.diamond(id, nx, fy_pos, vp.ry(4.4f), mul_alpha(accent, ta),
                           mul_alpha(theme::kGiltCaption, ta), theme::kZToast + 2);
        }

        char upper_title[192];
        format_upper_name(t.title.c_str(), upper_title, sizeof(upper_title));
        std::snprintf(id, sizeof(id), "hud.ts%u.t", static_cast<unsigned>(i));
        canvas.text(id, upper_title, text_x + slide, cur_y + vp.ry(16.0f),
                    mul_alpha(accent, ta),
                    vp.font_px(17.5f), font_display_.c_str(), 700, 0, text_align, 1, theme::kZToast + 3);

        if (!t.detail.empty()) {
            std::snprintf(id, sizeof(id), "hud.ts%u.d", static_cast<unsigned>(i));
            canvas.text(id, t.detail.c_str(), text_x + slide, cur_y + vp.ry(39.0f),
                        mul_alpha(theme::kToastDetail, ta),
                        vp.font_px(17.0f), font_detail_.c_str(), 400, BLSE_FONT_ITALIC, text_align, 1, theme::kZToast + 3);
        }

        cur_y += step_y;
    }
}

void HudScreen::draw_subtitles(UiCanvas& canvas) {
    if (subs_.count <= 0) {
        sub_tracks_.clear();
        sub_cache_.clear();
        return;
    }
    const UiViewport& vp = canvas.viewport();
    const int n = std::min(subs_.count, static_cast<int>(BLSE_SUBTITLE_MAX_LINES));
    const int font_px = vp.font_px(24.0f);
    const float line_step = vp.ry(34.0f);
    const float wrap_w = vp.rx(980.0f);
    const float base_y = vp.from_bottom(118.0f); // lower-middle, cleanly above bottom edge and clear of corner clusters
    const float cx = 0.5f;

    // Normalize shouting ALL-CAPS speaker prefix ("MALE: Heh, hey..." -> "Male: Heh, hey...")
    auto clean_line = [](const char* raw) -> std::string {
        std::string s = raw ? raw : "";
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
        const size_t colon = s.find(':');
        if (colon != std::string::npos && colon > 0 && colon < 28) {
            bool all_upper = true;
            for (size_t i = 0; i < colon; ++i) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                if (std::isalpha(c) && !std::isupper(c)) { all_upper = false; break; }
            }
            if (all_upper && std::any_of(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(colon), [](char c) { return (c & 0x80) != 0; })) {
                // Letters beyond ASCII: small ones after the first character.
                size_t first = 1;
                while (first < colon && (static_cast<unsigned char>(s[first]) & 0xC0) == 0x80) ++first;
                s = s.substr(0, first) + lang::lower(s.substr(first, colon - first)) + s.substr(colon);
            } else if (all_upper) {
                bool word_start = true;
                for (size_t i = 0; i < colon; ++i) {
                    const unsigned char c = static_cast<unsigned char>(s[i]);
                    if (std::isspace(c) || c == '-' || c == '_') {
                        word_start = true;
                    } else if (word_start) {
                        s[i] = static_cast<char>(std::toupper(c));
                        word_start = false;
                    } else {
                        s[i] = static_cast<char>(std::tolower(c));
                    }
                }
            }
        }
        return s;
    };

    // Separate status-effect / discipline feedback lines (Effect Gained/Lost, Obfuscate Timer,
    // Discipline Activated/Deactivated) and general HUD feedback notices ("Game Saved", etc.) from
    // NPC ambient speech subtitles. Both belong in the top-left corner, and status-effect notices
    // can be toggled off independently in MCM.
    auto classify_cleaned = [](const std::string& s) -> uint8_t {
        std::string low = s;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const bool has_colon = (low.find(':') != std::string::npos);
        if (const int kind = lang::notice_kind(s)) return static_cast<uint8_t>(kind); // a translated game's own notices
        if (low.rfind("effect gained:", 0) == 0 ||
            low.rfind("effect lost:", 0) == 0 ||
            low.rfind("lurking:", 0) == 0 ||
            low.find("obfuscate timer") != std::string::npos ||
            low.find("obfuscate failed") != std::string::npos) {
            return 1;
        }
        // Discipline activation/deactivation lines have no speaker colon and end with "activated"/"deactivated"
        if (!has_colon) {
            const bool ends_with_ended = low.size() > 6 && low.compare(low.size() - 6, 6, " ended") == 0;
            if (low.find(" activated") != std::string::npos ||
                low.find(" deactivated") != std::string::npos ||
                low.find(" expired") != std::string::npos ||
                ends_with_ended) {
                return 1;
            }
        }
        // Feedback lines with colons that are engine notices, NOT NPC speakers:
        if (low.rfind("mode selected:", 0) == 0 ||
            low.rfind("used key:", 0) == 0 ||
            low.rfind("lost key:", 0) == 0 ||
            low.rfind("damage inflicted:", 0) == 0 ||
            low.rfind("damage soaked:", 0) == 0 ||
            low.rfind("experience rewarded:", 0) == 0 ||
            low.rfind("money gained:", 0) == 0 ||
            low.rfind("money lost:", 0) == 0) {
            return 2;
        }
        if (has_colon) return 0; // speaker prefix => NPC dialogue
        if (low.find("game saved") != std::string::npos ||
            low.find("game saving") != std::string::npos ||
            low.find("auto-sav") != std::string::npos ||
            low.find("autosav") != std::string::npos ||
            low.find("quicksav") != std::string::npos ||
            low.find("quick sav") != std::string::npos ||
            low.find("can't save") != std::string::npos ||
            low.find("cannot save") != std::string::npos ||
            low.find("game loaded") != std::string::npos ||
            low.find("saving") == 0 ||
            low.find("screenshot") != std::string::npos ||
            low.find("cannot talk during combat") != std::string::npos ||
            low.find("must wait to use that discipline") != std::string::npos ||
            low.find("need more blood") != std::string::npos ||
            low.find("need lockpick") != std::string::npos ||
            low.find("feed attempt failed") != std::string::npos ||
            low.find("inadequate skill") != std::string::npos ||
            low.find("already sated") != std::string::npos ||
            low.find("diseased blood") != std::string::npos ||
            low.find("not a blueblood") != std::string::npos ||
            low.find("holster melee weapon") != std::string::npos ||
            low.find("lockpicking ") != std::string::npos ||
            low.find("no valid target") != std::string::npos ||
            low.find("target out of range") != std::string::npos ||
            low.find("target obstructed") != std::string::npos ||
            low.find("you have entered ") != std::string::npos ||
            low.find("you are not strong enough") != std::string::npos ||
            low.find("you gain no nourishment") != std::string::npos ||
            low.find("you cannot fight") != std::string::npos ||
            low.find("you already have this weapon") != std::string::npos ||
            low.find("your body rejects") != std::string::npos ||
            low.find("the cops are still looking") != std::string::npos ||
            low.find("doors unusable") != std::string::npos ||
            low.find("inventory full") != std::string::npos) {
            return 2;
        }
        return 0;
    };

    auto extract_speaker = [](const std::string& s) -> std::string {
        const size_t colon = s.find(':');
        if (colon == std::string::npos || colon == 0 || colon >= 28) return {};
        return s.substr(0, colon);
    };

    // Reuse cached cleaned/classified results for lines still present from previous frame.
    auto lookup_or_cache = [&](const char* raw_text) -> const SubClassifyCache& {
        for (const auto& entry : sub_cache_) {
            if (entry.raw == raw_text) return entry;
        }
        SubClassifyCache entry;
        entry.raw = raw_text;
        entry.cleaned = clean_line(raw_text);
        if (!entry.cleaned.empty()) {
            entry.kind = classify_cleaned(entry.cleaned);
            if (entry.kind == 0) entry.speaker = extract_speaker(entry.cleaned);
        }
        sub_cache_.push_back(std::move(entry));
        return sub_cache_.back();
    };

    // Drop lines that are gone, before any index into the cache is taken.
    if (sub_cache_.size() > static_cast<size_t>(BLSE_SUBTITLE_MAX_LINES)) {
        sub_cache_.erase(std::remove_if(sub_cache_.begin(), sub_cache_.end(), [&](const SubClassifyCache& c) {
            for (int i = 0; i < n; ++i) if (c.raw == subs_.lines[i].text) return false;
            return true;
        }), sub_cache_.end());
    }

    // Resolve all active entries first so sub_cache_ cannot reallocate while holding pointers.
    size_t resolved_idx[BLSE_SUBTITLE_MAX_LINES] = {};
    int resolved_count = 0;
    float resolved_alpha[BLSE_SUBTITLE_MAX_LINES] = {};
    for (int i = 0; i < n; ++i) {
        const float a = clampf(subs_.lines[i].alpha, 0.0f, 1.0f);
        if (!subs_.lines[i].text[0] || a <= 0.01f) continue;
        const SubClassifyCache& ref = lookup_or_cache(subs_.lines[i].text);
        if (ref.cleaned.empty()) continue;
        resolved_idx[resolved_count] = static_cast<size_t>(&ref - sub_cache_.data());
        resolved_alpha[resolved_count] = a;
        ++resolved_count;
    }

    const std::string* notices[6] = {};
    float notice_alphas[6] = {};
    int notice_count = 0;

    const SubClassifyCache* cleaned_speech[BLSE_SUBTITLE_MAX_LINES] = {};
    float cleaned_in_alpha[BLSE_SUBTITLE_MAX_LINES] = {};
    int cleaned_count = 0;
    for (int i = 0; i < resolved_count; ++i) {
        const SubClassifyCache& entry = sub_cache_[resolved_idx[i]];
        const float a = resolved_alpha[i];
        if (entry.kind == 1) {
            if (!hide_status_notices_ && notice_count < 6) {
                notices[notice_count] = &entry.cleaned;
                notice_alphas[notice_count] = a;
                ++notice_count;
            }
            continue;
        }
        if (entry.kind == 2) {
            if (notice_count < 6) {
                notices[notice_count] = &entry.cleaned;
                notice_alphas[notice_count] = a;
                ++notice_count;
            }
            continue;
        }
        cleaned_speech[cleaned_count] = &entry;
        cleaned_in_alpha[cleaned_count] = a;
        ++cleaned_count;
    }

    // Prune tracked lines that have left CHudChat.
    for (auto it = sub_tracks_.begin(); it != sub_tracks_.end();) {
        bool still_present = false;
        for (int i = 0; i < cleaned_count; ++i) {
            if (cleaned_speech[i]->cleaned == it->text) { still_present = true; break; }
        }
        if (!still_present) it = sub_tracks_.erase(it);
        else ++it;
    }

    // Track arrival times, shorten linger duration via subtitle_duration_scale_, and rapidly fade
    // out older lines from the same speaker so cutscene dialogue never stacks stale lines.
    const std::string* raw_lines[BLSE_SUBTITLE_MAX_LINES] = {};
    float raw_alphas[BLSE_SUBTITLE_MAX_LINES] = {};
    int raw_count = 0;
    const float dur_scale = clampf(subtitle_duration_scale_, 0.40f, 2.00f);
    for (int i = 0; i < cleaned_count; ++i) {
        const SubClassifyCache& entry = *cleaned_speech[i];
        const std::string& txt = entry.cleaned;
        int trk_idx = -1;
        for (int k = 0; k < static_cast<int>(sub_tracks_.size()); ++k) {
            if (sub_tracks_[static_cast<size_t>(k)].text == txt) { trk_idx = k; break; }
        }
        if (trk_idx < 0) {
            const std::string& spk = entry.speaker;
            if (!spk.empty()) {
                for (auto& old : sub_tracks_) {
                    if (old.speaker == spk) {
                        const float cap = clock_ + 0.35f;
                        if (old.cap_end < 0.0f || cap < old.cap_end) old.cap_end = cap;
                    }
                }
            }
            size_t spoken_chars = txt.size();
            const size_t colon = txt.find(':');
            if (colon != std::string::npos && colon < 28 && colon + 1 < txt.size()) {
                spoken_chars = txt.size() - (colon + 1);
                while (spoken_chars > 0 && txt[txt.size() - spoken_chars] == ' ') --spoken_chars;
            }
            const float base_unit = clampf(static_cast<float>(spoken_chars) / 19.0f + 0.65f, 1.4f, 6.5f);
            sub_tracks_.push_back({txt, spk, clock_, -1.0f, base_unit});
            trk_idx = static_cast<int>(sub_tracks_.size()) - 1;
        }
        const SubTrack& trk = sub_tracks_[static_cast<size_t>(trk_idx)];
        const float base_dur = trk.base_dur_unit * dur_scale;
        float end_time = trk.first_seen + base_dur;
        if (trk.cap_end > 0.0f) end_time = std::min(end_time, trk.cap_end);
        const float remaining = end_time - clock_;
        if (remaining <= 0.0f) continue;
        const float local_fade = clampf(remaining / 0.45f, 0.0f, 1.0f);
        const float final_a = cleaned_in_alpha[i] * local_fade;
        if (final_a <= 0.01f) continue;
        raw_lines[raw_count] = &txt;
        raw_alphas[raw_count] = final_a;
        ++raw_count;
    }

    // Show at most the 3 most recent non-notice ambient subtitle lines.
    const int start = std::max(0, raw_count - 3);
    float max_alpha = 0.0f;
    float max_w = 0.0f;
    float total_h = 0.0f;
    const std::string* lines[3] = {};
    float alphas[3] = {};
    float line_h[3] = {};
    int valid = 0;
    for (int i = start; i < raw_count && valid < 3; ++i) {
        lines[valid] = raw_lines[i];
        alphas[valid] = raw_alphas[i];
        max_alpha = std::max(max_alpha, alphas[valid]);
        float tw = 0.0f, th = 0.0f;
        if (canvas.measure_text(lines[valid]->c_str(), font_px, font_detail_.c_str(), 400, 0, tw, th, wrap_w, 1.05f)) {
            max_w = std::max(max_w, std::min(tw, wrap_w));
            line_h[valid] = std::max(line_step, th + vp.ry(8.0f));
        } else {
            const float est_w = vp.rx(10.0f * static_cast<float>(lines[valid]->size()));
            max_w = std::max(max_w, std::min(wrap_w, est_w));
            const int est_lines = std::max(1, static_cast<int>(std::ceil(est_w / std::max(0.01f, wrap_w))));
            line_h[valid] = line_step * static_cast<float>(est_lines);
        }
        total_h += line_h[valid];
        ++valid;
    }

    char id[32];
    if (notice_count > 0) {
        const int n_px = vp.font_px(21.0f);
        const float nx = vp.rx(48.0f);
        float ny = vp.ry(40.0f);
        const float n_step = vp.ry(28.0f);
        for (int i = 0; i < notice_count; ++i) {
            const float a = notice_alphas[i];
            std::snprintf(id, sizeof(id), "hud.sys%d.s", i);
            canvas.text(id, notices[i]->c_str(), nx + vp.rx(1.5f), ny + vp.ry(1.5f),
                        mul_alpha(0x000000D8u, a), n_px, font_detail_.c_str(), 400, 0, 0, 0, theme::kZToast + 2);
            std::snprintf(id, sizeof(id), "hud.sys%d.t", i);
            canvas.text(id, notices[i]->c_str(), nx, ny,
                        mul_alpha(0xEAE0CCF2u, a), n_px, font_detail_.c_str(), 400, 0, 0, 0, theme::kZToast + 3);
            ny += n_step;
        }
    }

    if (valid == 0 || max_alpha <= 0.01f) return;

    LayoutTransformScope lsc(canvas, LayoutSlot::Subtitles, layout_);
    bool sub_fx = false, sub_fy = false;
    slot_flips(layout_, LayoutSlot::Subtitles, sub_fx, sub_fy);
    (void)sub_fx;
    const float top_y = base_y - total_h;
    // Soft edge-free elliptical shade behind the active subtitle lines for effortless readability.
    const float sh_w = std::max(vp.rx(460.0f), max_w + vp.rx(220.0f));
    const float sh_h = total_h + vp.ry(96.0f);
    canvas.sprite("hud.sub.sh", "materials/giltui/frontend/menu_shade.png",
                  cx - sh_w * 0.5f, top_y + total_h * 0.5f - sh_h * 0.5f, sh_w, sh_h,
                  mul_alpha(0xFFFFFF98u, max_alpha), theme::kZToast - 2);

    float cur_y = top_y;
    for (int k = 0; k < valid; ++k) {
        const int i = sub_fy ? (valid - 1 - k) : k;
        const float y = cur_y + line_h[i] * 0.5f;
        cur_y += line_h[i];
        const float a = alphas[i];
        std::snprintf(id, sizeof(id), "hud.sub%d.s", k);
        canvas.text(id, lines[i]->c_str(), cx + vp.rx(1.5f), y + vp.ry(1.8f),
                    mul_alpha(0x000000E0u, a), font_px, font_detail_.c_str(), 400, 0, 1, 1,
                    theme::kZToast + 2, wrap_w, 1.05f);
        std::snprintf(id, sizeof(id), "hud.sub%d.t", k);
        canvas.text(id, lines[i]->c_str(), cx, y,
                    mul_alpha(0xF2ECE0F5u, a), font_px, font_detail_.c_str(), 400, 0, 1, 1,
                    theme::kZToast + 3, wrap_w, 1.05f);
    }
}

void HudScreen::draw_tutorial_popup(UiCanvas& canvas) {
    if (tut_alpha_ <= 0.01f || tut_shown_.text.empty()) return;
    const MenuFrame mf(canvas.viewport());
    const float a = clampf(tut_alpha_, 0.0f, 1.0f);
    const int Z = theme::kZToast + 40;

    // Subtle lift on entry for tactile polish.
    const float y_off = (1.0f - a) * mf.dh(8.0f);
    const float card_w_ref = 700.0f;
    const float pad_x_ref  = 58.0f;
    const float text_w_ref_px = card_w_ref - pad_x_ref * 2.0f;
    const int body_px = mf.font(21.5f);

    float tw = 0.0f, th = 0.0f;
    float body_h_ref = 160.0f;
    if (canvas.measure_text(tut_shown_.text.c_str(), body_px, font_detail_.c_str(), 400, 0,
                            tw, th, mf.dw(text_w_ref_px), 1.30f) && th > 0.0f) {
        body_h_ref = (th * mf.h) / mf.fit;
    } else {
        int lines = 1;
        int col = 0;
        for (char c : tut_shown_.text) {
            if (c == '\n') { ++lines; col = 0; }
            else if (++col >= 48) { ++lines; col = 0; }
        }
        body_h_ref = static_cast<float>(lines) * 30.0f;
    }

    const bool has_prompt = !tut_shown_.prompt.empty();
    const float header_h = 98.0f;
    const float footer_h = has_prompt ? 74.0f : 36.0f;
    const float card_h_ref = std::clamp(header_h + body_h_ref + footer_h, 250.0f, 680.0f);
    const float x0_ref = 960.0f - card_w_ref * 0.5f;
    const float y0_ref = 500.0f - card_h_ref * 0.5f;

    // Gentle local vignette behind the card without blacking out the tutorial subject on screen.
    draw_panel_frame(canvas, mf, "hud.tut.bg",
                     mf.x(x0_ref), mf.y(y0_ref) + y_off, mf.dw(card_w_ref), mf.dh(card_h_ref),
                     a, Z, 74.0f);

    // Tracked uppercase gothic header
    std::string raw_title = tut_shown_.title.empty() ? "TUTORIAL" : tut_shown_.title;
    const std::string tracked = lang::tracked(raw_title);
    canvas.text("hud.tut.tt", tracked.c_str(), mf.x(960.0f), mf.y(y0_ref + 44.0f) + y_off,
                mul_alpha(theme::kGilt, a), mf.font(19.0f), font_display_.c_str(), 700, 0, 1, 1, Z + 6);
    canvas.needle_rule("hud.tut.rl", mf.x(960.0f), mf.y(y0_ref + 74.0f) + y_off,
                       mf.dw(160.0f), mf.dw(260.0f), a, theme::kGilt, Z + 5);

    // Body copy (Cormorant with warm bone ink)
    const float body_top_y = mf.y(y0_ref + header_h) + y_off;
    const float body_box_h = mf.dh(card_h_ref - header_h - footer_h + 8.0f);
    const ClipRect bclip{true, mf.x(x0_ref + pad_x_ref - 4.0f), body_top_y,
                         mf.dw(text_w_ref_px + 8.0f), body_box_h};
    canvas.text("hud.tut.bd", tut_shown_.text.c_str(), mf.x(x0_ref + pad_x_ref), body_top_y,
                mul_alpha(theme::kBone, a), body_px, font_detail_.c_str(), 400, 0, 0, 0, Z + 6,
                mf.dw(text_w_ref_px), 1.30f, false, bclip);

    // Subtle bottom prompt ("Left-click to continue")
    if (has_prompt) {
        const float hr_y = mf.y(y0_ref + card_h_ref - 56.0f) + y_off;
        canvas.box("hud.tut.hr", mf.x(x0_ref + 48.0f), hr_y, mf.dw(card_w_ref - 96.0f), mf.dh(1.0f),
                   mul_alpha(0xC9A35C36u, a), 0, Z + 5);
        std::string prompt_clean = tut_shown_.prompt;
        if (!prompt_clean.empty()) {
            prompt_clean[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(prompt_clean[0])));
        }
        canvas.text("hud.tut.pr", prompt_clean.c_str(), mf.x(960.0f), mf.y(y0_ref + card_h_ref - 28.0f) + y_off,
                    mul_alpha(theme::kGiltCaption, a * 0.92f), mf.font(17.5f), font_detail_.c_str(),
                    400, BLSE_FONT_ITALIC, 1, 1, Z + 6);
    }
}

void HudScreen::draw_quest_banner(UiCanvas& canvas) {
    if (quest_banners_.empty()) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::QuestBanner, layout_);
    const QuestBannerEntry& qb = quest_banners_.front();
    const UiViewport& vp = canvas.viewport();
    const float t = qb.age;
    const int Z = theme::kZToast + 6;
    const float cx = 0.5f;

    auto stage_alpha = [](float local_t, float dur, float fade_in, float fade_out) -> float {
        if (local_t <= 0.0f || local_t >= dur) return 0.0f;
        const float a_in  = clampf(local_t / std::max(0.01f, fade_in), 0.0f, 1.0f);
        const float a_out = clampf((dur - local_t) / std::max(0.01f, fade_out), 0.0f, 1.0f);
        return std::min(a_in, a_out);
    };

    std::string caption;     // Small tracked gilt label above rule (optional)
    std::string headline;    // Large Skyrim-style Cinzel headline (optional)
    std::string body;        // Wrapped objective / reward line below rule (optional)
    uint32_t headline_col = 0xF4ECE0FFu;
    uint32_t rule_col     = theme::kGilt;
    float a = 0.0f;
    float local_t = t;
    bool body_italic = false;

    if (qb.kind == QuestBannerKind::Started) {
        if (t < 3.40f) {
            // Stage 1: "STARTED: <QUEST NAME>"
            local_t = t;
            a = stage_alpha(local_t, 3.40f, 0.40f, 0.55f);
            headline = lang::tracked(lang::fill("Started: %s", {qb.title}));
        } else if (!qb.objective.empty() && t >= 3.60f) {
            // Stage 2: Objective reveal right after quest start
            const float obj_dur = 4.60f + std::min(1.4f, static_cast<float>(qb.objective.size()) * 0.012f);
            local_t = t - 3.60f;
            a = stage_alpha(local_t, obj_dur, 0.35f, 0.65f);
            caption = lang::tracked("CURRENT OBJECTIVE");
            body = qb.objective;
        }
    } else if (qb.kind == QuestBannerKind::Updated) {
        const float dur = 4.80f + std::min(1.4f, static_cast<float>(qb.objective.size()) * 0.012f);
        local_t = t;
        a = stage_alpha(local_t, dur, 0.35f, 0.65f);
        if (!qb.title.empty()) {
            caption = lang::tracked(qb.title);
        } else {
            caption = lang::tracked("OBJECTIVE UPDATED");
        }
        body = qb.objective;
    } else if (qb.kind == QuestBannerKind::Completed) {
        local_t = t;
        a = stage_alpha(local_t, 4.20f, 0.38f, 0.65f);
        headline = lang::tracked(lang::fill("Completed: %s", {qb.title}));
        headline_col = 0xEED084FFu;
        body = qb.reward_text;
        body_italic = true;
    } else { // Failed
        local_t = t;
        a = stage_alpha(local_t, 4.20f, 0.38f, 0.65f);
        headline = lang::tracked(lang::fill("Failed: %s", {qb.title}));
        headline_col = theme::kAlarm;
        rule_col = theme::kAlarm;
        body = qb.objective;
        body_italic = true;
    }

    if (a <= 0.01f) return;

    const float ease_in = 1.0f - std::pow(1.0f - clampf(local_t / 0.55f, 0.0f, 1.0f), 3.0f);
    const float lift = (1.0f - ease_in) * vp.ry(5.0f);
    const float base_y = vp.ry(144.0f) + lift;
    const float wrap_w = vp.rx(860.0f);

    // Soft edge-free elliptical shade behind the banner so letters read crisply over any sky or neon.
    const float sh_w = vp.rx(!body.empty() ? 980.0f : 780.0f);
    const float sh_h = vp.ry(!body.empty() ? 196.0f : 138.0f);
    const float sh_cy = base_y + vp.ry(!body.empty() ? 32.0f : 6.0f);
    canvas.sprite("hud.qb.sh", "materials/giltui/frontend/menu_shade.png",
                  cx - sh_w * 0.5f, sh_cy - sh_h * 0.5f, sh_w, sh_h,
                  mul_alpha(0xFFFFFF94u, a), Z - 2);

    bool qb_fx = false, qb_fy = false;
    slot_flips(layout_, LayoutSlot::QuestBanner, qb_fx, qb_fy);
    (void)qb_fx;

    float rule_y = base_y + vp.ry(28.0f);
    const float title_y = qb_fy ? (base_y + vp.ry(!body.empty() ? 54.0f : 28.0f)) : base_y;
    if (qb_fy) rule_y = title_y - vp.ry(!headline.empty() ? 28.0f : 18.0f);
    if (!headline.empty()) {
        const int hl_px = vp.font_px(28.0f);
        canvas.text("hud.qb.hs", headline.c_str(), cx + vp.rx(1.5f), title_y + vp.ry(2.0f),
                    mul_alpha(0x000000DCu, a), hl_px, font_display_.c_str(), 700, 0, 1, 1, Z + 2);
        canvas.text("hud.qb.hl", headline.c_str(), cx, title_y,
                    mul_alpha(headline_col, a), hl_px, font_display_.c_str(), 700, 0, 1, 1, Z + 3);
        if (!qb_fy) rule_y = base_y + vp.ry(28.0f);
    } else if (!caption.empty()) {
        const int cap_px = vp.font_px(13.5f);
        canvas.text("hud.qb.cs", caption.c_str(), cx + vp.rx(1.2f), title_y + vp.ry(1.5f),
                    mul_alpha(0x000000D0u, a), cap_px, font_display_.c_str(), 700, 0, 1, 1, Z + 2);
        canvas.text("hud.qb.cp", caption.c_str(), cx, title_y,
                    mul_alpha(theme::kGilt, a), cap_px, font_display_.c_str(), 700, 0, 1, 1, Z + 3);
        if (!qb_fy) rule_y = base_y + vp.ry(18.0f);
    }

    // Expanding tapered brass needle rule
    const float rw = vp.rx(190.0f) * (0.25f + 0.75f * ease_in);
    const float rw_out = vp.rx(310.0f) * (0.25f + 0.75f * ease_in);
    canvas.needle_rule("hud.qb.rl", cx, rule_y, rw, rw_out, a, rule_col, Z + 2);

    if (!body.empty()) {
        const int bd_px = vp.font_px(body_italic ? 22.0f : 25.0f);
        const int bd_flags = body_italic ? BLSE_FONT_ITALIC : 0;
        const uint32_t bd_col = body_italic ? theme::kGiltCaption : 0xF2ECE0FFu;
        const float by = qb_fy ? (rule_y - vp.ry(36.0f)) : (rule_y + vp.ry(18.0f));
        canvas.text("hud.qb.bs", body.c_str(), cx + vp.rx(1.5f), by + vp.ry(1.8f),
                    mul_alpha(0x000000E0u, a), bd_px, font_detail_.c_str(), 400, bd_flags, 1, 0,
                    Z + 2, wrap_w, 1.16f);
        canvas.text("hud.qb.bd", body.c_str(), cx, by,
                    mul_alpha(bd_col, a), bd_px, font_detail_.c_str(), 400, bd_flags, 1, 0,
                    Z + 3, wrap_w, 1.16f);
    }
}

void HudScreen::draw_feeding_bar(UiCanvas& canvas) {
    if (feed_alpha_ <= 0.01f) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::Feeding, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::Feeding, fx, fy);
    const float a = feed_alpha_;
    const float cx = 0.5f;
    const int Z = theme::kZHudText + 10;

    // Symmetrical double-rounded pre-lit brass vial matching the health & blood tubes.
    const float vial_w = vp.rx(kFeedHousing.length);
    const float vial_h = vp.ry(kFeedHousing.height);
    const float vial_x = cx - vial_w * 0.5f;
    const float vial_cy = vp.ry(72.0f);

    // Soft elliptical shadow behind the floating top-center vessel
    canvas.soft_shadow("hud.fd.sh", vial_x - vp.rx(10.0f), vial_cy - vial_h * 0.5f - vp.ry(6.0f),
                       vial_w + vp.rx(20.0f), vial_h + vp.ry(12.0f),
                       vp.ry(34.0f), 0.52f, a, Z - 4);

    // Subtle crimson warning pulse when victim's blood is critically low (killing threshold)
    const float low_t = clampf((0.25f - feed_smooth_) / 0.25f, 0.0f, 1.0f);
    const float fd_pulse = (low_t > 0.0f) ? (0.5f + 0.5f * std::sin(clock_ * 6.4f)) * low_t : 0.0f;

    VialBarSpec fd_vial;
    fd_vial.x              = vial_x;
    fd_vial.cy             = vial_cy;
    fd_vial.housing        = &kFeedHousing;
    fd_vial.value          = clampf(feed_smooth_, 0.0f, 1.0f);
    fd_vial.trail          = clampf(feed_trail_, fd_vial.value, 1.0f);
    fd_vial.alpha          = a;
    fd_vial.pulse          = fd_pulse;
    fd_vial.time           = clock_ + 31.0f;
    fd_vial.slosh          = feed_slosh_;
    fd_vial.flip_x         = fx;
    fd_vial.flip_y         = fy;
    fd_vial.wave_px        = 1.4f;
    fd_vial.wave_speed     = 0.7f;
    fd_vial.bubbles        = 4;
    fd_vial.bubble_color   = 0xA8303A70u;
    fd_vial.body_color     = theme::kBloodBody;
    fd_vial.rim_color      = theme::kBloodRim;
    fd_vial.shimmer_tint   = 0xB8202C40u;
    fd_vial.meniscus_color = 0xB82A3498u;
    fd_vial.trail_color    = theme::kTrailBlood;
    fd_vial.cap_color      = theme::kGilt;
    fd_vial.z_base         = Z;
    canvas.vial_bar("hud.fd", fd_vial);
}

void HudScreen::draw_progress_bar(UiCanvas& canvas) {
    if (prog_alpha_ <= 0.01f) return;
    const UiViewport& vp = canvas.viewport();
    const float a = prog_alpha_;
    const float cx = 0.5f;
    const int Z = theme::kZHudText + 10;

    // Pointed-finial brass & glass vial at lower-center (inspired by vanilla VTMB's lockpick bar).
    const float vial_w = vp.rx(kProgressHousing.length);
    const float vial_h = vp.ry(kProgressHousing.height);
    const float vial_x = cx - vial_w * 0.5f;
    const float vial_cy = vp.from_bottom(176.0f);

    std::string raw_low = prog_shown_.label;
    for (char& ch : raw_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const bool is_lock = ((prog_shown_.flags & 0x04u) != 0u) || (raw_low.find("lock") != std::string::npos);
    const bool is_expl = ((prog_shown_.flags & 0x20u) != 0u) || ((prog_shown_.flags & 0x40u) != 0u) ||
                         (raw_low.find("explos") != std::string::npos);

    char label[128] = {};
    if (prog_result_state_ == 1) {
        if (is_expl) std::snprintf(label, sizeof(label), "EXPLOSIVE ARMED");
        else if (is_lock) std::snprintf(label, sizeof(label), "UNLOCKED");
        else std::snprintf(label, sizeof(label), "COMPLETE");
    } else if (prog_result_state_ == 2) {
        if (is_lock) std::snprintf(label, sizeof(label), "LOCKPICKING FAILED");
        else std::snprintf(label, sizeof(label), "FAILED");
    } else if (prog_result_state_ == 3) {
        std::snprintf(label, sizeof(label), "ABORTED");
    } else if (!prog_shown_.label.empty()) {
        format_upper_name(prog_shown_.label.c_str(), label, sizeof(label));
    } else if (is_lock) {
        std::snprintf(label, sizeof(label), "LOCKPICKING");
    } else if (is_expl) {
        std::snprintf(label, sizeof(label), "ARMING EXPLOSIVE");
    } else {
        std::snprintf(label, sizeof(label), "IN PROGRESS");
    }

    // Soft radial vignette shade behind the floating vial & caption (zero rectangular edges)
    const float sh_w = vial_w + vp.rx(240.0f);
    const float sh_h = vial_h + vp.ry(168.0f);
    const float sh_cy = vial_cy - vp.ry(10.0f);
    canvas.sprite("hud.pg.sh", "materials/giltui/frontend/menu_shade.png",
                  cx - sh_w * 0.5f, sh_cy - sh_h * 0.5f, sh_w, sh_h,
                  mul_alpha(0xFFFFFF9Cu, a), Z - 4);

    // Crisp uppercase Cinzel caption centered cleanly above the brass tube
    const float lbl_y = vial_cy - vp.ry(23.0f);
    const int lbl_px = vp.font_px(14.5f);
    const uint32_t lbl_col = (prog_result_state_ == 2) ? theme::kAlarm
                           : (prog_result_state_ == 1) ? 0xF5D98EFFu
                           : (prog_result_state_ == 3) ? theme::kBoneDim
                                                       : theme::kGiltCaption;
    canvas.text("hud.pg.lbs", label, cx + vp.rx(1.0f), lbl_y + vp.ry(1.2f),
                mul_alpha(0x000000D0u, a), lbl_px, font_display_.c_str(), 700, 0, 1, 1, Z + 10);
    canvas.text("hud.pg.lbl", label, cx, lbl_y,
                mul_alpha(lbl_col, a), lbl_px, font_display_.c_str(), 700, 0, 1, 1, Z + 11);

    VialBarSpec pg_vial;
    pg_vial.x          = vial_x;
    pg_vial.cy         = vial_cy;
    pg_vial.housing    = &kProgressHousing;
    pg_vial.value      = clampf(prog_smooth_, 0.0f, 1.0f);
    pg_vial.trail      = pg_vial.value;
    pg_vial.alpha      = a;
    pg_vial.pulse      = (prog_result_state_ == 2) ? (0.5f + 0.5f * std::sin(clock_ * 8.0f)) : 0.0f;
    pg_vial.time       = clock_ + 17.0f;
    pg_vial.slosh      = 0.0f;
    pg_vial.wave_px    = 1.1f;
    pg_vial.wave_speed = 0.85f;
    pg_vial.bubbles    = (prog_result_state_ == 2) ? 0 : 3;
    if (prog_result_state_ == 2) {
        pg_vial.body_color     = 0x641018FFu;
        pg_vial.rim_color      = 0xB41824FFu;
        pg_vial.shimmer_tint   = 0xA8162248u;
        pg_vial.meniscus_color = 0xBE202C98u;
        pg_vial.bubble_color   = 0xB4182460u;
    } else if (prog_result_state_ == 1) {
        pg_vial.body_color     = 0xB88C34FFu;
        pg_vial.rim_color      = 0xF8DE8CFFu;
        pg_vial.shimmer_tint   = 0xFFE69858u;
        pg_vial.meniscus_color = 0xFFF0B4A8u;
        pg_vial.bubble_color   = 0xFFE8A070u;
    } else {
        pg_vial.body_color     = 0x8F6828FFu;
        pg_vial.rim_color      = 0xE6C26EFFu;
        pg_vial.shimmer_tint   = 0xE8C46E44u;
        pg_vial.meniscus_color = 0xF0D28498u;
        pg_vial.bubble_color   = 0xE6C26E66u;
    }
    pg_vial.trail_color = pg_vial.body_color;
    pg_vial.cap_color   = theme::kGilt;
    pg_vial.z_base      = Z;
    canvas.vial_bar("hud.pg", pg_vial);
}

void HudScreen::draw_status_effects(UiCanvas& canvas) {
    if (!status_widgets_enabled_ || status_effects_.empty()) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::StatusEffects, layout_);
    const UiViewport& vp = canvas.viewport();
    bool fx = false, fy = false;
    slot_flips(layout_, LayoutSlot::StatusEffects, fx, fy);
    const int Z = theme::kZHudOrnament + 4;

    constexpr float kIconRef = 44.0f;
    constexpr float kPitchRef = 56.0f;
    const float cx = vp.from_right(54.0f);
    const float iw = vp.rx(kIconRef);
    const float ih = vp.ry(kIconRef);
    const float pitch = vp.ry(kPitchRef);
    const float start_y = fy ? vp.ry(358.0f) : vp.ry(190.0f);
    const float step_y  = fy ? -pitch : pitch;
    const float u0 = fx ? 1.0f : 0.0f, u1 = fx ? 0.0f : 1.0f;

    const int count = std::min(static_cast<int>(status_effects_.size()), static_cast<int>(BLSE_MAX_STATUS_EFFECTS));
    char id[32];
    for (int i = 0; i < count; ++i) {
        const StatusEffectView& ef = status_effects_[static_cast<size_t>(i)];
        if (ef.icon.empty()) continue;
        const std::string path = "materials/giltui/effects/" + ef.icon + ".png";
        const float cy = start_y + step_y * static_cast<float>(i);
        const float ix = cx - iw * 0.5f;
        const float iy = cy - ih * 0.5f;

        const float rem = clampf(ef.remaining, 0.0f, 1.0f);
        float pulse = 1.0f;
        if (ef.duration > 0.0f && rem < 0.15f) {
            pulse = 0.65f + 0.35f * (0.5f + 0.5f * std::sin(clock_ * 9.0f));
        }

        const uint32_t bright_col = ef.is_debuff ? 0xB41622FFu : 0xE4BE6CFFu;
        const uint32_t dim_col    = ef.is_debuff ? 0x54121866u : 0x52422466u;

        const float halo_w = vp.rx(kIconRef * 1.75f);
        const float halo_h = vp.ry(kIconRef * 1.75f);
        std::snprintf(id, sizeof(id), "hud.se%d.bg", i);
        canvas.sprite(id, "materials/giltui/frontend/menu_shade.png",
                      cx - halo_w * 0.5f, cy - halo_h * 0.5f, halo_w, halo_h,
                      0xFFFFFF78u, Z - 1);

        std::snprintf(id, sizeof(id), "hud.se%d.sh", i);
        canvas.sprite(id, path.c_str(), ix + vp.rx(1.5f), iy + vp.ry(1.8f), iw, ih,
                      0x00000090u, Z, 0.0f, false, u0, 0.0f, u1, 1.0f);

        std::snprintf(id, sizeof(id), "hud.se%d.d", i);
        canvas.sprite(id, path.c_str(), ix, iy, iw, ih, dim_col, Z + 1, 0.0f, false, u0, 0.0f, u1, 1.0f);

        if (rem > 0.005f) {
            const float bh = ih * rem;
            const float by = fy ? iy : (iy + ih * (1.0f - rem));
            const float v0 = fy ? 0.0f : (1.0f - rem);
            const float v1 = fy ? rem  : 1.0f;
            std::snprintf(id, sizeof(id), "hud.se%d.f", i);
            canvas.sprite(id, path.c_str(), ix, by, iw, bh,
                          mul_alpha(bright_col, pulse), Z + 2, 0.0f, false,
                          u0, v0, u1, v1);
        }
    }
}

void HudScreen::draw_humanity_lost_emblem(UiCanvas& canvas) {
    if (!humanity_lost_active_) return;
    LayoutTransformScope lsc(canvas, LayoutSlot::HumanityLost, layout_);
    // Continuous downward cylindrical slot-machine wheel with physical follow-through, anticipation, & squash:
    //   0.00..0.22s : snappy roll DOWN from over the top of the drum (-56 deg -> +14 deg catch) with subtle downward squash
    //   0.22..0.54s : underdamped spring detent bounce (+14 deg -> -5 deg rebound -> +1.3 deg -> 0 deg) with subtle elastic settle
    //   0.54..2.48s : crisp flat stationary hold (32x32px compact emblem on right-middle edge)
    //   2.48..2.61s : subtle upward anticipation jump (-12.5 deg) with slight stretch before release
    //   2.61..2.86s : brisk whip DOWN around the underside of the cylinder (+63 deg) with subtle vertical squash
    //   2.86..2.96s : soft diffuse crimson puff dissipates below center
    constexpr float kEntryRoll   = 0.22f;
    constexpr float kEntrySettle = 0.54f;
    constexpr float kExitStart   = 2.48f;
    constexpr float kUnlatchEnd  = 2.61f;
    constexpr float kExitRollEnd = 2.86f;
    constexpr float kTotalDur    = 2.96f;
    constexpr float kPi          = 3.14159265f;

    const float t = humanity_lost_age_;
    if (t < 0.0f || t >= kTotalDur) return;

    const UiViewport& vp = canvas.viewport();
    const int Z = theme::kZToast + 12;

    float theta        = 0.0f; // angle on vertical reel drum: <0 above center (receding), 0 front, >0 below center (receding)
    float squash_y     = 1.0f; // subtle vertical squash (<1) / stretch (>1) for physical weight
    float squash_x     = 1.0f; // gentle volume-preserving horizontal counter-scale
    float icon_fade    = 1.0f;
    float haze_a       = 0.0f;
    float haze_y_off   = 0.0f;
    float haze_stretch = 1.0f;
    float flash_a      = 0.0f;

    if (t < kEntryRoll) {
        const float u = clampf(t / kEntryRoll, 0.0f, 1.0f);
        const float ease = 1.0f - std::pow(1.0f - u, 2.5f);
        theta        = -0.98f + (0.24f + 0.98f) * ease;
        const float sq = std::sin(u * kPi * 0.78f);
        squash_y     = 1.0f - 0.14f * sq;
        squash_x     = 1.0f + 0.05f * sq;
        icon_fade    = clampf(0.35f + 0.65f * (u / 0.20f), 0.35f, 1.0f);
        haze_a       = clampf(0.48f * std::pow(1.0f - u, 1.25f) + 0.12f, 0.0f, 0.58f);
        haze_y_off   = -3.0f * (1.0f - u);
        haze_stretch = 1.0f + 0.28f * (1.0f - u);
        flash_a      = clampf((t - 0.14f) / 0.08f, 0.0f, 1.0f) * 0.32f;
    } else if (t < kEntrySettle) {
        const float s = clampf((t - kEntryRoll) / (kEntrySettle - kEntryRoll), 0.0f, 1.0f);
        const float env = std::exp(-2.8f * s) * (1.0f - s * s * s);
        const float osc = std::cos(s * 2.5f * kPi);
        theta = 0.24f * env * osc;
        // Subtle elastic squash-and-stretch matching the mechanical stop bounce (continuous at s = 0)
        const float sq = -0.09f * env * osc;
        squash_y = 1.0f + sq;
        squash_x = 1.0f - 0.36f * sq;
        flash_a = (1.0f - clampf((t - kEntryRoll) / 0.28f, 0.0f, 1.0f)) * 0.32f;
    } else if (t < kExitStart) {
        theta = 0.0f;
    } else if (t < kUnlatchEnd) {
        // Subtle upward anticipation jump right before spinning down
        const float u = clampf((t - kExitStart) / (kUnlatchEnd - kExitStart), 0.0f, 1.0f);
        const float hop = 1.0f - std::pow(1.0f - u, 2.2f);
        theta = -0.22f * hop;
        const float stretch = std::sin(u * kPi);
        squash_y = 1.0f + 0.07f * stretch;
        squash_x = 1.0f - 0.04f * stretch;
    } else if (t < kExitRollEnd) {
        const float p = clampf((t - kUnlatchEnd) / (kExitRollEnd - kUnlatchEnd), 0.0f, 1.0f);
        theta        = -0.22f + 1.32f * std::pow(p, 2.05f);
        const float sq = std::sin(std::min(1.0f, p * 1.15f) * kPi * 0.72f);
        squash_y     = 1.0f - 0.16f * sq;
        squash_x     = 1.0f + 0.04f * sq;
        icon_fade    = (p > 0.54f) ? clampf(1.0f - std::pow((p - 0.54f) / 0.46f, 1.35f), 0.0f, 1.0f) : 1.0f;
        haze_a       = clampf(std::sin(p * kPi) * 0.62f, 0.0f, 0.62f);
        haze_y_off   = -3.0f * p;
        haze_stretch = 1.0f + 0.25f * p;
    } else {
        const float p = clampf((t - kExitRollEnd) / (kTotalDur - kExitRollEnd), 0.0f, 1.0f);
        theta        = 1.10f;
        icon_fade    = 0.0f;
        haze_a       = 0.44f * std::pow(1.0f - p, 1.5f);
        haze_y_off   = 22.0f + 5.0f * p;
        haze_stretch = 1.08f;
    }

    // Compact 32x32px emblem on right-middle of screen riding the front face of a receding vertical cylinder
    const float cx        = vp.from_right(54.0f);
    const float cy        = vp.ry(485.0f);
    const float base_px   = 32.0f;
    const float half_px   = base_px * 0.5f;
    const float drum_r_px = 36.0f;
    const float alpha     = half_px / drum_r_px; // exact arc half-angle (~0.4444 rad)

    const float clip_w = vp.rx(88.0f);
    const float clip_h = vp.ry(120.0f);
    const ClipRect reel_clip{ true, cx - clip_w * 0.5f, cy - clip_h * 0.5f, clip_w, clip_h };

    const float cos_t = std::max(0.0f, std::cos(theta));
    const float yc_px = drum_r_px * std::sin(theta) / (1.0f + 0.45f * (1.0f - cos_t));

    // Subtle dark ambient vignette tracking the emblem on the drum
    if (icon_fade > 0.01f) {
        const float breath = 0.92f + 0.08f * std::sin(t * 4.2f);
        const float sh_a = icon_fade * std::pow(cos_t, 0.50f) * breath;
        if (sh_a > 0.01f) {
            const float sh_w = vp.rx(base_px * 2.10f);
            const float sh_h = vp.ry(base_px * 2.10f);
            canvas.sprite("hud.hl.sh", "materials/giltui/frontend/menu_shade.png",
                          cx - sh_w * 0.5f, cy + vp.ry(yc_px) - sh_h * 0.5f, sh_w, sh_h,
                          mul_alpha(0xFFFFFFB0u, sh_a), Z - 2);
        }
    }

    // Soft diffuse crimson motion haze / dissolve puff (white radial glow tinted crimson)
    if (haze_a > 0.01f) {
        const float hy = cy + vp.ry((icon_fade > 0.01f ? yc_px : 0.0f) + haze_y_off);
        const float hw = vp.rx(base_px * 1.90f);
        const float hh = vp.ry(base_px * 1.90f * haze_stretch);
        canvas.sprite("hud.hl.hz", "materials/giltui/medallion_glow.png",
                      cx - hw * 0.5f, hy - hh * 0.5f, hw, hh,
                      mul_alpha(0xB4141EFFu, haze_a), Z - 1);
    }

    // Brief subtle crimson detent glow when the reel locks into center
    if (flash_a > 0.01f) {
        const float fl_w = vp.rx(base_px * (2.15f + 0.25f * (1.0f - flash_a)));
        const float fl_h = vp.ry(base_px * (2.15f + 0.25f * (1.0f - flash_a)));
        canvas.sprite("hud.hl.fl", "materials/giltui/medallion_glow.png",
                      cx - fl_w * 0.5f, cy - fl_h * 0.5f, fl_w, fl_h,
                      mul_alpha(0xAE141EFFu, flash_a), Z);
    }

    if (icon_fade <= 0.01f) return;

    bool hl_fx = false, hl_fy = false;
    slot_flips(layout_, LayoutSlot::HumanityLost, hl_fx, hl_fy);
    const float hl_u0 = hl_fx ? 1.0f : 0.0f, hl_u1 = hl_fx ? 0.0f : 1.0f;

    // Stationary crisp hold: draw as one single seamless 32x32 sprite
    if (std::fabs(theta) < 0.010f && std::fabs(squash_y - 1.0f) < 0.008f && std::fabs(squash_x - 1.0f) < 0.008f) {
        const float w = vp.rx(base_px);
        const float h = vp.ry(base_px);
        canvas.sprite("hud.hl.ic", "materials/giltui/hud/humanity_lost.png",
                      cx - w * 0.5f, cy - h * 0.5f, w, h,
                      mul_alpha(0xFFFFFFFFu, icon_fade), Z + 2, 0.0f, false,
                      hl_u0, hl_fy ? 1.0f : 0.0f, hl_u1, hl_fy ? 0.0f : 1.0f, reel_clip);
        return;
    }

    // Active cylindrical drum roll: slice into 12 horizontal UV strips wrapped around the front of a receding
    // vertical cylinder (z3 >= 0 everywhere, narrowing smoothly as it curves away). Keeps corners crisp during
    // the small landing bounce & anticipation jump, then wraps fully onto the cylinder during the steep roll.
    const float c_raw = clampf((std::fabs(theta) - 0.14f) / 0.26f, 0.0f, 1.0f);
    const float curve = c_raw * c_raw * (3.0f - 2.0f * c_raw);
    const float yc_raw = drum_r_px * std::sin(theta);
    const float zc_raw = 1.0f - cos_t;

    auto project_slice = [&](float s_val, float& out_y_px, float& out_pw, float& out_phi) {
        out_phi = theta + s_val * alpha;
        const float y_flat = yc_raw + s_val * half_px * cos_t;
        const float z_flat = zc_raw;
        const float y_cyl  = drum_r_px * std::sin(out_phi);
        const float z_cyl  = 1.0f - std::cos(out_phi);
        const float y3     = (1.0f - curve) * y_flat + curve * y_cyl;
        const float z3     = std::max(0.0f, (1.0f - curve) * z_flat + curve * z_cyl);
        out_pw   = (1.0f / (1.0f + 0.92f * z3)) * squash_x;
        const float py = 1.0f / (1.0f + 0.45f * z3);
        const float y_raw = y3 * py;
        out_y_px = yc_px + (y_raw - yc_px) * squash_y;
    };

    constexpr int kSlices = 12;
    char sid[24];
    for (int i = 0; i < kSlices; ++i) {
        const float v0 = static_cast<float>(i) / static_cast<float>(kSlices);
        const float v1 = static_cast<float>(i + 1) / static_cast<float>(kSlices);
        const float s0 = -1.0f + 2.0f * v0;
        const float s1 = -1.0f + 2.0f * v1;
        const float sm = 0.5f * (s0 + s1);

        float y0_px = 0.0f, y1_px = 0.0f, dummy_pw = 0.0f, dummy_phi = 0.0f;
        float ym_px = 0.0f, pw = 1.0f, phi_m = 0.0f;
        project_slice(s0, y0_px, dummy_pw, dummy_phi);
        project_slice(s1, y1_px, dummy_pw, dummy_phi);
        project_slice(sm, ym_px, pw, phi_m);
        (void)ym_px;

        // Skip back-facing slices that have curved past the lower/upper cylinder horizon
        if (y1_px <= y0_px + 0.12f) continue;
        const float cos_m = std::max(0.0f, std::cos(phi_m));
        if (cos_m <= 0.04f) continue;

        const float slice_a = icon_fade * std::pow(cos_m, 0.42f);
        if (slice_a <= 0.01f) continue;

        const float lit = clampf(0.42f + 0.58f * cos_m, 0.36f, 1.0f);
        const uint32_t rc = static_cast<uint32_t>(clampf(lit * 255.0f, 0.0f, 255.0f));
        const uint32_t gc = static_cast<uint32_t>(clampf(lit * 250.0f, 0.0f, 255.0f));
        const uint32_t bc = static_cast<uint32_t>(clampf(lit * 240.0f, 0.0f, 255.0f));
        const uint32_t tint = (rc << 24) | (gc << 16) | (bc << 8) | 0xFFu;

        const float sw = vp.rx(base_px * pw);
        const float sh = vp.ry((y1_px - y0_px) + 0.75f);
        const float y0 = cy + vp.ry(y0_px);

        std::snprintf(sid, sizeof(sid), "hud.hl.s%d", i);
        canvas.sprite(sid, "materials/giltui/hud/humanity_lost.png",
                      cx - sw * 0.5f, y0, sw, sh,
                      mul_alpha(tint, slice_a), Z + 2, 0.0f, false,
                      hl_u0, hl_fy ? (1.0f - v0) : v0, hl_u1, hl_fy ? (1.0f - v1) : v1, reel_clip);
    }
}

void HudScreen::draw_layout_preview(UiCanvas& canvas, float dt) {
    clock_ += clampf(dt, 0.0f, 0.1f);
    frame_dt_ = dt;
    HudSnapshot snap{};
    build_demo_snapshot(snap);
    snap.look_target[0] = '\0';
    snap.stealth_level = 0;
    snap.stealth_meter = 0;
    snap.crouched = 0;

    hp_smooth_ = hp_trail_ = 0.78f;
    blood_smooth_ = blood_trail_ = 0.65f;
    hp_cluster_alpha_ = 1.0f;
    blood_cluster_alpha_ = 1.0f;
    weapon_cluster_alpha_ = 1.0f;
    dynamic_bars_alpha_ = 1.0f;
    dynamic_combat_alpha_ = 1.0f;
    ammo_alpha_ = 1.0f;
    disc_caption_alpha_ = 1.0f;
    disc_ready_alpha_ = 1.0f;
    last_shown_clip_ = 5;
    last_shown_reserve_ = 22;
    last_shown_mag_ = 5;

    // Sample Weapon Selector (3 items)
    wlist_ = WeaponListView{};
    wlist_.open = 1;
    wlist_.category = 2;
    wlist_.count = 3;
    wlist_.highlighted = 1;
    std::snprintf(wlist_.classes[0], sizeof(wlist_.classes[0]), "item_w_thirtyeight");
    std::snprintf(wlist_.names[0], sizeof(wlist_.names[0]), "Colt Police Positive");
    std::snprintf(wlist_.classes[1], sizeof(wlist_.classes[1]), "item_w_ithaca_m_37");
    std::snprintf(wlist_.names[1], sizeof(wlist_.names[1]), "Ithaca M37");
    std::snprintf(wlist_.classes[2], sizeof(wlist_.classes[2]), "item_w_deserteagle");
    std::snprintf(wlist_.names[2], sizeof(wlist_.names[2]), "Desert Eagle");
    wlist_alpha_ = 1.0f;
    wlist_hl_pos_ = 1.0f;

    // Sample Top-Right Notifications (Item Acquired + XP)
    toasts_.clear();
    toasts_.push_back({ToastKind::Item, "Acquired", "Tire Iron", 1.2f, 5.0f});
    toasts_.push_back({ToastKind::Experience, "+2 Experience", "14 Total", 1.2f, 5.0f});

    // Sample Humanity Lost emblem pinned in crisp centered hold
    humanity_lost_active_ = true;
    humanity_lost_first_frame_ = false;
    humanity_lost_age_ = 1.20f;

    // Sample Feeding Meter
    feed_alpha_ = 1.0f;
    feed_smooth_ = 0.68f;
    feed_trail_ = 0.78f;

    // Sample Quest Banner pinned in full hold
    quest_banners_.clear();
    quest_banners_.push_back({QuestBannerKind::Started, "The Ghost Haunts at Midnight",
                              "Investigate the Ocean House Hotel", "", 1.5f});

    // Sample Subtitles
    subs_ = SubtitleView{};
    subs_.count = 1;
    std::snprintf(subs_.lines[0].text, sizeof(subs_.lines[0].text),
                  "Jeanette: Welcome to the Asylum, fledgling. Make yourself at home.");
    subs_.lines[0].alpha = 1.0f;
    sub_tracks_.clear();
    sub_cache_.clear();
    sub_tracks_.push_back({subs_.lines[0].text, "Jeanette", clock_, -1.0f, 3.6f});

    // Sample Status Effect Widgets (shown in editor so user can always position them)
    const bool prev_sw = status_widgets_enabled_;
    status_widgets_enabled_ = true;
    status_effects_.clear();
    status_effects_.push_back({"strength", "Strength", 0.78f, 30.0f, false, 2});
    status_effects_.push_back({"dexterity", "Dexterity", 0.52f, 30.0f, false, 2});
    status_effects_.push_back({"healing_rate", "Healing Rate", 0.35f, 15.0f, false, 8});
    status_effects_.push_back({"wits", "Wits", 1.0f, 0.0f, true, -2});

    draw_vitals(canvas, snap);
    draw_combat_cluster(canvas, snap);
    draw_weapon_list(canvas);
    draw_toasts(canvas);
    draw_humanity_lost_emblem(canvas);
    draw_feeding_bar(canvas);
    draw_quest_banner(canvas);
    draw_subtitles(canvas);
    draw_status_effects(canvas);

    status_widgets_enabled_ = prev_sw;
}

} // namespace giltui
