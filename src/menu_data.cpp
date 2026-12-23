#include "menu_data.h"
#include "lang.h"
#include "quest_objectives.h"
#include "world_state.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace giltui {

const StatMetaInfo kAttributeDefs[kNumAttributes] = {
    {"strength",     "Strength",     0, 1, 4},
    {"dexterity",    "Dexterity",    0, 1, 4},
    {"stamina",      "Stamina",      0, 1, 4},
    {"charisma",     "Charisma",     1, 1, 4},
    {"manipulation", "Manipulation", 1, 1, 4},
    {"appearance",   "Appearance",   1, 1, 4},
    {"perception",   "Perception",   2, 1, 4},
    {"intelligence", "Intelligence", 2, 1, 4},
    {"wits",         "Wits",         2, 1, 4},
};

const StatMetaInfo kAbilityDefs[kNumAbilities] = {
    {"brawl",         "Brawl",         3, 3, 3},
    {"dodge",         "Dodge",         3, 3, 3},
    {"intimidation",  "Intimidation",  3, 3, 3},
    {"subterfuge",    "Subterfuge",    3, 3, 3},
    {"firearms",      "Firearms",      4, 3, 3},
    {"melee",         "Melee",         4, 3, 3},
    {"security",      "Security",      4, 3, 3},
    {"stealth",       "Stealth",       4, 3, 3},
    {"computer",      "Computer",      5, 3, 3},
    {"finance",       "Finance",       5, 3, 3},
    {"investigation", "Investigation", 5, 3, 3},
    {"academics",     "Scholarship",   5, 3, 3},
};

const StatMetaInfo kDisciplineDefs[kNumDisciplines] = {
    {"animalism",   "Animalism",   6, 10, 5},
    {"auspex",      "Auspex",      6, 10, 5},
    {"celerity",    "Celerity",    6, 10, 5},
    {"dementation", "Dementation", 6, 10, 5},
    {"dominate",    "Dominate",    6, 10, 5},
    {"fortitude",   "Fortitude",   6, 10, 5},
    {"obfuscate",   "Obfuscate",   6, 10, 5},
    {"potence",     "Potence",     6, 10, 5},
    {"presence",    "Presence",    6, 10, 5},
    {"protean",     "Protean",     6, 10, 5},
    {"thaumaturgy", "Thaumaturgy", 6, 10, 5},
};

namespace {

std::string to_lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

void copy_str(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

// Extracts up to 2 quoted tokens from a single KeyValues line (stripping // comments outside quotes).
int parse_kv_line(const std::string& line, std::string& k, std::string& v) {
    k.clear();
    v.clear();
    int n = 0;
    size_t i = 0;
    while (i < line.size() && n < 2) {
        if (line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/') break;
        if (line[i] != '"') { ++i; continue; }
        ++i;
        std::string tok;
        while (i < line.size() && line[i] != '"') {
            if (line[i] == '\\' && i + 1 < line.size()) {
                char nxt = line[i + 1];
                if (nxt == '"' || nxt == '\\') { tok.push_back(nxt); i += 2; continue; }
                if (nxt == 'n') { tok.push_back('\n'); i += 2; continue; }
            }
            tok.push_back(line[i++]);
        }
        if (i < line.size() && line[i] == '"') ++i;
        if (n == 0) k = std::move(tok);
        else v = std::move(tok);
        ++n;
    }
    return n;
}

std::string trim_copy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

struct KvTok { bool quoted; std::string s; };

std::vector<KvTok> tokenize_kv(const char* text) {
    std::vector<KvTok> toks;
    if (!text) return toks;
    const char* p = text;
    while (*p) {
        while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
        if (!*p) break;
        if (*p == '/' && p[1] == '/') {
            while (*p && *p != '\n') ++p;
            continue;
        }
        if (*p == '{' || *p == '}') {
            toks.push_back({false, std::string(1, *p++)});
            continue;
        }
        if (*p == '"') {
            ++p;
            std::string v;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) {
                    char nxt = p[1];
                    if (nxt == '"' || nxt == '\\') { v.push_back(nxt); p += 2; continue; }
                    if (nxt == 'n') { v.push_back('\n'); p += 2; continue; }
                }
                v.push_back(*p++);
            }
            if (*p == '"') ++p;
            toks.push_back({true, std::move(v)});
            continue;
        }
        const char* start = p;
        while (*p && !std::isspace(static_cast<unsigned char>(*p)) && *p != '{' && *p != '}' && *p != '"') ++p;
        toks.push_back({false, std::string(start, static_cast<size_t>(p - start))});
    }
    return toks;
}

// Strictly Python 2.1 compatible (vampire_python21.dll): no ternary expressions (2.5+)
// and no nested lexical closures (2.2+ default).
const char* kPythonMenuHelper =
    "def _giltui_g(p, n, d=0):\n"
    "    try:\n"
    "        v = getattr(p, n, None)\n"
    "        if callable(v): v = v()\n"
    "        if v is not None: return int(v)\n"
    "    except:\n"
    "        pass\n"
    "    return d\n"
    "def _giltui_gb(p, n, d=0):\n"
    "    try:\n"
    "        v = getattr(p, 'base_' + n, None)\n"
    "        if callable(v): v = v()\n"
    "        if v is not None: return int(v)\n"
    "    except:\n"
    "        pass\n"
    "    return _giltui_g(p, n, d)\n"
    "def _giltui_menu_poll(qlist_str):\n"
    "    try:\n"
    "        p = FindPlayer()\n"
    "        if not p: return ''\n"
    "        hp = _giltui_g(p, 'health', 100)\n"
    "        mhp = _giltui_g(p, 'max_health', 100)\n"
    "        if mhp < 1: mhp = 100\n"
    "        bp = _giltui_g(p, 'bloodpool', 10)\n"
    "        mbp = 15\n"
    "        if bp > mbp: mbp = bp\n"
    "        hum = _giltui_gb(p, 'humanity', 7)\n"
    "        masq = _giltui_g(p, 'masquerade', 0)\n"
    "        xp = _giltui_gb(p, 'experience', 0)\n"
    "        mon = _giltui_g(p, 'money', 0)\n"
    "        clan = _giltui_g(p, 'clan', 0)\n"
    "        arm = _giltui_g(p, 'armor_rating', -1)\n"
    "        if arm < 0: arm = _giltui_g(p, 'base_armor_rating', 0)\n"
    "        wcls = ''\n"
    "        try:\n"
    "            w = p.GetActiveWeapon()\n"
    "            if w: wcls = str(w.GetClassName())\n"
    "        except:\n"
    "            pass\n"
    "        a_list = []\n"
    "        for s in ('strength','dexterity','stamina','charisma','manipulation','appearance','perception','intelligence','wits'):\n"
    "            a_list.append(str(_giltui_gb(p, s, 1)))\n"
    "        b_list = []\n"
    "        for s in ('brawl','dodge','intimidation','subterfuge','firearms','melee','security','stealth','computer','finance','investigation','academics'):\n"
    "            b_list.append(str(_giltui_gb(p, s, 0)))\n"
    "        d_list = []\n"
    "        for s in ('animalism','auspex','celerity','dementation','dominate','fortitude','obfuscate','potence','presence','protean','thaumaturgy'):\n"
    "            d_list.append(str(_giltui_gb(p, s, 0)))\n"
    "        f_list = []\n"
    "        for s in ('close_combat_brawl','close_combat_melee','ranged_combat','defensive_maneuvers','soak_vs_bashing_kindred','intrusion','sneaking','hacking','inspection','research','persuasion','seduction','intimidate','haggle'):\n"
    "            fv = -1\n"
    "            try:\n"
    "                v = p.CalcFeat(s)\n"
    "                if v is not None: fv = int(v)\n"
    "            except:\n"
    "                fv = _giltui_g(p, s, -1)\n"
    "            f_list.append(str(fv))\n"
    "        qs = []\n"
    "        if qlist_str:\n"
    "            for qt in qlist_str.split('|'):\n"
    "                if not qt: continue\n"
    "                try:\n"
    "                    st = int(p.GetQuestState(qt))\n"
    "                    if st > 0: qs.append('%s=%d' % (qt, st))\n"
    "                except:\n"
    "                    pass\n"
    "        head = '%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%d\\t%s' % (hp, mhp, bp, mbp, hum, masq, xp, mon, clan, arm, wcls)\n"
    "        return head + '\\t' + ','.join(a_list) + '\\t' + ','.join(b_list) + '\\t' + ','.join(d_list) + '\\t' + ';'.join(qs) + '\\t' + ','.join(f_list)\n"
    "    except:\n"
    "        return ''\n";

} // namespace

