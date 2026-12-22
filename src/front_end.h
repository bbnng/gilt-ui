#ifndef GILTUI_FRONT_END_H
#define GILTUI_FRONT_END_H

// GiltUI's main menu, Esc menu and loading screen.
//
// The pictures come from BLSE's menu_backdrop (drawn in place of the game menu's 3D scene and the
// loading screen's art, under the game's own dialogs): the main menu picture for the game menu, a
// random one of the loading pictures per load. Over them GiltUI draws (HUD overlay, shown over
// menus): the title and its own button list for the game menu (the game's buttons are hidden and
// pressed for it, so their labels, order and actions stay the game's own), and the tip and a loading
// bar for the loading screen. While a dialog is open over the game menu (Options, Load Game, ...) only
// the picture stays. Menus and loading screens have no game frames: drawn at blse.ui_frame.

#include "blse_api.h"
#include "ui_primitives.h"

#include <string>
#include <vector>

namespace giltui {

struct FrontButton {
    std::string path;   // the game's button (menu_press target)
    std::string label;  // its text
    float y = 0.0f;     // its position in the game's layout (ordering)
};

struct DialogActionButton {
    bool active = false;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; // screen pixels
    std::string label;
};

struct DialogFrameRect {
    bool valid = false;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; // screen pixels
    float sep_y = 0.0f;                           // header divider Y relative to dialog top (px)
    std::string title;                            // dialog title (drawn centered between top border and divider)
    DialogActionButton action;                    // intercepted transition button (e.g. Load Game / Okay)
};

struct FrontView {
    enum class Mode { None, Menu, Loading };
    Mode mode = Mode::None;
    bool in_level = false;       // the Esc menu (a level runs behind it)
    bool pause_blur = false;     // blurred live 3D world + corner vignette behind Esc menu
    bool dialog_over = false;    // a game dialog is open over the game menu
    DialogFrameRect dialog_rect; // bounds of the topmost open VGUI dialog (for corner ornaments)
    std::vector<FrontButton> buttons;
    std::string tip;             // loading screen: the game's tip text
    int progress = 0;            // loading screen: 0..100
};

// One record of BLSE menu_panels: path, class, visible, x, y, w, h, label, text, kind, image, command.
struct PanelRecord {
    std::string path, cls, text, kind;
    bool visible = false;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; // in the parent, as the game lays it out
};
std::vector<PanelRecord> parse_menu_panels(const char* data, size_t size);

class FrontEnd {
public:
    void set_fonts(const char* text_face, const char* caps_face) {
        if (text_face) text_face_ = text_face;
        if (caps_face) caps_face_ = caps_face;
    }
    // Draws the view (nothing for Mode::None). Returns true if anything was drawn.
    bool draw(UiCanvas& canvas, const FrontView& view, float dt);
    void reset();

    // Input. on_hud_click returns the index of the button clicked (-1 none); on_key the button to press
    // for Enter (-1 none) after moving the focus with the arrow keys.
    int on_hud_click(const char* id) const;
    void on_hud_hover(const char* id);
    int on_key(const char* key, int button_count);
    int focused() const { return focus_; }

private:
    void draw_menu(UiCanvas& canvas, const FrontView& v, float dt);
    void draw_loading(UiCanvas& canvas, const FrontView& v, float dt);

    const char* text_face_ = "GiltUI Text";
    const char* caps_face_ = "GiltUI Caps";
    FrontView::Mode last_mode_ = FrontView::Mode::None;
    float appear_ = 0.0f;          // 0..1 fade-in of the current screen's own elements
    float t_ = 0.0f;               // seconds since the current screen appeared (capped)
    float hot_[16] = {};           // per-button hover glow
    int hovered_ = -1;
    int focus_ = -1;               // keyboard focus (follows the mouse)
    bool dlg_act_hovered_ = false;
    float shown_progress_ = 0.0f;  // the loading bar, eased toward the engine's value
};

} // namespace giltui

#endif
