#ifndef GILTUI_CREATION_H
#define GILTUI_CREATION_H

// Character creation ("The Embrace"): GiltUI's flow drawn over the game's creation
// screens, in the same chrome as GiltUI's menus (gilt-clasped smoked panels, ornamented rails, bold
// tracked tabs, key caps). The questionnaire (screen character_creation) is covered entirely and
// answered with its number keys; on the character sheet (screen character) the game's panels are
// hidden and pressed for the player, and its 3D model stays on the right over the stage picture.

#include "front_end.h"
#include "ui_primitives.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace giltui {

struct CreationTraitDef {
    const char* stat;   // the game's name ("strength", "academics", ...)
    const char* label;  // shown
    int group;          // 0 physical, 1 social, 2 mental, 3 talents, 4 skills, 5 knowledges, 6 disciplines
};
extern const CreationTraitDef kCreationTraits[];
extern const int kCreationTraitCount;      // attributes and abilities
extern const char* const kDisciplineNames[11];
extern const char* const kDisciplineLabels[11];

// A feat (the game's derived skill checks) and the two traits it adds up, as the Character menu shows them.
struct CreationFeatDef {
    const char* label;
    const char* a;  // trait (stat name)
    const char* b;  // trait or discipline (stat name)
};
extern const CreationFeatDef kCreationFeats[14];

struct CreationView {
    enum class Mode { None, Wizard, Sheet };
    Mode mode = Mode::None;

    // The questionnaire: the pop-up's name (BLSE chargen_step), its text and answers.
    std::string step;
    std::string question;
    std::vector<std::string> answers;
    int question_number = 0;  // 0: the first pop-up (origin), else the questions answered + 1
    bool confirm = false;     // a yes/no pop-up of the creation screens (leaving it, ...), not a question

    // The sheet.
    std::string name;  // the game's name field
    std::string clan, gender, history;
    std::vector<std::string> clans, genders, histories;
    std::string base_title, base_text;  // the Base page's description (the chosen clan / history)
    std::string trait_title, trait_text;  // the Sheet page's description of the last trait asked for
    std::string info_stat;                // ... which trait that was
    int pool_attr[4] = {-1, -1, -1, -1};  // total, physical, social, mental (points left; -1 unknown)
    int pool_abil[4] = {-1, -1, -1, -1};  // total, talents, skills, knowledges
    int pool_disc = -1;
    std::vector<std::string> disciplines;  // the clan's (the sheet's visible ones)
    std::map<std::string, int> values;     // stat -> dots (from the world poll)
    bool values_known = false;
    bool have_acc = false;                 // Advanced Character Creation is loaded
    bool acc_open = false;                 // ... and its studio is open (GiltUI shows only its header)
    bool name_focus = false;               // the name field has the keyboard (its well was clicked)
    int can_accept = -1;                   // -1 unknown (offline tests), 0 game not ready, 1 game accepts
};

// What the player asked for; giltui.cpp carries it out through the game's panels.
struct CreationAction {
    enum class Kind { None, Answer, Clan, Gender, History, Dot, Info, AutoSpend, Reset, Accept, Cancel, SkipIntro, Step,
                      Appearance, Denied, OpenMcm, MainMenu, Quit };
    Kind kind = Kind::None;
    std::string arg;
    int value = 0;  // Dot: the value to go to (the current value itself takes one point back)
};

class CreationUI {
public:
    enum Step { kClan = 0, kIdentity, kTraits, kAppearance, kBegin, kStepCount };

    void set_fonts(const char* text_face, const char* caps_face) { text_face_ = text_face; caps_face_ = caps_face; }
    // Draws (in_menus) and returns false when there is nothing to show (mode None).
    bool draw(UiCanvas& canvas, const CreationView& view, float dt);
    void reset();