const char* python_menu_helper_source() { return kPythonMenuHelper; }

const char* category_display_name(ItemCategory cat) {
    switch (cat) {
        case ItemCategory::All:      return "All Belongings";
        case ItemCategory::Melee:    return "Melee & Thrown";
        case ItemCategory::Firearms: return "Firearms";
        case ItemCategory::Armor:    return "Armor";
        case ItemCategory::Blood:    return "Blood";
        case ItemCategory::Occult:   return "Occult";
        case ItemCategory::Papers:   return "Papers & Evidence";
        case ItemCategory::Keys:     return "Keys";
        default:                     return "Belongings";
    }
}

const char* clan_name_from_id(int clan_id) {
    switch (clan_id) {
        case 2:  return "Brujah";
        case 3:  return "Gangrel";
        case 4:  return "Malkavian";
        case 5:  return "Nosferatu";
        case 6:  return "Toreador";
        case 7:  return "Tremere";
        case 8:  return "Ventrue";
        case 9:  return "Condotierre";
        case 10: return "Inquisitor";
        case 11: return "Mercenary";
        default: return "Kindred";
    }
}

int stat_upgrade_cost(int kind, int current_rank) {
    if (current_rank < 0) current_rank = 0;
    if (kind == 0) { // Attribute (max 5): 1, 4, 8, 12, 16
        if (current_rank >= 5) return 0;
        return current_rank == 0 ? 1 : current_rank * 4;
    }
    if (kind == 1) { // Ability (max 5): 3, 3, 6, 9, 12
        if (current_rank >= 5) return 0;
        return current_rank == 0 ? 3 : current_rank * 3;
    }
    if (kind == 2) { // Discipline (max 5): 10, 5, 10, 15, 20
        if (current_rank >= 5) return 0;
        return current_rank == 0 ? 10 : current_rank * 5;
    }
    if (kind == 3) { // Humanity (max 10): 2, 2, 4, 6, ..., 18
        if (current_rank >= 10) return 0;
        return current_rank == 0 ? 2 : current_rank * 2;
    }
    return 0;
}

int TraitRules::slot(int kind, int index) {
    if (kind == 0 && index >= 0 && index < kNumAttributes) return index;
    if (kind == 1 && index >= 0 && index < kNumAbilities) return kNumAttributes + index;
    if (kind == 2 && index >= 0 && index < kNumDisciplines) return kNumAttributes + kNumAbilities + index;
    return kind == 3 ? kTraits - 1 : -1;
}

void TraitRules::refresh(const BLSE_HostAPI* host, const MenuSnapshot& snap) {
    rules_ = {};
    nosferatu_ = snap.clan_id == 5;
    if (!host || !BLSE_HOST_HAS(host, player_trait) || !host->player_trait) return;
    auto ask = [&](int kind, int index, const char* name, int points) {
        Rule& r = rules_[static_cast<size_t>(slot(kind, index))];
        BLSE_PlayerTrait t{};
        t.struct_size = sizeof(t);
        if (!host->player_trait(host->context, name, -1, &t)) return;
        r.known = true;
        r.max = std::clamp(t.buy_max, 0, kMaxRank);
        // In the split's window the snapshot and the game's sheet can be a moment apart: from the lower one on.
        int priced = t.base; // the rank t.cost is for
        for (int rank = std::clamp(t.base, 0, std::max(0, points)); rank < r.max; ++rank) {
            if (rank != priced) {
                t.struct_size = sizeof(t);
                if (!host->player_trait(host->context, name, rank, &t)) break;
                priced = rank;
            }
            if (t.cost < 0) { r.max = rank; break; } // not for sale from here on
            r.cost[static_cast<size_t>(rank)] = t.cost;
        }
    };
    for (int i = 0; i < kNumAttributes; ++i) ask(0, i, kAttributeDefs[i].internal_name, snap.attributes[i]);
    for (int i = 0; i < kNumAbilities; ++i) ask(1, i, kAbilityDefs[i].internal_name, snap.abilities[i]);
    for (int i : character_disciplines(snap)) ask(2, i, kDisciplineDefs[i].internal_name, snap.disciplines[i]);
    ask(3, 0, "humanity", snap.humanity);
}

int TraitRules::max_rank(int kind, int index) const {
    const int s = slot(kind, index);
    if (s < 0) return 0;
    if (rules_[static_cast<size_t>(s)].known) return rules_[static_cast<size_t>(s)].max;
    if (kind == 0 && index == 5 && nosferatu_) return 0; // a Nosferatu's Appearance stays at 0
    return kind == 3 ? 10 : 5;
}

int TraitRules::cost(int kind, int index, int rank) const {
    const int s = slot(kind, index);
    if (s < 0) return 0;
    const Rule& r = rules_[static_cast<size_t>(s)];
    if (!r.known) return stat_upgrade_cost(kind, rank);
    return rank >= 0 && rank < r.max ? r.cost[static_cast<size_t>(rank)] : 0;
}

int player_blood_max(const BLSE_HostAPI* host, int fallback) {
    BLSE_PlayerTrait t{};
    t.struct_size = sizeof(t);
    if (!host || !BLSE_HOST_HAS(host, player_trait) || !host->player_trait ||
        !host->player_trait(host->context, "bloodpool", -1, &t) || t.max <= 0) return fallback;
    return t.max;
}

ItemCategory classify_item(const std::string& classname, const std::string& item_type) {
    const std::string cls = to_lower(classname);
    const std::string tp  = to_lower(item_type);

    if (tp == "weapon_firearm") return ItemCategory::Firearms;
    if (tp == "weapon_melee" || tp == "weapon_thrown" ||
        cls == "item_g_stake" || cls == "item_g_wireless_camera_4") {
        return ItemCategory::Melee;
    }
    if (tp == "armor" || cls.rfind("item_a_", 0) == 0) return ItemCategory::Armor;
    if (tp == "bloodpack" || cls.find("bloodpack") != std::string::npos || cls.find("vitae") != std::string::npos) {
        return ItemCategory::Blood;
    }
    if (cls.rfind("item_k_", 0) == 0 || tp == "key" ||
        cls.find("lockpick") != std::string::npos ||
        cls.find("passkey") != std::string::npos ||
        cls == "item_g_keyring") {
        return ItemCategory::Keys;
    }
    if (cls.rfind("item_p_", 0) == 0 ||
        cls == "item_g_badlucktalisman" ||
        cls == "item_g_ghost_pendant" ||
        cls == "item_g_pisha_fetish" ||
        cls.rfind("item_g_idol_", 0) == 0 ||
        cls == "item_g_locket" ||
        cls == "item_g_wireless_camera_3") {
        return ItemCategory::Occult;
    }
    if (cls.rfind("item_g_", 0) == 0) {
        static const char* const kPaperTokens[] = {
            "book", "journal", "diary", "flyer", "report", "receipt",
            "invitation", "magazine", "businesscard", "linedpaper", "clipboard",
            "ledger", "screenplay", "license", "apocrypha", "photo",
            "note", "letter", "manifest", "manual", "paper", "document"
        };
        for (const char* tok : kPaperTokens) {
            if (cls.find(tok) != std::string::npos) return ItemCategory::Papers;
        }
        return ItemCategory::All;
    }
    if (tp == "powerup") return ItemCategory::Occult;
    if (cls.rfind("item_w_", 0) == 0) return ItemCategory::Melee;
    return ItemCategory::All;
}

const QuestStageDef* QuestDef::find_stage(int id) const {
    for (const auto& st : stages) {
        if (st.id == id) return &st;
    }
    return nullptr;
}

void MenuCatalog::init(const BLSE_HostAPI* host) {
    host_ = host;
    loaded_ = false;
}

