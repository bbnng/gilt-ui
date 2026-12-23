#include "creation.h"
#include "lang.h"
#include "creation_art.h"
#include "ui_kit.h"
#include "weapon_icons.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace giltui {

const CreationTraitDef kCreationTraits[] = {
    {"strength", "Strength", 0},       {"dexterity", "Dexterity", 0},       {"stamina", "Stamina", 0},
    {"charisma", "Charisma", 1},       {"manipulation", "Manipulation", 1}, {"appearance", "Appearance", 1},
    {"perception", "Perception", 2},   {"intelligence", "Intelligence", 2}, {"wits", "Wits", 2},
    {"brawl", "Brawl", 3},             {"dodge", "Dodge", 3},               {"intimidation", "Intimidation", 3},
    {"subterfuge", "Subterfuge", 3},   {"firearms", "Firearms", 4},         {"melee", "Melee", 4},
    {"security", "Security", 4},       {"stealth", "Stealth", 4},           {"computer", "Computer", 5},
    {"finance", "Finance", 5},         {"investigation", "Investigation", 5}, {"academics", "Scholarship", 5},
};
const int kCreationTraitCount = static_cast<int>(sizeof(kCreationTraits) / sizeof(kCreationTraits[0]));
const char* const kDisciplineNames[11] = {"animalism", "auspex", "celerity", "dementation", "dominate", "fortitude",
                                          "obfuscate", "potence", "presence", "protean", "thaumaturgy"};
const char* const kDisciplineLabels[11] = {"Animalism", "Auspex", "Celerity", "Dementation", "Dominate", "Fortitude",
                                           "Obfuscate", "Potence", "Presence", "Protean", "Thaumaturgy"};
const char* const kCreationFeatNames[14] = {"Unarmed", "Melee", "Ranged", "Defense", "Soak", "Lockpicking", "Sneaking", "Hacking",
                                            "Inspection", "Research", "Persuasion", "Seduction", "Intimidate", "Haggle"};

namespace {

constexpr int kZ = theme::kZMenuBase + 90;

// Reference layout (1920x1080): the folio (left panel) leaves the model on the right free.
constexpr float kFolioX = 64.0f, kFolioY = 140.0f, kFolioW = 952.0f, kFolioH = 848.0f;
constexpr float kInL = 104.0f, kInR = 976.0f;  // the folio's content edges
constexpr float kFootY = 944.0f;               // the folio's own footer (its buttons' centre)

constexpr uint32_t kBone = 0xE8DCC4FFu;
constexpr uint32_t kMuted = 0xC8BCAAFFu;
constexpr uint32_t kDim = 0x8C8174FFu;
constexpr uint32_t kCaption = 0xD9B46BFFu;
constexpr uint32_t kGilt = 0xC9A35CFFu;
constexpr uint32_t kGiltHi = 0xE2C078FFu;
constexpr uint32_t kHair = 0xC9A35C38u;
constexpr uint32_t kRose = 0xD4706CFFu;
constexpr uint32_t kAlarm = 0xE04A52FFu;
constexpr const char* kStagePath = "materials/giltui/creation/stage_wide.jpg";
constexpr const char* kGlowPath = "materials/giltui/menu_glow.png";

const char* const kStepNames[CreationUI::kStepCount] = {"Clan", "Identity", "Traits", "Appearance", "Begin"};
const char* const kGroupNames[7] = {"Physical", "Social", "Mental", "Talents", "Skills", "Knowledges", "Disciplines"};

struct DisciplineLine { const char* stat; const char* line; };
const DisciplineLine kDisciplineLines[11] = {
    {"animalism", "Call on animal spirits to attack and incapacitate foes."},
    {"auspex", "Enhances mental faculties and reveals auras in darkness."},
    {"celerity", "Preternatural speed that slows the world around you."},
    {"dementation", "Channels madness into the minds of those around you."},
    {"dominate", "Control the minds of weaker kine and some Kindred."},
    {"fortitude", "Preternatural constitution that absorbs incoming damage."},
    {"obfuscate", "Vampiric invisibility for stealth and silent kills."},
    {"potence", "Adds supernatural strength to brawl and melee attacks."},
    {"presence", "Dread aura that reduces enemies' effectiveness in combat."},
    {"protean", "Grants bestial forms, claws, and heightened physical power."},
    {"thaumaturgy", "Blood magic that bends vitae to offensive and defensive ends."},
};

float smooth01(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::string upper(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// A name the game gave (a clan, a history), in the player's language and in capitals.
std::string shout(const std::string& s) { return lang::upper(lang::tr(s)); }

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool starts(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }

struct InMenus {
    UiCanvas& c;
    explicit InMenus(UiCanvas& canvas) : c(canvas) { c.set_force_in_menus(true); c.set_optical_center(true); }
    ~InMenus() { c.set_force_in_menus(false); c.set_optical_center(false); }
    InMenus(const InMenus&) = delete;
    InMenus& operator=(const InMenus&) = delete;
};

float text_h_ref(const UiCanvas& canvas, const MenuFrame& mf, const std::string& s, int size_px, const char* face,
                 float wrap_ref, int flags = 0) {
    if (s.empty()) return 0.0f;
    float w = 0.0f, h = 0.0f;
    if (canvas.measure_text(s.c_str(), size_px, face, 400, flags, w, h, mf.dw(wrap_ref), 1.0f) && h > 0.0f)
        return h * mf.h / mf.fit;
    const float per_line = std::max(1.0f, wrap_ref * mf.fit / (static_cast<float>(size_px) * 0.42f));
    return std::ceil(static_cast<float>(s.size()) / per_line) * static_cast<float>(size_px) / mf.fit;
}

void atlas_sprite(UiCanvas& canvas, const char* id, const chrome::AtlasUv& uv, float x, float y, float w, float h,
                  uint32_t tint, int z) {
    canvas.sprite(id, cc_art::kAtlasPath, x, y, w, h, tint, z, 0.0f, false, uv.u0, uv.v0, uv.u1, uv.v1);
}

// A left-aligned gilt rule: a small diamond, then a line fading out.
void left_rule(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x0, float x1, float y, float a, int z) {
    char id[48];
    std::snprintf(id, sizeof(id), "%s.d", prefix);
    canvas.diamond(id, mf.x(x0 + 4.0f), mf.y(y), mf.dh(4.0f), mul_alpha(kGilt, a), 0, z + 1);
    std::snprintf(id, sizeof(id), "%s.l", prefix);
    canvas.box(id, mf.x(x0 + 12.0f), mf.y(y) - mf.dh(0.5f), mf.dw(x1 - x0 - 12.0f), mf.dh(1.0f), mul_alpha(0xC9A35C90u, a), 0, z,
               0.0f, mul_alpha(0xC9A35C00u, a), BLSE_GRADIENT_HORIZONTAL);
}

std::string title_case_clan(const std::string& clan) {
    std::string s = trim(clan);
    if (s.empty()) return s;
    const std::string l = lower(s);
    if (l == "gladiusdei") return "Gladius Dei";
    for (const char ch : s) if (ch & 0x80) return s; // not English: as the game writes it
    bool word_start = true;
    for (char& ch : s) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isspace(u) || ch == '-' || ch == '_') {
            word_start = true;
        } else if (word_start) {
            ch = static_cast<char>(std::toupper(u));
            word_start = false;
        } else {
            ch = static_cast<char>(std::tolower(u));
        }
    }
    return s;
}

std::string clan_sect_line(const std::string& clan) {
    const std::string name = title_case_clan(clan);
    if (name.empty()) return "";
    const std::string l = lower(lang::english_clan(clan));
    if (l == "gangrel") return name + "  \xC2\xB7  Independent";
    if (l == "gladiusdei" || l == "condotierre" || l == "mercenary") return name + "  \xC2\xB7  Society of Leopold";
    if (l == "brujah" || l == "malkavian" || l == "nosferatu" || l == "toreador" || l == "tremere" || l == "ventrue")
        return name + "  \xC2\xB7  Camarilla";
    return name;
}

// Canonical World of Darkness / VTMB clan nicknames and sect affiliations.
const char* clan_epithet(const std::string& clan) {
    static const char* const e[][2] = {{"brujah", "The Rabble  \xC2\xB7  Camarilla"},
                                       {"gangrel", "The Outlanders  \xC2\xB7  Independent"},
                                       {"malkavian", "The Lunatics  \xC2\xB7  Camarilla"},
                                       {"nosferatu", "The Sewer Rats  \xC2\xB7  Camarilla"},
                                       {"toreador", "The Degenerates  \xC2\xB7  Camarilla"},
                                       {"tremere", "The Warlocks  \xC2\xB7  Camarilla"},
                                       {"ventrue", "The Blue Bloods  \xC2\xB7  Camarilla"},
                                       {"gladiusdei", "Society of Leopold"},
                                       {"condotierre", "Society of Leopold"},
                                       {"mercenary", "Society of Leopold"}};
    const std::string l = lower(lang::english_clan(clan));
    for (const auto& p : e)
        if (l == p[0]) return p[1];
    return "Kindred Clan";
}

const char* clan_key(const std::string& clan) {
    static const char* const keys[] = {"brujah", "gangrel", "malkavian", "nosferatu", "toreador", "tremere", "ventrue",
                                       "gladiusdei", "condotierre", "mercenary"};
    const std::string l = lower(lang::english_clan(clan));
    for (const char* k : keys)
        if (l == k) return k;
    return nullptr;
}

std::string clan_sigil(const std::string& clan) {
    const char* k = clan_key(clan);
    return k ? std::string("materials/giltui/creation/clan_") + k + ".png" : std::string();
}

const char* discipline_stat(const std::string& label) {
    for (int d = 0; d < 11; ++d)
        if (upper(kDisciplineLabels[d]) == upper(trim(label))) return kDisciplineNames[d];
    return nullptr;
}

const char* trait_label(const std::string& stat) {
    for (int i = 0; i < kCreationTraitCount; ++i)
        if (stat == kCreationTraits[i].stat) return kCreationTraits[i].label;
    for (int d = 0; d < 11; ++d)
        if (stat == kDisciplineNames[d]) return kDisciplineLabels[d];
    return "";
}

std::string no_points(const std::string& pool, bool from_the_start) {
    const std::string p = lang::tr(pool);
    return from_the_start ? lang::fill("This clan starts with no %s points.", {p})
                          : lang::fill("No %s points remaining. Refund a point from another %s trait first.", {p, p});
}

// "None", the first entry of the list (which a translated game writes in its own language).
bool no_history(const CreationView& v) {
    const std::string h = trim(v.history);
    return h.empty() || upper(h) == "NONE" || (!lang::game_is_english() && !v.histories.empty() && h == trim(v.histories[0]));
}

} // namespace

std::string CreationUI::base_text_for(const CreationView& v, const std::string& name) const {
    const auto it = base_desc_.find(upper(trim(name)));
    if (it != base_desc_.end()) return it->second;
    return trim(v.base_title).empty() ? trim(v.base_text) : std::string();  // unknown title: the box as it is
}

int creation_pool_from_heading(const std::string& text) {
    if (text.empty()) return -1;
    const size_t open = text.rfind('(');
    if (open == std::string::npos) return 0;
    return std::max(0, std::atoi(text.c_str() + open + 1));
}

std::string creation_clean_answer(const std::string& text) {
    std::string s = trim(text);
    size_t i = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    if (i > 0 && i < s.size() && s[i] == '.') s = trim(s.substr(i + 1));
    for (const char* tag : {"<<< SPOILERS >>>", "<<<SPOILERS>>>"}) {
        size_t at;
        while ((at = s.find(tag)) != std::string::npos) s.erase(at, std::strlen(tag));
    }
    s = trim(s);
    if (!s.empty() && s.back() == '?') s.pop_back();  // the answers continue the question ("Would you like to...")
    return trim(s);
}

int creation_feat_value(const FeatRule& rule, const std::map<std::string, int>& values) {
    int sum = 0;
    auto add = [&](const char* stat) {
        const auto it = values.find(stat);
        if (it != values.end()) sum += std::max(0, it->second);
    };
    for (int i : rule.attributes) add(kAttributeDefs[i].internal_name);
    for (int i : rule.abilities) add(kAbilityDefs[i].internal_name);
    for (int i : rule.disciplines) add(kDisciplineDefs[i].internal_name);
    return sum;
}

bool feat_uses_trait(const FeatRule& rule, const std::string& stat) {
    for (int i : rule.attributes) if (stat == kAttributeDefs[i].internal_name) return true;
    for (int i : rule.abilities) if (stat == kAbilityDefs[i].internal_name) return true;
    for (int i : rule.disciplines) if (stat == kDisciplineDefs[i].internal_name) return true;
    return false;
}

// ---- state

void CreationUI::reset() {
    step_ = kClan;
    appear_ = step_t_ = 0.0f;
    hovered_.clear();
    hot_.clear();
    hits_.clear();
    skip_intro_ = false;
    last_mode_ = CreationView::Mode::None;
    focus_stat_.clear();
    undo_.clear();
    hint_.clear();
    hint_t_ = shake_t_ = 0.0f;
    drop_fill_.clear();
    origin_focus_ = -1;
    esc_open_ = false;
    esc_alpha_ = 0.0f;
    esc_sel_ = 0;
}

void CreationUI::set_step(Step s) {
    if (s == step_) return;
    step_ = s;
    step_t_ = 0.0f;
    hovered_.clear();
}

void CreationUI::name_field_rect(float& x, float& y, float& w, float& h) const {
    x = y = w = h = 0.0f;
    if (last_mode_ != CreationView::Mode::Sheet || step_ != kIdentity || last_view_.acc_open) return;
    x = kInL + 16.0f;
    y = 212.0f;
    w = 508.0f;
    h = 52.0f;
}

float CreationUI::hot(const std::string& id) {
    auto it = hot_.find(id);
    if (it == hot_.end()) it = hot_.emplace(id, 0.0f).first;
    return it->second;
}

std::vector<CreationUI::Step> CreationUI::steps(const CreationView& v) const {
    std::vector<Step> out = {kClan, kIdentity, kTraits};
    if (v.have_acc) out.push_back(kAppearance);
    out.push_back(kBegin);
    return out;
}

int CreationUI::value_of(const CreationView& v, const std::string& stat) const {
    if (!v.values_known) return -1;
    const auto it = v.values.find(stat);
    return it != v.values.end() ? it->second : -1;
}

int CreationUI::base_of(const std::string& stat) const {
    for (int i = 0; i < kCreationTraitCount; ++i)
        if (stat == kCreationTraits[i].stat) return kCreationTraits[i].group < 3 ? 1 : 0;
    return 1;  // a clan discipline starts with a dot
}

int CreationUI::pool_for(const CreationView& v, const std::string& stat) const {
    auto pick = [](int total, int sub) { return (total >= 0 && sub >= 0) ? std::min(total, sub) : (sub >= 0 ? sub : total); };
    for (int i = 0; i < kCreationTraitCount; ++i) {
        if (stat != kCreationTraits[i].stat) continue;
        const int g = kCreationTraits[i].group;
        return g < 3 ? pick(v.pool_attr[0], v.pool_attr[g + 1]) : pick(v.pool_abil[0], v.pool_abil[g - 2]);
    }
    return v.pool_disc;
}

