#include "world_state.h"
#include "menu_data.h"
#include "lang.h"
#include "weapon_icons.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace giltui {

namespace {

void copy_str(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

// Installed once in __main__ on the World process to gather player stats
// in a single safe python_eval call without ever raising a traceback.
const char* kPythonPollHelper =
    "_giltui_discs = (('celerity','active_celerity'),('potence','active_potence'),('fortitude','active_fortitude'),"
    "('auspex','active_auspex'),('obfuscate','active_obfuscate'),('presence','active_presence'),('protean','active_protean'),"
    "('blood_healing','active_blood_healing'),('blood_buff','active_blood_buff'),('corpus_vampirus','active_corpus_vampirus'),"
    "('thaumaturgy','active_thaumaturgy'),('dominate','active_dominate'),('dementation','active_dementation'),('animalism','active_animalism'))\n"
    "def _giltui_poll_g(o, names, d):\n"
    "    for n in names:\n"
    "        try:\n"
    "            v = getattr(o, n, None)\n"
    "            if callable(v): v = v()\n"
    "            if v is not None: return int(v)\n"
    "        except: pass\n"
    "    return d\n"
    "def _giltui_poll(full=1):\n"
    "    try:\n"
    "        p = FindPlayer()\n"
    "        if not p: return ''\n"
    "        g = _giltui_poll_g\n"
    "        hp = g(p, ('health', 'GetHealth'), -1)\n"
    "        mhp = g(p, ('max_health', 'GetMaxHealth'), 100)\n"
    "        if mhp < 1: mhp = 100\n"
    "        bp = g(p, ('bloodpool',), -1)\n"
    "        mbp = 15\n"
    "        if bp > mbp: mbp = bp\n"
    "        hum = g(p, ('base_humanity', 'humanity'), -1)\n"
    "        masq = g(p, ('masquerade',), -1)\n"
    "        xp = g(p, ('base_experience', 'experience'), -1)\n"
    "        mon = g(p, ('money',), -1)\n"
    "        if not full: return '%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d' % (hp, mhp, bp, mbp, hum, masq, xp, mon)\n"
    "        wcls = ''\n"
    "        clip = -1\n"
    "        res = -1\n"
    "        try:\n"
    "            w = p.GetActiveWeapon()\n"
    "            if w:\n"
    "                fn = getattr(w, 'GetClassName', None)\n"
    "                if fn is not None:\n"
    "                    try: wcls = str(fn())\n"
    "                    except: pass\n"
    "                if not wcls:\n"
    "                    cn = getattr(w, 'classname', None)\n"
    "                    if cn is not None: wcls = str(cn)\n"
    "                clip = g(w, ('clip', 'GetClip', 'ammo_clip', 'Clip1'), -1)\n"
    "                res = g(w, ('ammo', 'reserve', 'GetReserveAmmo'), -1)\n"
    "        except: pass\n"
    "        adisc = ''\n"
    "        alvl = 0\n"
    "        for d, attr in _giltui_discs:\n"
    "            lv = g(p, (attr,), 0)\n"
    "            if lv > 0:\n"
    "                adisc = d\n"
    "                alvl = lv\n"
    "                break\n"
    "        return '%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%s\\t%s\\t%d' % (hp, mhp, bp, mbp, hum, masq, xp, mon, clip, res, wcls, adisc, alvl)\n"
    "    except:\n"
    "        return ''\n";

} // namespace

const char* canonical_discipline(const char* name) {
    if (!name) return name;
    if (std::strcmp(name, "corpus_vampirus") == 0) return "blood_buff";
    return name;
}

void parse_discipline_durations(const char* text, DisciplineDurations& out) {
    if (!text) return;
    std::string current;           // the Active_ stat being read ("" outside one)
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line(p, eol);
        p = *eol ? eol + 1 : eol;
        const size_t comment = line.find("//");
        if (comment != std::string::npos) line.resize(comment);
        // Quoted tokens on the line
        std::string tok[2];
        int n = 0;
        for (size_t i = 0; i < line.size() && n < 2; ++i) {
            if (line[i] != '"') continue;
            const size_t j = line.find('"', i + 1);
            if (j == std::string::npos) break;
            tok[n++] = line.substr(i + 1, j - i - 1);
            i = j;
        }
        if (n < 2) continue;
        std::string key = tok[0];
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (key == "internalname") {
            std::string v = tok[1];
            for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            current = v.rfind("active_", 0) == 0 ? v.substr(7) : std::string();
        } else if (!current.empty() && key.rfind("initial_", 0) == 0) {
            const int level = std::atoi(key.c_str() + 8);
            const float secs = static_cast<float>(std::atof(tok[1].c_str()));
            if (level >= 1 && level <= 5 && secs > 0.0f) {
                auto& arr = out[current];
                arr[static_cast<size_t>(level)] = secs;
            }
        }
    }
}

bool parse_nul_field(const void* payload, size_t size, size_t index, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';
    if (!payload || size == 0) return false;

    const auto* p = static_cast<const char*>(payload);
    size_t cur = 0;
    size_t start = 0;
    for (size_t i = 0; i <= size; ++i) {
        bool at_end = (i == size) || (p[i] == '\0');
        if (at_end) {
            if (cur == index) {
                size_t len = i - start;
                if (len >= out_cap) len = out_cap - 1;
                if (len > 0) std::memcpy(out, p + start, len);
                out[len] = '\0';
                return true;
            }
            ++cur;
            start = i + 1;
        }
    }
    return false;
}