bool MenuCatalog::read_game_file(const char* path, std::string& out) const {
    out.clear();
    if (!host_ || !BLSE_HOST_HAS(host_, read_file) || !host_->read_file || !path) return false;
    size_t sz = 0;
    std::vector<char> buf(512 * 1024);
    if (!host_->read_file(host_->context, path, buf.data(), buf.size() - 1, &sz)) {
        if (sz > buf.size() && sz <= 4u * 1024u * 1024u) {
            buf.resize(sz + 1);
            if (!host_->read_file(host_->context, path, buf.data(), buf.size() - 1, &sz)) return false;
        } else {
            return false;
        }
    }
    size_t n = std::min(sz, buf.size() - 1);
    buf[n] = '\0';
    out = lang::from_game(std::string(buf.data(), n));
    return true;
}

void MenuCatalog::ensure_loaded() {
    if (loaded_) return;
    loaded_ = true;
    if (!host_) return;

    std::string text;
    if (read_game_file("vdata/system/traiteffects000.txt", text)) parse_traiteffects(text.c_str());
    if (read_game_file("vdata/system/experience_table.txt", text)) parse_experience_table(text.c_str());
    if (read_game_file("vdata/system/quests_santamonica.txt", text)) parse_quest_file(text.c_str(), "Santa Monica");
    if (read_game_file("vdata/system/quests_downtown.txt", text)) parse_quest_file(text.c_str(), "Downtown");
    if (read_game_file("vdata/system/quests_hollywood.txt", text)) parse_quest_file(text.c_str(), "Hollywood");
    if (read_game_file("vdata/system/quests_chinatown.txt", text)) parse_quest_file(text.c_str(), "Chinatown");
    if (read_game_file("vdata/system/mapnames_localized.txt", text)) parse_map_names(text.c_str());
    if (read_game_file("vdata/system/stats.txt", text)) parse_stat_help(text.c_str());
    if (read_game_file("vdata/system/clandoc000.txt", text)) parse_clan_docs(text.c_str());
    if (read_game_file("vdata/system/feats.txt", text)) parse_feats(text.c_str());
    if (read_game_file("vdata/giltui/quest_objectives.txt", text)) parse_quest_objectives(text.c_str());
}

// The price and weight the game has now: a mod can change them without touching the file (BLSE's item_set).
void MenuCatalog::read_live_price(ItemCatalogMeta& meta) const {
    if (!host_ || !BLSE_HOST_HAS(host_, item_info) || !host_->item_info) return;
    BLSE_ItemInfo info{};
    info.struct_size = sizeof(info);
    if (!host_->item_info(host_->context, meta.classname.c_str(), &info)) return;
    meta.worth = info.price;
    meta.sell_price = info.sell_price;
    meta.weight = info.weight;
}

void MenuCatalog::refresh_prices(const MenuSnapshot& snap) {
    for (int i = 0; i < std::clamp(snap.item_count, 0, static_cast<int32_t>(kMaxMenuItems)); ++i) {
        const auto it = items_.find(to_lower(snap.items[i].classname));
        if (it != items_.end()) read_live_price(it->second);
    }
}

void MenuCatalog::refresh_texts() {
    for (auto& kv : items_) {
        const std::string* own = lang::item(kv.first);
        kv.second.description = own ? *own : kv.second.game_description;
    }
}

void MenuCatalog::parse_quest_objectives(const char* text) {
    parse_quest_objectives_override(text, quest_obj_overrides_);
}

std::string MenuCatalog::short_quest_objective(const std::string& quest_title, int stage_id,
                                               const std::string& fallback_desc) const {
    return resolve_short_quest_objective(quest_title, stage_id, fallback_desc, &quest_obj_overrides_);
}

void MenuCatalog::parse_traiteffects(const char* text) {
    if (!text) return;
    std::vector<KvTok> toks = tokenize_kv(text);

    // Supports real VTMB TraitEffectGroup { "InternalName" "..." TraitEffect { "Trait" "Armor_Rating" "Modifier" "+3" } }
    // as well as legacy compact blocks.
    int depth = 0;
    int group_depth = -1;
    int effect_depth = -1;
    std::string cur_group;
    std::string cur_trait;
    std::string cur_mod;

    auto commit_effect = [&]() {
        if (cur_group.empty() || cur_trait.empty() || cur_mod.empty()) return;
        std::string tr = to_lower(cur_trait);
        int val = std::atoi(cur_mod.c_str());
        if (val == 0) {
            // Handle "+ 3" / "- 1" with spaces
            size_t pos = 0;
            bool neg = false;
            while (pos < cur_mod.size() && !std::isdigit(static_cast<unsigned char>(cur_mod[pos]))) {
                if (cur_mod[pos] == '-') neg = true;
                ++pos;
            }
            if (pos < cur_mod.size()) {
                val = std::atoi(cur_mod.c_str() + pos);
                if (neg) val = -val;
            }
        }
        if (tr == "armor_rating") {
            trait_effects_[cur_group].armor_rating = val;
        } else if (tr == "dexterity") {
            trait_effects_[cur_group].dex_penalty = val;
        }
        cur_trait.clear();
        cur_mod.clear();
    };

    std::string pending_block;
    for (size_t i = 0; i < toks.size(); ++i) {
        const KvTok& t = toks[i];
        if (!t.quoted && t.s == "{") {
            ++depth;
            std::string pb = to_lower(pending_block);
            if (pb == "traiteffectgroup") {
                group_depth = depth;
                cur_group.clear();
            } else if (pb == "traiteffect") {
                effect_depth = depth;
                cur_trait.clear();
                cur_mod.clear();
            }
            pending_block.clear();
            continue;
        }
        if (!t.quoted && t.s == "}") {
            if (depth == effect_depth) {
                commit_effect();
                effect_depth = -1;
            }
            if (depth == group_depth) {
                cur_group.clear();
                group_depth = -1;
            }
            if (depth > 0) --depth;
            pending_block.clear();
            continue;
        }
        if (!t.quoted) {
            pending_block = t.s;
            continue;
        }
        if (t.quoted && i + 1 < toks.size() && toks[i + 1].quoted) {
            std::string kl = to_lower(t.s);
            const std::string& v = toks[i + 1].s;
            if (effect_depth > 0 && depth >= effect_depth) {
                if (kl == "trait") cur_trait = v;
                else if (kl == "modifier" || kl == "modify") cur_mod = v;
            } else if (group_depth > 0 && depth >= group_depth) {
                if (kl == "internalname") cur_group = to_lower(v);
            }
            ++i;
        }
    }
}

void MenuCatalog::parse_experience_table(const char* text) {
    if (!text) return;
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line = trim_copy(std::string(p, eol));
        p = *eol ? eol + 1 : eol;
        if (line.empty() || line[0] == '>' || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) continue;
        size_t bar1 = line.find('|');
        if (bar1 == std::string::npos) continue;
        size_t bar2 = line.find('|', bar1 + 1);
        if (bar2 == std::string::npos) continue;
        std::string key = to_lower(trim_copy(line.substr(0, bar1)));
        std::string val_s = trim_copy(line.substr(bar2 + 1));
        int raw = std::atoi(val_s.c_str());
        int xp = raw / 100;
        if (!key.empty() && xp > 0) {
            xp_table_[key] = xp;
        }
    }
}

int MenuCatalog::resolve_xp_award(const std::string& raw) const {
    std::string s = trim_copy(raw);
    if (s.empty()) return 0;
    bool all_digits = true;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) { all_digits = false; break; }
    }
    if (all_digits) return std::atoi(s.c_str());
    auto it = xp_table_.find(to_lower(s));
    return (it != xp_table_.end()) ? it->second : 0;
}