std::string CreationUI::pool_name(const std::string& stat) const {
    for (int i = 0; i < kCreationTraitCount; ++i)
        if (stat == kCreationTraits[i].stat) return kGroupNames[kCreationTraits[i].group];
    return "Discipline";
}

std::vector<std::string> CreationUI::missing(const CreationView& v) const {
    std::vector<std::string> out;
    auto pts = [](int n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? " point to spend" : " points to spend"); };
    int attr = v.pool_attr[0];
    int attr_sub = 0;
    for (int i = 1; i <= 3; ++i) if (v.pool_attr[i] > 0) attr_sub += v.pool_attr[i];
    if (attr_sub > attr) attr = attr_sub;
    int abil = v.pool_abil[0];
    int abil_sub = 0;
    for (int i = 1; i <= 3; ++i) if (v.pool_abil[i] > 0) abil_sub += v.pool_abil[i];
    if (abil_sub > abil) abil = abil_sub;
    if (attr > 0) out.push_back(pts(attr, "Attribute"));
    if (abil > 0) out.push_back(pts(abil, "Ability"));
    if (v.pool_disc > 0) out.push_back(pts(v.pool_disc, "Discipline"));
    if (out.empty() && v.can_accept == 0 && !trim(v.name).empty() && upper(trim(v.name)) != "UNNAMED") {
        out.push_back("Spend remaining character points");
    }
    return out;
}

std::vector<std::vector<std::string>> CreationUI::trait_columns(const CreationView& v) const {
    std::vector<std::vector<std::string>> cols(3);
    for (int i = 0; i < kCreationTraitCount; ++i) {
        const int g = kCreationTraits[i].group;
        cols[static_cast<size_t>(g % 3)].push_back(kCreationTraits[i].stat);
    }
    // Attributes first (groups 0..2), then abilities (3..5): the loop above already keeps that order.
    for (size_t i = 0; i < v.disciplines.size() && i < 3; ++i)
        if (const char* d = discipline_stat(v.disciplines[i])) cols[i].push_back(d);
    return cols;
}

CreationAction CreationUI::trait_step(const std::string& stat, int dir) {
    const CreationView& v = last_view_;
    const int cur = value_of(v, stat);
    if (cur < 0) return {};
    focus_stat_ = stat;
    if (dir > 0) {
        if (cur >= 5) {
            hint_ = lang::fill("%s is at maximum (5).", {lang::tr(trait_label(stat))});
            hint_t_ = 2.0f;
            return {CreationAction::Kind::Denied, stat, 0};
        }
        if (pool_for(v, stat) == 0) {
            hint_ = no_points(pool_name(stat), pool_spent(v, stat) == 0);
            hint_t_ = 2.4f;
            shake_pool_ = pool_name(stat);
            shake_t_ = 0.3f;
            return {CreationAction::Kind::Denied, stat, 0};
        }
        undo_.push_back({stat, cur});
        return {CreationAction::Kind::Dot, stat, cur + 1};
    }
    if (cur <= base_of(stat)) {
        hint_ = lang::fill("%s cannot go lower.", {lang::tr(trait_label(stat))});
        hint_t_ = 2.0f;
        return {CreationAction::Kind::Denied, stat, 0};
    }
    undo_.push_back({stat, cur});
    return {CreationAction::Kind::Dot, stat, cur};  // the current value itself takes one point back
}

// ---- drawing

bool CreationUI::draw(UiCanvas& canvas, const CreationView& v, float dt) {
    if (v.mode != last_mode_) {
        if (last_mode_ == CreationView::Mode::None || v.mode == CreationView::Mode::None) step_ = kClan;
        last_mode_ = v.mode;
        appear_ = 0.0f;
        step_t_ = 0.0f;
        hovered_.clear();
    }
    if (v.mode == CreationView::Mode::Wizard && last_view_.mode == CreationView::Mode::Wizard && v.question != last_view_.question) {
        hovered_.clear();  // a new question: nothing is pointed at yet, and its rows fade in again
        step_t_ = 0.0f;
    }
    last_view_ = v;
    if (v.mode != CreationView::Mode::Sheet || step_ != kIdentity || v.acc_open) name_seeded_ = false;  // its input goes with the step
    if (v.mode == CreationView::Mode::None) return false;
    // The game's description of a trait, kept once its title shows that trait (the text can lag a poll).
    if (!v.info_stat.empty() && !trim(v.trait_text).empty()) {
        const std::string title = upper(trim(v.trait_title));
        const std::string own = lang::game_stat(v.info_stat); // what a translated game calls it
        if (!title.empty() && ((!own.empty() && title.find(upper(own)) != std::string::npos) || title.find(upper(v.info_stat)) != std::string::npos || title.find(upper(trait_label(v.info_stat))) != std::string::npos))
            trait_desc_[v.info_stat] = trim(v.trait_text);
    }
    // The Base page's one description box shows the clan or the history changed last: each is kept by
    // its title so the Clan and Identity steps always show their own.
    if (!trim(v.base_title).empty() && !trim(v.base_text).empty()) base_desc_[upper(trim(v.base_title))] = trim(v.base_text);
    if (v.mode == CreationView::Mode::Wizard && origin_focus_ >= 0 && v.question_number <= 0 && hovered_.empty())
        hovered_ = "cc.a" + std::to_string(origin_focus_);
    if (step_ == kAppearance && !v.have_acc) step_ = kBegin;
    appear_ = std::min(1.0f, appear_ + dt / 0.35f);
    step_t_ = std::min(step_t_ + dt, 8.0f);
    clock_ += dt;
    hint_t_ = std::max(0.0f, hint_t_ - dt);
    shake_t_ = std::max(0.0f, shake_t_ - dt);
    if (v.acc_open) esc_open_ = false;
    esc_alpha_ = exp_lerp(esc_alpha_, esc_open_ ? 1.0f : 0.0f, 18.0f, dt);
    if (esc_alpha_ < 0.005f) esc_alpha_ = 0.0f;
    for (auto& h : hot_) h.second = exp_lerp(h.second, h.first == hovered_ ? 1.0f : 0.0f, 14.0f, dt);
    hits_.clear();
    InMenus scope(canvas);
    const float a = smooth01(appear_);
    if (v.mode == CreationView::Mode::Wizard) {
        draw_wizard(canvas, v, a);
        if (esc_alpha_ > 0.01f) draw_esc_menu(canvas, a * esc_alpha_);
        return true;
    }
    {
        // The game's window frame draws a 1px grey border around the screen: covered.
        const UiViewport& vp = canvas.viewport();
        const float px = vp.width > 0 ? 2.0f / static_cast<float>(vp.width) : 0.002f;
        const float py = vp.height > 0 ? 2.0f / static_cast<float>(vp.height) : 0.002f;
        canvas.box("cc.edge.t", 0.0f, 0.0f, 1.0f, py, 0x060405FFu, 0, kZ - 9);
        canvas.box("cc.edge.b", 0.0f, 1.0f - py, 1.0f, py, 0x060405FFu, 0, kZ - 9);
        canvas.box("cc.edge.l", 0.0f, 0.0f, px, 1.0f, 0x060405FFu, 0, kZ - 9);
        canvas.box("cc.edge.r", 1.0f - px, 0.0f, px, 1.0f, 0x060405FFu, 0, kZ - 9);
    }
    draw_header(canvas, v, a);
    if (v.acc_open) return true;  // Advanced Character Creation's studio fills the screen below the header
    const MenuFrame mf(canvas.viewport());
    draw_panel_frame(canvas, mf, "cc.fo", mf.x(kFolioX), mf.y(kFolioY), mf.dw(kFolioW), mf.dh(kFolioH), a, kZ, 64.0f);
    const float sa = a * smooth01(step_t_ / 0.2f);
    switch (step_) {
        case kClan: draw_clan(canvas, v, sa); break;
        case kIdentity: draw_identity(canvas, v, sa); break;
        case kTraits: draw_traits(canvas, v, sa); break;
        case kAppearance: draw_appearance(canvas, v, sa); break;
        default: draw_begin(canvas, v, sa); break;
    }
    draw_folio_footer(canvas, v, a);
    draw_bottom_bar(canvas, v, a);
    if (esc_alpha_ > 0.01f) draw_esc_menu(canvas, a * esc_alpha_);
    return true;
}

void CreationUI::draw_esc_menu(UiCanvas& canvas, float a) {
    const MenuFrame mf(canvas.viewport());
    const int Z = kZ + 40;
    // Full-screen dark scrim that absorbs clicks behind the modal
    canvas.box("cc.esc.bg", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x050304CCu, a), 0, Z);
    canvas.clickable("cc.esc.bg", true);
    add_hit("cc.esc.bg", {CreationAction::Kind::None, "esc_close", 0});

    const float pw = 420.0f, ph = 386.0f;
    const float px = 960.0f - pw * 0.5f;
    const float py = 540.0f - ph * 0.5f;
    draw_panel_frame(canvas, mf, "cc.esc.p", mf.x(px), mf.y(py), mf.dw(pw), mf.dh(ph), a, Z + 2, 48.0f);

    canvas.text("cc.esc.k", "CHARACTER CREATION", mf.x(960.0f), mf.y(py + 46.0f),
                mul_alpha(kCaption, a), mf.font(12.5f), caps_face_, 700, 0, 1, 1, Z + 6);
    canvas.text("cc.esc.t", "MENU", mf.x(960.0f), mf.y(py + 78.0f),
                mul_alpha(kBone, a), mf.font(26.0f), caps_face_, 700, 0, 1, 1, Z + 6);
    canvas.needle_rule("cc.esc.r", mf.x(960.0f), mf.y(py + 108.0f), mf.dw(90.0f), mf.dw(156.0f), a, theme::kGilt, Z + 6);

    struct EscItem { const char* id; const char* label; CreationAction::Kind kind; bool danger; };
    static const EscItem kItems[4] = {
        {"cc.esc.cont", "CONTINUE",          CreationAction::Kind::None,     false},
        {"cc.esc.mcm",  "MOD CONFIGURATION", CreationAction::Kind::OpenMcm,  false},
        {"cc.esc.menu", "MAIN MENU",         CreationAction::Kind::MainMenu, false},
        {"cc.esc.quit", "QUIT TO DESKTOP",   CreationAction::Kind::Quit,     true},
    };

    const float bx = px + 44.0f, bw = pw - 88.0f, bh = 46.0f, step = 54.0f;
    float y = py + 132.0f;
    char sid[48];
    for (int i = 0; i < 4; ++i) {
        const auto& it = kItems[i];
        add_hit(it.id, {it.kind, i == 0 ? "esc_close" : "", i});
        const bool sel = (esc_sel_ == i);
        const float h = std::max(hot(it.id), sel ? 0.85f : 0.0f);
        const uint32_t bg0 = it.danger
            ? lerp_color(0x140A0CE0u, 0x3E161AE8u, h)
            : lerp_color(0x140D0FE0u, 0x3A1C1EE8u, h);
        const uint32_t bd = it.danger
            ? lerp_color(0x8A1C2455u, 0xE04A52CCu, h)
            : lerp_color(0xC9A35C38u, kGiltHi, h);
        canvas.box(it.id, mf.x(bx), mf.y(y), mf.dw(bw), mf.dh(bh), mul_alpha(bg0, a), mul_alpha(bd, a), Z + 6, mf.dh(3.0f));
        canvas.clickable(it.id, true);

        const uint32_t tc = it.danger
            ? lerp_color(kRose, 0xFFB8B4FFu, h)
            : lerp_color(kBone, 0xFFF4DEFFu, h);
        if (sel || h > 0.35f) {
            std::snprintf(sid, sizeof(sid), "%s.d", it.id);
            canvas.diamond(sid, mf.x(bx + 18.0f), mf.y(y + bh * 0.5f), mf.dh(4.0f),
                           mul_alpha(it.danger ? kAlarm : kGiltHi, a * h), 0, Z + 7);
        }
        std::snprintf(sid, sizeof(sid), "%s.t", it.id);
        canvas.text(sid, it.label, mf.x(960.0f), mf.y(y + bh * 0.5f),
                    mul_alpha(tc, a), mf.font(14.5f), caps_face_, 700, 0, 1, 1, Z + 8);
        y += step;
    }

    canvas.text("cc.esc.ht", "Press Esc to resume", mf.x(960.0f), mf.y(py + ph - 24.0f),
                mul_alpha(kDim, a), mf.font(15.5f), text_face_, 400, BLSE_FONT_ITALIC, 1, 1, Z + 6);
}

void CreationUI::draw_button(UiCanvas& canvas, const char* id, const char* label, float x, float cy, float w, float h,
                             bool primary, bool enabled, float a) {
    const MenuFrame mf(canvas.viewport());
    const float hv = enabled ? hot(id) : 0.0f;
    const float ba = a * (enabled ? 1.0f : 0.42f);
    char sub[64];
    std::snprintf(sub, sizeof(sub), "%s.b", id);
    draw_chrome(canvas, sub, primary ? chrome::k_btn_primary : chrome::k_btn_normal, mf.x(x), mf.y(cy - h * 0.5f), mf.dw(w), mf.dh(h),
                mul_alpha(0xFFFFFFFFu, ba * (1.0f - hv)), kZ + 6);
    std::snprintf(sub, sizeof(sub), "%s.h", id);
    if (hv > 0.01f)
        draw_chrome(canvas, sub, chrome::k_btn_hover, mf.x(x), mf.y(cy - h * 0.5f), mf.dw(w), mf.dh(h), mul_alpha(0xFFFFFFFFu, ba * hv), kZ + 7);
    canvas.box(id, mf.x(x), mf.y(cy - h * 0.5f), mf.dw(w), mf.dh(h), 0x00000000u, 0, kZ + 8);
    canvas.clickable(id, enabled);
    std::snprintf(sub, sizeof(sub), "%s.t", id);
    canvas.text(sub, label, mf.x(x + w * 0.5f), mf.y(cy), mul_alpha(lerp_color(kBone, 0xFFF4DEFFu, hv), ba),
                fit_px(canvas, mf, label, 13.5f, caps_face_, 700, w - 24.0f), caps_face_, 700, 0, 1, 1, kZ + 9);
}

// ---- the questionnaire

void CreationUI::draw_wizard(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    canvas.sprite("cc.stage", kStagePath, 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0xFFFFFFFFu, a), kZ - 8);
    draw_chrome(canvas, "cc.vig", chrome::k_vignette, 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0xFFFFFFFFu, a), kZ - 7);
    if (v.question_number <= 0) draw_origin(canvas, v, a);
    else draw_question(canvas, v, a);
    draw_bottom_bar(canvas, v, a);
}