void format_readable_name(const char* raw, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!raw || !raw[0]) return;

    const char* s = raw;
    if (std::strncmp(s, "item_w_", 7) == 0) s += 7;
    else if (std::strncmp(s, "item_g_", 7) == 0) s += 7;
    else if (std::strncmp(s, "item_a_", 7) == 0) s += 7;
    else if (std::strncmp(s, "item_p_", 7) == 0) s += 7;
    else if (std::strncmp(s, "item_", 5) == 0) s += 5;
    else if (std::strncmp(s, "npc_", 4) == 0) s += 4;
    else if (std::strncmp(s, "prop_", 5) == 0) s += 5;

    size_t o = 0;
    bool cap_next = true;
    for (; *s && o + 1 < out_cap; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c == '_' || c == '-') {
            if (o > 0 && out[o - 1] != ' ') out[o++] = ' ';
            cap_next = true;
        } else {
            out[o++] = cap_next ? static_cast<char>(std::toupper(c)) : static_cast<char>(c);
            cap_next = (c == ' ');
        }
    }
    while (o > 0 && out[o - 1] == ' ') --o;
    out[o] = '\0';
}

void format_upper_name(const char* raw, char* out, size_t out_cap) {
    format_readable_name(raw, out, out_cap);
    const std::string s = lang::cut(lang::upper(lang::tr(std::string(out))), out_cap - 1);
    std::memcpy(out, s.c_str(), s.size() + 1);
}

bool parse_poll_line(const char* line, HudSnapshot& snap) {
    if (!line || !line[0]) return false;

    int vals[10] = { -1, 100, -1, 10, -1, -1, -1, -1, -1, -1 };
    const char* p = line;
    bool vitals_only = false; // the short poll: eight values and nothing about weapon and Discipline
    for (int i = 0; i < 10; ++i) {
        char* end = nullptr;
        long v = std::strtol(p, &end, 10);
        if (end == p) return false;
        vals[i] = static_cast<int>(v);
        if (i == 7 && *end == '\0') { vitals_only = true; break; }
        if (*end != '\t') {
            if (i < 9) return false;
            p = end;
            break;
        }
        p = end + 1;
    }

    if (vals[0] >= 0) snap.health = vals[0];
    if (vals[1] > 0)  snap.max_health = vals[1];
    if (vals[2] >= 0) snap.blood = vals[2];
    if (vals[3] > 0)  snap.max_blood = std::max(vals[3], snap.blood);
    if (vals[4] >= 0) snap.humanity = vals[4];
    if (vals[5] >= 0) snap.masquerade_violations = std::clamp(vals[5], 0, 5);
    if (vals[6] >= 0) snap.xp = vals[6];
    if (vals[7] >= 0) snap.money = vals[7];
    if (vitals_only) return true;
    snap.ammo_clip = vals[8];
    snap.ammo_reserve = vals[9];

    // Remaining optional tab-separated fields: weapon_class \t active_disc \t active_disc_level
    if (p && *p) {
        const char* tab1 = std::strchr(p, '\t');
        // VTMB's Python often can't name the weapon in hand: an empty field keeps what we know
        // (the equip events, or the window process's own reading through BLSE).
        if (!tab1) {
            if (*p) copy_str(snap.weapon_class, sizeof(snap.weapon_class), p);
        } else {
            size_t wlen = std::min(static_cast<size_t>(tab1 - p), sizeof(snap.weapon_class) - 1);
            if (wlen > 0) {
                std::memcpy(snap.weapon_class, p, wlen);
                snap.weapon_class[wlen] = '\0';
            }

            const char* dstart = tab1 + 1;
            const char* tab2 = std::strchr(dstart, '\t');
            if (tab2) {
                size_t dlen = std::min(static_cast<size_t>(tab2 - dstart), sizeof(snap.active_disc) - 1);
                if (dlen > 0) {
                    std::memcpy(snap.active_disc, dstart, dlen);
                    snap.active_disc[dlen] = '\0';
                    snap.active_disc_level = std::atoi(tab2 + 1);
                }
            }
        }
    }
    return true;
}

void WorldStateBridge::init(const BLSE_HostAPI* host, int split_role, ToastCallback on_toast) {
    host_ = host;
    role_ = split_role;
    linked_ = (host_ && BLSE_HOST_HAS(host_, split_linked) && host_->split_linked)
        ? (host_->split_linked(host_->context) != 0)
        : false;
    on_toast_ = std::move(on_toast);
    world_snap_ = HudSnapshot{};
    last_sent_snap_ = HudSnapshot{};
    screen_snap_ = HudSnapshot{};
    py_helper_installed_ = false;
    poll_requested_ = false;
    poll_accum_ = 0.0f;
    look_target_handle_ = BLSE_NO_ENTITY;
    look_target_raw_[0] = '\0';
}

bool WorldStateBridge::is_world_active() const {
    if (role_ == BLSE_SPLIT_WORLD) return true;
    if (role_ == BLSE_SPLIT_NONE) return true;
    return !linked_;
}

bool WorldStateBridge::is_screen_active() const {
    return role_ != BLSE_SPLIT_WORLD;
}

void WorldStateBridge::on_split_link_changed(bool linked) {
    linked_ = linked;
    if (role_ == BLSE_SPLIT_WORLD && linked_) {
        sync_to_screen(true);
    }
    if (role_ == BLSE_SPLIT_SCREEN && !linked_) {
        screen_snap_.in_level = 0;
    }
}