void MenuCatalog::parse_quest_file(const char* text, const char* hub_name) {
    if (!text || !hub_name) return;

    std::vector<KvTok> toks = tokenize_kv(text);

    int depth = 0;
    bool in_quest = false;
    bool in_stage = false;
    QuestDef cur_q;
    QuestStageDef cur_s;

    for (size_t i = 0; i < toks.size(); ++i) {
        const KvTok& t = toks[i];
        if (!t.quoted && t.s == "{") {
            ++depth;
            continue;
        }
        if (!t.quoted && t.s == "}") {
            if (in_stage && depth == 3) {
                if (cur_s.id > 0) cur_q.stages.push_back(cur_s);
                in_stage = false;
            } else if (in_quest && depth == 2) {
                if (!cur_q.title.empty()) {
                    std::string key = to_lower(cur_q.title);
                    if (quest_index_.find(key) == quest_index_.end()) {
                        quest_index_[key] = quests_.size();
                        quests_.push_back(cur_q);
                    }
                }
                in_quest = false;
            }
            if (depth > 0) --depth;
            continue;
        }
        if (!t.quoted && t.s == "Quest" && depth == 1) {
            cur_q = QuestDef{};
            cur_q.hub = hub_name;
            in_quest = true;
            continue;
        }
        if (!t.quoted && t.s == "CompletionState" && in_quest && depth == 2) {
            cur_s = QuestStageDef{};
            in_stage = true;
            continue;
        }
        if (t.quoted && i + 1 < toks.size() && toks[i + 1].quoted) {
            std::string kl = to_lower(t.s);
            const std::string& v = toks[i + 1].s;
            if (in_stage) {
                if (kl == "id") cur_s.id = std::atoi(v.c_str());
                else if (kl == "description") cur_s.description = v;
                else if (kl == "type") {
                    std::string vl = to_lower(v);
                    if (vl == "success") cur_s.status_type = 1;
                    else if (vl == "failure") cur_s.status_type = 2;
                    else cur_s.status_type = 0;
                } else if (kl == "awardxp") cur_s.award_xp = v;
                else if (kl == "awardmoney") cur_s.award_money = std::atoi(v.c_str());
            } else if (in_quest) {
                if (kl == "title") cur_q.title = v;
                else if (kl == "displayname") cur_q.display_name = v;
            }
            ++i;
        }
    }
}

void MenuCatalog::parse_map_names(const char* text) {
    if (!text) return;
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line(p, eol);
        p = *eol ? eol + 1 : eol;
        std::string k, v;
        if (parse_kv_line(line, k, v) >= 2) {
            std::string kl = to_lower(k);
            if (!kl.empty() && !v.empty() && kl != "mapnames") {
                map_names_[kl] = v;
            }
        }
    }
}

void MenuCatalog::parse_stat_help(const char* text) {
    if (!text) return;
    std::string cur_internal;
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line(p, eol);
        p = *eol ? eol + 1 : eol;
        std::string k, v;
        if (parse_kv_line(line, k, v) < 2) continue;
        std::string kl = to_lower(k);
        if (kl == "internalname") {
            cur_internal = to_lower(v);
        } else if (kl == "helptext" && !cur_internal.empty() && !v.empty()) {
            if (stat_help_.find(cur_internal) == stat_help_.end()) {
                stat_help_[cur_internal] = v;
            }
        }
    }
}

std::array<FeatRule, kNumFeats> default_feat_rules() {
    std::array<FeatRule, kNumFeats> r;
    // Attribute and ability of each: Unarmed, Melee, Ranged, Defense, (Soak), Lockpicking, Sneaking, Hacking,
    // Inspection, Research, Persuasion, Seduction, Intimidate, Haggle.
    static const int parts[kNumFeats][2] = {{0, 0}, {0, 5}, {6, 4}, {8, 1}, {2, -1}, {1, 6}, {1, 7}, {8, 8},
                                            {6, 10}, {7, 11}, {3, 11}, {5, 3}, {7, 2}, {4, 9}};
    for (size_t i = 0; i < r.size(); ++i) {
        r[i].attributes = {parts[i][0]};
        if (parts[i][1] >= 0) r[i].abilities = {parts[i][1]};
        r[i].max = (i == 5 || i == 6 || i >= 9) ? 10 : 20;
    }
    r[4].armor = true;
    r[4].disciplines = {5}; // Fortitude
    return r;
}

const FeatRule& feat_rule_of(const MenuCatalog* catalog, int feat) {
    static const std::array<FeatRule, kNumFeats> standard = default_feat_rules();
    return catalog ? catalog->feat_rule(feat) : standard[static_cast<size_t>(feat)];
}

int feat_sum(const MenuSnapshot& snap, const FeatRule& rule) {
    int sum = rule.armor ? snap.armor_rating : 0;
    for (int i : rule.attributes) sum += snap.attributes[i];
    for (int i : rule.abilities) sum += snap.abilities[i];
    for (int i : rule.disciplines) sum += snap.disciplines[i];
    return sum;
}

int feat_value(const MenuSnapshot& snap, int feat, const FeatRule& rule) {
    return snap.feats[feat] >= 0 ? static_cast<int>(snap.feats[feat]) : feat_sum(snap, rule);
}

std::vector<int> character_disciplines(const MenuSnapshot& snap) {
    static const int kClans[7][3] = {{2, 7, 8}, {0, 5, 9}, {1, 3, 6}, {0, 6, 7}, {1, 2, 8}, {1, 4, 10}, {4, 5, 8}}; // clan_id 2..8
    unsigned owned = snap.disc_owned;
    int count = 0;
    for (unsigned bits = owned; bits; bits &= bits - 1) ++count;
    if (count == 0 || count > 6) { // not known, or every one is there at 0: what the clans have in the game
        owned = 0;
        if (snap.clan_id >= 2 && snap.clan_id <= 8)
            for (int d : kClans[snap.clan_id - 2]) owned |= 1u << d;
    }
    std::vector<int> out;
    for (int i = 0; i < kNumDisciplines; ++i)
        if (snap.disciplines[i] > 0 || (owned & (1u << i))) out.push_back(i);
    return out;
}

void MenuCatalog::parse_feats(const char* text) {
    if (!text) return;
    static const char* const names[kNumFeats] = {
        "close_combat_brawl", "close_combat_melee", "ranged_combat", "defensive_maneuvers", "soak_vs_bashing_kindred",
        "intrusion", "sneaking", "hacking", "inspection", "research", "persuasion", "seduction", "intimidate", "haggle"};
    FeatRule* rule = nullptr;
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line(p, eol), k, v;
        p = *eol ? eol + 1 : eol;
        if (parse_kv_line(line, k, v) < 2) continue;
        const std::string key = to_lower(k), value = to_lower(v);
        if (key == "internalname") {
            rule = nullptr;
            for (size_t i = 0; i < feat_rules_.size(); ++i) {
                if (value != names[i]) continue;
                rule = &feat_rules_[i];
                *rule = FeatRule{};
            }
        } else if (!rule) {
            continue;
        } else if (key == "maxvalue") {
            rule->max = std::max(0, std::atoi(v.c_str()));
        } else if (key.size() > 4 && key.rfind("base", 0) == 0 && key.find_first_not_of("0123456789", 4) == std::string::npos) {
            for (int i = 0; i < kNumAttributes; ++i) if (value == kAttributeDefs[i].internal_name) rule->attributes.push_back(i);
            for (int i = 0; i < kNumAbilities; ++i) if (value == kAbilityDefs[i].internal_name) rule->abilities.push_back(i);
            for (int i = 0; i < kNumDisciplines; ++i) if (value == kDisciplineDefs[i].internal_name) rule->disciplines.push_back(i);
            if (value == "armor_rating") rule->armor = true;
            if (value == "soak_pool") rule->disciplines.push_back(5); // what Fortitude adds to
        }
    }
}

void MenuCatalog::parse_clan_docs(const char* text) {
    if (!text) return;
    std::string clan, section_of; // section_of: whose lists follow
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        const std::string line(p, eol);
        p = *eol ? eol + 1 : eol;
        std::string k, v;
        if (parse_kv_line(line, k, v) < 2) continue;
        const std::string kl = to_lower(k);
        if (kl == "name") {
            clan = to_lower(trim_copy(v)); // "Brujah " in the Unofficial Patch
            section_of = clan_disciplines_.count(clan) ? std::string() : clan; // the first of a name is the player's
        } else if (kl == "description" && !clan.empty() && !v.empty()) {
            clan_text_.emplace(clan, v); // the player's clans come before the other characters'
            clan_text_.emplace(to_lower(lang::english_clan(clan)), v); // GiltUI asks by the English name
            clan.clear();
        } else if (!section_of.empty()) {
            for (int i = 0; i < kNumDisciplines; ++i) {
                if (kl != kDisciplineDefs[i].internal_name || v.empty() || std::atoi(v.c_str()) < 0) continue;
                for (const std::string& name : {section_of, to_lower(lang::english_clan(section_of))}) {
                    auto& list = clan_disciplines_[name];
                    if (std::find(list.begin(), list.end(), i) == list.end()) list.push_back(i);
                }
            }
        }
    }
}

