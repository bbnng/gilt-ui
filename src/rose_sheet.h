#ifndef GILTUI_ROSE_SHEET_H
#define GILTUI_ROSE_SHEET_H

#include "menu_data.h"
#include "ui_primitives.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace giltui {

// The character sheet as a stained-glass rose window ("Menu" stained_glass_sheet, experimental). Every
// point of a stat is one pane that is lit; Humanity is the light behind the glass. rose_art.h says
// where everything is in the pictures.
class RoseSheet {
public:
    enum class Kind { Clan, Attribute, Ability, Discipline, Humanity, Masquerade };
    struct Selection {
        Kind kind = Kind::Clan;
        int index = 0; // in the order of kAttributeDefs / kAbilityDefs / kDisciplineDefs
        bool operator==(const Selection& o) const { return kind == o.kind && index == o.index; }
        bool operator!=(const Selection& o) const { return !(*this == o); }
    };
    struct Page {
        const MenuSnapshot* snap = nullptr;
        const MenuCatalog* catalog = nullptr;
        const TraitRules* rules = nullptr; // how high each trait goes
        const char* clan = "";          // the clan's name
        std::string place;              // where the character is
        const char* font_display = "";
        const char* font_text = "";
        const char* font_caps = "";     // capitals with air between them
        const char* tab_does = "Back";  // what Tab does on this page
        const std::string* hovered = nullptr;
        bool as_list = false;           // the plain list, while Alt is held
        bool still = false;             // no movement (previews)
    };

    static const char* const kPictures[5]; // for hud_prepare_image

    // The page fills the whole height, so a menu scale above 1 would push its edges off the screen.
    static UiViewport frame(UiViewport vp) {
        vp.ui_scale = std::min(vp.ui_scale, 1.0f);
        return vp;
    }

    // The page was opened: the panes light up one after another, the clan is selected.
    void open();
    void draw(UiCanvas& canvas, const Page& page, float alpha, float dt);
    // Selects what is at a point (1080p reference pixels). True if that changed the selection.
    bool point_at(const MenuSnapshot& snap, float x, float y);
    // Moves the selection: 'w', 'a', 's' or 'd'. True if it changed.
    bool move(const MenuSnapshot& snap, char key);
    Selection selected() const { return sel_; }

    // The disciplines shown (at most five), as indices of kDisciplineDefs.
    static std::vector<int> shown_disciplines(const MenuSnapshot& snap);

private:
    const MenuCatalog* catalog_ = nullptr; // of the page drawn last: which feats a trait counts for
    Selection sel_;
    Selection focus_;          // what focus_anim_ belongs to
    float focus_anim_ = 1.0f;  // 0..1 since the selection changed
    float level_[21] = {};     // how bright each stat is shown now: what is not meant steps back
    float rose_level_ = 1.0f;  // the whole window, while something beside it is selected
    float swell_ = 0.0f;       // Humanity is selected: its light grows
    float time_ = 0.0f;        // seconds since the page was opened
    float haze_ = 0.0f;        // the smoke's own clock: it goes on where it was
    int seen_[21] = {};        // the points shown last time, to let new ones flare up
    bool have_seen_ = false;
    std::string seen_name_;
    int flare_from_[21] = {};  // the points from here on are new
};

} // namespace giltui

#endif