void WorldStateBridge::ensure_python_helper() {
    if (py_helper_installed_ || !host_ || !host_->python_exec) return;
    if (host_->python_exec(host_->context, kPythonPollHelper) != 0) {
        py_helper_installed_ = true;
    }
}

void WorldStateBridge::resolve_weapon_info(const char* classname) {
    if (!classname || !classname[0] || std::strcmp(classname, "item_w_unarmed") == 0) {
        world_snap_.weapon_class[0] = '\0';
        world_snap_.weapon_name[0] = '\0';
        world_snap_.ammo_mag_size = 0;
        world_snap_.is_melee = 1;
        return;
    }

    // First consult our pre-parsed weapon table (exact mag_size & is_melee from vdata/items)
    if (const WeaponIconMeta* meta = find_weapon_meta(classname)) {
        world_snap_.ammo_mag_size = meta->mag_size;
        world_snap_.is_melee = meta->is_melee;
    } else {
        world_snap_.ammo_mag_size = 0;
        world_snap_.is_melee = (world_snap_.ammo_clip >= 0 || world_snap_.ammo_reserve >= 0) ? 0 : 1;
    }

    if (host_ && BLSE_HOST_HAS(host_, item_info) && host_->item_info) {
        BLSE_ItemInfo info{};
        info.struct_size = sizeof(info);
        if (host_->item_info(host_->context, classname, &info)) {
            if (info.name[0] && info.name[0] != '#') {
                copy_str(world_snap_.weapon_name, sizeof(world_snap_.weapon_name), info.name);
            } else {
                format_readable_name(classname, world_snap_.weapon_name, sizeof(world_snap_.weapon_name));
            }
            if (std::strstr(info.type, "firearm") != nullptr || std::strstr(info.type, "ranged") != nullptr) {
                world_snap_.is_melee = 0;
            }
            return;
        }
    }
    format_readable_name(classname, world_snap_.weapon_name, sizeof(world_snap_.weapon_name));
}

void WorldStateBridge::poll_player_python() {
    if (!is_world_active() || !world_snap_.in_level || !host_ || !host_->python_eval) return;
    ensure_python_helper();
    char buf[320] = {};
    size_t len = 0;
    // Weapon and Discipline (most of the script's work) come from events and, in the window, from BLSE
    // every frame: the script is only asked for them now and then, in case an event was missed.
    const bool full = full_poll_in_ <= 0;
    full_poll_in_ = full ? 7 : full_poll_in_ - 1;
    if (host_->python_eval(host_->context, full ? "_giltui_poll()" : "_giltui_poll(0)", buf, sizeof(buf), &len) && buf[0]) {
        char prev_wcls[64];
        copy_str(prev_wcls, sizeof(prev_wcls), world_snap_.weapon_class);
        if (parse_poll_line(buf, world_snap_)) {
            world_snap_.max_blood = player_blood_max(host_, world_snap_.max_blood); // Python has no way to ask
            if (std::strcmp(prev_wcls, world_snap_.weapon_class) != 0 ||
                (world_snap_.weapon_class[0] && !world_snap_.weapon_name[0])) {
                resolve_weapon_info(world_snap_.weapon_class);
            }
        }
    }
}

void WorldStateBridge::on_world_frame(float dt) {
    if (!is_world_active() || !world_snap_.in_level) return;

    poll_accum_ += dt;
    if (poll_requested_ || poll_accum_ >= 0.25f) {
        if (poll_requested_) full_poll_in_ = 0; // something happened: ask for everything
        poll_requested_ = false;
        poll_accum_ = 0.0f;
        poll_player_python();
    }
    read_player_stealth();
    if (look_target_raw_[0] && look_target_handle_ != BLSE_NO_ENTITY) {
        refresh_look_target_distance();
    }
    sync_to_screen(false);
}

// The stealth meter moves all the time and blse.stealth_changed only reports level changes, so the
// meter and the stance are read every frame (cheap: two fields of the player).
void WorldStateBridge::read_player_stealth() {
    if (!host_ || !BLSE_HOST_HAS(host_, player_stealth) || !host_->player_stealth) return;
    int level = 0, meter = 0, crouched = 0;
    if (!host_->player_stealth(host_->context, &level, &meter, &crouched)) return;
    world_snap_.stealth_level = std::clamp(level, 0, 2);
    world_snap_.stealth_meter = std::clamp(meter, 0, 100);
    world_snap_.crouched = crouched ? 1 : 0;
}

void WorldStateBridge::sync_to_screen(bool force) {
    if (!is_world_active()) return;

    if (role_ == BLSE_SPLIT_WORLD) {
        if (!linked_ || !host_ || !BLSE_HOST_HAS(host_, split_send) || !host_->split_send) return;
        if (!force && std::memcmp(&world_snap_, &last_sent_snap_, sizeof(HudSnapshot)) == 0) return;
        if (host_->split_send(host_->context, kTopicHudState, &world_snap_, sizeof(HudSnapshot))) {
            last_sent_snap_ = world_snap_;
        }
    } else {
        screen_snap_ = world_snap_;
    }
}

void WorldStateBridge::emit_toast(ToastKind kind, const char* title, const char* detail) {
    HudToastMsg msg{};
    msg.kind = static_cast<int32_t>(kind);
    copy_str(msg.title, sizeof(msg.title), title);
    copy_str(msg.detail, sizeof(msg.detail), detail);

    if (role_ == BLSE_SPLIT_WORLD) {
        if (linked_ && host_ && BLSE_HOST_HAS(host_, split_send) && host_->split_send) {
            host_->split_send(host_->context, kTopicToast, &msg, sizeof(msg));
        }
    } else if (on_toast_) {
        on_toast_(msg);
    }
}