std::vector<int> MenuCatalog::clan_disciplines(const std::string& clan_name) const {
    const auto it = clan_disciplines_.find(to_lower(trim_copy(clan_name)));
    return it != clan_disciplines_.end() ? it->second : std::vector<int>();
}

std::string MenuCatalog::clan_text(const std::string& clan_name) const {
    const auto it = clan_text_.find(to_lower(trim_copy(clan_name)));
    return it != clan_text_.end() ? it->second : std::string();
}

void MenuCatalog::parse_item_vdata(const char* text, ItemCatalogMeta& meta) const {
    if (!text) return;
    bool in_primary = false;
    bool saw_primary_dmg = false;
    const char* p = text;
    while (*p) {
        const char* eol = p;
        while (*eol && *eol != '\n') ++eol;
        std::string line(p, eol);
        p = *eol ? eol + 1 : eol;

        std::string k, v;
        if (parse_kv_line(line, k, v) < 2) continue;
        std::string kl = to_lower(k);

        if (kl == "printname" && !v.empty() && v[0] != '#') meta.display_name = v;
        else if (kl == "description" && !v.empty() && meta.description.empty()) meta.description = v;
        else if (kl == "item_type") meta.type_raw = to_lower(v);
        else if (kl == "infomodel" && !v.empty()) {
            meta.infomodel = v;
            std::replace(meta.infomodel.begin(), meta.infomodel.end(), '\\', '/');
        } else if (kl == "item_worth") meta.worth = std::atoi(v.c_str());
        else if (kl == "player_sell") meta.sell_price = std::atoi(v.c_str());
        else if (kl == "weight") meta.weight = std::atoi(v.c_str());
        else if (kl == "is_droppable") meta.is_droppable = (std::atoi(v.c_str()) != 0);
        else if (kl == "permanent_inventory" && std::atoi(v.c_str()) != 0) meta.is_droppable = false;
        else if (kl == "bloodpoints_restored") meta.blood_restored = std::atoi(v.c_str());
        else if (kl == "upgrade_ability" && !v.empty()) meta.upgrade_ability = to_lower(v);
        else if (kl == "knowledge_min") meta.knowledge_min = std::atoi(v.c_str());
        else if (kl == "occult_power" && !v.empty()) meta.occult_power = v;
        else if (kl == "ammoprintname" && !v.empty()) meta.ammo_name = v;
        else if (kl == "ammodescription" && !v.empty()) meta.ammo_description = v;
        else if (kl == "ammoinfomodel" && !v.empty()) {
            meta.ammo_infomodel = v;
            std::replace(meta.ammo_infomodel.begin(), meta.ammo_infomodel.end(), '\\', '/');
        }
        else if (kl == "wield_effect") {
            auto it = trait_effects_.find(to_lower(v));
            if (it != trait_effects_.end()) {
                meta.armor_rating = it->second.armor_rating;
                meta.dex_penalty  = it->second.dex_penalty;
            }
        } else if (kl == "tag") {
            in_primary = (to_lower(v) == "primary");
        } else if (kl == "dmg" && (!saw_primary_dmg || in_primary)) {
            // Example: "3 Lethal Ranged_Combat DMG_BULLET"
            int dnum = std::atoi(v.c_str());
            if (dnum > 0) {
                meta.dmg_num = dnum;
                std::string vl = to_lower(v);
                if (vl.find("aggravated") != std::string::npos) meta.dmg_type = "Aggravated";
                else if (vl.find("bashing") != std::string::npos) meta.dmg_type = "Bashing";
                else meta.dmg_type = "Lethal";
                if (in_primary) saw_primary_dmg = true;
            }
        } else if (kl == "attack_rate" && meta.attack_rate <= 0.0f) {
            meta.attack_rate = static_cast<float>(std::atof(v.c_str()));
        } else if (kl == "range" && meta.range_ft <= 0) {
            meta.range_ft = std::atoi(v.c_str());
        }
    }
}

void MenuCatalog::finalize_effect_summary(ItemCatalogMeta& meta) const {
    meta.category = classify_item(meta.classname, meta.type_raw);
    meta.is_hidden = (meta.type_raw == "hidden" ||
                      meta.classname == "item_w_fists" ||
                      meta.classname == "item_w_unarmed" ||
                      meta.classname == "item_g_wallet" ||
                      meta.classname == "item_g_keyring" ||
                      meta.classname == "weapon_physcannon");
    meta.is_consumable = (meta.category == ItemCategory::Blood);
    {
        const std::string low_cls = to_lower(meta.classname);
        const std::string low_nm  = to_lower(meta.display_name);
        auto has_doc_word = [](const std::string& s) {
            return s.find("written") != std::string::npos || s.find("journal") != std::string::npos ||
                   s.find("diary") != std::string::npos || s.find("note") != std::string::npos ||
                   s.find("letter") != std::string::npos || s.find("ledger") != std::string::npos ||
                   s.find("report") != std::string::npos || s.find("dossier") != std::string::npos ||
                   s.find("memo") != std::string::npos || s.find("book") != std::string::npos ||
                   s.find("flyer") != std::string::npos || s.find("invitation") != std::string::npos;
        };
        meta.is_readable = (meta.category == ItemCategory::Papers) && (has_doc_word(low_cls) || has_doc_word(low_nm));
    }
    meta.is_quest = (!meta.is_droppable && (meta.category == ItemCategory::Keys || meta.category == ItemCategory::Papers));

    switch (meta.category) {
        case ItemCategory::Firearms: meta.type_label = "Firearm"; break;
        case ItemCategory::Melee:    meta.type_label = (meta.type_raw == "weapon_thrown") ? "Thrown" : "Melee"; break;
        case ItemCategory::Armor:    meta.type_label = "Armor"; break;
        case ItemCategory::Blood:    meta.type_label = "Blood"; break;
        case ItemCategory::Occult:   meta.type_label = "Occult"; break;
        case ItemCategory::Keys:     meta.type_label = "Key"; break;
        default:                     meta.type_label = meta.is_readable ? "Document" : "Gear"; break;
    }

    char eff[64] = {};
    if (meta.dmg_num > 0) {
        std::snprintf(eff, sizeof(eff), "%d %s", meta.dmg_num, meta.dmg_type.empty() ? "Lethal" : meta.dmg_type.c_str());
    } else if (meta.armor_rating > 0) {
        if (meta.dex_penalty < 0)
            std::snprintf(eff, sizeof(eff), "Armor %d · Dex %d", meta.armor_rating, meta.dex_penalty);
        else
            std::snprintf(eff, sizeof(eff), "Armor %d", meta.armor_rating);
    } else if (meta.blood_restored > 0) {
        std::snprintf(eff, sizeof(eff), "+%d Blood", meta.blood_restored);
    } else if (meta.category == ItemCategory::Occult) {
        std::snprintf(eff, sizeof(eff), "Passive");
    } else if (meta.category == ItemCategory::Keys) {
        std::snprintf(eff, sizeof(eff), "Access");
    } else if (meta.is_readable) {
        std::snprintf(eff, sizeof(eff), "Readable");
    } else {
        std::snprintf(eff, sizeof(eff), "\xE2\x80\x94");
    }
    meta.effect_summary = eff;

    if (meta.sell_price <= 0 && meta.worth > 0) {
        meta.sell_price = std::max(1, meta.worth / 5);
    }
}