    CreationAction on_hud_click(const char* id);
    CreationAction on_hud_hover(const char* id);
    // Keys while the sheet shows (lower case BLSE names: "w", "uparrow", "tab", ...); none while a text
    // field has the keyboard.
    CreationAction on_key(const char* key);
    Step step() const { return step_; }
    void set_step(Step s);
    // Where GiltUI's name input sits on the Identity step (reference px; w 0 elsewhere).
    void name_field_rect(float& x, float& y, float& w, float& h) const;
    bool skip_intro() const { return skip_intro_; }
    bool esc_menu_open() const { return esc_open_; }
    void close_esc_menu() { esc_open_ = false; }
    void toggle_esc_menu() { esc_open_ = !esc_open_; esc_sel_ = 0; }

private:
    void draw_wizard(UiCanvas& canvas, const CreationView& v, float a);
    void draw_esc_menu(UiCanvas& canvas, float a);
    void draw_origin(UiCanvas& canvas, const CreationView& v, float a);
    void draw_question(UiCanvas& canvas, const CreationView& v, float a);
    void draw_header(UiCanvas& canvas, const CreationView& v, float a);
    void draw_folio_footer(UiCanvas& canvas, const CreationView& v, float a);
    void draw_clan(UiCanvas& canvas, const CreationView& v, float a);
    void draw_identity(UiCanvas& canvas, const CreationView& v, float a);
    void draw_traits(UiCanvas& canvas, const CreationView& v, float a);
    void draw_appearance(UiCanvas& canvas, const CreationView& v, float a);
    void draw_begin(UiCanvas& canvas, const CreationView& v, float a);
    void draw_bottom_bar(UiCanvas& canvas, const CreationView& v, float a);
    void draw_button(UiCanvas& canvas, const char* id, const char* label, float x, float cy, float w, float h, bool primary,
                     bool enabled, float a);
    void draw_trait_row(UiCanvas& canvas, const CreationView& v, const std::string& stat, const char* label,
                        const char* icon, float x, float cy, float a);
    void draw_cells(UiCanvas& canvas, const char* prefix, const std::string& stat, int value, int base, int preview,
                    float x, float cy, float cell_w, float cell_h, float a, bool clickable);
    void draw_drops(UiCanvas& canvas, const std::string& pool, int left, int total, float x, float cy, float a);
    float hot(const std::string& id);
    void add_hit(const std::string& id, CreationAction act) { hits_[id] = std::move(act); }
    std::vector<std::string> missing(const CreationView& v) const;
    int value_of(const CreationView& v, const std::string& stat) const;
    int base_of(const std::string& stat) const;
    int pool_for(const CreationView& v, const std::string& stat) const;  // points left where `stat` spends
    std::string pool_name(const std::string& stat) const;
    int pool_spent(const CreationView& v, const std::string& stat) const;
    int hover_target(const CreationView& v, const std::string& stat) const;  // the value a click where the mouse is would give (-1: none)   // points spent above base in `stat`'s pool
    CreationAction trait_step(const std::string& stat, int dir);           // +1 buys, -1 sells one point
    std::vector<Step> steps(const CreationView& v) const;
    std::vector<std::vector<std::string>> trait_columns(const CreationView& v) const;  // keyboard grid on Traits

    const char* text_face_ = "GiltUI Text";
    const char* caps_face_ = "GiltUI Caps";
    CreationView::Mode last_mode_ = CreationView::Mode::None;
    CreationView last_view_;
    Step step_ = kClan;
    float appear_ = 0.0f, step_t_ = 0.0f, clock_ = 0.0f;
    std::string hovered_;
    std::map<std::string, float> hot_;
    std::map<std::string, CreationAction> hits_;  // hit ids -> what they do (rebuilt every frame)
    bool skip_intro_ = false;
    std::string focus_stat_;                       // the keyboard's trait on Traits
    std::vector<std::pair<std::string, int>> undo_; // (stat, value before) of each change, newest last
    std::string hint_;                             // a short message in the trait detail (out of points, ...)
    float hint_t_ = 0.0f;
    std::string shake_pool_;                       // the pool that just refused a point
    float shake_t_ = 0.0f;
    std::map<std::string, float> drop_fill_;       // pool -> shown points (eased toward the real count)
    std::map<std::string, std::string> trait_desc_; // stat -> the game's description, once seen
    std::map<std::string, std::string> base_desc_;  // clan / history name (upper case) -> its description, once seen
    std::string base_text_for(const CreationView& v, const std::string& name) const;
    int origin_focus_ = -1;                        // the origin card the keyboard points at
    bool name_seeded_ = false;                     // the name input got the game's name (once per visit)
    bool esc_open_ = false;                        // Esc modal menu open over Character Creation
    float esc_alpha_ = 0.0f;
    int esc_sel_ = 0;
};

// The sheet's pool heading ("Social(2)" -> 2, "Physical" -> 0, "" -> -1).
int creation_pool_from_heading(const std::string& text);
// "1. Answer a series of..." -> "Answer a series of..."; "<<< SPOILERS >>>" and a closing "?" removed.
std::string creation_clean_answer(const std::string& text);
// A feat's value from the trait values (missing traits count 0).
int creation_feat_value(const CreationFeatDef& f, const std::map<std::string, int>& values);

} // namespace giltui

#endif