void WorldStateBridge::handle_level_init(const void* payload, size_t size) {
    char map[64] = {};
    parse_nul_field(payload, size, 0, map, sizeof(map));
    if (is_screen_active()) {
        screen_snap_.in_level = 1;
        if (map[0]) copy_str(screen_snap_.map_name, sizeof(screen_snap_.map_name), map);
    }
    if (!is_world_active()) return;
    world_snap_.in_level = 1;
    copy_str(world_snap_.map_name, sizeof(world_snap_.map_name), map);
    world_snap_.look_target[0] = '\0';
    look_target_handle_ = BLSE_NO_ENTITY;
    look_target_raw_[0] = '\0';
    world_snap_.stealth_level = 0;
    world_snap_.stealth_meter = 0;
    world_snap_.crouched = 0;
    world_snap_.combat_state = static_cast<int32_t>(CombatState::Normal);
    py_helper_installed_ = false;
    poll_requested_ = true;
    full_poll_in_ = 0;
    sync_to_screen(true);
}

void WorldStateBridge::handle_level_shutdown() {
    if (is_world_active()) {
        world_snap_.in_level = 0;
        world_snap_.active_disc[0] = '\0';
        world_snap_.active_disc_level = 0;
        world_snap_.disc_duration = 0.0f;
        world_snap_.disc_remaining = 0.0f;
        world_snap_.look_target[0] = '\0';
        look_target_handle_ = BLSE_NO_ENTITY;
        look_target_raw_[0] = '\0';
        sync_to_screen(true);
    }
    if (is_screen_active()) {
        screen_snap_.in_level = 0;
    }
}

void WorldStateBridge::handle_game_loaded() {
    if (!is_world_active()) return;
    poll_requested_ = true;
}

void WorldStateBridge::handle_stat_change(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char owner[16] = {}, old_s[32] = {}, new_s[32] = {}, stat[64] = {};
    if (!parse_nul_field(payload, size, 0, owner, sizeof(owner))) return;
    if (std::strcmp(owner, "1") != 0) return;
    parse_nul_field(payload, size, 2, old_s, sizeof(old_s));
    parse_nul_field(payload, size, 3, new_s, sizeof(new_s));
    parse_nul_field(payload, size, 7, stat, sizeof(stat));

    int old_v = std::atoi(old_s);
    int new_v = std::atoi(new_s);

    if (std::strcmp(stat, "health") == 0 || std::strcmp(stat, "max_health") == 0) {
        // Not taken from the event: while the game applies a hit, the stat passes through a lower
        // value before it settles (the bar dipped and came back). The poll reads the settled
        // health; the event only makes it happen on the next frame instead of within 0.25 s.
        poll_requested_ = true;
    } else if (std::strcmp(stat, "bloodpool") == 0) {
        world_snap_.blood = new_v;
        if (new_v > world_snap_.max_blood) world_snap_.max_blood = new_v;
    } else if (std::strcmp(stat, "humanity") == 0) {
        // Only update cached humanity value here; genuine Humanity Lost/Gained notifications are
        // driven exclusively by vampire.dll's SendInfobar(12/13) via handle_humanity_event() so
        // feeding or stat-list resyncs never falsely trigger the Humanity Lost emblem.
        world_snap_.humanity = new_v;
    } else if (std::strcmp(stat, "masquerade") == 0) {
        // VTMB counts Masquerade violations (0 = clean, 1..5 = broken seals)
        world_snap_.masquerade_violations = std::clamp(new_v, 0, 5);
        if (new_v > old_v) {
            char detail[64];
            std::snprintf(detail, sizeof(detail), "Violation %d of 5", world_snap_.masquerade_violations);
            emit_toast(ToastKind::Masquerade, "Masquerade Broken", detail);
        } else if (new_v < old_v) {
            char detail[64];
            std::snprintf(detail, sizeof(detail), "Redemption \xE2\x80\x93 %d of 5", world_snap_.masquerade_violations);
            emit_toast(ToastKind::Item, "Masquerade Restored", detail);
        }
    } else if (std::strcmp(stat, "experience") == 0) {
        world_snap_.xp = new_v;
        if (new_v > old_v) {
            char title[64], detail[64];
            std::snprintf(title, sizeof(title), "+%d Experience", new_v - old_v);
            std::snprintf(detail, sizeof(detail), "%d Total", new_v);
            emit_toast(ToastKind::Experience, title, detail);
        }
    }
    sync_to_screen(false);
}

void WorldStateBridge::handle_humanity_event(const void* payload, size_t size) {
    if (!is_world_active() || !world_snap_.in_level || !payload || size == 0) return;
    char kind[16] = {};
    parse_nul_field(payload, size, 0, kind, sizeof(kind));
    if (std::strcmp(kind, "loss") == 0) {
        emit_toast(ToastKind::Humanity, "Humanity Lost", "");
        poll_requested_ = true;
    } else if (std::strcmp(kind, "gain") == 0) {
        emit_toast(ToastKind::Humanity, "Humanity Gained", "");
        poll_requested_ = true;
    }
}

void WorldStateBridge::handle_need_lockpick() {
    if (!is_world_active() || !world_snap_.in_level) return;
    emit_toast(ToastKind::Alert, "Need Lockpick", "Requires a lockpick");
}