const ItemCatalogMeta& MenuCatalog::item_meta(const char* classname) {
    ensure_loaded();
    const char* raw = classname ? classname : "";
    char low_buf[128];
    size_t len = 0;
    while (raw[len] && len + 1 < sizeof(low_buf)) {
        low_buf[len] = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[len])));
        ++len;
    }
    low_buf[len] = '\0';
    std::string key = raw[len] ? to_lower(raw) : std::string(low_buf, len);
    auto it = items_.find(key);
    if (it != items_.end()) return it->second;

    ItemCatalogMeta meta;
    meta.classname = key;

    // 1. Query BLSE item_info first
    if (host_ && BLSE_HOST_HAS(host_, item_info) && host_->item_info) {
        BLSE_ItemInfo info{};
        info.struct_size = sizeof(info);
        if (host_->item_info(host_->context, raw, &info)) {
            if (info.name[0] && info.name[0] != '#') meta.display_name = info.name;
            if (info.type[0]) meta.type_raw = to_lower(info.type);
            if (info.model[0]) {
                meta.infomodel = info.model;
                std::replace(meta.infomodel.begin(), meta.infomodel.end(), '\\', '/');
            }
            meta.worth = info.price;
            meta.sell_price = info.sell_price;
            meta.weight = info.weight;
            if (info.description[0]) meta.description = info.description;
        }
    }

    // 2. Parse vdata/items/<classname>.txt for damage, rate, range, wield_effect, blood restored
    std::string vpath = "vdata/items/" + key + ".txt";
    std::string vtxt;
    if (read_game_file(vpath.c_str(), vtxt)) {
        parse_item_vdata(vtxt.c_str(), meta);
    }
    read_live_price(meta);

    // 3. Apply GiltUI curated dark-noir description override when present
    meta.game_description = meta.description;
    if (const std::string* own = lang::item(key)) meta.description = *own;

    if (meta.display_name.empty()) {
        char readable[128] = {};
        format_readable_name(raw, readable, sizeof(readable));
        meta.display_name = readable;
    }

    finalize_effect_summary(meta);
    return items_.emplace(std::move(key), std::move(meta)).first->second;
}

void MenuCatalog::register_item_meta(const ItemCatalogMeta& meta) {
    ItemCatalogMeta copy = meta;
    copy.classname = to_lower(meta.classname);
    if (copy.effect_summary.empty()) finalize_effect_summary(copy);
    items_[copy.classname] = std::move(copy);
}

const QuestDef* MenuCatalog::find_quest(const std::string& title) const {
    auto it = quest_index_.find(to_lower(title));
    if (it == quest_index_.end()) return nullptr;
    return &quests_[it->second];
}

std::string MenuCatalog::localized_map_name(const std::string& map_name) const {
    if (map_name.empty()) return "Los Angeles";
    std::string low = to_lower(map_name);
    auto it = map_names_.find(low);
    if (it != map_names_.end()) return it->second;
    if (low.find("sm_") != std::string::npos) return "Santa Monica";
    if (low.find("la_") != std::string::npos) return "Downtown LA";
    if (low.find("hw_") != std::string::npos) return "Hollywood";
    if (low.find("ch_") != std::string::npos) return "Chinatown";
    char buf[64] = {};
    format_readable_name(map_name.c_str(), buf, sizeof(buf));
    return buf[0] ? std::string(buf) : std::string("Los Angeles");
}

std::string MenuCatalog::stat_help_text(const std::string& internal_name) const {
    auto it = stat_help_.find(to_lower(internal_name));
    if (it != stat_help_.end()) return it->second;
    return "A core Kindred trait governing your rolls and capabilities in the World of Darkness.";
}

// ---------------------------------------------------------------------------
// World-side snapshot & action handler
// ---------------------------------------------------------------------------

void MenuWorld::init(const BLSE_HostAPI* host, int split_role, DeferredSnapshotFn on_deferred_snap) {
    host_ = host;
    role_ = split_role;
    linked_ = (host && BLSE_HOST_HAS(host, split_linked) && host->split_linked)
                  ? (host->split_linked(host->context) != 0)
                  : false;
    on_deferred_snap_ = on_deferred_snap;
    py_ready_ = false;
    deferred_snap_frames_ = 0;
    deferred_seq_ = 0;
}

void MenuWorld::set_known_quest_titles(const std::vector<std::string>& titles) {
    quest_titles_ = titles;
}

void MenuWorld::handle_level_init(const char* map_name) {
    map_name_ = map_name ? map_name : "";
    py_ready_ = false;
    deferred_snap_frames_ = 0;
    if (cname_dirty_ && !char_name_.empty()) {
        persist_state();
        cname_dirty_ = false;
    }
}

void MenuWorld::handle_level_shutdown() {
    // Keep char_name_, last_worn_armor_ and quest_history_ across map transitions.
    // They are only cleared on new_game or before_load.
    if (host_ && BLSE_HOST_HAS(host_, time_scale) && host_->time_scale) {
        host_->time_scale(host_->context, 1.0f);
    }
    map_name_.clear();
    pending_equipped_weapon_.clear();
    frozen_ = false;
    py_ready_ = false;
    deferred_snap_frames_ = 0;
}

void MenuWorld::handle_new_game() {
    // blse.chargen_finished fires before the map change to sp_theatre, and blse.new_game
    // fires at that map's start with fresh save data: promote pending_cname_ instead of wiping it.
    char_name_ = std::move(pending_cname_);
    pending_cname_.clear();
    cname_dirty_ = !char_name_.empty();
    last_worn_armor_.clear();
    pending_equipped_weapon_.clear();
    frozen_ = false;
    quest_history_.clear();
    deferred_snap_frames_ = 0;
}

void MenuWorld::handle_before_load() {
    char_name_.clear();
    pending_cname_.clear();
    cname_dirty_ = false;
    last_worn_armor_.clear();
    pending_equipped_weapon_.clear();
    frozen_ = false;
    quest_history_.clear();
    deferred_snap_frames_ = 0;
}

void MenuWorld::handle_before_save() {
    persist_state();
}

void MenuWorld::handle_game_loaded() {
    restore_state();
}

void MenuWorld::handle_chargen_finished(const char* char_name) {
    if (char_name && char_name[0]) {
        pending_cname_ = char_name;
    }
}

void MenuWorld::handle_item_equipped(const char* item_class) {
    if (item_class && std::strncmp(item_class, "item_a_", 7) == 0) {
        last_worn_armor_ = item_class;
        persist_state();
    }
}

void MenuWorld::handle_quest_changed(const char* quest_title, int state_id) {
    if (!quest_title || !quest_title[0] || state_id <= 0) return;
    std::string key = to_lower(quest_title);
    auto& stages = quest_history_[key];
    if (std::find(stages.begin(), stages.end(), state_id) == stages.end()) {
        if (static_cast<int>(stages.size()) >= kMaxQuestHistory) {
            stages.erase(stages.begin());
        }
        stages.push_back(state_id);
        persist_state();
    }
}

std::string MenuWorld::serialize_quest_history() const {
    std::string out;
    for (const auto& kv : quest_history_) {
        if (kv.first.empty() || kv.second.empty()) continue;
        out += kv.first;
        out.push_back('=');
        for (size_t i = 0; i < kv.second.size(); ++i) {
            if (i > 0) out.push_back(',');
            out += std::to_string(kv.second[i]);
        }
        out.push_back('\n');
    }
    return out;
}

void MenuWorld::deserialize_quest_history(const std::string& data) {
    quest_history_.clear();
    const char* p = data.c_str();
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        std::string line = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        p = nl ? (nl + 1) : (p + std::strlen(p));
        size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string key = to_lower(line.substr(0, eq));
        std::vector<int> stages;
        const char* sp = line.c_str() + eq + 1;
        while (*sp && static_cast<int>(stages.size()) < kMaxQuestHistory) {
            int st = std::atoi(sp);
            if (st > 0 && std::find(stages.begin(), stages.end(), st) == stages.end()) {
                stages.push_back(st);
            }
            const char* cm = std::strchr(sp, ',');
            if (!cm) break;
            sp = cm + 1;
        }
        if (!stages.empty()) quest_history_[key] = std::move(stages);
    }
}

