#ifndef GILTUI_MENU_DATA_H
#define GILTUI_MENU_DATA_H

#include "blse_api.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace giltui {

constexpr uint32_t kMenuProtoMagic   = 0x424D5531u; // "BMU1"
constexpr uint32_t kMenuProtoVersion = 3u;

constexpr const char* kTopicMenuReq  = "giltui.menu.req";
constexpr const char* kTopicMenuSnap = "giltui.menu.snap";

enum class MenuTab : int32_t {
    Inventory = 0,
    Character = 1,
    Journal   = 2,
    Tween     = 3,
    Upgrades  = 4
};

enum class ItemCategory : int32_t {
    All      = 0,
    Melee    = 1,
    Firearms = 2,
    Armor    = 3,
    Blood    = 4,
    Occult   = 5,
    Papers   = 6,
    Keys     = 7,
    Count    = 8
};

enum class MenuOp : int32_t {
    Snapshot    = 0,
    Equip       = 1,
    Use         = 2,
    Drop        = 3,
    SetFreeze   = 4,
    UpgradeStat = 5
};

enum ItemEntryFlags : uint32_t {
    kItemFlagEquipped = 1u << 0,
    kItemFlagWorn     = 1u << 1,
    kItemFlagPending  = 1u << 2
};

struct MenuRequestMsg {
    uint32_t magic = kMenuProtoMagic;
    uint32_t version = kMenuProtoVersion;
    uint32_t seq = 0;
    int32_t op = 0; // MenuOp
    char classname[64] = {};
    int32_t count = 1;
};

struct MenuItemEntry {
    char classname[64] = {};
    int32_t count = 1;
    uint32_t flags = 0;
};

constexpr int kMaxQuestHistory = 6;

struct MenuQuestState {
    char title[48] = {};
    int32_t state = 0;
    uint8_t history_count = 0;
    int32_t history[kMaxQuestHistory] = {};
};

constexpr int kMaxMenuItems  = 1024;
constexpr int kMaxMenuQuests = 96;

// 9 Attributes: Str, Dex, Sta | Cha, Man, App | Per, Int, Wit
constexpr int kNumAttributes  = 9;
// 12 Abilities: Brawl, Dodge, Intimidation, Subterfuge | Firearms, Melee, Security, Stealth | Computer, Finance, Investigation, Academics
constexpr int kNumAbilities   = 12;
// 11 Disciplines: Animalism, Auspex, Celerity, Dementation, Dominate, Fortitude, Obfuscate, Potence, Presence, Protean, Thaumaturgy
constexpr int kNumDisciplines = 11;

struct MenuSnapshot {
    uint32_t magic = kMenuProtoMagic;
    uint32_t version = kMenuProtoVersion;
    uint32_t seq_ack = 0;
    int32_t ack_ok = 1;
    char error[64] = {};

    char char_name[48] = {};
    int32_t clan_id = 0;
    char clan_name[32] = {};
    char map_name[64] = {};
    char active_weapon[64] = {};
    char worn_armor[64] = {};

    int32_t health = 100;
    int32_t max_health = 100;
    int32_t blood = 10;
    int32_t max_blood = 15;
    int32_t humanity = 7;
    int32_t masquerade = 0;
    int32_t xp = 0;
    int32_t money = 0;
    int32_t armor_rating = 0;

    uint8_t attributes[kNumAttributes] = {};
    uint8_t abilities[kNumAbilities] = {};
    uint8_t disciplines[kNumDisciplines] = {};
    uint16_t disc_owned = 0; // a bit for each discipline the character has, also at 0 points; 0: not known
    int8_t  feats[14] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1}; // live engine feats (-1 = compute from base stats)

    int32_t item_count = 0;
    MenuItemEntry items[kMaxMenuItems] = {};

    int32_t quest_count = 0;
    MenuQuestState quests[kMaxMenuQuests] = {};
};

// Static metadata parsed from vdata/items/<cls>.txt + BLSE_ItemInfo + traiteffects000.txt.
struct ItemCatalogMeta {
    std::string classname;
    std::string display_name;
    std::string type_raw;
    std::string type_label;
    ItemCategory category = ItemCategory::Papers;
    std::string infomodel;
    std::string ammo_infomodel;
    std::string ammo_name;
    std::string ammo_description;
    std::string description;
    std::string game_description; // the game's own, where GiltUI has another one
    std::string effect_summary;

    int worth = 0;
    int sell_price = 0;
    int weight = 0;
    bool is_droppable = true;
    bool is_hidden = false;
    bool is_quest = false;
    bool is_readable = false;
    bool is_consumable = false;

