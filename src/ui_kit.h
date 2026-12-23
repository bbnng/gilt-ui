#ifndef GILTUI_UI_KIT_H
#define GILTUI_UI_KIT_H

// Pieces the menus and the dialogue box share: the centred 1920x1080 frame, text widths in reference
// pixels, atlas pieces, the gilt-cornered panel and key prompts.

#include "menu_chrome.h"
#include "ui_primitives.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

namespace giltui {

// Where the corner ornament's lines run inside its sprite.
constexpr float kCornerLineFrac = 9.0f / 182.0f;

// Aspect-ratio-safe centered 1920x1080 virtual coordinate frame.
// Keeps every menu element inside [0..1] on 16:9, 16:10, 4:3, 5:4, and 21:9 ultrawide displays,
// enforces an 11px minimum font floor at 720p, and maps normalized mouse coords back to 1920x1080.
struct MenuFrame {
    float w = 1920.0f;
    float h = 1080.0f;
    float fit = 1.0f;
    float ox = 0.0f;
    float oy = 0.0f;

    explicit MenuFrame(const UiViewport& vp) {
        w = static_cast<float>(std::max(1, vp.width));
        h = static_cast<float>(std::max(1, vp.height));
        const float menu_scale = std::clamp(vp.ui_scale, 0.70f, 1.08f);
        fit = std::min(w / 1920.0f, h / 1080.0f) * menu_scale;
        ox = (w - 1920.0f * fit) * 0.5f;
        oy = (h - 1080.0f * fit) * 0.5f;
    }

    float x(float px) const { return (ox + px * fit) / w; }
    float y(float py) const { return (oy + py * fit) / h; }
    float dw(float px) const { return (px * fit) / w; }
    float dh(float py) const { return (py * fit) / h; }
    // A thin line: its top on a whole pixel, and never thinner than one.
    float line_y(float py) const { return (std::round(oy + py * fit) + 0.25f) / h; }
    float line_h() const { return std::max(1.0f, std::round(fit)) / h; }

    // Menu sizes are letter (em) sizes, as the layout was designed; BLSE (GDI) takes the line box's
    // height, which for Cinzel / Cormorant is ~1.36 em, so without this all menu text came out ~27% small.
    static constexpr float kEmToCell = 1.36f;
    int font(float ref_px) const {
        int px = static_cast<int>(std::lround(ref_px * kEmToCell * fit));
        return std::clamp(px, 11, 96);
    }

    float to_ref_x(float norm_x) const { return (norm_x * w - ox) / fit; }
    float to_ref_y(float norm_y) const { return (norm_y * h - oy) / fit; }
};

// A small square button with a drawn + or -. (cx, cy): its middle; size: reference pixels. Box and sign
// sit on whole screen pixels around the same point, so the sign is exactly in the middle at any resolution
// (a font's + is not: its place depends on the font).
void draw_step_button(UiCanvas& canvas, const MenuFrame& mf, const char* id, bool plus, float cx, float cy, float size,
                      uint32_t fill, uint32_t border, uint32_t sign, float corner, int z, bool in_menus = false,
                      const ClipRect& clip = {});

// Width of a text in reference pixels (an estimate before the first frame, when BLSE can't measure).
float text_w_ref(const UiCanvas& canvas, const MenuFrame& mf, const char* str, int size_px,
                 const char* face, int weight, int flags = 0);
// The pixel size for a text of `size` that has only `room` (reference pixels) in one line: smaller letters
// where a translation is longer than the English, down to about half.
int fit_px(const UiCanvas& canvas, const MenuFrame& mf, const char* str, float size, const char* face, int weight,
           float room, int flags = 0);

// The columns of an item list with the same empty space between each two: every column is as wide as its
// widest entry, and what is left of the row is shared out evenly. Measured over the whole list, so
// scrolling moves nothing, and kept while the player types in the search box.
class ListColumns {
public:
    static constexpr int kMax = 5;
    static constexpr float kMinGap = 28.0f; // room for the sort arrow
    // `list` tells lists apart (category, buying or selling).
    void begin(int list, bool searching);
    void fit(int col, const UiCanvas& canvas, const MenuFrame& mf, const char* str, int size_px, const char* face, int weight = 400);
    void skip(int col) { skipped_[col] = true; }
    // Places the columns 0..n-1 between x0 and x1 (reference pixels). False if they do not fit with
    // kMinGap between them: the first column (the names) is cut short then.
    bool place(int n, float x0, float x1);
    float left(int col) const { return left_[col]; }
    float right(int col) const { return right_[col]; }
    float gap() const { return gap_; }
    // False while a width is only an estimate (BLSE could not measure yet): measure again next frame.
    bool measured() const { return measured_; }

private:
    int list_ = -1;
    bool keep_ = false;
    bool measured_ = false;
    float width_[kMax] = {}, left_[kMax] = {}, right_[kMax] = {};
    bool skipped_[kMax] = {};
    float gap_ = kMinGap;
};

// One piece of the menu chrome atlas (menu_chrome.h), optionally mirrored.
void draw_chrome(UiCanvas& canvas, const char* id, const chrome::AtlasUv& uv,
                 float x, float y, float w, float h, uint32_t tint, int z,
                 bool mirror_x = false, bool mirror_y = false, const ClipRect& clip = {});

// A panel: soft shadow, a dark body that deepens toward the bottom, a faint hairline border and the
// gilt corner ornaments (corner_px: their size in reference pixels).
void draw_panel_frame(UiCanvas& canvas, const MenuFrame& mf, const char* prefix,
                      float x, float y, float w, float h, float alpha, int z, float corner_px = 88.0f);

// A key cap sized to its key name, and what the key does, starting at x (reference px). `hit_id`
// (optional) makes the whole prompt clickable. Returns where the next prompt can start.
float draw_key_prompt(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, const char* hit_id,
                      const char* key, const char* label, float x, float cy, float alpha,
                      bool enabled, bool hovered, const char* text_face, int z);

// The ruby pip strip (atlas pips): `value` of `max_pips` filled, square cells pip_h_ref tall. Points beyond
// max_pips turn the first pips gold.
void draw_pips(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x, float y, float pip_h_ref,
               int value, int max_pips, float alpha, int z, bool pending = false);
// Ruby pips with additional glowing-gold staged pips (`base_val` crimson + `staged_val` gold).
void draw_pips_staged(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x, float y, float pip_h_ref,
                      int base_val, int staged_val, int max_pips, float alpha, int z);
// An ornamented gilt rail from x0 to x1 (normalized) centred on cy, h_px reference pixels tall, with the
// ruby boss in the middle if asked.
void draw_flat_rail(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, float x0, float x1, float cy,
                    float h_px, bool with_boss, float alpha, int z);
// A square key cap with its key name, centred on (cx, cy) normalized; size_u reference pixels.
void draw_keycap(UiCanvas& canvas, const MenuFrame& mf, const char* prefix, const char* label,
                 float cx, float cy, float size_u, float alpha, int z,
                 const char* font_display, bool clickable = false);

// Custom per-clan wax seal sprite path (intact or cracked/broken), falling back to generic Ankh.
const char* clan_seal_path(const char* clan_name, bool broken = false);

} // namespace giltui

#endif
