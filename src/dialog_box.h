#ifndef GILTUI_DIALOG_BOX_H
#define GILTUI_DIALOG_BOX_H

// GiltUI's dialogue box: replaces the game's (BLSE_HUD_PART_DIALOG hides it) with a gilt-cornered panel
// at the bottom of the screen. The NPC's line comes first (the reply the player
// gave last echoed above it), and the replies are numbered key caps (keys 1-4 still pick them; with
// the mouse a click does). Skill and Discipline replies carry a tag in the game's colours (muted to the
// palette) and their level as small diamonds. Data from BLSE dialog_state each frame.

#include "blse_api.h"
#include "ui_primitives.h"

#include <string>

namespace giltui {

// What the box shows: a copy of BLSE_DialogState (texts UTF-8).
struct DialogView {
    bool active = false;
    bool replies_shown = false;
    bool picked_shown = false;
    bool malkavian = false;
    int reply_count = 0;
    int reply_kind[4] = {};
    int reply_level[4] = {};
    int picked = -1;
    std::string npc_text;
    std::string replies[4];
    std::string picked_text;
};
DialogView dialog_view_from(const BLSE_DialogState& s);

// The tag shown before a reply of this kind (BLSE_DIALOG_REPLY_*), "" for none.
const char* dialog_kind_tag(int kind);
// The tag's colour (0xRRGGBBAA).
uint32_t dialog_kind_color(int kind);

class DialogPanel {
public:
    void set_fonts(const char* text_face, const char* caps_face) {
        if (text_face) text_face_ = text_face;
        if (caps_face) caps_face_ = caps_face;
    }
    void set_stylized_faces(const char* seduction, const char* intimidation,
                            const char* presence, const char* dominate, const char* madness) {
        if (seduction)    seduction_face_    = seduction;
        if (intimidation) intimidation_face_ = intimidation;
        if (presence)     presence_face_     = presence;
        if (dominate)     dominate_face_     = dominate;
        if (madness)      madness_face_      = madness;
    }
    void set_stylized_fonts(bool enabled) { stylized_fonts_ = enabled; }
    bool stylized_fonts() const { return stylized_fonts_; }

    // Each frame while a level runs (an inactive view fades the box out). Returns true while it shows.
    bool update_and_draw(UiCanvas& canvas, const DialogView& view, float dt);
    bool visible() const { return alpha_ > 0.001f; }
    // Keep the cursor active for the entire active conversation (never drop back to 3D mouselook
    // between NPC lines or after picking a reply, which would recenter the pointer, and allow LMB
    // anywhere on screen to skip voicelines).
    bool wants_cursor() const { return was_active_ && alpha_ > 0.001f; }

    // A click on a HUD element: the reply to pick (0-3), kSkip when clicking the box or screen while
    // the NPC is speaking (no replies shown), or -1 when it is not one of the box's.
    static constexpr int kSkip = 100;
    int on_hud_click(const char* id) const;
    void on_hud_hover(const char* id);
    void reset();

    // For tests and previews.
    int hovered() const { return hovered_; }
    const std::string& echo() const { return echo_; }

private:
    enum class Mode { None, Replies, Picked };

    void track(const DialogView& v, float dt);
    void resolve_reply_style(int kind, bool is_silent, const char*& out_face, int& out_flags,
                             float& out_ref_px, float& out_y_off) const;

    const char* text_face_ = "GiltUI Text";
    const char* caps_face_ = "GiltUI Caps";
    const char* seduction_face_    = theme::kFontDlgSeduction;
    const char* intimidation_face_ = theme::kFontDlgIntimidation;
    const char* presence_face_     = theme::kFontDlgPresence;
    const char* dominate_face_     = theme::kFontDlgDominate;
    const char* madness_face_      = theme::kFontDlgMadness;
    bool stylized_fonts_ = false;

    bool was_active_ = false;
    float alpha_ = 0.0f;
    float box_h_ = 0.0f;          // animated panel height, reference px (0 = not laid out yet)
    float npc_anim_ = 1.0f;       // seconds since the NPC's line changed (it fades in)
    float replies_anim_ = 1.0f;   // seconds since the replies changed (they fade in one after another)
    float others_fade_ = 1.0f;    // 1..0 the replies not picked, after a pick
    float echo_anim_ = 1.0f;      // seconds since the echo changed
    Mode mode_ = Mode::None;

    std::string npc_text_;
    std::string echo_;            // the reply the player gave last (shown above the NPC's answer)
    std::string shown_[4];        // the replies as offered (kept through the pick)
    int shown_kind_[4] = {};
    int shown_level_[4] = {};
    int shown_count_ = 0;
    std::string pick_text_;
    int picked_ = -1;             // the picked reply while its row shows
    bool pick_pending_ = false;   // picked; the NPC's answer has not come yet
    int hovered_ = -1;
    bool malkavian_ = false;
};

} // namespace giltui

#endif