    int dmg_num = 0;
    std::string dmg_type;   // "Lethal", "Bashing", "Aggravated"
    int range_ft = 0;
    float attack_rate = 0.0f;
    int blood_restored = 0;
    int armor_rating = 0;
    int dex_penalty = 0;
    std::string upgrade_ability; // VTMB skill book ability ("firearms", "computer", "dodge", ...)
    int knowledge_min = 0;       // VTMB skill book Research requirement
    std::string occult_power;    // VTMB occult artifact power ("Dexterity", "BloodBuff", ...)
};

struct QuestStageDef {
    int id = 0;
    int status_type = 0; // 0 = incomplete, 1 = success, 2 = failure
    std::string description;
    std::string award_xp;
    int award_money = 0;
};

struct QuestDef {
    std::string title;        // internal quest title (GetQuestState key)
    std::string display_name; // localized journal title
    std::string hub;          // "Santa Monica", "Downtown", "Hollywood", "Chinatown"
    std::vector<QuestStageDef> stages;

    const QuestStageDef* find_stage(int id) const;
};

struct TraitModifier {
    int armor_rating = 0;
    int dex_penalty = 0;
};

struct StatMetaInfo {
    const char* internal_name;
    const char* display_name;
    int group;        // 0=Physical,1=Social,2=Mental,3=Talents,4=Skills,5=Knowledges,6=Disciplines
    int cost_new;
    int cost_mult;
};

extern const StatMetaInfo kAttributeDefs[kNumAttributes];
extern const StatMetaInfo kAbilityDefs[kNumAbilities];
extern const StatMetaInfo kDisciplineDefs[kNumDisciplines];

const char* category_display_name(ItemCategory cat);
const char* clan_name_from_id(int clan_id);
// XP cost to buy the next rank of a stat (kind: 0=attribute, 1=ability, 2=discipline, 3=humanity).
// Matches VTMB's vdata/system/stats.txt (CVStatSubCost_t::GetCostToBuy). Returns 0 when already maxed.
int stat_upgrade_cost(int kind, int current_rank);

// The limits and prices of the player's traits, asked from the game each time a snapshot arrives (BLSE's
// player_trait), so what other mods change is in them. Without it: the game's own numbers.
class TraitRules {
public:
    static constexpr int kMaxRank = 15;
    void refresh(const BLSE_HostAPI* host, const MenuSnapshot& snap);
    // kind: 0 attribute, 1 ability, 2 discipline, 3 humanity. max_rank: the highest rank to be bought.
    int max_rank(int kind, int index) const;
    // Experience for the step from `rank` up; 0 when there is none (what cannot be bought further ends at max_rank).
    int cost(int kind, int index, int rank) const;
private:
    static constexpr int kTraits = kNumAttributes + kNumAbilities + kNumDisciplines + 1;
    static int slot(int kind, int index);
    struct Rule { bool known = false; int max = 0; std::array<int, kMaxRank> cost{}; };
    std::array<Rule, kTraits> rules_{};
    bool nosferatu_ = false;
};
// How much blood the player can hold, as the game has it; `fallback` when it cannot be asked. World side only: the
// game sends the window no numbers above 15.
int player_blood_max(const BLSE_HostAPI* host, int fallback);

// What a feat is made of (vdata/system/feats.txt). The order is that of MenuSnapshot::feats.
constexpr int kNumFeats = 14;
struct FeatRule {
    std::vector<int> attributes, abilities, disciplines; // indexes into the k...Defs
    bool armor = false;
    int max = 10; // the game's when feats.txt names none

    bool has_attribute(int i) const { return std::find(attributes.begin(), attributes.end(), i) != attributes.end(); }
    bool has_ability(int i) const { return std::find(abilities.begin(), abilities.end(), i) != abilities.end(); }
};
ItemCategory classify_item(const std::string& classname, const std::string& item_type);
const char* python_menu_helper_source();

std::array<FeatRule, kNumFeats> default_feat_rules();
class MenuCatalog;
const FeatRule& feat_rule_of(const MenuCatalog* catalog, int feat); // the standard one without a catalog
int feat_sum(const MenuSnapshot& snap, const FeatRule& rule);        // what the points give, without effects
int feat_value(const MenuSnapshot& snap, int feat, const FeatRule& rule); // the game's own number, or that sum when it is not known
// The character's disciplines, also those without a point yet, in the order of kDisciplineDefs.
std::vector<int> character_disciplines(const MenuSnapshot& snap);

// Screen-side static data cache (reads vdata once through BLSE read_file + item_info).
class MenuCatalog {
public:
    void init(const BLSE_HostAPI* host);
    void ensure_loaded();
    void refresh_texts(); // another language: the descriptions of the items already looked up