void WorldStateBridge::handle_lockpick_event(const void* payload, size_t size) {
    if (!is_world_active() || !world_snap_.in_level || !payload || size == 0) return;
    char kind[24] = {};
    char val_s[16] = {};
    parse_nul_field(payload, size, 0, kind, sizeof(kind));
    parse_nul_field(payload, size, 1, val_s, sizeof(val_s));
    const int diff = val_s[0] ? std::atoi(val_s) : 0;
    char detail[64] = {};
    if (std::strcmp(kind, "need_lockpick") == 0) {
        emit_toast(ToastKind::Alert, "Need Lockpick", "Requires a lockpick");
    } else if (std::strcmp(kind, "skill_low") == 0) {
        if (diff > 0) std::snprintf(detail, sizeof(detail), "Skill below lock difficulty of %d", diff);
        else std::snprintf(detail, sizeof(detail), "Lockpicking skill too low");
        emit_toast(ToastKind::Alert, "Lockpicking Failed", detail);
    } else if (std::strcmp(kind, "succeeded") == 0) {
        if (diff > 0) std::snprintf(detail, sizeof(detail), "Lock difficulty %d", diff);
        else std::snprintf(detail, sizeof(detail), "Lock opened");
        emit_toast(ToastKind::Item, "Lockpicking Succeeded", detail);
    }
}

void WorldStateBridge::handle_infobar_event(const void* payload, size_t size) {
    if (!is_world_active() || !world_snap_.in_level || !payload || size == 0) return;
    char idx_s[16] = {};
    char val_s[16] = {};
    if (!parse_nul_field(payload, size, 0, idx_s, sizeof(idx_s)) || !idx_s[0]) return;
    parse_nul_field(payload, size, 1, val_s, sizeof(val_s));
    const int index = std::atoi(idx_s);
    const int value = val_s[0] ? std::atoi(val_s) : 0;
    char title[64] = {};
    char detail[64] = {};

    switch (index) {
        case 0: // Frenzy
            emit_toast(ToastKind::Alert, "Frenzy", "The Beast takes control");
            break;
        case 1: // Need_Blood
            emit_toast(ToastKind::Alert, "Need Blood", "Blood pool low");
            break;
        case 2: // Botch
            emit_toast(ToastKind::Alert, "Botch", "Critical failure");
            break;
        case 5: // Criminal_Violation
            emit_toast(ToastKind::Alert, "Criminal Violation", "Witnessed crime");
            break;
        case 6: // Inventory_Full
            emit_toast(ToastKind::Alert, "Inventory Full", "Cannot carry more items");
            break;
        case 10: // Money_Gained
            if (value > 0) {
                std::snprintf(title, sizeof(title), "+$%d", value);
                emit_toast(ToastKind::Item, title, "Money gained");
            } else {
                emit_toast(ToastKind::Item, "Money Gained", "");
            }
            poll_requested_ = true;
            break;
        case 11: // Money_Lost
            if (value > 0) {
                std::snprintf(title, sizeof(title), "-$%d", value);
                emit_toast(ToastKind::Info, title, "Money spent");
            } else {
                emit_toast(ToastKind::Info, "Money Lost", "");
            }
            poll_requested_ = true;
            break;
        case 12: // Humanity_Loss
            emit_toast(ToastKind::Humanity, "Humanity Lost", "");
            poll_requested_ = true;
            break;
        case 13: // Humanity_Gain
            emit_toast(ToastKind::Humanity, "Humanity Gained", "");
            poll_requested_ = true;
            break;
        case 14: // New_Discipline_Gained
            emit_toast(ToastKind::Experience, "New Discipline", "Power awakened");
            poll_requested_ = true;
            break;
        case 15: // Need_Lockpicks
            emit_toast(ToastKind::Alert, "Need Lockpick", "Requires a lockpick");
            break;
        case 24: // Lockpicking_Skill_Too_Low
            if (value > 0) std::snprintf(detail, sizeof(detail), "Skill below lock difficulty of %d", value);
            else std::snprintf(detail, sizeof(detail), "Lockpicking skill too low");
            emit_toast(ToastKind::Alert, "Lockpicking Failed", detail);
            break;
        case 25: // Skill_Increased
            emit_toast(ToastKind::Experience, "Stats Increased", "Character improved");
            poll_requested_ = true;
            break;
        case 59: // Cop_Heightened_Alert_Start (Police Hunting)
            emit_toast(ToastKind::Alert, "Police Hunting", "Law enforcement alerted");
            break;
        case 60: // Cop_Heightened_Alert_End (Police Giving Up)
            emit_toast(ToastKind::Item, "Pursuit Ended", "Police called off the search");
            break;
        case 61: // Weapons_Not_Allowed
            emit_toast(ToastKind::Alert, "Elysium", "Weapons not allowed");
            break;
        case 62: // Disciplines_Not_Allowed
            emit_toast(ToastKind::Alert, "Elysium", "Disciplines not allowed");
            break;
        case 75: // Lockpicking_Skill_Success
            if (value > 0) std::snprintf(detail, sizeof(detail), "Lock difficulty %d", value);
            else std::snprintf(detail, sizeof(detail), "Lock opened");
            emit_toast(ToastKind::Item, "Lockpicking Succeeded", detail);
            break;
        case 82: // Inventory_Full_Dropped
            emit_toast(ToastKind::Alert, "Inventory Full", "Item dropped");
            break;
        default:
            // Indices 3/4 (Masquerade), 7/8 (Quests), 9 (XP), 29/48 (Item Gained) are already handled by dedicated systems.
            break;
    }
}