void MenuWorld::persist_state() {
    if (!host_ || !BLSE_HOST_HAS(host_, save_set_versioned) || !host_->save_set_versioned) return;
    if (!char_name_.empty()) {
        host_->save_set_versioned(host_->context, "giltui.cname", 1u,
                                  char_name_.data(), char_name_.size());
    }
    if (!last_worn_armor_.empty()) {
        host_->save_set_versioned(host_->context, "giltui.armor", 1u,
                                  last_worn_armor_.data(), last_worn_armor_.size());
    }
    std::string qh = serialize_quest_history();
    if (!qh.empty()) {
        host_->save_set_versioned(host_->context, "giltui.qhist", 1u, qh.data(), qh.size());
    }
}

void MenuWorld::restore_state() {
    if (!host_ || !BLSE_HOST_HAS(host_, save_get_versioned) || !host_->save_get_versioned) return;
    // Saves made while the mod was called BloodUI hold these under the old names.
    auto load = [&](const char* name, const char* old_name, void* out, size_t cap, size_t* size, uint32_t* ver) {
        if (host_->save_get_versioned(host_->context, name, out, cap, size, ver) && *size > 0) return true;
        *size = 0;
        return host_->save_get_versioned(host_->context, old_name, out, cap, size, ver) && *size > 0;
    };
    char cbuf[64] = {};
    size_t csz = 0;
    uint32_t cver = 0;
    if (load("giltui.cname", "bloodui.cname", cbuf, sizeof(cbuf) - 1, &csz, &cver)) {
        cbuf[std::min(csz, sizeof(cbuf) - 1)] = '\0';
        char_name_ = cbuf;
    }
    char abuf[128] = {};
    size_t asz = 0;
    uint32_t aver = 0;
    if (load("giltui.armor", "bloodui.armor", abuf, sizeof(abuf) - 1, &asz, &aver)) {
        abuf[std::min(asz, sizeof(abuf) - 1)] = '\0';
        last_worn_armor_ = abuf;
    }
    std::vector<char> qbuf(16384);
    size_t qsz = 0;
    uint32_t qver = 0;
    if (load("giltui.qhist", "bloodui.qhist", qbuf.data(), qbuf.size() - 1, &qsz, &qver)) {
        qbuf[std::min(qsz, qbuf.size() - 1)] = '\0';
        deserialize_quest_history(std::string(qbuf.data(), std::min(qsz, qbuf.size() - 1)));
    }
}

void MenuWorld::on_world_frame() {
    if (deferred_snap_frames_ <= 0) return;
    --deferred_snap_frames_;
    if (deferred_snap_frames_ > 0) return;

    auto snap = std::make_unique<MenuSnapshot>();
    gather_snapshot(*snap);
    snap->seq_ack = deferred_seq_;
    snap->ack_ok = 1;
    if (on_deferred_snap_) {
        on_deferred_snap_(*snap);
    } else {
        send_snapshot(*snap);
    }
}

void MenuWorld::ensure_python_helper() {
    if (py_ready_ || !host_ || !host_->python_exec) return;
    if (host_->python_exec(host_->context, kPythonMenuHelper)) {
        py_ready_ = true;
    }
}

void MenuWorld::gather_snapshot(MenuSnapshot& out) {
    out = MenuSnapshot{};
    copy_str(out.map_name, sizeof(out.map_name), map_name_.c_str());
    copy_str(out.worn_armor, sizeof(out.worn_armor), last_worn_armor_.c_str());
    std::string resolved_name;
    if (host_ && BLSE_HOST_HAS(host_, player_name) && host_->player_name) {
        char pnbuf[64] = {};
        size_t pnsz = 0;
        if (host_->player_name(host_->context, pnbuf, sizeof(pnbuf) - 1, &pnsz) && pnbuf[0]) {
            const std::string low_n = to_lower(pnbuf);
            if (low_n != "unnamed" && low_n != "player") {
                resolved_name = pnbuf;
                char_name_ = resolved_name;
            }
        }
    }
    if (resolved_name.empty()) resolved_name = char_name_;
    if (resolved_name.empty() && host_ && BLSE_HOST_HAS(host_, cvar_get) && host_->cvar_get) {
        char nbuf[48] = {};
        size_t nsz = 0;
        if (host_->cvar_get(host_->context, "name", nbuf, sizeof(nbuf) - 1, &nsz) && nbuf[0]) {
            std::string low_n = to_lower(nbuf);
            if (low_n != "unnamed" && low_n != "player") {
                resolved_name = nbuf;
            }
        }
    }
    copy_str(out.char_name, sizeof(out.char_name),
             resolved_name.empty() ? "Fledgling" : resolved_name.c_str());
    if (!host_) return;

    // 1. Inventory list via BLSE list_inventory + item_count
    if (host_->list_inventory) {
        std::vector<char> buf(65536);
        size_t sz = 0;
        if (host_->list_inventory(host_->context, "", buf.data(), buf.size(), &sz) && sz > 0) {
            size_t len = std::min(sz, buf.size());
            std::unordered_map<std::string, int> seen;
            size_t pos = 0;
            while (pos < len && out.item_count < kMaxMenuItems) {
                const char* cls = buf.data() + pos;
                const size_t clen = strnlen(cls, len - pos);
                pos += clen + 1;
                if (clen == 0) continue;
                const std::string cls_str(cls, clen);
                std::string key = to_lower(cls_str.c_str());
                if (seen.find(key) != seen.end()) continue;
                seen[key] = out.item_count;

                MenuItemEntry& ent = out.items[out.item_count++];
                copy_str(ent.classname, sizeof(ent.classname), cls_str.c_str());
                int cnt = 1;
                if (BLSE_HOST_HAS(host_, item_count) && host_->item_count) {
                    int ic = host_->item_count(host_->context, 1, cls_str.c_str());
                    if (ic > 0) cnt = ic;
                }
                ent.count = cnt;
                if (!last_worn_armor_.empty() && key == to_lower(last_worn_armor_)) {
                    ent.flags |= kItemFlagWorn | kItemFlagEquipped;
                }
            }
        }
    }

    // 2. Batched Python poll for stats, clan, money, xp, active weapon, quest states
    ensure_python_helper();
    if (py_ready_ && host_->python_eval) {
        std::string qarg;
        for (size_t i = 0; i < quest_titles_.size() && i < 120; ++i) {
            if (i > 0) qarg.push_back('|');
            for (char c : quest_titles_[i]) {
                if (c != '\'' && c != '\\' && c != '|') qarg.push_back(c);
            }
        }
        std::string expr = "_giltui_menu_poll('" + qarg + "')";
        std::vector<char> rbuf(8192);
        size_t rsz = 0;
        if (host_->python_eval(host_->context, expr.c_str(), rbuf.data(), rbuf.size() - 1, &rsz) && rsz > 0) {
            rbuf[std::min(rsz, rbuf.size() - 1)] = '\0';
            // Split by '\t' into 15 fields
            std::vector<std::string> f;
            const char* s = rbuf.data();
            while (true) {
                const char* tab = std::strchr(s, '\t');
                if (!tab) { f.emplace_back(s); break; }
                f.emplace_back(s, static_cast<size_t>(tab - s));
                s = tab + 1;
            }
            if (f.size() >= 15) {
                out.health       = std::atoi(f[0].c_str());
                out.max_health   = std::max(1, std::atoi(f[1].c_str()));
                out.blood        = std::atoi(f[2].c_str());
                out.max_blood    = std::max(1, player_blood_max(host_, std::atoi(f[3].c_str())));
                out.humanity     = std::atoi(f[4].c_str());
                out.masquerade   = std::atoi(f[5].c_str());
                out.xp           = std::atoi(f[6].c_str());
                out.money        = std::atoi(f[7].c_str());
                out.clan_id      = std::atoi(f[8].c_str());
                out.armor_rating = std::atoi(f[9].c_str());
                copy_str(out.active_weapon, sizeof(out.active_weapon), f[10].c_str());
                copy_str(out.clan_name, sizeof(out.clan_name), clan_name_from_id(out.clan_id));
                copy_str(out.char_name, sizeof(out.char_name),
                         resolved_name.empty() ? "Fledgling" : resolved_name.c_str());

                auto parse_u8_csv = [](const std::string& csv, uint8_t* dst, int max_n) {
                    int idx = 0;
                    const char* p = csv.c_str();
                    while (*p && idx < max_n) {
                        int val = std::atoi(p);
                        dst[idx++] = static_cast<uint8_t>(std::clamp(val, 0, TraitRules::kMaxRank));
                        const char* c = std::strchr(p, ',');
                        if (!c) break;
                        p = c + 1;
                    }
                };
                parse_u8_csv(f[11], out.attributes, kNumAttributes);
                parse_u8_csv(f[12], out.abilities, kNumAbilities);
                parse_u8_csv(f[13], out.disciplines, kNumDisciplines);
                out.disc_owned = 0;
                const char* dp = f[13].c_str(); // -1: the character does not have it
                for (int i = 0; i < kNumDisciplines && *dp; ++i) {
                    if (std::atoi(dp) >= 0) out.disc_owned = static_cast<uint16_t>(out.disc_owned | (1u << i));
                    const char* c = std::strchr(dp, ',');
                    if (!c) break;
                    dp = c + 1;
                }
                if (f.size() >= 16 && !f[15].empty()) {
                    int fidx = 0;
                    const char* fp = f[15].c_str();
                    while (*fp && fidx < 14) {
                        int val = std::atoi(fp);
                        out.feats[fidx++] = static_cast<int8_t>(std::clamp(val, -1, 99));
                        const char* c = std::strchr(fp, ',');
                        if (!c) break;
                        fp = c + 1;
                    }
                }

                // Mark equipped active weapon (while world is frozen, honor pending_equipped_weapon_ so
                // clicking a weapon updates the equipped dot immediately before time resumes).
                std::string act_low = to_lower(out.active_weapon);
                if (frozen_ && !pending_equipped_weapon_.empty()) {
                    for (int i = 0; i < out.item_count; ++i) {
                        if (to_lower(out.items[i].classname) == pending_equipped_weapon_) {
                            act_low = pending_equipped_weapon_;
                            copy_str(out.active_weapon, sizeof(out.active_weapon), out.items[i].classname);
                            break;
                        }
                    }
                }
                if (!act_low.empty()) {
                    for (int i = 0; i < out.item_count; ++i) {
                        if (to_lower(out.items[i].classname) == act_low) {
                            out.items[i].flags |= kItemFlagEquipped;
                        }
                    }
                }

                // Parse quest states ("Title=State;Title2=State2") + attach world quest history
                const char* qp = f[14].c_str();
                while (*qp && out.quest_count < kMaxMenuQuests) {
                    const char* semi = std::strchr(qp, ';');
                    std::string tok = semi ? std::string(qp, static_cast<size_t>(semi - qp)) : std::string(qp);
                    size_t eq = tok.rfind('=');
                    if (eq != std::string::npos && eq > 0) {
                        int st = std::atoi(tok.c_str() + eq + 1);
                        if (st > 0) {
                            MenuQuestState& qs = out.quests[out.quest_count++];
                            std::string qtitle = tok.substr(0, eq);
                            copy_str(qs.title, sizeof(qs.title), qtitle.c_str());
                            qs.state = st;
                            auto hit = quest_history_.find(to_lower(qtitle));
                            if (hit != quest_history_.end()) {
                                int n = std::min<int>(static_cast<int>(hit->second.size()), kMaxQuestHistory);
                                qs.history_count = static_cast<uint8_t>(n);
                                for (int hi = 0; hi < n; ++hi) qs.history[hi] = hit->second[static_cast<size_t>(hi)];
                            }
                        }
                    }
                    if (!semi) break;
                    qp = semi + 1;
                }
            }
        }
    }
}