void CreationUI::draw_origin(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    canvas.text("cc.o.k", "CHARACTER CREATION", mf.x(960.0f), mf.y(192.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 1, 1, kZ + 4);
    canvas.text("cc.o.t", "How would you like to create your character?", mf.x(960.0f), mf.y(246.0f), mul_alpha(kBone, a), mf.font(36.0f), caps_face_, 700, 0,
                1, 1, kZ + 4);
    canvas.needle_rule("cc.o.r", mf.x(960.0f), mf.y(292.0f), mf.dw(120.0f), mf.dw(220.0f), a, theme::kGilt, kZ + 4);

    static const char* const titles[3] = {"Questionnaire", "Character Sheet", "Society of Leopold"};
    static const char* const kicks[3] = {"GUIDED SETUP", "CUSTOM BUILD", "HUNTER CAMPAIGN"};
    static const char* const ctas[3] = {"START QUESTIONNAIRE", "OPEN CHARACTER SHEET", "SELECT HUNTER CAMPAIGN"};
    static const char* const medals[3] = {"materials/giltui/creation/origin_interview.png", "materials/giltui/creation/origin_sheet.png",
                                          "materials/giltui/creation/clan_gladiusdei.png"};
    const int n = std::min(3, static_cast<int>(v.answers.size()));
    const float cw = 500.0f, ch = 448.0f, gap = 36.0f;
    const float x0 = 960.0f - (cw * static_cast<float>(n) + gap * static_cast<float>(n - 1)) * 0.5f;
    char id[40];
    for (int i = 0; i < n; ++i) {
        std::snprintf(id, sizeof(id), "cc.a%d", i);
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Answer, "", i + 1});
        const float h = hot(hid);
        const float ca = a * smooth01((step_t_ - 0.07f * static_cast<float>(i)) / 0.3f);
        const float x = x0 + (cw + gap) * static_cast<float>(i), y = 350.0f - 6.0f * h;
        std::snprintf(id, sizeof(id), "cc.a%d.f", i);
        draw_panel_frame(canvas, mf, id, mf.x(x), mf.y(y), mf.dw(cw), mf.dh(ch), ca, kZ, 56.0f);
        // Crimson light from the card's top edge, washing down.
        std::snprintf(id, sizeof(id), "cc.a%d.gl", i);
        draw_chrome(canvas, id, chrome::k_tab_glow, mf.x(x + 60.0f), mf.y(y + 1.0f), mf.dw(cw - 120.0f), mf.dh(36.0f), mul_alpha(0xFFFFFFFFu, ca * h),
                    kZ + 2, false, true);
        canvas.box(hid.c_str(), mf.x(x), mf.y(y), mf.dw(cw), mf.dh(ch), 0x00000000u, 0, kZ + 9);
        canvas.clickable(hid.c_str(), true);
        // Medallions: Questionnaire uses Inventory's Papers icon; Sheet uses Ankh; Hunter uses Chi-Rho.
        std::snprintf(id, sizeof(id), "cc.a%d.m", i);
        const float msz = (i == 1) ? 64.0f : 48.0f;
        const float moff = (64.0f - msz) * 0.5f;
        if (i == 0) {
            draw_chrome(canvas, id, chrome::k_cat_papers, mf.x(x + 40.0f + moff), mf.y(y + 40.0f + moff),
                        mf.dw(msz), mf.dh(msz), mul_alpha(0xFFFFFFFFu, ca * (0.85f + 0.15f * h)), kZ + 4);
        } else {
            canvas.sprite(id, medals[i], mf.x(x + 40.0f + moff), mf.y(y + 40.0f + moff), mf.dw(msz), mf.dh(msz),
                          mul_alpha(lerp_color(kGilt, kGiltHi, h), ca), kZ + 4);
        }
        std::snprintf(id, sizeof(id), "cc.a%d.kc", i);
        const char key[2] = {static_cast<char>('1' + i), 0};
        draw_keycap(canvas, mf, id, key, mf.x(x + cw - 56.0f), mf.y(y + 72.0f), 30.0f, ca * (0.78f + 0.22f * h), kZ + 5, caps_face_);
        std::snprintf(id, sizeof(id), "cc.a%d.k", i);
        canvas.text(id, kicks[i], mf.x(x + 40.0f), mf.y(y + 140.0f), mul_alpha(i == 2 ? kAlarm : kCaption, ca), mf.font(12.0f), caps_face_, 700,
                    0, 0, 1, kZ + 5);
        std::snprintf(id, sizeof(id), "cc.a%d.t", i);
        canvas.text(id, titles[i], mf.x(x + 40.0f), mf.y(y + 176.0f), mul_alpha(lerp_color(kBone, 0xFFF4DEFFu, h), ca), mf.font(24.0f),
                    caps_face_, 700, 0, 0, 1, kZ + 5);
        std::snprintf(id, sizeof(id), "cc.a%d.r", i);
        left_rule(canvas, mf, id, x + 40.0f, x + 40.0f + 120.0f + 140.0f * h, y + 206.0f, ca, kZ + 5);
        std::snprintf(id, sizeof(id), "cc.a%d.b", i);
        std::string body = creation_clean_answer(v.answers[static_cast<size_t>(i)]);
        if (!body.empty() && body.back() != '.' && body.back() != '!' && body.back() != '?') body += '.';
        canvas.text(id, body.c_str(), mf.x(x + 40.0f), mf.y(y + 234.0f), mul_alpha(kMuted, ca * (i == 2 ? h : 1.0f)), mf.font(20.0f), text_face_,
                    400, 0, 0, 0, kZ + 5, mf.dw(cw - 80.0f), 1.12f);
        // The card's foot: what choosing it does.
        std::snprintf(id, sizeof(id), "cc.a%d.cta", i);
        const uint32_t ccol = mul_alpha(lerp_color(kDim, kGiltHi, h), ca);
        canvas.text(id, ctas[i], mf.x(x + 40.0f), mf.y(y + ch - 34.0f), ccol, mf.font(12.0f), caps_face_, 700, 0, 0, 1, kZ + 5);
        std::snprintf(id, sizeof(id), "cc.a%d.ar", i);  // the caps face has no arrow
        canvas.text(id, "\xE2\x86\x92", mf.x(x + 48.0f + 4.0f * h + text_w_ref(canvas, mf, ctas[i], mf.font(12.0f), caps_face_, 700)),
                    mf.y(y + ch - 35.0f), ccol, mf.font(17.0f), text_face_, 400, 0, 0, 1, kZ + 5);
        if (i == 2) {
            // The Society's story spoils the game: veiled until pointed at.
            const float veil = ca * (1.0f - h);
            std::snprintf(id, sizeof(id), "cc.a%d.v", i);
            canvas.box(id, mf.x(x + 28.0f), mf.y(y + 222.0f), mf.dw(cw - 56.0f), mf.dh(ch - 296.0f), mul_alpha(0x0B0708F2u, veil),
                       mul_alpha(0x8A1C2470u, veil), kZ + 7, mf.dh(3.0f));
            std::snprintf(id, sizeof(id), "cc.a%d.vt", i);
            canvas.text(id, "SPOILERS", mf.x(x + cw * 0.5f), mf.y(y + 278.0f), mul_alpha(kAlarm, veil), mf.font(14.0f), caps_face_, 700, 0, 1, 1,
                        kZ + 8);
            std::snprintf(id, sizeof(id), "cc.a%d.vs", i);
            canvas.text(id, "Hover here, or press D, to reveal. Recommended after finishing the game.", mf.x(x + cw * 0.5f), mf.y(y + 312.0f),
                        mul_alpha(kDim, veil), mf.font(17.0f), text_face_, 400, BLSE_FONT_ITALIC, 1, 1, kZ + 8, mf.dw(cw - 96.0f), 1.1f);
        }
    }
}

void CreationUI::draw_question(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    // Sized to its content, centred above the bottom bar: an editorial line length.
    const float pw = 1120.0f, px = 960.0f - pw * 0.5f;
    const int qp = mf.font(28.0f), ap = mf.font(21.0f);
    const std::string q = trim(v.question);
    const float qh = text_h_ref(canvas, mf, q, qp, text_face_, pw - 112.0f, BLSE_FONT_ITALIC) * 1.1f;
    std::vector<std::string> bodies;
    std::vector<float> rhs;
    float rows = 0.0f;
    for (size_t i = 0; i < v.answers.size() && i < 9; ++i) {
        bodies.push_back(creation_clean_answer(v.answers[i]));
        const float th = std::max(30.0f, text_h_ref(canvas, mf, bodies.back(), ap, text_face_, pw - 220.0f) * 1.08f);
        rhs.push_back(std::max(58.0f, th + 26.0f));
        rows += rhs.back() + 6.0f;
    }
    const float ph = std::clamp(120.0f + qh + 26.0f + 40.0f + rows + 44.0f, 340.0f, 860.0f);
    const float py = std::max(40.0f, (1012.0f - ph) * 0.5f);
    draw_panel_frame(canvas, mf, "cc.q", mf.x(px), mf.y(py), mf.dw(pw), mf.dh(ph), a, kZ, 64.0f);
    canvas.text("cc.q.k", v.confirm ? "CHARACTER CREATION  \xC2\xB7  CONFIRM" : "CHARACTER CREATION  \xC2\xB7  QUESTIONNAIRE", mf.x(px + 56.0f),
                mf.y(py + 52.0f), mul_alpha(v.confirm ? kAlarm : kCaption, a), mf.font(12.5f), caps_face_, 700, 0, 0, 1, kZ + 4);
    // The rosary: a gem per question answered, the current one red, named on its left.
    char id[40];
    const int n = v.confirm ? 0 : std::clamp(v.question_number, 1, 16);  // a yes/no pop-up is no question
    float leftmost = px + pw - 56.0f;
    for (int i = 0; i < n; ++i) {
        std::snprintf(id, sizeof(id), "cc.q.g%d", i);
        const float gx = px + pw - 56.0f - 22.0f * static_cast<float>(n - 1 - i);
        leftmost = std::min(leftmost, gx);
        draw_chrome(canvas, id, i + 1 == n ? chrome::k_gem_equipped : chrome::k_gem_complete, mf.x(gx - 8.0f), mf.y(py + 44.0f), mf.dw(16.0f),
                    mf.dh(16.0f), mul_alpha(0xFFFFFFFFu, a), kZ + 4);
    }
    char qn[24];
    std::snprintf(qn, sizeof(qn), "QUESTION %d", n);
    if (n > 0) canvas.text("cc.q.n", qn, mf.x(leftmost - 24.0f), mf.y(py + 52.0f), mul_alpha(kDim, a), mf.font(12.0f), caps_face_, 700, 0, 2, 1, kZ + 4);
    canvas.box("cc.q.hr", mf.x(px + 56.0f), mf.y(py + 80.0f), mf.dw(pw - 112.0f), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    canvas.text("cc.q.t", q.c_str(), mf.x(px + 56.0f), mf.y(py + 120.0f), mul_alpha(kBone, a), qp, text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 4,
                mf.dw(pw - 112.0f), 1.1f);
    float y = py + 120.0f + qh + 26.0f;
    left_rule(canvas, mf, "cc.q.r", px + 56.0f, px + 380.0f, y, a, kZ + 4);
    y += 36.0f;
    for (size_t i = 0; i < bodies.size(); ++i) {
        std::snprintf(id, sizeof(id), "cc.a%d", static_cast<int>(i));
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Answer, "", static_cast<int>(i) + 1});
        const float h = hot(hid);
        const float rh = rhs[i];
        const float ra = a * smooth01((step_t_ - 0.05f * static_cast<float>(i)) / 0.25f);
        // At rest: a faint row on a gilt rail; pointed at: the crimson warmth of a chosen clan.
        canvas.box(hid.c_str(), mf.x(px + 40.0f), mf.y(y), mf.dw(pw - 80.0f), mf.dh(rh), mul_alpha(lerp_color(0x160E1080u, 0x3A1C1EC8u, h), ra), 0,
                   kZ + 3, 0.0f, mul_alpha(lerp_color(0x160E1010u, 0x3A1C1E00u, h), ra), BLSE_GRADIENT_HORIZONTAL);
        canvas.clickable(hid.c_str(), true);
        std::snprintf(id, sizeof(id), "cc.a%d.bar", static_cast<int>(i));
        canvas.box(id, mf.x(px + 40.0f), mf.y(y), mf.dw(1.0f + h), mf.dh(rh), mul_alpha(lerp_color(0xC9A35C30u, kGiltHi, h), ra), 0, kZ + 4);
        std::snprintf(id, sizeof(id), "cc.a%d.sep", static_cast<int>(i));
        canvas.box(id, mf.x(px + 40.0f), mf.y(y + rh), mf.dw(pw - 80.0f), mf.dh(1.0f), mul_alpha(0xC9A35C18u, ra), 0, kZ + 3);
        std::snprintf(id, sizeof(id), "cc.a%d.kc", static_cast<int>(i));
        const char key[2] = {static_cast<char>('1' + i), 0};
        draw_keycap(canvas, mf, id, key, mf.x(px + 84.0f), mf.y(y + rh * 0.5f), 30.0f, ra * (0.8f + 0.2f * h), kZ + 5, caps_face_);
        std::snprintf(id, sizeof(id), "cc.a%d.t", static_cast<int>(i));
        canvas.text(id, bodies[i].c_str(), mf.x(px + 124.0f + 6.0f * h), mf.y(y + rh * 0.5f), mul_alpha(lerp_color(kMuted, 0xFFF4DEFFu, h), ra), ap,
                    text_face_, 400, 0, 0, 1, kZ + 5, mf.dw(pw - 220.0f), 1.08f);
        y += rh + 6.0f;
    }
}

// ---- the sheet: header, folio footer, bottom bar