void WorldStateBridge::handle_discipline_activated(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char owner_idx[16] = {}, disc[32] = {}, lvl_s[16] = {};
    parse_nul_field(payload, size, 2, owner_idx, sizeof(owner_idx));
    if (std::strcmp(owner_idx, "1") != 0) return;
    parse_nul_field(payload, size, 3, disc, sizeof(disc));
    parse_nul_field(payload, size, 4, lvl_s, sizeof(lvl_s));
    copy_str(world_snap_.active_disc, sizeof(world_snap_.active_disc), disc);
    world_snap_.active_disc_level = std::atoi(lvl_s);
    // Remember last-used discipline as selected_disc too (so dim ready medallion can show when it ends)
    copy_str(world_snap_.selected_disc, sizeof(world_snap_.selected_disc), disc);
    world_snap_.selected_disc_level = world_snap_.active_disc_level;
    world_snap_.disc_duration = 0.0f;
    world_snap_.disc_remaining = 0.0f;
    sync_to_screen(false);
}

void WorldStateBridge::handle_discipline_ended(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char owner_idx[16] = {}, disc[32] = {};
    parse_nul_field(payload, size, 2, owner_idx, sizeof(owner_idx));
    if (std::strcmp(owner_idx, "1") != 0) return;
    parse_nul_field(payload, size, 3, disc, sizeof(disc));
    if (std::strcmp(world_snap_.active_disc, disc) == 0) {
        world_snap_.active_disc[0] = '\0';
        world_snap_.active_disc_level = 0;
        world_snap_.disc_duration = 0.0f;
        world_snap_.disc_remaining = 0.0f;
        sync_to_screen(false);
    }
}

void WorldStateBridge::handle_stealth_changed(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char lvl_s[16] = {}, meter_s[16] = {};
    parse_nul_field(payload, size, 1, lvl_s, sizeof(lvl_s));
    parse_nul_field(payload, size, 2, meter_s, sizeof(meter_s));
    world_snap_.stealth_level = std::clamp(std::atoi(lvl_s), 0, 2);
    world_snap_.stealth_meter = std::clamp(std::atoi(meter_s), 0, 100);
    sync_to_screen(false);
}

void WorldStateBridge::handle_combat_state(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char state[32] = {};
    parse_nul_field(payload, size, 0, state, sizeof(state));
    if (std::strcmp(state, "combat") == 0) {
        world_snap_.combat_state = static_cast<int32_t>(CombatState::Combat);
    } else if (std::strcmp(state, "alert") == 0) {
        world_snap_.combat_state = static_cast<int32_t>(CombatState::Alert);
    } else {
        world_snap_.combat_state = static_cast<int32_t>(CombatState::Normal);
    }
    sync_to_screen(false);
}

void WorldStateBridge::handle_item_equipped(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char owner_cls[32] = {}, item_cls[64] = {};
    parse_nul_field(payload, size, 0, owner_cls, sizeof(owner_cls));
    if (std::strcmp(owner_cls, "player") != 0) return;
    parse_nul_field(payload, size, 2, item_cls, sizeof(item_cls));
    copy_str(world_snap_.weapon_class, sizeof(world_snap_.weapon_class), item_cls);
    resolve_weapon_info(item_cls);
    poll_requested_ = true;
    sync_to_screen(false);
}

void WorldStateBridge::handle_item_unequipped(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char owner_cls[32] = {}, item_cls[64] = {};
    parse_nul_field(payload, size, 0, owner_cls, sizeof(owner_cls));
    if (std::strcmp(owner_cls, "player") != 0) return;
    parse_nul_field(payload, size, 2, item_cls, sizeof(item_cls));
    if (std::strcmp(world_snap_.weapon_class, item_cls) == 0) {
        resolve_weapon_info("");
        world_snap_.ammo_clip = -1;
        world_snap_.ammo_reserve = -1;
        sync_to_screen(false);
    }
}