    const ItemCatalogMeta& item_meta(const char* classname);
    const ItemCatalogMeta& item_meta(const std::string& classname) { return item_meta(classname.c_str()); }
    const std::vector<QuestDef>& quests() const { return quests_; }
    const QuestDef* find_quest(const std::string& title) const;
    std::string localized_map_name(const std::string& map_name) const;
    std::string stat_help_text(const std::string& internal_name) const;
    // What the game says about a clan (vdata/system/clandoc000.txt); empty if it says nothing.
    std::string clan_text(const std::string& clan_name) const;
    // The disciplines a clan starts with (the same file), as indexes into kDisciplineDefs; empty if it says nothing.
    std::vector<int> clan_disciplines(const std::string& clan_name) const;
    int resolve_xp_award(const std::string& raw) const;
    const FeatRule& feat_rule(int feat) const { return feat_rules_[static_cast<size_t>(feat)]; }
    void refresh_prices(const MenuSnapshot& snap); // of what the player carries: a mod may have changed them since
    // Returns a concise single-line Skyrim-style objective for the top-center quest banner
    // (override file -> the language file's -> the journal text made shorter).
    std::string short_quest_objective(const std::string& quest_title, int stage_id,
                                      const std::string& fallback_desc) const;

    // Pure parsers exposed for unit tests and offline previews.
    void parse_traiteffects(const char* text);
    void parse_experience_table(const char* text);
    void parse_quest_file(const char* text, const char* hub_name);
    void parse_quest_objectives(const char* text);
    void parse_map_names(const char* text);
    void parse_stat_help(const char* text);
    void parse_clan_docs(const char* text);
    void parse_feats(const char* text);
    void parse_item_vdata(const char* text, ItemCatalogMeta& meta) const;

    // Allows offline tests / demo to inject parsed metadata cleanly.
    void register_item_meta(const ItemCatalogMeta& meta);

private:
    bool read_game_file(const char* path, std::string& out) const;
    void finalize_effect_summary(ItemCatalogMeta& meta) const;
    void read_live_price(ItemCatalogMeta& meta) const;

    const BLSE_HostAPI* host_ = nullptr;
    bool loaded_ = false;
    std::unordered_map<std::string, TraitModifier> trait_effects_;
    std::unordered_map<std::string, int> xp_table_;
    std::unordered_map<std::string, ItemCatalogMeta> items_;
    std::vector<QuestDef> quests_;
    std::unordered_map<std::string, size_t> quest_index_;
    std::unordered_map<std::string, std::string> map_names_;
    std::unordered_map<std::string, std::string> stat_help_;
    std::unordered_map<std::string, std::string> clan_text_;
    std::unordered_map<std::string, std::vector<int>> clan_disciplines_;
    std::array<FeatRule, kNumFeats> feat_rules_ = default_feat_rules();
    std::unordered_map<std::string, std::string> quest_obj_overrides_;
};

// World-side inventory/character/quest snapshot gatherer & action executor.
class MenuWorld {
public:
    using DeferredSnapshotFn = void (*)(const MenuSnapshot& snap);

    void init(const BLSE_HostAPI* host, int split_role, DeferredSnapshotFn on_deferred_snap = nullptr);
    void on_split_link_changed(bool linked) { linked_ = linked; }

    void set_known_quest_titles(const std::vector<std::string>& titles);
    void handle_level_init(const char* map_name);
    void handle_level_shutdown();
    void handle_new_game();
    void handle_before_load();
    void handle_before_save();
    void handle_game_loaded();
    void handle_chargen_finished(const char* char_name);
    void handle_item_equipped(const char* item_class);
    void handle_quest_changed(const char* quest_title, int state_id);
    void on_world_frame();

    // Executes request on the world process and fills updated snapshot into `out` (heap-safe for large snapshots).
    void handle_request(const MenuRequestMsg& req, MenuSnapshot& out);
    MenuSnapshot handle_request(const MenuRequestMsg& req);
    void send_snapshot(const MenuSnapshot& snap);

    // Save serialization helpers exposed for unit tests.
    std::string serialize_quest_history() const;
    void deserialize_quest_history(const std::string& data);

private:
    void ensure_python_helper();
    void gather_snapshot(MenuSnapshot& out);
    void persist_state();
    void restore_state();

    const BLSE_HostAPI* host_ = nullptr;
    DeferredSnapshotFn on_deferred_snap_ = nullptr;
    int role_ = BLSE_SPLIT_NONE;
    bool linked_ = false;
    bool py_ready_ = false;
    int deferred_snap_frames_ = 0;
    uint32_t deferred_seq_ = 0;
    std::string map_name_;
    std::string char_name_;
    std::string pending_cname_;
    bool cname_dirty_ = false;
    std::string last_worn_armor_;
    std::string pending_equipped_weapon_;
    bool frozen_ = false;
    std::unordered_map<std::string, std::vector<int>> quest_history_;
    std::vector<std::string> quest_titles_;
};

} // namespace giltui

#endif