void CreationUI::draw_header(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    canvas.soft_shadow("cc.hd.sh", mf.x(64.0f), mf.y(20.0f), mf.dw(1792.0f), mf.dh(90.0f), mf.dh(20.0f), 0.45f, a, kZ - 6);
    canvas.box("cc.hd", mf.x(64.0f), mf.y(20.0f), mf.dw(1792.0f), mf.dh(90.0f), mul_alpha(0x120C0EE8u, a), mul_alpha(0xC9A35C2Eu, a), kZ - 2,
               0.0f, mul_alpha(0x080506F0u, a), BLSE_GRADIENT_VERTICAL);
    // No boss: the current step's gem is the rail's one jewel.
    draw_flat_rail(canvas, mf, "cc.hr", mf.x(72.0f), mf.x(1848.0f), mf.y(110.0f), 10.0f, false, a, kZ + 1);

    canvas.text("cc.hd.k", "CHARACTER CREATION", mf.x(100.0f), mf.y(50.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    std::string who = trim(v.name);
    if (who.empty()) who = "Unnamed";
    const std::string clan_disp = title_case_clan(v.clan);
    if (!clan_disp.empty()) who += "  \xC2\xB7  " + clan_disp;
    canvas.text("cc.hd.s", who.c_str(), mf.x(100.0f), mf.y(80.0f), mul_alpha(kMuted, a), mf.font(17.0f), text_face_, 400, BLSE_FONT_ITALIC, 0, 1,
                kZ + 4);

    const std::vector<Step> st = steps(v);
    const float spacing = 210.0f;
    const float first = 960.0f - spacing * static_cast<float>(st.size() - 1) * 0.5f;
    const float cy = 66.0f;
    const float ha = a * (v.acc_open ? 0.55f : 1.0f);  // the studio has the keyboard: the steps step back
    char id[40];
    int cur_index = 0;
    for (size_t i = 0; i < st.size(); ++i) {
        const Step s = st[i];
        if (s == step_) cur_index = static_cast<int>(i);
        const float cx = first + spacing * static_cast<float>(i);
        std::snprintf(id, sizeof(id), "cc.st%d", static_cast<int>(s));
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Step, "", static_cast<int>(s)});
        const float h = hot(hid);
        const bool cur = s == step_;
        canvas.box(id, mf.x(cx - 92.0f), mf.y(cy - 24.0f), mf.dw(184.0f), mf.dh(48.0f), 0x00000000u, 0, kZ + 8);
        canvas.clickable(id, true);
        const std::string label = lang::tracked(kStepNames[s]);  // tracked caps, as the menus' tabs
        const int label_px = fit_px(canvas, mf, label.c_str(), 15.5f, caps_face_, 700, 180.0f);
        const uint32_t col = cur ? kBone : lerp_color(mul_alpha(kMuted, 0.78f), kCaption, h);
        std::snprintf(id, sizeof(id), "cc.st%d.t", static_cast<int>(s));
        canvas.text(id, label.c_str(), mf.x(cx), mf.y(cy), mul_alpha(col, cur ? a : ha), label_px, caps_face_, 700, 0, 1, 1, kZ + 10);
        if (cur) {
            // Seated on the rail, as in the menus.
            draw_chrome(canvas, "cc.st.gl", chrome::k_tab_glow, mf.x(cx - 110.0f), mf.y(78.0f), mf.dw(220.0f), mf.dh(32.0f),
                        mul_alpha(0xFFFFFFFFu, a), kZ + 2);
            draw_chrome(canvas, "cc.st.gem", chrome::k_gem_equipped, mf.x(cx - 8.0f), mf.y(102.0f), mf.dw(16.0f), mf.dh(16.0f),
                        mul_alpha(0xFFFFFFFFu, a), kZ + 6);
        }
        // Something still to do on that step: a small red gem before its name.
        const std::string nm_trim = trim(v.name);
        const bool unnamed = nm_trim.empty() || upper(nm_trim) == "UNNAMED";
        const bool owe = (s == kIdentity && unnamed) || (s == kTraits && !missing(v).empty());
        if (owe) {
            const float tw = text_w_ref(canvas, mf, label.c_str(), label_px, caps_face_, 700);
            std::snprintf(id, sizeof(id), "cc.st%d.o", static_cast<int>(s));
            draw_chrome(canvas, id, chrome::k_gem_equipped, mf.x(cx - tw * 0.5f - 26.0f), mf.y(cy - 5.0f), mf.dw(10.0f), mf.dh(10.0f),
                        mul_alpha(0xFFFFFFFFu, cur ? a : ha), kZ + 10);
        }
    }
    const float lx = first - 138.0f, rx = first + spacing * static_cast<float>(st.size() - 1) + 138.0f;
    add_hit("cc.kq.kc", {CreationAction::Kind::Step, "", static_cast<int>(st[static_cast<size_t>(std::max(0, cur_index - 1))])});
    add_hit("cc.ke.kc", {CreationAction::Kind::Step, "", static_cast<int>(st[static_cast<size_t>(std::min<int>(cur_index + 1, static_cast<int>(st.size()) - 1))])});
    draw_keycap(canvas, mf, "cc.kq", "Q", mf.x(lx), mf.y(cy), 28.0f, ha * (cur_index > 0 ? 1.0f : 0.4f), kZ + 10, caps_face_, true);
    draw_keycap(canvas, mf, "cc.ke", "E", mf.x(rx), mf.y(cy), 28.0f, ha * (cur_index + 1 < static_cast<int>(st.size()) ? 1.0f : 0.4f), kZ + 10,
                caps_face_, true);

    if (v.acc_open) {
        // Closes the studio (as its own Esc does) and comes back to GiltUI's Appearance page.
        const char* label = "Back to Character Creation";
        const float w = 40.0f + 9.0f + text_w_ref(canvas, mf, label, mf.font(18.0f), text_face_, 400);
        add_hit("cc.hd.esc", {CreationAction::Kind::Appearance, "close", 0});
        draw_key_prompt(canvas, mf, "cc.hd.esc", "cc.hd.esc", "Esc", label, 1820.0f - w, mf.y(cy), a, true, hot("cc.hd.esc") > 0.5f, text_face_,
                        kZ + 10);
    }
}