void WorldStateBridge::handle_item_added(const void* payload, size_t size) {
    if (!is_world_active() || !world_snap_.in_level) return;
    char owner_cls[32] = {}, item_cls[64] = {};
    parse_nul_field(payload, size, 0, owner_cls, sizeof(owner_cls));
    if (std::strcmp(owner_cls, "player") != 0) return;
    parse_nul_field(payload, size, 2, item_cls, sizeof(item_cls));
    if (!item_cls[0]) return;

    // Suppress built-in/default/natural items VTMB grants automatically (never real pickups).
    std::string low_cls = item_cls;
    for (char& ch : low_cls) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (low_cls == "item_w_fists" || low_cls == "item_w_unarmed" || low_cls == "item_w_hands" ||
        low_cls == "item_g_wallet" || low_cls == "item_m_wallet" || low_cls == "item_g_keyring" ||
        low_cls == "item_w_zombie_fists" || low_cls == "item_w_bat_hands" ||
        low_cls.rfind("item_w_claws", 0) == 0 || low_cls.rfind("item_w_werewolf", 0) == 0 ||
        low_cls.rfind("item_w_gargoyle", 0) == 0) {
        return;
    }

    char readable[64] = {};
    if (host_ && BLSE_HOST_HAS(host_, item_info) && host_->item_info) {
        BLSE_ItemInfo info{};
        info.struct_size = sizeof(info);
        if (host_->item_info(host_->context, item_cls, &info) && info.name[0] && info.name[0] != '#') {
            copy_str(readable, sizeof(readable), info.name);
        }
    }
    if (!readable[0]) format_readable_name(item_cls, readable, sizeof(readable));
    std::string low_name = readable;
    for (char& ch : low_name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (low_name == "hands" || low_name == "unarmed" || low_name == "wallet" || low_name == "fists") {
        return;
    }
    emit_toast(ToastKind::Item, "Acquired", readable);
}

void WorldStateBridge::handle_quest_changed(const void* /*payload*/, size_t /*size*/) {
    // Quest start / objective update / completion notices are now presented by
    // HudScreen's Skyrim-style top-center Quest Banner (replacing vanilla InfoBar & right-corner toast).
}

void clean_npc_target_name(const char* raw, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!raw || !raw[0]) return;

    auto to_low = [](const std::string& s) {
        std::string r = s;
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    };

    // Trim leading/trailing whitespace, underscores, and trailing digits (e.g. "SMblueblood_1" -> "SMblueblood")
    std::string s(raw);
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.front())) || s.front() == '_')) s.erase(s.begin());
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.back())) ||
                          std::isdigit(static_cast<unsigned char>(s.back())) || s.back() == '_')) {
        s.pop_back();
    }
    if (s.empty()) return;

    // Split into raw tokens on _, -, space, plus camelCase / ACRONYM+word boundaries (preserving LaCroix / McGee)
    std::vector<std::string> tokens;
    auto push_token = [&](const std::string& tok) {
        if (tok.empty()) return;
        std::string low = to_low(tok);
        if (low == "lacroix" || low == "mcgee" || low == "mac" || low == "vv" || low == "v.v.") {
            tokens.push_back(tok);
            return;
        }
        // Check for glued VTMB hub prefix at start of token (e.g., "SMblueblood", "SMcop", "DTbum", "HWguard")
        static const char* const kGluedHubs[] = {"tut", "sm", "dt", "la", "hw", "ch", "sp"};
        static const char* const kArchetypes[] = {
            "blueblood", "thinblood", "cop", "bum", "thug", "hooker", "prostitute", "goth", "punk",
            "dancer", "guard", "clerk", "mortal", "vamp", "vampire", "ghoul", "sabbat", "anarch",
            "triad", "hunter", "swat", "police", "gang", "dealer", "bouncer", "bartender", "patron",
            "clubber", "clubgoer", "ped", "civilian", "citizen", "woman", "man", "guy", "girl",
            "security", "waiter", "waitress", "nurse", "doctor", "patient", "homeless", "raver",
            "skater", "stripper", "tourist", "shopper", "worker", "janitor", "receptionist",
            "teller", "cashier", "medic", "victim", "feeder", "vessel", "cultist", "acolyte", "monk"
        };
        std::string cur = tok;
        for (const char* hub : kGluedHubs) {
            const size_t hlen = std::strlen(hub);
            if (cur.size() > hlen + 2 && low.compare(0, hlen, hub) == 0) {
                const std::string rest_low = low.substr(hlen);
                bool matched_arch = false;
                for (const char* arch : kArchetypes) {
                    const size_t alen = std::strlen(arch);
                    if (rest_low == arch || (rest_low.size() > alen && rest_low.compare(0, alen, arch) == 0)) {
                        matched_arch = true;
                        break;
                    }
                }
                const bool upper_run_split =
                    (hlen == 2 && std::isupper(static_cast<unsigned char>(cur[0])) &&
                     std::isupper(static_cast<unsigned char>(cur[1])) &&
                     std::islower(static_cast<unsigned char>(cur[2])));
                if (matched_arch || upper_run_split) {
                    cur = cur.substr(hlen);
                    low = rest_low;
                    break;
                }
            }
        }
        // Split camelCase inside token (e.g. "SecurityGuard" -> "Security", "Guard")
        std::string piece;
        for (size_t i = 0; i < cur.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(cur[i]);
            if (i > 0 && std::isupper(c) && std::islower(static_cast<unsigned char>(cur[i - 1]))) {
                if (!piece.empty()) tokens.push_back(piece);
                piece.clear();
            }
            piece.push_back(static_cast<char>(c));
        }
        if (!piece.empty()) tokens.push_back(piece);
    };

    std::string cur;
    for (char c : s) {
        if (c == '_' || c == '-' || std::isspace(static_cast<unsigned char>(c))) {
            push_token(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    push_token(cur);

    auto is_leading_noise = [](const std::string& w) {
        static const char* const kLead[] = {
            "tutorial", "tut", "sm", "dt", "la", "hw", "ch", "sp", "hub", "map", "npc",
            "generic", "filler", "ambient", "random", "ped", "civ", "santamonica",
            "downtown", "hollywood", "chinatown"
        };
        for (const char* k : kLead) if (w == k) return true;
        return false;
    };
    auto is_trailing_noise = [](const std::string& w) {
        static const char* const kTrail[] = {
            "m", "f", "a", "b", "c", "d", "male", "female", "tutorial", "tut", "npc",
            "generic", "filler", "ambient", "hub", "ped", "civ", "walk", "stand", "sit",
            "talk", "idle", "dead", "hostile", "friendly", "test", "copy", "clone", "alt"
        };
        for (const char* k : kTrail) if (w == k) return true;
        bool all_digits = !w.empty();
        for (char c : w) if (!std::isdigit(static_cast<unsigned char>(c))) { all_digits = false; break; }
        return all_digits;
    };

    // Strip leading map/zone/tutorial prefixes while leaving at least one meaningful word
    while (tokens.size() >= 2) {
        const std::string l0 = to_low(tokens.front());
        if (tokens.size() >= 3 && l0 == "santa" && to_low(tokens[1]) == "monica") {
            tokens.erase(tokens.begin(), tokens.begin() + 2);
            continue;
        }
        if (is_leading_noise(l0)) {
            tokens.erase(tokens.begin());
            continue;
        }
        break;
    }

    // Strip trailing gender/variant/numeric tokens while leaving at least one meaningful word
    while (tokens.size() >= 2) {
        if (is_trailing_noise(to_low(tokens.back()))) {
            tokens.pop_back();
            continue;
        }
        break;
    }

    // Expand known glued compound words and apply clean title casing
    std::string result;
    auto append_word = [&](const std::string& word) {
        if (word.empty()) return;
        if (!result.empty()) result.push_back(' ');
        result += word;
    };
    for (const std::string& t : tokens) {
        const std::string low = to_low(t);
        if (low == "blueblood")       { append_word("Blue Blood"); continue; }
        if (low == "thinblood")       { append_word("Thin-Blood"); continue; }
        if (low == "securityguard")   { append_word("Security Guard"); continue; }
        if (low == "vampirehunter")   { append_word("Vampire Hunter"); continue; }
        if (low == "blooddoll")       { append_word("Blood Doll"); continue; }
        if (low == "policeofficer")   { append_word("Police Officer"); continue; }
        if (low == "nightwatchman")   { append_word("Night Watchman"); continue; }
        if (low == "frontdesk")       { append_word("Front Desk"); continue; }
        if (low == "lacroix")         { append_word("LaCroix"); continue; }
        if (low == "mcgee")           { append_word("McGee"); continue; }
        if (low == "swat")            { append_word("SWAT"); continue; }
        if (low == "fbi")             { append_word("FBI"); continue; }
        if (low == "dj")              { append_word("DJ"); continue; }
        if (low == "vv" || low == "v.v.") { append_word("V.V."); continue; }
        std::string titled = low;
        if (!titled.empty()) titled[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(titled[0])));
        append_word(titled);
    }

    copy_str(out, out_cap, result.c_str());
}

void WorldStateBridge::refresh_look_target_distance() {
    // Only display NPC nameplates within close conversational/interaction distance (~180 Source units)
    // so distant NPCs down a hallway or across a street do not light up the center of the screen.
    constexpr float kNpcNameplateMaxDist = 180.0f;
    if (!look_target_raw_[0]) {
        world_snap_.look_target[0] = '\0';
        return;
    }
    bool in_range = true;
    if (look_target_handle_ != BLSE_NO_ENTITY && host_ &&
        BLSE_HOST_HAS(host_, entity_position) && host_->entity_position) {
        float ppos[3] = {}, npos[3] = {};
        if (host_->entity_position(host_->context, 1u, ppos) != 0 &&
            host_->entity_position(host_->context, look_target_handle_, npos) != 0) {
            const float dx = npos[0] - ppos[0];
            const float dy = npos[1] - ppos[1];
            const float dz = npos[2] - ppos[2];
            in_range = (dx * dx + dy * dy + dz * dz) <= (kNpcNameplateMaxDist * kNpcNameplateMaxDist);
        }
    }
    if (in_range) {
        copy_str(world_snap_.look_target, sizeof(world_snap_.look_target), look_target_raw_);
    } else {
        world_snap_.look_target[0] = '\0';
    }
}

void WorldStateBridge::handle_look_target_changed(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char cls[64] = {}, name[64] = {}, handle_s[32] = {};
    parse_nul_field(payload, size, 0, cls, sizeof(cls));
    parse_nul_field(payload, size, 1, name, sizeof(name));
    parse_nul_field(payload, size, 2, handle_s, sizeof(handle_s));

    // Only show look-target nameplates for named characters (NPCs), filtering out internal doors/props/brushes
    bool is_npc = (std::strncmp(cls, "npc_", 4) == 0);
    if (is_npc && name[0]) {
        clean_npc_target_name(name, look_target_raw_, sizeof(look_target_raw_));
        const unsigned long h = handle_s[0] ? std::strtoul(handle_s, nullptr, 10) : 0ul;
        look_target_handle_ = (h != 0ul) ? static_cast<uint32_t>(h) : BLSE_NO_ENTITY;
    } else {
        look_target_raw_[0] = '\0';
        look_target_handle_ = BLSE_NO_ENTITY;
    }
    refresh_look_target_distance();
    sync_to_screen(false);
}

void WorldStateBridge::handle_attack(const void* payload, size_t size) {
    if (!is_world_active()) return;
    char attacker_cls[32] = {};
    parse_nul_field(payload, size, 1, attacker_cls, sizeof(attacker_cls));
    if (std::strcmp(attacker_cls, "player") == 0) {
        poll_requested_ = true;
    }
}

void WorldStateBridge::handle_remote_hud_state(const void* payload, size_t size) {
    if (role_ != BLSE_SPLIT_SCREEN || !payload || size != sizeof(HudSnapshot)) return;
    HudSnapshot incoming{};
    std::memcpy(&incoming, payload, sizeof(HudSnapshot));
    if (incoming.magic != kHudSnapshotMagic || incoming.version != kHudSnapshotVersion) return;
    screen_snap_ = incoming;
}

void WorldStateBridge::handle_remote_toast(const void* payload, size_t size) {
    if (role_ != BLSE_SPLIT_SCREEN || !payload || size != sizeof(HudToastMsg)) return;
    HudToastMsg msg{};
    std::memcpy(&msg, payload, sizeof(HudToastMsg));
    if (msg.magic != kHudSnapshotMagic || msg.version != kHudSnapshotVersion) return;
    if (on_toast_) on_toast_(msg);
}

} // namespace giltui