void MenuWorld::handle_request(const MenuRequestMsg& req, MenuSnapshot& snap) {
    snap = MenuSnapshot{};
    bool ok = true;
    bool schedule_deferred = false;
    const char* err = "";
    const MenuOp op = static_cast<MenuOp>(req.op);

    if (op == MenuOp::SetFreeze) {
        frozen_ = (req.count != 0);
        if (!frozen_) pending_equipped_weapon_.clear();
        if (host_ && BLSE_HOST_HAS(host_, time_scale) && host_->time_scale) {
            host_->time_scale(host_->context, frozen_ ? 0.001f : 1.0f);
        }
        snap.seq_ack = req.seq;
        snap.ack_ok = 1;
        return;
    }

    if (host_ && req.classname[0]) {
        if (op == MenuOp::Equip) {
            bool is_armor = (std::strncmp(req.classname, "item_a_", 7) == 0);
            if (!is_armor && BLSE_HOST_HAS(host_, equip_item) && host_->equip_item) {
                ok = host_->equip_item(host_->context, 1, req.classname) != 0;
                if (ok) {
                    pending_equipped_weapon_ = to_lower(req.classname);
                    schedule_deferred = true;
                }
            } else if (BLSE_HOST_HAS(host_, console_command) && host_->console_command) {
                // Do not optimistically overwrite last_worn_armor_; wait for item_equipped or deferred re-poll.
                char cmd[96];
                std::snprintf(cmd, sizeof(cmd), "use %s", req.classname);
                ok = host_->console_command(host_->context, cmd) != 0;
                if (ok) {
                    if (!is_armor) pending_equipped_weapon_ = to_lower(req.classname);
                    schedule_deferred = true;
                }
            } else {
                ok = false;
            }
            if (!ok) err = "Could not equip item.";
        } else if (op == MenuOp::Use) {
            if (BLSE_HOST_HAS(host_, console_command) && host_->console_command) {
                char cmd[96];
                std::snprintf(cmd, sizeof(cmd), "use %s", req.classname);
                ok = host_->console_command(host_->context, cmd) != 0;
                if (ok) schedule_deferred = true;
            } else {
                ok = false;
            }
            if (!ok) err = "Could not use item.";
        } else if (op == MenuOp::Drop) {
            if (BLSE_HOST_HAS(host_, drop_item) && host_->drop_item) {
                ok = host_->drop_item(host_->context, 1, req.classname) != 0;
                if (ok) {
                    if (to_lower(req.classname) == pending_equipped_weapon_) pending_equipped_weapon_.clear();
                    schedule_deferred = true;
                }
            } else {
                ok = false;
            }
            if (!ok) err = "This item cannot be dropped.";
        } else if (op == MenuOp::UpgradeStat) {
            // Buy stat ranks via VTMB's native `vstats buy <stat> 1` console command
            // (exact same path used by vanilla CharEditStatsPanel).
            std::string safe;
            for (const char* p = req.classname; *p && safe.size() < 40; ++p) {
                const unsigned char c = static_cast<unsigned char>(*p);
                if (std::isalnum(c) || c == '_') safe.push_back(static_cast<char>(std::tolower(c)));
            }
            const int times = std::clamp(req.count, 1, TraitRules::kMaxRank);
            if (!safe.empty() && BLSE_HOST_HAS(host_, console_command) && host_->console_command) {
                char cmd[96];
                std::snprintf(cmd, sizeof(cmd), "vstats buy %s 1", safe.c_str());
                ok = true;
                for (int i = 0; i < times; ++i) {
                    if (!host_->console_command(host_->context, cmd)) {
                        ok = false;
                        break;
                    }
                }
                if (ok) schedule_deferred = true;
            } else {
                ok = false;
            }
            if (!ok) err = "Could not purchase stat upgrade.";
        }
    }

    if (schedule_deferred) {
        deferred_snap_frames_ = 2;
        deferred_seq_ = req.seq;
    }

    gather_snapshot(snap);
    snap.seq_ack = req.seq;
    snap.ack_ok = ok ? 1 : 0;
    copy_str(snap.error, sizeof(snap.error), err);
}

MenuSnapshot MenuWorld::handle_request(const MenuRequestMsg& req) {
    MenuSnapshot snap;
    handle_request(req, snap);
    return snap;
}

void MenuWorld::send_snapshot(const MenuSnapshot& snap) {
    if (!host_) return;
    if (role_ == BLSE_SPLIT_WORLD && linked_ && BLSE_HOST_HAS(host_, split_send) && host_->split_send) {
        host_->split_send(host_->context, kTopicMenuSnap, &snap, sizeof(snap));
    }
}

} // namespace giltui