void CreationUI::draw_folio_footer(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    canvas.box("cc.ff.hr", mf.x(kInL - 8.0f), mf.y(904.0f), mf.dw(kInR - kInL + 16.0f), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    const std::vector<Step> st = steps(v);
    size_t idx = 0;
    while (idx < st.size() && st[idx] != step_) ++idx;
    // Primary: on to the next step, or into the night.
    if (step_ == kBegin) {
        const bool named = !trim(v.name).empty() && upper(trim(v.name)) != "UNNAMED";
        const bool ready = missing(v).empty() && named && (v.can_accept != 0);
        add_hit("cc.next", {CreationAction::Kind::Accept, "", 0});
        if (ready) {
            const float pulse = 0.55f + 0.45f * std::sin(clock_ * 2.4f);
            canvas.sprite("cc.next.gl", kGlowPath, mf.x(kInR - 360.0f), mf.y(kFootY - 56.0f), mf.dw(400.0f), mf.dh(112.0f),
                          mul_alpha(0xD8343E98u, a * pulse), kZ + 4);
        }
        const char* no = !named ? "NAME REQUIRED" : "SPEND ALL POINTS";
        if (ready) {
            const float pulse2 = 0.5f + 0.5f * std::sin(clock_ * 2.4f);
            canvas.box("cc.next.fr", mf.x(kInR - 8.0f - 300.0f - 4.0f), mf.y(kFootY - 23.0f - 4.0f), mf.dw(308.0f), mf.dh(54.0f), 0x00000000u,
                       mul_alpha(0xE2C07870u, a * (0.4f + 0.6f * pulse2)), kZ + 5, mf.dh(3.0f));
        }
        draw_button(canvas, "cc.next", ready ? "ACCEPT" : no, kInR - 8.0f - 300.0f, kFootY, 300.0f, 46.0f, true, ready, a);
        if (!ready) hits_.erase("cc.next");
    } else if (idx + 1 < st.size()) {
        const Step next = st[idx + 1];
        add_hit("cc.next", {CreationAction::Kind::Step, "", static_cast<int>(next)});
        const std::string label = "NEXT  \xC2\xB7  " + upper(kStepNames[next]);
        draw_button(canvas, "cc.next", label.c_str(), kInR - 8.0f - 280.0f, kFootY, 280.0f, 46.0f, true, true, a);
    }
    // Secondary, on the left.
    if (step_ == kClan) {
        add_hit("cc.cancel", {CreationAction::Kind::Cancel, "", 0});
        draw_button(canvas, "cc.cancel", "MAIN MENU", kInL + 8.0f, kFootY, 170.0f, 44.0f, false, true, a);
    } else if (step_ == kTraits) {
        add_hit("cc.auto", {CreationAction::Kind::AutoSpend, "", 0});
        add_hit("cc.reset", {CreationAction::Kind::Reset, "", 0});
        add_hit("cc.undo", {CreationAction::Kind::None, "undo", 0});
        draw_button(canvas, "cc.auto", "AUTO-SPEND", kInL + 8.0f, kFootY, 168.0f, 44.0f, false, true, a);
        draw_button(canvas, "cc.reset", "RESET", kInL + 188.0f, kFootY, 120.0f, 44.0f, false, true, a);
        draw_button(canvas, "cc.undo", "UNDO", kInL + 320.0f, kFootY, 120.0f, 44.0f, false, !undo_.empty(), a);
        if (undo_.empty()) hits_.erase("cc.undo");
    } else if (idx > 0) {
        add_hit("cc.back", {CreationAction::Kind::Step, "", static_cast<int>(st[idx - 1])});
        const std::string label = "BACK  \xC2\xB7  " + upper(kStepNames[st[idx - 1]]);
        draw_button(canvas, "cc.back", label.c_str(), kInL + 8.0f, kFootY, 240.0f, 44.0f, false, true, a);
    }
}

void CreationUI::draw_bottom_bar(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    const bool sheet = v.mode == CreationView::Mode::Sheet;
    // Solid under the folio, fading out before the model (its feet stay in view).
    canvas.box("cc.bb", 0.0f, mf.y(1012.0f), mf.x(sheet ? 1016.0f : 1920.0f), 1.0f - mf.y(1012.0f), mul_alpha(0x070506E4u, a), 0, kZ - 2);
    if (sheet)
        canvas.box("cc.bb.f", mf.x(1016.0f), mf.y(1012.0f), mf.dw(260.0f), 1.0f - mf.y(1012.0f), mul_alpha(0x070506E4u, a), 0, kZ - 2, 0.0f,
                   0x07050600u, BLSE_GRADIENT_HORIZONTAL);
    canvas.box("cc.bb.hr", mf.x(64.0f), mf.y(1012.0f), mf.dw(sheet ? 952.0f : 1792.0f), mf.dh(1.0f), mul_alpha(0xC9A35C30u, a), 0, kZ - 1);
    if (sheet)
        canvas.box("cc.bb.hrf", mf.x(1016.0f), mf.y(1012.0f), mf.dw(260.0f), mf.dh(1.0f), mul_alpha(0xC9A35C30u, a), 0, kZ - 1, 0.0f,
                   0xC9A35C00u, BLSE_GRADIENT_HORIZONTAL);
    const float cy = mf.y(1046.0f);
    struct P { const char* k; const char* l; };
    std::vector<P> ps;
    if (!sheet) {
        if (v.question_number <= 0) ps = {{"A/D", "Look"}, {"1-3", "Choose"}, {"Esc", "Menu"}};
        else {
            static char keys[8];
            std::snprintf(keys, sizeof(keys), "1-%d", std::max(1, std::min(9, static_cast<int>(v.answers.size()))));
            ps = {{keys, "Answer"}, {"Esc", "Menu"}};
        }
    } else if (step_ == kClan) ps = {{"W/S", "Clan"}, {"Q/E", "Step"}, {"Esc", "Menu"}};
    else if (step_ == kIdentity) ps = {{"W/S", "History"}, {"A/D", "Gender"}, {"Q/E", "Step"}, {"Esc", "Menu"}};
    else if (step_ == kTraits) ps = {{"W/S", "Select"}, {"A/D", "Spend"}, {"Tab", "Column"}, {"Z", "Undo"}, {"Q/E", "Step"}, {"Esc", "Menu"}};
    else ps = {{"Q/E", "Step"}, {"Esc", "Menu"}};
    float x = 64.0f;
    char id[24];
    for (size_t i = 0; i < ps.size(); ++i) {
        std::snprintf(id, sizeof(id), "cc.bp%d", static_cast<int>(i));
        x = draw_key_prompt(canvas, mf, id, nullptr, ps[i].k, ps[i].l, x, cy, a * 0.85f, true, false, text_face_, kZ);
    }
    if (!sheet) return;
    // What is left to spend, right-aligned under the folio.
    struct Vt { const char* label; int n; };
    const Vt vt[3] = {{"ATTRIBUTES", v.pool_attr[0]}, {"ABILITIES", v.pool_abil[0]}, {"DISCIPLINES", v.pool_disc}};
    float total = 0.0f;
    const int lp = mf.font(12.0f), vp = mf.font(20.0f);
    for (const Vt& t : vt) total += text_w_ref(canvas, mf, t.label, lp, caps_face_, 700) + 9.0f + 16.0f + 30.0f;
    float vx = 1000.0f - total + 30.0f;
    if (vx < x) return;  // no room next to the prompts
    for (int i = 0; i < 3; ++i) {
        if (vt[i].n < 0) continue;
        std::snprintf(id, sizeof(id), "cc.bv%d", i);
        canvas.text(id, vt[i].label, mf.x(vx), cy, mul_alpha(kCaption, a * 0.74f), lp, caps_face_, 700, 0, 0, 1, kZ);
        vx += text_w_ref(canvas, mf, vt[i].label, lp, caps_face_, 700) + 9.0f;
        char num[8];
        std::snprintf(num, sizeof(num), "%d", vt[i].n);
        std::snprintf(id, sizeof(id), "cc.bv%dn", i);
        canvas.text(id, num, mf.x(vx), cy, mul_alpha(vt[i].n > 0 ? kGiltHi : kDim, a), vp, text_face_, 700, 0, 0, 1, kZ);
        vx += 16.0f + 30.0f;
    }
}

// ---- Clan

void CreationUI::draw_clan(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    char id[48];
    canvas.text("cc.c.k", "CLAN", mf.x(kInL), mf.y(180.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    float y = 204.0f;
    for (size_t i = 0; i < v.clans.size() && i < 11; ++i) {
        const std::string& name = v.clans[i];
        const bool sel = trim(name) == trim(v.clan);
        std::snprintf(id, sizeof(id), "cc.cl%d", static_cast<int>(i));
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Clan, name, 0});
        const float h = hot(hid);
        const float ra = a * smooth01((step_t_ - 0.03f * static_cast<float>(i)) / 0.25f);
        canvas.box(id, mf.x(88.0f), mf.y(y), mf.dw(266.0f), mf.dh(68.0f),
                   sel ? mul_alpha(0x3A1C1ED8u, ra) : mul_alpha(0xC9A35C1Cu, ra * h), 0, kZ + 3, 0.0f,
                   sel ? mul_alpha(0x3A1C1E00u, ra) : mul_alpha(0xC9A35C00u, ra * h), BLSE_GRADIENT_HORIZONTAL);
        canvas.clickable(id, true);
        if (sel) {
            std::snprintf(id, sizeof(id), "cc.cl%d.b", static_cast<int>(i));
            canvas.box(id, mf.x(88.0f), mf.y(y), mf.dw(2.0f), mf.dh(68.0f), mul_alpha(kGiltHi, ra), 0, kZ + 4);
        }
        const std::string sig = clan_sigil(name);
        if (!sig.empty()) {
            std::snprintf(id, sizeof(id), "cc.cl%d.s", static_cast<int>(i));
            canvas.sprite(id, sig.c_str(), mf.x(102.0f), mf.y(y + 16.0f), mf.dw(36.0f), mf.dh(36.0f),
                          mul_alpha(sel ? kGiltHi : lerp_color(0x9C8256FFu, kGilt, h), ra), kZ + 5);
        }
        std::snprintf(id, sizeof(id), "cc.cl%d.t", static_cast<int>(i));
        canvas.text(id, shout(trim(name)).c_str(), mf.x(152.0f + 4.0f * h), mf.y(y + 34.0f), mul_alpha(sel ? kBone : lerp_color(kMuted, kBone, h), ra),
                    mf.font(18.0f), caps_face_, 700, 0, 0, 1, kZ + 5);
        y += 76.0f;
    }
    canvas.box("cc.c.vr", mf.x(372.0f), mf.y(172.0f), mf.dw(1.0f), mf.dh(724.0f), mul_alpha(kHair, a), 0, kZ + 3);

    // The chosen clan.
    const float x = 400.0f, w = kInR - x;
    const std::string sig = clan_sigil(v.clan);
    if (!sig.empty())
        canvas.sprite("cc.c.sig", sig.c_str(), mf.x(kInR - 92.0f), mf.y(168.0f), mf.dw(92.0f), mf.dh(92.0f), mul_alpha(kGilt, a), kZ + 4);
    canvas.text("cc.c.name", shout(trim(v.clan)).c_str(), mf.x(x), mf.y(206.0f), mul_alpha(kBone, a), mf.font(36.0f), caps_face_, 700, 0, 0, 1,
                kZ + 4);
    canvas.text("cc.c.sub", clan_epithet(v.clan), mf.x(x), mf.y(242.0f), mul_alpha(kCaption, a), mf.font(17.0f), text_face_, 400,
                BLSE_FONT_ITALIC, 0, 1, kZ + 4);
    left_rule(canvas, mf, "cc.c.r", x, x + 300.0f, 268.0f, a, kZ + 4);
    const std::string lore = base_text_for(v, v.clan);
    const float lore_h = text_h_ref(canvas, mf, lore, mf.font(19.5f), text_face_, w) * 1.2f;
    const float hr_y = std::clamp(298.0f + lore_h + 28.0f, 440.0f, 632.0f);
    const ClipRect clip{true, mf.x(x), mf.y(286.0f), mf.dw(w), mf.dh(hr_y - 300.0f)};
    canvas.text("cc.c.body", lore.c_str(), mf.x(x), mf.y(296.0f), mul_alpha(kMuted, a), mf.font(19.5f), text_face_, 400, 0, 0, 0, kZ + 4, mf.dw(w),
                1.2f, false, clip);
    canvas.box("cc.c.hr", mf.x(x), mf.y(hr_y), mf.dw(w), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    canvas.text("cc.c.dk", "CLAN DISCIPLINES", mf.x(x), mf.y(hr_y + 30.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    float dy = hr_y + 60.0f;
    for (size_t i = 0; i < v.disciplines.size() && i < 3; ++i) {
        const char* stat = discipline_stat(v.disciplines[i]);
        std::snprintf(id, sizeof(id), "cc.c.d%d", static_cast<int>(i));
        canvas.box(id, mf.x(x), mf.y(dy), mf.dw(52.0f), mf.dh(52.0f), mul_alpha(0x110B0DE0u, a), mul_alpha(theme::kGiltFaint, a), kZ + 4,
                   mf.dh(4.0f));
        if (const DisciplineIconMeta* dm = stat ? find_discipline_meta(stat) : nullptr) {
            std::snprintf(id, sizeof(id), "cc.c.d%di", static_cast<int>(i));
            canvas.sprite(id, dm->sprite_path, mf.x(x + 6.0f), mf.y(dy + 6.0f), mf.dw(40.0f), mf.dh(40.0f), mul_alpha(0xFFFFFFFFu, a * 0.96f),
                          kZ + 5);
        }
        std::snprintf(id, sizeof(id), "cc.c.d%dn", static_cast<int>(i));
        canvas.text(id, upper(trim(v.disciplines[i])).c_str(), mf.x(x + 70.0f), mf.y(dy + 15.0f), mul_alpha(kBone, a), mf.font(17.0f), caps_face_,
                    700, 0, 0, 1, kZ + 5);
        const char* line = "";
        for (const DisciplineLine& dl : kDisciplineLines)
            if (stat && std::strcmp(dl.stat, stat) == 0) line = dl.line;
        std::snprintf(id, sizeof(id), "cc.c.d%dl", static_cast<int>(i));
        canvas.text(id, line, mf.x(x + 70.0f), mf.y(dy + 38.0f), mul_alpha(kMuted, a * 0.85f), mf.font(17.5f), text_face_, 400, BLSE_FONT_ITALIC, 0,
                    1, kZ + 5);
        dy += 72.0f;
    }
}

// ---- Identity

void CreationUI::draw_identity(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    char id[48];
    const std::string nm = trim(v.name);
    const bool unnamed = nm.empty() || upper(nm) == "UNNAMED";
    canvas.text("cc.i.nk", "NAME", mf.x(kInL), mf.y(186.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    if (unnamed) {
        const int rp = mf.font(12.0f);
        const float rw = text_w_ref(canvas, mf, "REQUIRED", rp, caps_face_, 700);
        canvas.text("cc.i.req", "REQUIRED", mf.x(kInL + 540.0f), mf.y(186.0f), mul_alpha(kAlarm, a), rp, caps_face_, 700, 0, 2, 1, kZ + 4);
        draw_chrome(canvas, "cc.i.reqg", chrome::k_gem_equipped, mf.x(kInL + 540.0f - rw - 18.0f), mf.y(181.0f), mf.dw(10.0f), mf.dh(10.0f),
                    mul_alpha(0xFFFFFFFFu, a), kZ + 4);
    }
    // A recessed well holding GiltUI's own text input (a BLSE input: it types over the game's screen);
    // giltui.cpp copies what is typed into the game's hidden name field.
    const float hw = std::max(hot("cc.name"), v.name_focus ? 1.0f : 0.0f);
    canvas.box("cc.i.wb", mf.x(kInL), mf.y(208.0f), mf.dw(540.0f), mf.dh(60.0f), mul_alpha(0x060405F0u, a),
               mul_alpha(lerp_color(unnamed ? 0x8A1C2488u : 0xC9A35C66u, 0xE2C078E0u, hw), a), kZ + 2, mf.dh(3.0f));
    float fx = 0, fy = 0, fw = 0, fh = 0;
    name_field_rect(fx, fy, fw, fh);
    if (fw > 0.0f) {
        canvas.input("cc.name", mf.x(fx), mf.y(fy), mf.dw(fw), mf.dh(fh), name_seeded_ ? nullptr : v.name.c_str(), mf.font(22.0f), 32, 0x00000000u,
                     0x00000000u, kBone, "", kZ + 6, true, text_face_, 400, 0, 1);
        name_seeded_ = true;
        add_hit("cc.name", {CreationAction::Kind::None, "name", 0});
    }
    if (nm.empty() && !v.name_focus)
        canvas.text("cc.i.np", "Enter character name", mf.x(kInL + 270.0f), mf.y(238.0f), mul_alpha(kDim, a * 0.9f), mf.font(21.0f),
                    text_face_, 400, BLSE_FONT_ITALIC, 1, 1, kZ + 4);

    // Gender: a segmented switch in its own well, the height of the name's.
    canvas.text("cc.i.gk", "GENDER", mf.x(668.0f), mf.y(186.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    canvas.box("cc.i.gw", mf.x(668.0f), mf.y(208.0f), mf.dw(308.0f), mf.dh(60.0f), mul_alpha(0x080506F0u, a), mul_alpha(0xC9A35C30u, a), kZ + 2,
               mf.dh(3.0f));
    for (size_t i = 0; i < v.genders.size() && i < 2; ++i) {
        const std::string g = trim(v.genders[i]);
        const bool sel = g == trim(v.gender);
        std::snprintf(id, sizeof(id), "cc.g%d", static_cast<int>(i));
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Gender, v.genders[i], 0});
        const float h = hot(hid);
        const float gx = 672.0f + 152.0f * static_cast<float>(i);
        canvas.box(id, mf.x(gx), mf.y(212.0f), mf.dw(148.0f), mf.dh(52.0f),
                   sel ? mul_alpha(0x3A1C1ED8u, a) : mul_alpha(0xC9A35C14u, a * h),
                   sel ? mul_alpha(kGiltHi, a) : mul_alpha(lerp_color(0xC9A35C00u, 0xC9A35C48u, h), a), kZ + 3, mf.dh(2.0f));
        canvas.clickable(id, true);
        const std::string label = shout(g);
        const int gp = mf.font(14.0f);
        const float tw = text_w_ref(canvas, mf, label.c_str(), gp, caps_face_, 700);
        const float tx = gx + 74.0f + (sel ? 9.0f : 0.0f);
        if (sel) {
            std::snprintf(id, sizeof(id), "cc.g%d.d", static_cast<int>(i));
            canvas.diamond(id, mf.x(tx - tw * 0.5f - 14.0f), mf.y(238.0f), mf.dh(4.0f), mul_alpha(kGiltHi, a), 0, kZ + 5);
        }
        std::snprintf(id, sizeof(id), "cc.g%d.t", static_cast<int>(i));
        canvas.text(id, label.c_str(), mf.x(tx), mf.y(238.0f), mul_alpha(sel ? kBone : lerp_color(kDim, kBone, h), a), gp, caps_face_, 700, 0, 1, 1,
                    kZ + 5);
    }
    canvas.box("cc.i.hr", mf.x(kInL), mf.y(300.0f), mf.dw(kInR - kInL), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);

    // History: rows close up when there are many (a mod's list), so none is ever cut off.
    canvas.text("cc.i.hk", "HISTORY", mf.x(kInL), mf.y(332.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    const size_t nh = v.histories.size();
    const float step = nh > 0 ? std::clamp(540.0f / static_cast<float>(nh), 22.0f, 42.0f) : 42.0f;
    const float rh = step - 2.0f;
    float y = 352.0f;
    for (size_t i = 0; i < nh; ++i) {
        const std::string hname = trim(v.histories[i]);
        const bool sel = hname == trim(v.history);
        std::snprintf(id, sizeof(id), "cc.h%d", static_cast<int>(i));
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::History, v.histories[i], 0});
        const float h = hot(hid);
        canvas.box(id, mf.x(88.0f), mf.y(y), mf.dw(272.0f), mf.dh(rh), sel ? mul_alpha(0x3A1C1ED8u, a) : mul_alpha(0xC9A35C1Cu, a * h), 0,
                   kZ + 3, 0.0f, sel ? mul_alpha(0x3A1C1E00u, a) : mul_alpha(0xC9A35C00u, a * h), BLSE_GRADIENT_HORIZONTAL);
        canvas.clickable(id, true);
        if (sel) {
            std::snprintf(id, sizeof(id), "cc.h%d.b", static_cast<int>(i));
            canvas.box(id, mf.x(88.0f), mf.y(y), mf.dw(2.0f), mf.dh(rh), mul_alpha(kGiltHi, a), 0, kZ + 4);
        }
        std::snprintf(id, sizeof(id), "cc.h%d.t", static_cast<int>(i));
        const ClipRect hclip{true, mf.x(88.0f), mf.y(y), mf.dw(272.0f), mf.dh(rh)};
        canvas.text(id, hname.c_str(), mf.x(kInL + 4.0f * h), mf.y(y + rh * 0.5f), mul_alpha(sel ? kBone : lerp_color(kMuted, kBone, h), a),
                    mf.font(std::min(18.5f, rh * 0.5f)), text_face_, sel ? 700 : 400, 0, 0, 1, kZ + 5, 0.0f, 1.0f, false, hclip);
        y += step;
    }
    canvas.box("cc.i.vr", mf.x(380.0f), mf.y(320.0f), mf.dw(1.0f), mf.dh(576.0f), mul_alpha(kHair, a), 0, kZ + 3);
    const float x = 404.0f, w = kInR - x;
    const bool none = no_history(v);
    canvas.text("cc.i.ht", none ? "NO HISTORY" : shout(trim(v.history)).c_str(), mf.x(x), mf.y(366.0f), mul_alpha(kBone, a), mf.font(24.0f),
                caps_face_, 700, 0, 0, 1, kZ + 4);
    left_rule(canvas, mf, "cc.i.r", x, x + 260.0f, 394.0f, a, kZ + 4);
    const ClipRect clip{true, mf.x(x), mf.y(410.0f), mf.dw(w), mf.dh(480.0f)};
    if (!none) {
        canvas.text("cc.i.hb", base_text_for(v, v.history).c_str(), mf.x(x), mf.y(414.0f), mul_alpha(kMuted, a), mf.font(19.0f), text_face_, 400, 0, 0, 0,
                    kZ + 4, mf.dw(w), 1.2f, false, clip);
    } else {
        canvas.text("cc.i.hb", "A history grants a starting bonus along with a drawback. Choosing one is optional.", mf.x(x), mf.y(414.0f),
                    mul_alpha(kMuted, a), mf.font(19.0f), text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 4, mf.dw(w), 1.2f);
        canvas.box("cc.i.nc", mf.x(x), mf.y(484.0f), mf.dw(w), mf.dh(116.0f), mul_alpha(0x120B0DD0u, a), mul_alpha(0xC9A35C28u, a), kZ + 3,
                   mf.dh(3.0f));
        canvas.box("cc.i.ncb", mf.x(x), mf.y(484.0f), mf.dw(2.0f), mf.dh(116.0f), mul_alpha(kGilt, a), 0, kZ + 4);
        canvas.text("cc.i.nck", "NO HISTORY SELECTED", mf.x(x + 22.0f), mf.y(510.0f), mul_alpha(kCaption, a), mf.font(12.0f), caps_face_, 700, 0, 0,
                    1, kZ + 4);
        canvas.text("cc.i.ncb2", "Start with your clan's default traits. Select a history on the left to view its effects.",
                    mf.x(x + 22.0f), mf.y(530.0f), mul_alpha(kMuted, a), mf.font(17.5f), text_face_, 400, 0, 0, 0, kZ + 4, mf.dw(w - 44.0f), 1.15f);
    }
}

// ---- Traits

namespace {
// The trait an element id belongs to ("cc.tp.wits", "cc.tc.wits.3", "cc.tr.wits.t" -> "wits"); "" otherwise.
std::string trait_of_id(const std::string& id) {
    for (const char* p : {"cc.tp.", "cc.tm.", "cc.tc.", "cc.tr."})
        if (starts(id, p)) {
            const std::string rest = id.substr(6);
            return rest.substr(0, rest.find('.'));
        }
    return "";
}
}  // namespace

int CreationUI::pool_spent(const CreationView& v, const std::string& stat) const {
    int group = 6;
    for (int i = 0; i < kCreationTraitCount; ++i)
        if (stat == kCreationTraits[i].stat) group = kCreationTraits[i].group;
    int spent = 0;
    if (group < 6) {
        for (int i = 0; i < kCreationTraitCount; ++i)
            if (kCreationTraits[i].group == group) spent += std::max(0, value_of(v, kCreationTraits[i].stat) - base_of(kCreationTraits[i].stat));
    } else {
        for (const std::string& d : v.disciplines)
            if (const char* s = discipline_stat(d)) spent += std::max(0, value_of(v, s) - base_of(s));
    }
    return spent;
}

int CreationUI::hover_target(const CreationView& v, const std::string& stat) const {
    if (stat.empty() || trait_of_id(hovered_) != stat) return -1;
    const int value = value_of(v, stat), base = base_of(stat), pool = pool_for(v, stat);
    if (value < 0) return -1;
    int target = -1;
    if (starts(hovered_, "cc.tp.")) target = (value < 5 && pool != 0) ? value + 1 : -1;
    else if (starts(hovered_, "cc.tm.")) target = value > base ? value - 1 : -1;
    else if (starts(hovered_, "cc.tc.")) {
        const int k = std::atoi(hovered_.c_str() + hovered_.rfind('.') + 1);
        if (k > value) target = pool == 0 ? -1 : std::min(k, pool > 0 ? value + pool : k);
        else target = std::max(base, k == value ? value - 1 : k);
    }
    return target == value ? -1 : target;
}

void CreationUI::draw_cells(UiCanvas& canvas, const char* prefix, const std::string& stat, int value, int base, int preview,
                            float x, float cy, float cw, float ch, float a, bool clickable) {
    (void)base;
    (void)cw;
    (void)ch;
    const MenuFrame mf(canvas.viewport());
    // Circular crimson-in-gold-ring dots matching the Character Sheet (chrome::k_pip_* 5-pip strips).
    constexpr float kPip = 17.5f;
    constexpr float kPitch = 18.0f; // 5 dots span 89.5px inside [x .. x+90] between - and + steppers
    const float top_y = mf.y(cy - kPip * 0.5f);
    const float pip_w = mf.dw(kPip);
    const float pip_h = mf.dh(kPip);
    char id[64];
    auto draw_pip_slice = [&](const char* pid, const chrome::AtlasUv& uv, int idx0, float px, float pa, int z) {
        const float du = (uv.u1 - uv.u0) * 0.2f;
        const float u0 = uv.u0 + du * static_cast<float>(idx0);
        const float u1 = u0 + du;
        canvas.sprite(pid, chrome::kAtlasPath, mf.x(px), top_y, pip_w, pip_h,
                      mul_alpha(0xFFFFFFFFu, pa), z, 0.0f, false, u0, uv.v0, u1, uv.v1);
    };
    const float pulse = 0.72f + 0.28f * std::sin(clock_ * 6.0f);
    for (int k = 1; k <= 5; ++k) {
        const float px = x + kPitch * static_cast<float>(k - 1);
        std::snprintf(id, sizeof(id), "%s.%de", prefix, k);
        draw_pip_slice(id, chrome::k_pip_empty, k - 1, px, a, kZ + 5);

        const bool is_buy_preview  = (preview > value && k > value && k <= preview);
        const bool is_sell_preview = (preview >= 0 && preview < value && k > preview && k <= value);
        if (is_buy_preview) {
            std::snprintf(id, sizeof(id), "%s.%df", prefix, k);
            draw_pip_slice(id, chrome::k_pip_pending, k - 1, px, a * pulse, kZ + 6);
        } else if (value >= k) {
            std::snprintf(id, sizeof(id), "%s.%df", prefix, k);
            const float fa = is_sell_preview ? (0.34f + 0.24f * (0.5f + 0.5f * std::sin(clock_ * 6.0f))) : 1.0f;
            draw_pip_slice(id, chrome::k_pip_filled, k - 1, px, a * fa, kZ + 6);
        }
        if (clickable) {
            std::snprintf(id, sizeof(id), "cc.tc.%s.%d", stat.c_str(), k);
            canvas.box(id, mf.x(px - 0.5f), mf.y(cy - 14.0f), mf.dw(kPitch), mf.dh(28.0f), 0x00000000u, 0, kZ + 7);
            canvas.clickable(id, true);
            add_hit(id, {CreationAction::Kind::Info, stat, k});
        }
    }
}

void CreationUI::draw_drops(UiCanvas& canvas, const std::string& pool, int left, int total_in, float x, float cy, float a) {
    const MenuFrame mf(canvas.viewport());
    if (left < 0) return;
    auto it = drop_fill_.find(pool);
    if (it == drop_fill_.end()) it = drop_fill_.emplace(pool, static_cast<float>(left)).first;
    // Ease the shown count toward the real one (a drop drains rather than vanishes).
    it->second += (static_cast<float>(left) - it->second) * 0.2f;
    // All the pool's points: those left and those spent (so a drop shows empty once spent).
    const int total = std::min(8, std::max(left, total_in));
    const float shake = (shake_pool_ == pool && shake_t_ > 0.0f) ? std::sin(clock_ * 70.0f) * 3.0f * (shake_t_ / 0.3f) : 0.0f;
    char id[64];
    for (int i = 0; i < total; ++i) {
        const float fill = clampf(it->second - static_cast<float>(i), 0.0f, 1.0f);
        const float dx = x + shake + 15.0f * static_cast<float>(i);
        std::snprintf(id, sizeof(id), "cc.dr.%s.%d", pool.c_str(), i);
        atlas_sprite(canvas, id, cc_art::k_drop_empty, mf.x(dx), mf.y(cy - 8.0f), mf.dw(15.0f), mf.dh(15.0f), mul_alpha(0xFFFFFFFFu, a), kZ + 5);
        std::snprintf(id, sizeof(id), "cc.dr.%s.%df", pool.c_str(), i);
        const bool flash = shake_pool_ == pool && shake_t_ > 0.0f;
        atlas_sprite(canvas, id, cc_art::k_drop_full, mf.x(dx), mf.y(cy - 8.0f), mf.dw(15.0f), mf.dh(15.0f),
                     mul_alpha(flash ? 0xFF8080FFu : 0xFFFFFFFFu, a * fill), kZ + 6);
    }
}

void CreationUI::draw_trait_row(UiCanvas& canvas, const CreationView& v, const std::string& stat, const char* label, const char* icon,
                                float x, float cy, float a) {
    const MenuFrame mf(canvas.viewport());
    const int value = value_of(v, stat);
    const int base = base_of(stat);
    const std::string rid = "cc.tr." + stat, pid = "cc.tp." + stat, mid = "cc.tm." + stat;
    // One active row: the one the mouse last pointed at, or the keyboard's (they are the same trait).
    const bool focused = focus_stat_ == stat;
    const float show = focused ? 1.0f : 0.0f;
    char id[64];
    canvas.box(rid.c_str(), mf.x(x - 10.0f), mf.y(cy - 18.0f), mf.dw(290.0f - 4.0f), mf.dh(36.0f), mul_alpha(0xC9A35C1Eu, a * show), 0, kZ + 3, 0.0f,
               mul_alpha(0xC9A35C04u, a * show), BLSE_GRADIENT_HORIZONTAL);
    canvas.clickable(rid.c_str(), true);
    add_hit(rid, {CreationAction::Kind::Info, stat, 0});
    if (focused) {
        std::snprintf(id, sizeof(id), "cc.tr.%s.f", stat.c_str());
        canvas.box(id, mf.x(x - 10.0f), mf.y(cy - 18.0f), mf.dw(2.0f), mf.dh(36.0f), mul_alpha(kGiltHi, a), 0, kZ + 4);
    }
    float lx = x;
    if (icon) {
        if (const DisciplineIconMeta* dm = find_discipline_meta(icon)) {
            std::snprintf(id, sizeof(id), "cc.tr.%s.i", stat.c_str());
            canvas.sprite(id, dm->sprite_path, mf.x(x), mf.y(cy - 9.0f), mf.dw(18.0f), mf.dh(18.0f), mul_alpha(0xFFFFFFFFu, a * 0.96f), kZ + 5);
        }
        lx += 22.0f;
    }
    std::snprintf(id, sizeof(id), "cc.tr.%s.t", stat.c_str());
    canvas.text(id, label, mf.x(lx), mf.y(cy), mul_alpha(lerp_color(kMuted, 0xFFF4DEFFu, show), a), mf.font(icon ? 15.5f : 17.5f), text_face_, 400,
                0, 0, 1, kZ + 5);

    // What a click here would do, shown on the cells first (only what can really happen).
    const int preview = hover_target(v, stat);
    draw_cells(canvas, ("cc.tcs." + stat).c_str(), stat, std::max(0, value), base, preview, x + 143.0f, cy, 15.0f, 10.0f, a, value >= 0);

    // Steppers on either side of the cells (shown with the active row), and the number.
    const float sa = a * show * (value >= 0 ? 1.0f : 0.0f);
    const bool can_buy = value >= 0 && value < 5 && pool_for(v, stat) != 0;
    const bool can_sell = value > base;
    atlas_sprite(canvas, (mid + ".s").c_str(), cc_art::k_step_minus, mf.x(x + 120.0f), mf.y(cy - 9.0f), mf.dw(18.0f), mf.dh(18.0f),
                 mul_alpha(0xFFFFFFFFu, sa * (can_sell ? (0.75f + 0.25f * hot(mid)) : 0.25f)), kZ + 6);
    atlas_sprite(canvas, (pid + ".s").c_str(), cc_art::k_step_plus, mf.x(x + 236.0f), mf.y(cy - 9.0f), mf.dw(18.0f), mf.dh(18.0f),
                 mul_alpha(0xFFFFFFFFu, sa * (can_buy ? (0.75f + 0.25f * hot(pid)) : 0.25f)), kZ + 6);
    if (value >= 0) {
        canvas.box(mid.c_str(), mf.x(x + 116.0f), mf.y(cy - 16.0f), mf.dw(26.0f), mf.dh(32.0f), 0x00000000u, 0, kZ + 7);
        canvas.clickable(mid.c_str(), true);
        canvas.box(pid.c_str(), mf.x(x + 232.0f), mf.y(cy - 16.0f), mf.dw(26.0f), mf.dh(32.0f), 0x00000000u, 0, kZ + 7);
        canvas.clickable(pid.c_str(), true);
        add_hit(mid, {CreationAction::Kind::Info, stat, 0});
        add_hit(pid, {CreationAction::Kind::Info, stat, 0});
        char num[8];
        std::snprintf(num, sizeof(num), "%d", value);
        const uint32_t ncol = value == 0 ? kDim : value <= 2 ? kBone : value <= 4 ? kGiltHi : 0xF2545EFFu;
        std::snprintf(id, sizeof(id), "cc.tr.%s.n", stat.c_str());
        canvas.text(id, num, mf.x(x + 274.0f), mf.y(cy), mul_alpha(ncol, a), mf.font(18.5f), text_face_, 700, 0, 2, 1, kZ + 5);
    }
}

void CreationUI::draw_traits(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    constexpr float L = 96.0f, R = 984.0f;  // this page runs a little wider than the others
    const float colx[3] = {L - 2.0f, L + 302.0f, L + 606.0f};
    char id[64];
    auto section = [&](const char* key, const char* title, int left, float y) {
        std::snprintf(id, sizeof(id), "cc.t.%s", key);
        canvas.text(id, title, mf.x(L), mf.y(y), mul_alpha(kBone, a), mf.font(18.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
        if (left >= 0) {
            const bool done = left == 0;
            char buf[32];
            if (done) std::snprintf(buf, sizeof(buf), "COMPLETE");
            else std::snprintf(buf, sizeof(buf), "%d TO SPEND", left);
            const int px = mf.font(12.5f);
            const float tw = text_w_ref(canvas, mf, buf, px, caps_face_, 700);
            std::snprintf(id, sizeof(id), "cc.t.%s.p", key);
            canvas.text(id, buf, mf.x(R), mf.y(y), mul_alpha(done ? kDim : kGiltHi, a), px, caps_face_, 700, 0, 2, 1, kZ + 4);
            std::snprintf(id, sizeof(id), "cc.t.%s.g", key);
            draw_chrome(canvas, id, done ? chrome::k_gem_complete : chrome::k_gem_equipped, mf.x(R - tw - 20.0f), mf.y(y - 6.0f), mf.dw(12.0f),
                        mf.dh(12.0f), mul_alpha(0xFFFFFFFFu, a * (done ? 0.6f : 1.0f)), kZ + 4);
        }
        std::snprintf(id, sizeof(id), "cc.t.%s.r", key);
        canvas.box(id, mf.x(L), mf.y(y + 18.0f), mf.dw(R - L), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    };
    auto group_head = [&](int g, float x, float y, int left, const char* any_stat) {
        std::snprintf(id, sizeof(id), "cc.t.gh%d", g);
        const std::string label = upper(kGroupNames[g]);
        const int px = mf.font(12.0f);
        canvas.text(id, label.c_str(), mf.x(x), mf.y(y), mul_alpha(left > 0 ? kCaption : kDim, a), px, caps_face_, 700, 0, 0, 1, kZ + 4);
        draw_drops(canvas, kGroupNames[g], left, left < 0 ? 0 : left + pool_spent(v, any_stat),
                   x + text_w_ref(canvas, mf, label.c_str(), px, caps_face_, 700) + 12.0f, y, a);
    };
    const char* first_of[6] = {};
    for (int i = kCreationTraitCount - 1; i >= 0; --i) first_of[kCreationTraits[i].group] = kCreationTraits[i].stat;

    section("ga", "ATTRIBUTES", v.pool_attr[0], 172.0f);
    for (int g = 0; g < 3; ++g) group_head(g, colx[g], 214.0f, v.pool_attr[g + 1], first_of[g]);
    int row_in_group[7] = {};
    for (int i = 0; i < kCreationTraitCount; ++i) {
        const CreationTraitDef& t = kCreationTraits[i];
        if (t.group > 2) continue;
        const int r = row_in_group[t.group]++;
        draw_trait_row(canvas, v, t.stat, t.label, nullptr, colx[t.group], 248.0f + 38.0f * static_cast<float>(r), a);
    }
    section("gb", "ABILITIES", v.pool_abil[0], 380.0f);
    for (int g = 0; g < 3; ++g) group_head(g + 3, colx[g], 422.0f, v.pool_abil[g + 1], first_of[g + 3]);
    for (int i = 0; i < kCreationTraitCount; ++i) {
        const CreationTraitDef& t = kCreationTraits[i];
        if (t.group < 3) continue;
        const int r = row_in_group[t.group]++;
        draw_trait_row(canvas, v, t.stat, t.label, nullptr, colx[t.group - 3], 456.0f + 38.0f * static_cast<float>(r), a);
    }
    section("gc", "DISCIPLINES", v.pool_disc, 626.0f);
    const char* first_disc = v.disciplines.empty() ? nullptr : discipline_stat(v.disciplines[0]);
    draw_drops(canvas, "Discipline", v.pool_disc, v.pool_disc < 0 ? 0 : v.pool_disc + (first_disc ? pool_spent(v, first_disc) : 0),
               L + text_w_ref(canvas, mf, "DISCIPLINES", mf.font(18.0f), caps_face_, 700) + 16.0f, 626.0f, a);
    for (size_t i = 0; i < v.disciplines.size() && i < 3; ++i) {
        const char* stat = discipline_stat(v.disciplines[i]);
        if (!stat) continue;
        draw_trait_row(canvas, v, stat, trait_label(stat), stat, colx[i], 668.0f, a);
    }

    // The trait in hand: what it is, and what a click would change.
    const std::string stat = focus_stat_.empty() ? v.info_stat : focus_stat_;
    const int cur = value_of(v, stat);
    const int target = hover_target(v, stat);
    canvas.box("cc.t.dhr", mf.x(L), mf.y(706.0f), mf.dw(R - L), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    canvas.box("cc.t.dvr", mf.x(592.0f), mf.y(720.0f), mf.dw(1.0f), mf.dh(170.0f), mul_alpha(kHair, a), 0, kZ + 3);
    if (!stat.empty()) {
        canvas.text("cc.t.dn", upper(trait_label(stat)).c_str(), mf.x(L), mf.y(734.0f), mul_alpha(kBone, a), mf.font(18.0f), caps_face_, 700, 0, 0, 1,
                    kZ + 4);
        if (cur >= 0) {
            char buf[24];
            if (target >= 0) std::snprintf(buf, sizeof(buf), "%d  \xE2\x86\x92  %d / 5", cur, target);
            else std::snprintf(buf, sizeof(buf), "%d / 5", cur);
            canvas.text("cc.t.dv", buf, mf.x(568.0f), mf.y(734.0f), mul_alpha(target >= 0 && target < cur ? kRose : kGiltHi, a), mf.font(18.0f),
                        text_face_, 700, 0, 2, 1, kZ + 4);
        }
    }
    const ClipRect clip{true, mf.x(L), mf.y(752.0f), mf.dw(472.0f), mf.dh(142.0f)};
    // Pointing at a + that cannot buy: say why, quietly.
    std::string why;
    const bool buy_hover = starts(hovered_, "cc.tp.") ||
                           (starts(hovered_, "cc.tc.") && std::atoi(hovered_.c_str() + hovered_.rfind('.') + 1) > cur);
    if (buy_hover && trait_of_id(hovered_) == stat && cur >= 0 && target < 0) {
        if (cur >= 5) why = lang::fill("%s is at maximum (5).", {lang::tr(trait_label(stat))});
        else why = no_points(pool_name(stat), pool_for(v, stat) + pool_spent(v, stat) == 0);
    }
    const auto desc = trait_desc_.find(stat);
    if (hint_t_ > 0.0f || !why.empty()) {
        const std::string& msg = hint_t_ > 0.0f ? hint_ : why;
        canvas.text("cc.t.db", msg.c_str(), mf.x(L), mf.y(758.0f), mul_alpha(hint_t_ > 0.0f ? kAlarm : kRose, a * (hint_t_ > 0.0f ? std::min(1.0f, hint_t_ / 0.3f) : 1.0f)),
                    mf.font(18.0f), text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 4, mf.dw(472.0f), 1.15f, false, clip);
    } else if (desc != trait_desc_.end()) {
        canvas.text("cc.t.db", desc->second.c_str(), mf.x(L), mf.y(758.0f), mul_alpha(kMuted, a), mf.font(17.5f), text_face_, 400, 0, 0, 0, kZ + 4,
                    mf.dw(472.0f), 1.15f, false, clip);
    } else if (stat.empty()) {
        canvas.text("cc.t.db", "Hover over a trait to view its description. Click the dots or use + / - to spend or refund points.",
                    mf.x(L), mf.y(758.0f), mul_alpha(kDim, a), mf.font(17.5f), text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 4, mf.dw(472.0f), 1.15f,
                    false, clip);
    }
    canvas.text("cc.t.fk", "AFFECTED FEATS", mf.x(616.0f), mf.y(734.0f), mul_alpha(kCaption, a), mf.font(12.5f), caps_face_, 700, 0, 0, 1, kZ + 4);
    int shown = 0;
    for (int feat = 0; feat < kNumFeats; ++feat) {
        const FeatRule& f = feat_rule_of(v.catalog, feat);
        if (stat.empty() || !feat_uses_trait(f, stat)) continue;
        if (shown >= 5) break;
        const float fy = 768.0f + 27.0f * static_cast<float>(shown);
        const int now = creation_feat_value(f, v.values);
        const int to = (target >= 0 && cur >= 0) ? now + (target - cur) : now;
        std::snprintf(id, sizeof(id), "cc.t.f%dn", shown);
        canvas.text(id, kCreationFeatNames[feat], mf.x(616.0f), mf.y(fy), mul_alpha(kMuted, a), mf.font(18.0f), text_face_, 400, 0, 0, 1, kZ + 4);
        char buf[24];
        if (to != now) std::snprintf(buf, sizeof(buf), "%d  \xE2\x86\x92  %d", now, to);
        else std::snprintf(buf, sizeof(buf), "%d", now);
        std::snprintf(id, sizeof(id), "cc.t.f%dv", shown);
        canvas.text(id, buf, mf.x(R), mf.y(fy), mul_alpha(to > now ? kGiltHi : to < now ? kRose : kBone, a), mf.font(18.0f), text_face_, 700, 0, 2, 1,
                    kZ + 4);
        ++shown;
    }
    if (shown == 0)
        canvas.text("cc.t.f0n", stat.empty() ? "Hover over a trait." : "Does not directly modify any feats.", mf.x(616.0f),
                    mf.y(768.0f), mul_alpha(kDim, a), mf.font(17.0f), text_face_, 400, BLSE_FONT_ITALIC, 0, 0, kZ + 4, mf.dw(R - 616.0f), 1.15f);
}

// ---- Appearance (when the studio is closed)

void CreationUI::draw_appearance(UiCanvas& canvas, const CreationView& v, float a) {
    (void)v;
    const MenuFrame mf(canvas.viewport());
    canvas.text("cc.p.k", "CHARACTER APPEARANCE", mf.x(kInL), mf.y(186.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700,
                0, 0, 1, kZ + 4);
    canvas.text("cc.p.t", "APPEARANCE", mf.x(kInL), mf.y(234.0f), mul_alpha(kBone, a), mf.font(36.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    left_rule(canvas, mf, "cc.p.r", kInL, kInL + 300.0f, 268.0f, a, kZ + 4);
    canvas.text("cc.p.b",
                "Customize your character's face and body, or start from a preset. Press Esc in the editor to return.",
                mf.x(kInL), mf.y(298.0f), mul_alpha(kMuted, a), mf.font(19.0f), text_face_, 400, 0, 0, 0, kZ + 4, mf.dw(kInR - kInL), 1.16f);
    add_hit("cc.sculpt", {CreationAction::Kind::Appearance, "", 0});
    draw_button(canvas, "cc.sculpt", "OPEN APPEARANCE EDITOR", kInL, 412.0f, 320.0f, 50.0f, true, true, a);
    // The studio's controls, in a framed card: a map of what comes. Keys on the left of each column,
    // what they do on a fixed axis beside them.
    const float py = 488.0f, ph = 232.0f;
    canvas.box("cc.p.card", mf.x(kInL), mf.y(py), mf.dw(kInR - kInL), mf.dh(ph), mul_alpha(0x120B0DD0u, a), mul_alpha(0xC9A35C28u, a), kZ + 3,
               mf.dh(3.0f));
    canvas.box("cc.p.cardb", mf.x(kInL), mf.y(py), mf.dw(2.0f), mf.dh(ph), mul_alpha(kGilt, a), 0, kZ + 4);
    canvas.text("cc.p.ck", "CONTROLS", mf.x(kInL + 28.0f), mf.y(py + 34.0f), mul_alpha(kCaption, a), mf.font(12.5f), caps_face_, 700, 0, 0, 1,
                kZ + 4);
    struct K { const char* key; const char* what; };
    static const K ks[] = {{"Tab", "Sculpt with brushes"}, {"Wheel", "Zoom in and out"}, {"Mouse", "Turn and move the view"},
                           {"Shift+RMB", "Move the light"}, {"R", "Reset the view"},   {"Esc", "Return to Character Creation"}};
    char id[24];
    for (int i = 0; i < 6; ++i) {
        const float cx = kInL + 28.0f + 436.0f * static_cast<float>(i % 2);
        const float cy = mf.y(py + 84.0f + 52.0f * static_cast<float>(i / 2));
        std::snprintf(id, sizeof(id), "cc.p.c%d", i);
        draw_key_prompt(canvas, mf, id, nullptr, ks[i].key, "", cx, cy, a * 0.95f, true, false, text_face_, kZ + 4);
        std::snprintf(id, sizeof(id), "cc.p.c%dt", i);
        canvas.text(id, ks[i].what, mf.x(cx + 104.0f), cy, mul_alpha(kMuted, a), mf.font(18.5f), text_face_, 400, 0, 0, 1, kZ + 4);
    }
}

// ---- Begin: the dossier

void CreationUI::draw_begin(UiCanvas& canvas, const CreationView& v, float a) {
    const MenuFrame mf(canvas.viewport());
    char id[48];
    const std::vector<std::string> miss = missing(v);
    const std::string name = trim(v.name);
    const bool named = !name.empty() && upper(name) != "UNNAMED";
    const bool ready = miss.empty() && named && (v.can_accept != 0);
    canvas.sprite("cc.b.seal", clan_seal_path(v.clan.c_str(), false), mf.x(kInL - 6.0f), mf.y(166.0f), mf.dw(118.0f), mf.dh(118.0f),
                  mul_alpha(0xFFFFFFFFu, a), kZ + 4);
    canvas.text("cc.b.n", name.empty() ? "UNNAMED" : lang::upper(name).c_str(), mf.x(240.0f), mf.y(196.0f), mul_alpha(name.empty() ? kDim : kBone, a),
                mf.font(36.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    std::string line = title_case_clan(v.clan);
    if (!trim(v.gender).empty()) line += "  \xC2\xB7  " + trim(v.gender);
    if (!no_history(v)) line += "  \xC2\xB7  " + trim(v.history);
    canvas.text("cc.b.l", line.c_str(), mf.x(240.0f), mf.y(234.0f), mul_alpha(kCaption, a), mf.font(19.0f), text_face_, 400, BLSE_FONT_ITALIC, 0, 1,
                kZ + 4);
    // The clan's disciplines as three framed pills spanning to the folio's edge.
    const float pw = 232.0f, pg = (kInR - 240.0f - 3.0f * pw) / 2.0f;
    for (size_t i = 0; i < v.disciplines.size() && i < 3; ++i) {
        const float px = 240.0f + (pw + pg) * static_cast<float>(i);
        std::snprintf(id, sizeof(id), "cc.b.d%d", static_cast<int>(i));
        canvas.box(id, mf.x(px), mf.y(266.0f), mf.dw(pw), mf.dh(36.0f), mul_alpha(0x120B0DD0u, a), mul_alpha(0xC9A35C2Cu, a), kZ + 3, mf.dh(3.0f));
        const char* stat = discipline_stat(v.disciplines[i]);
        if (const DisciplineIconMeta* dm = stat ? find_discipline_meta(stat) : nullptr) {
            std::snprintf(id, sizeof(id), "cc.b.d%di", static_cast<int>(i));
            canvas.sprite(id, dm->sprite_path, mf.x(px + 10.0f), mf.y(273.0f), mf.dw(22.0f), mf.dh(22.0f), mul_alpha(0xFFFFFFFFu, a * 0.96f), kZ + 4);
        }
        std::snprintf(id, sizeof(id), "cc.b.d%dn", static_cast<int>(i));
        canvas.text(id, upper(trim(v.disciplines[i])).c_str(), mf.x(px + 40.0f), mf.y(284.0f), mul_alpha(kMuted, a), mf.font(13.0f), caps_face_, 700,
                    0, 0, 1, kZ + 4);
        const int dv = stat ? value_of(v, stat) : -1;
        if (dv >= 0) {
            char num[8];
            std::snprintf(num, sizeof(num), "%d", dv);
            std::snprintf(id, sizeof(id), "cc.b.d%dv", static_cast<int>(i));
            canvas.text(id, num, mf.x(px + pw - 14.0f), mf.y(284.0f), mul_alpha(kGiltHi, a), mf.font(18.0f), text_face_, 700, 0, 2, 1, kZ + 4);
        }
    }
    canvas.box("cc.b.hr", mf.x(kInL), mf.y(326.0f), mf.dw(kInR - kInL), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    canvas.box("cc.b.vr", mf.x(528.0f), mf.y(344.0f), mf.dw(1.0f), mf.dh(544.0f), mul_alpha(kHair, a), 0, kZ + 3);

    // Left: the strongest traits (what was raised counts first among equals), then what is left to do.
    canvas.text("cc.b.sk", "HIGHEST TRAITS", mf.x(kInL), mf.y(362.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    struct Best { int value, raised, index; };
    std::vector<Best> best;
    for (int i = 0; i < kCreationTraitCount; ++i) {
        const int val = value_of(v, kCreationTraits[i].stat);
        const int raised = val - base_of(kCreationTraits[i].stat);
        if (val >= 2 || raised > 0) best.push_back({val, raised, i});
    }
    std::stable_sort(best.begin(), best.end(), [](const Best& p, const Best& q) {
        return p.value != q.value ? p.value > q.value : p.raised > q.raised;
    });
    for (size_t i = 0; i < best.size() && i < 5; ++i) {
        const float y = 400.0f + 40.0f * static_cast<float>(i);
        const CreationTraitDef& t = kCreationTraits[best[i].index];
        std::snprintf(id, sizeof(id), "cc.b.s%dn", static_cast<int>(i));
        canvas.text(id, t.label, mf.x(kInL), mf.y(y), mul_alpha(kMuted, a), mf.font(19.0f), text_face_, 400, 0, 0, 1, kZ + 4);
        std::snprintf(id, sizeof(id), "cc.b.s%dc", static_cast<int>(i));
        draw_cells(canvas, id, t.stat, best[i].value, base_of(t.stat), -1, 372.0f, y, 15.0f, 10.0f, a, false);
        char num[8];
        std::snprintf(num, sizeof(num), "%d", best[i].value);
        std::snprintf(id, sizeof(id), "cc.b.s%dv", static_cast<int>(i));
        canvas.text(id, num, mf.x(500.0f), mf.y(y), mul_alpha(kGiltHi, a), mf.font(19.0f), text_face_, 700, 0, 2, 1, kZ + 4);
    }
    if (best.empty())
        canvas.text("cc.b.s0n", "No traits raised yet.", mf.x(kInL), mf.y(400.0f), mul_alpha(kDim, a), mf.font(18.0f), text_face_, 400,
                    BLSE_FONT_ITALIC, 0, 1, kZ + 4);

    const float rk_y = 400.0f + 40.0f * static_cast<float>(std::max<size_t>(1, std::min<size_t>(5, best.size()))) + 40.0f;
    canvas.text("cc.b.rk", "REMAINING STEPS", mf.x(kInL), mf.y(rk_y), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    float y = rk_y + 38.0f;
    int row = 0;
    auto todo = [&](const char* text, Step go) {
        std::snprintf(id, sizeof(id), "cc.m%d", row);
        const std::string hid = id;
        add_hit(hid, {CreationAction::Kind::Step, "", static_cast<int>(go)});
        const float h = hot(hid);
        canvas.box(id, mf.x(kInL - 8.0f), mf.y(y - 17.0f), mf.dw(412.0f), mf.dh(34.0f), mul_alpha(0xC9A35C1Cu, a * h), 0, kZ + 3);
        canvas.clickable(id, true);
        std::snprintf(id, sizeof(id), "cc.m%d.hr", row);
        canvas.box(id, mf.x(kInL - 8.0f), mf.y(y + 17.0f), mf.dw(412.0f), mf.dh(1.0f), mul_alpha(0xC9A35C16u, a), 0, kZ + 3);
        std::snprintf(id, sizeof(id), "cc.m%d.g", row);
        draw_chrome(canvas, id, chrome::k_gem_failed, mf.x(kInL), mf.y(y - 7.0f), mf.dw(14.0f), mf.dh(14.0f), mul_alpha(0xFFFFFFFFu, a), kZ + 4);
        std::snprintf(id, sizeof(id), "cc.m%d.t", row);
        canvas.text(id, text, mf.x(kInL + 24.0f), mf.y(y), mul_alpha(lerp_color(kRose, 0xFFB0A8FFu, h), a), mf.font(17.5f), text_face_, 400, 0, 0, 1,
                    kZ + 4);
        std::snprintf(id, sizeof(id), "cc.m%d.go", row);
        const uint32_t gcol = mul_alpha(lerp_color(kDim, kGiltHi, h), a);
        canvas.text(id, go == kIdentity ? "IDENTITY" : "TRAITS", mf.x(478.0f), mf.y(y), gcol, mf.font(11.5f), caps_face_, 700, 0, 2, 1, kZ + 4);
        std::snprintf(id, sizeof(id), "cc.m%d.ar", row);
        canvas.text(id, "\xE2\x86\x92", mf.x(500.0f + 3.0f * h), mf.y(y - 1.0f), gcol, mf.font(16.0f), text_face_, 400, 0, 2, 1, kZ + 4);
        y += 40.0f;
        ++row;
    };
    if (!named) todo("Give your character a name", kIdentity);
    for (const std::string& m : miss) todo(m.c_str(), kTraits);
    if (ready) {
        draw_chrome(canvas, "cc.m.ok.g", chrome::k_gem_complete, mf.x(kInL), mf.y(y - 7.0f), mf.dw(14.0f), mf.dh(14.0f), mul_alpha(0xFFFFFFFFu, a),
                    kZ + 4);
        canvas.text("cc.m.ok", "Character is ready. Click Accept to start the game.", mf.x(kInL + 24.0f), mf.y(y), mul_alpha(kMuted, a), mf.font(18.0f),
                    text_face_, 400, BLSE_FONT_ITALIC, 0, 1, kZ + 4);
    }

    // Skip the intro.
    add_hit("cc.skip", {CreationAction::Kind::SkipIntro, "", 0});
    const float hs = hot("cc.skip");
    canvas.box("cc.skip", mf.x(kInL - 8.0f), mf.y(842.0f), mf.dw(300.0f), mf.dh(40.0f), mul_alpha(0xC9A35C14u, a * hs), 0, kZ + 3);
    canvas.clickable("cc.skip", true);
    canvas.box("cc.skip.b", mf.x(kInL), mf.y(852.0f), mf.dw(20.0f), mf.dh(20.0f), mul_alpha(0x0A0708E0u, a),
               mul_alpha(lerp_color(0xC9A35C88u, kGiltHi, hs), a), kZ + 4, mf.dh(3.0f));
    if (skip_intro_)
        draw_chrome(canvas, "cc.skip.g", chrome::k_gem_complete, mf.x(kInL + 3.0f), mf.y(855.0f), mf.dw(14.0f), mf.dh(14.0f), mul_alpha(0xFFFFFFFFu, a),
                    kZ + 5);
    canvas.text("cc.skip.t", "SKIP INTRO", mf.x(kInL + 34.0f), mf.y(862.0f), mul_alpha(lerp_color(kMuted, kBone, hs), a), mf.font(13.0f),
                caps_face_, 700, 0, 0, 1, kZ + 4);

    // Right: the feats this build gives, then where the character comes from.
    canvas.text("cc.b.fk", "FEATS", mf.x(556.0f), mf.y(362.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    canvas.box("cc.b.fvr", mf.x(758.0f), mf.y(382.0f), mf.dw(1.0f), mf.dh(300.0f), mul_alpha(0xC9A35C18u, a), 0, kZ + 3);
    for (int i = 0; i < 14; ++i) {
        const int col = i / 7, r = i % 7;
        const float fx = col == 0 ? 556.0f : 780.0f, vx = col == 0 ? 736.0f : kInR;
        const float fy = 400.0f + 42.0f * static_cast<float>(r);
        std::snprintf(id, sizeof(id), "cc.b.f%dn", i);
        canvas.text(id, kCreationFeatNames[i], mf.x(fx), mf.y(fy), mul_alpha(kMuted, a), mf.font(19.0f), text_face_, 400, 0, 0, 1, kZ + 4);
        if (!v.values_known) continue;
        const int val = creation_feat_value(feat_rule_of(v.catalog, i), v.values);
        char num[8];
        std::snprintf(num, sizeof(num), "%d", val);
        std::snprintf(id, sizeof(id), "cc.b.f%dv", i);
        canvas.text(id, num, mf.x(vx), mf.y(fy), mul_alpha(val >= 4 ? kGiltHi : val == 0 ? kDim : kBone, a), mf.font(19.0f), text_face_, 700, 0, 2, 1,
                    kZ + 4);
    }
    canvas.box("cc.b.fhr", mf.x(556.0f), mf.y(704.0f), mf.dw(kInR - 556.0f), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZ + 3);
    canvas.text("cc.b.hk", "HISTORY", mf.x(556.0f), mf.y(736.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    const bool none = no_history(v);
    canvas.text("cc.b.hv", none ? "None" : trim(v.history).c_str(), mf.x(556.0f), mf.y(770.0f), mul_alpha(none ? kDim : kBone, a),
                mf.font(19.0f), text_face_, 400, none ? BLSE_FONT_ITALIC : 0, 0, 1, kZ + 4);
    canvas.text("cc.b.ck", "CLAN", mf.x(556.0f), mf.y(812.0f), mul_alpha(kCaption, a), mf.font(13.0f), caps_face_, 700, 0, 0, 1, kZ + 4);
    const std::string csect = clan_sect_line(v.clan);
    canvas.text("cc.b.cv", csect.c_str(), mf.x(556.0f), mf.y(846.0f), mul_alpha(kMuted, a), mf.font(18.0f), text_face_, 400, BLSE_FONT_ITALIC, 0,
                1, kZ + 4);
}

// ---- input

CreationAction CreationUI::on_hud_click(const char* idc) {
    if (!idc) return {};
    const std::string id = idc;
    if (esc_open_) {
        if (id == "cc.esc.cont" || id == "cc.esc.bg") { esc_open_ = false; return {}; }
        if (id == "cc.esc.mcm")  { esc_open_ = false; return {CreationAction::Kind::OpenMcm, "", 0}; }
        if (id == "cc.esc.menu") { esc_open_ = false; return {CreationAction::Kind::MainMenu, "", 0}; }
        if (id == "cc.esc.quit") { esc_open_ = false; return {CreationAction::Kind::Quit, "", 0}; }
        return {};
    }
    if (starts(id, "cc.tp.")) return trait_step(id.substr(6), +1);
    if (starts(id, "cc.tm.")) return trait_step(id.substr(6), -1);
    if (starts(id, "cc.tc.")) {
        const std::string rest = id.substr(6);
        const size_t dot = rest.rfind('.');
        if (dot == std::string::npos) return {};
        const std::string stat = rest.substr(0, dot);
        const int k = std::atoi(rest.c_str() + dot + 1);
        const int cur = value_of(last_view_, stat);
        if (cur < 0) return {};
        focus_stat_ = stat;
        if (k > cur) {
            const int pool = pool_for(last_view_, stat);
            if (pool == 0) return trait_step(stat, +1);  // refused, with the message
            undo_.push_back({stat, cur});
            return {CreationAction::Kind::Dot, stat, pool > 0 ? std::min(k, cur + pool) : k};
        }
        const int target = std::max(base_of(stat), k == cur ? cur - 1 : k);
        if (target >= cur) return trait_step(stat, -1);
        undo_.push_back({stat, cur});
        return {CreationAction::Kind::Dot, stat, target == cur - 1 ? cur : target};
    }
    if (starts(id, "cc.tr.")) {
        focus_stat_ = id.substr(6);
        return {CreationAction::Kind::Info, focus_stat_, 0};
    }
    const auto it = hits_.find(id);
    if (it == hits_.end()) return {};
    CreationAction act = it->second;
    if (act.kind == CreationAction::Kind::None && act.arg == "undo") {
        while (!undo_.empty()) {
            const auto u = undo_.back();
            undo_.pop_back();
            const int cur = value_of(last_view_, u.first);
            if (cur >= 0 && cur != u.second) {
                focus_stat_ = u.first;
                return {CreationAction::Kind::Dot, u.first, u.second};
            }
        }
        return {};
    }
    if (act.kind == CreationAction::Kind::Step) set_step(static_cast<Step>(std::clamp(act.value, 0, kStepCount - 1)));
    else if (act.kind == CreationAction::Kind::SkipIntro) skip_intro_ = !skip_intro_;
    else if (act.kind == CreationAction::Kind::AutoSpend || act.kind == CreationAction::Kind::Reset ||
             act.kind == CreationAction::Kind::Clan || act.kind == CreationAction::Kind::History) undo_.clear();
    return act;
}

CreationAction CreationUI::on_hud_hover(const char* id) {
    hovered_ = (id && (hits_.count(id) || starts(id, "cc.tc.") || starts(id, "cc.tp.") || starts(id, "cc.tm.") || starts(id, "cc.tr.") || starts(id, "cc.esc."))) ? id : "";
    if (hovered_.empty()) return {};
    if (esc_open_) {
        if (hovered_ == "cc.esc.cont") esc_sel_ = 0;
        else if (hovered_ == "cc.esc.mcm") esc_sel_ = 1;
        else if (hovered_ == "cc.esc.menu") esc_sel_ = 2;
        else if (hovered_ == "cc.esc.quit") esc_sel_ = 3;
        hot(hovered_);
        return {};
    }
    if (starts(hovered_, "cc.a")) origin_focus_ = -1;  // the mouse takes over from the keyboard
    const std::string ts = trait_of_id(hovered_);
    if (!ts.empty()) focus_stat_ = ts;  // the mouse and the keyboard share one active row
    hot(hovered_);
    const auto it = hits_.find(hovered_);
    if (it != hits_.end() && it->second.kind == CreationAction::Kind::Info) return {CreationAction::Kind::Info, it->second.arg, 0};
    return {};
}

CreationAction CreationUI::on_key(const char* keyc) {
    if (!keyc) return {};
    const std::string k = lower(keyc);
    if ((last_mode_ == CreationView::Mode::Wizard || (last_mode_ == CreationView::Mode::Sheet && !last_view_.acc_open))) {
        if (k == "escape") {
            esc_open_ = !esc_open_;
            if (esc_open_) esc_sel_ = 0;
            return {};
        }
        if (esc_open_) {
            if (k == "w" || k == "uparrow") {
                esc_sel_ = (esc_sel_ + 3) % 4;
            } else if (k == "s" || k == "downarrow") {
                esc_sel_ = (esc_sel_ + 1) % 4;
            } else if (k == "enter" || k == "return" || k == "space" || k == "e") {
                const int sel = esc_sel_;
                esc_open_ = false;
                if (sel == 1) return {CreationAction::Kind::OpenMcm, "", 0};
                if (sel == 2) return {CreationAction::Kind::MainMenu, "", 0};
                if (sel == 3) return {CreationAction::Kind::Quit, "", 0};
            }
            return {};
        }
    }
    if (last_mode_ == CreationView::Mode::Wizard) {
        // The origin cards: A/D look at one (lifting the spoiler veil); the number keys choose (the game's own).
        const int n = std::min(3, static_cast<int>(last_view_.answers.size()));
        if (last_view_.question_number > 0 || n == 0) return {};
        const bool l = k == "a" || k == "leftarrow", r = k == "d" || k == "rightarrow";
        if (!l && !r) return {};
        origin_focus_ = origin_focus_ < 0 ? (r ? 0 : n - 1) : std::clamp(origin_focus_ + (r ? 1 : -1), 0, n - 1);
        hovered_ = "cc.a" + std::to_string(origin_focus_);
        return {};
    }
    if (last_mode_ != CreationView::Mode::Sheet || last_view_.acc_open) return {};
    const CreationView& v = last_view_;
    const std::vector<Step> st = steps(v);
    int idx = 0;
    while (idx < static_cast<int>(st.size()) && st[static_cast<size_t>(idx)] != step_) ++idx;
    if (k == "q" || k == "e") {
        const int to = std::clamp(idx + (k == "q" ? -1 : 1), 0, static_cast<int>(st.size()) - 1);
        if (to == idx) return {};
        set_step(st[static_cast<size_t>(to)]);
        return {CreationAction::Kind::Step, "", static_cast<int>(st[static_cast<size_t>(to)])};
    }
    const bool up = k == "w" || k == "uparrow", down = k == "s" || k == "downarrow";
    const bool left = k == "a" || k == "leftarrow", right = k == "d" || k == "rightarrow";
    auto pick = [&](const std::vector<std::string>& list, const std::string& cur, int dir) -> std::string {
        if (list.empty()) return "";
        int i = 0;
        while (i < static_cast<int>(list.size()) && trim(list[static_cast<size_t>(i)]) != trim(cur)) ++i;
        if (i >= static_cast<int>(list.size())) i = dir > 0 ? -1 : 0;
        return list[static_cast<size_t>(std::clamp(i + dir, 0, static_cast<int>(list.size()) - 1))];
    };
    if (step_ == kClan && (up || down)) {
        const std::string to = pick(v.clans, v.clan, down ? 1 : -1);
        if (!to.empty() && trim(to) != trim(v.clan)) { undo_.clear(); return {CreationAction::Kind::Clan, to, 0}; }
    } else if (step_ == kIdentity) {
        if (up || down) {
            const std::string to = pick(v.histories, v.history, down ? 1 : -1);
            if (!to.empty() && trim(to) != trim(v.history)) { undo_.clear(); return {CreationAction::Kind::History, to, 0}; }
        } else if ((left || right) && v.genders.size() >= 2) {
            const std::string to = pick(v.genders, v.gender, right ? 1 : -1);
            if (!to.empty() && trim(to) != trim(v.gender)) return {CreationAction::Kind::Gender, to, 0};
        }
    } else if (step_ == kTraits) {
        const auto cols = trait_columns(v);
        int c = 0, r = 0;
        bool found = false;
        for (size_t ci = 0; ci < cols.size() && !found; ++ci)
            for (size_t ri = 0; ri < cols[ci].size(); ++ri)
                if (cols[ci][ri] == focus_stat_) { c = static_cast<int>(ci); r = static_cast<int>(ri); found = true; break; }
        if (!found) {
            focus_stat_ = cols[0].empty() ? "" : cols[0][0];
            if (up || down || k == "tab") return {CreationAction::Kind::Info, focus_stat_, 0};
        }
        if (up || down) {
            r = std::clamp(r + (down ? 1 : -1), 0, static_cast<int>(cols[static_cast<size_t>(c)].size()) - 1);
            focus_stat_ = cols[static_cast<size_t>(c)][static_cast<size_t>(r)];
            return {CreationAction::Kind::Info, focus_stat_, 0};
        }
        if (k == "tab") {
            c = (c + 1) % 3;
            r = std::min(r, static_cast<int>(cols[static_cast<size_t>(c)].size()) - 1);
            if (r >= 0) focus_stat_ = cols[static_cast<size_t>(c)][static_cast<size_t>(r)];
            return {CreationAction::Kind::Info, focus_stat_, 0};
        }
        if ((left || right) && !focus_stat_.empty()) return trait_step(focus_stat_, right ? 1 : -1);
        if (k == "z") {
            hits_["cc.undo"] = {CreationAction::Kind::None, "undo", 0};
            return on_hud_click("cc.undo");
        }
    }
    return {};
}

} // namespace giltui
