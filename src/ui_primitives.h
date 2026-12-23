#ifndef GILTUI_UI_PRIMITIVES_H
#define GILTUI_UI_PRIMITIVES_H

#include "blse_api.h"
#include "ui_theme.h"
#include "vial_housing.h"
#include <cstdint>
#include <string>
#include <vector>

namespace giltui {

// Converts 1080p reference pixels into BLSE normalized screen coordinates (0..1),
// preserving physical proportions on 4:3, 16:9, 16:10, and 21:9 ultrawide displays.
struct UiViewport {
    int width = 1920;
    int height = 1080;
    float ui_scale = 1.0f;

    void update(int w, int h) {
        if (w > 0 && h > 0) {
            width = w;
            height = h;
        }
    }

    float scale() const { return (static_cast<float>(height) / 1080.0f) * ui_scale; }
    float aspect() const { return width > 0 ? static_cast<float>(height) / static_cast<float>(width) : (9.0f / 16.0f); }

    // Reference 1080p pixel offsets -> normalized screen fractions.
    float rx(float px) const { return (px * scale()) / static_cast<float>(width); }
    float ry(float px) const { return (px * scale()) / static_cast<float>(height); }

    // Anchored helpers (left/top directly via rx/ry; right/bottom pinned to edges on ultrawide).
    float from_right(float px_from_right) const { return 1.0f - rx(px_from_right); }
    float from_bottom(float px_from_bottom) const { return 1.0f - ry(px_from_bottom); }

    int font_px(float ref_px) const {
        int px = static_cast<int>(std::lround(ref_px * scale()));
        if (px < 8) px = 8;
        if (px > 96) px = 96;
        return px;
    }

    int line_px(float ref_px) const {
        int px = static_cast<int>(std::lround(ref_px * scale()));
        if (px < 1) px = 1;
        if (px > 32) px = 32;
        return px;
    }
};

struct ClipRect {
    bool enabled = false;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

// Text laid along a circle (see blse_api.h, hud_text_arc). radius: a part of the screen height.
struct TextArc {
    float radius = 0.0f;
    float angle = 0.0f;
    float spacing = 0.0f;
    bool inside = false;
};

// A horizontal test tube: flat open end with a gilt lip on the left, rounded glass dome on the
// right. The fluid inside is animated: its leading surface ripples and sloshes, bubbles rise and
// pop, and two caustic layers drift in opposite directions.
struct VialBarSpec {
    float x = 0.0f;            // Tube left edge (normalized)
    float cy = 0.0f;           // Centerline Y
    float w = 0.0f;            // Tube length including the dome (normalized)
    float h = 0.0f;            // Tube outer height (normalized)
    float value = 1.0f;        // 0..1 active fluid fill
    float trail = 1.0f;        // 0..1 delayed drain/damage trail
    float alpha = 1.0f;
    float pulse = 0.0f;
    float time = 0.0f;         // Seconds; drives ripples, bubbles and caustics
    float slosh = 0.0f;        // 0..1 extra surface motion after the level changes (decays)
    float wave_px = 1.5f;      // Idle ripple amplitude of the fluid surface, 1080p pixels
    float wave_speed = 1.0f;   // Ripple speed (lower = thicker liquid)
    int bubbles = 4;           // Bubble slots (0..8)
    uint32_t body_color = theme::kIvoryBot;  // The liquid where it is deepest (the middle of the tube)
    uint32_t rim_color = theme::kIvoryTop;   // Light through the thin layer along the walls
    uint32_t shimmer_tint = 0xFFF4DCFFu;
    uint32_t meniscus_color = 0xFFF8E6D0u;
    uint32_t bubble_color = 0xFFFFFFA0u;
    uint32_t trail_color = theme::kTrailIvory;
    uint32_t cap_color = theme::kGilt;
    int z_base = theme::kZHudBase;
    bool flip_x = false;       // Mirror housing & fill right-to-left (for right-side HUD placement)
    bool flip_y = false;       // Mirror housing vertically
    // A pre-lit brass housing. When set, x is the housing's left end,
    // w and h are ignored (the fluid fills the housing's glass window) and the housing image is
    // drawn on top of the fluid.
    const VialHousing* housing = nullptr;
};

struct MedallionSpec {
    float cx = 0.0f;
    float cy = 0.0f;
    float alpha = 1.0f;
    float scale = 1.0f;        // For subtle end-fade shrink
    bool active = false;       // True when discipline is currently active (glow on)
    float breath = 0.0f;       // -1..1 sinusoidal breathing phase
    bool has_duration = false; // Only draw duration arc when real timing is known
    float remaining = 1.0f;    // 0..1 remaining fraction
    int level = 0;             // 1..5 level diamonds along upper bezel
    uint32_t tint = 0xE8D8B0FFu;
    const char* sprite_path = nullptr;
    const char* caption = nullptr; // Tracked uppercase Cinzel label (or nullptr)
    const char* font_display = theme::kFontDisplayPrimary;
    int z_base = theme::kZHudBase;
};

// Retained, frame-diffed wrapper over BLSE 0.8's AA D3D9 HUD primitives.
class UiCanvas {
public:
    UiCanvas() = default;

    void attach(const BLSE_HostAPI* host) {
        if (host_ != host) {
            host_ = host;
            invalidate_measure_cache();
        }
    }
    bool ready() const { return host_ != nullptr && host_->hud_box != nullptr && host_->hud_set != nullptr; }
    bool has_aa_primitives() const;

    void begin_frame(const UiViewport& vp);
    void end_frame();
    void clear_all();
    void invalidate_measure_cache() const;

    // When on, text with valign = 1 is centred on its letters rather than on GDI's line box (whose top
    // is much taller than its bottom in some faces: Cormorant sat ~0.1 em lower than Cinzel).
    void set_optical_center(bool on) { optical_center_ = on; }
    // When on, every element is also drawn over game screens (BLSE hud_in_menus): for the dialogue box,
    // which BLSE counts as a game screen.
    void set_force_in_menus(bool on) { force_in_menus_ = on; }
    // Local 2D affine layout transform applied to all primitives drawn while active (used by LayoutConfig).
    void set_transform(bool active, float anchor_x, float anchor_y, float dx_norm, float dy_norm, float scale) {
        tx_active_ = active;
        tx_ax_ = anchor_x;
        tx_ay_ = anchor_y;
        tx_dx_ = dx_norm;
        tx_dy_ = dy_norm;
        tx_scale_ = scale;
    }
    void get_transform(bool& active, float& ax, float& ay, float& dx, float& dy, float& scale) const {
        active = tx_active_; ax = tx_ax_; ay = tx_ay_; dx = tx_dx_; dy = tx_dy_; scale = tx_scale_;
    }

    const UiViewport& viewport() const { return vp_; }
    size_t active_element_count() const { return elements_.size(); }
    size_t last_frame_updates() const { return frame_updates_; }

    bool image_size(const char* path, int& w, int& h) const;
    bool measure_text(const char* str, int size_px, const char* face, int weight, int flags,
                      float& w, float& h, float max_width = 0.0f, float line_spacing = 1.0f) const;

    // Low-level retained primitives (automatically diffed & garbage-collected).
    void box(const char* id, float x, float y, float w, float h,
             uint32_t color, uint32_t border = 0, int z = theme::kZHudBase,
             float corner_radius = 0.0f, uint32_t grad_color2 = 0, int grad_dir = BLSE_GRADIENT_NONE,
             bool in_menus = false, const ClipRect& clip = {});

    void line(const char* id, float x0, float y0, float x1, float y1,
              uint32_t color, int width = 1, int z = theme::kZHudOrnament,
              bool in_menus = false);

    void polygon(const char* id, const float* xy, size_t count,
                 uint32_t color, uint32_t border = 0, bool strip = false,
                 int z = theme::kZHudBase, bool in_menus = false);

    void circle(const char* id, float cx, float cy, float radius,
                uint32_t color, uint32_t border = 0, int z = theme::kZHudOrnament,
                bool in_menus = false);

    void ring(const char* id, float cx, float cy, float radius, float inner_radius,
              uint32_t color, uint32_t border, float start_deg, float end_deg,
              int z = theme::kZHudFill, bool in_menus = false);

    void sprite(const char* id, const char* path, float x, float y, float w, float h,
                uint32_t color = 0xFFFFFFFFu, int z = theme::kZHudOrnament,
                float rotate_deg = 0.0f, bool in_menus = false,
                float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
                const ClipRect& clip = {});

    void text(const char* id, const char* str, float x, float y,
              uint32_t color, int size_px, const char* face = theme::kFontDisplayPrimary,
              int weight = 400, int flags = 0, int align = 0, int valign = 0,
              int z = theme::kZHudText, float wrap_w = 0.0f, float line_spacing = 1.0f,
              bool in_menus = false, const ClipRect& clip = {}, const TextArc* arc = nullptr);
    // Text along a circle: x, y is its centre, the letters' middle runs at arc.radius. Needs BLSE 0.8.1.
    bool has_arc_text() const { return host_ && BLSE_HOST_HAS(host_, hud_text_arc) && host_->hud_text_arc; }

    // Interactive menu primitives (retained & auto-GC'd).
    void clickable(const char* id, bool enabled = true);
    void input(const char* id, float x, float y, float w, float h,
               const char* text_override, int size_px, int max_chars,
               uint32_t bg, uint32_t border, uint32_t text_color,
               const char* hint = nullptr, int z = theme::kZMenuBase + 20,
               bool in_menus = false, const char* face = nullptr, int weight = 400, int flags = 0,
               int align = 0);

    // GiltUI v0.2 Frameless Gothic-Noir composite primitives.
    void diamond(const char* id, float cx, float cy, float radius_y,
                 uint32_t fill, uint32_t border = 0, int z = theme::kZHudOrnament,
                 bool in_menus = false);

    // 4-layer soft feathered shadow underlay (zero hard edges).
    void feather_underlay(const char* prefix, float x, float y, float w, float h,
                          float alpha, bool fade_left_to_right,
                          int layers = 4, uint32_t step_color = theme::kFeather,
                          int z_base = theme::kZFeather);

    // A soft shadow around the content box (x, y, w, h): full `strength` (0..1 black) over the box and a
    // smooth falloff `spread_y` tall (in screen height fractions; as wide on screen) outside it. Nine
    // slices of hud_shadow9.png, so the falloff keeps its width however big the box gets.
    void soft_shadow(const char* prefix, float x, float y, float w, float h, float spread_y,
                     float strength, float alpha, int z = theme::kZFeather);

    // Procedural Ankh & Blood-drop blade pommels.
    void sigil_ankh(const char* prefix, float cx, float cy, float alpha,
                    uint32_t color = theme::kBone, int z_base = theme::kZHudOrnament);
    void sigil_drop(const char* prefix, float cx, float cy, float alpha,
                    int z_base = theme::kZHudOrnament);

    // Test-tube fluid vial (see VialBarSpec). Element ids are "<prefix>.<part>".
    void vial_bar(const char* prefix, const VialBarSpec& spec);

    // Luminous sculpted discipline medallion.
    void medallion(const char* prefix, const MedallionSpec& spec);

    // Shadowed PNG sprite (offset shadow copy + main tinted sprite).
    void sprite_shadowed(const char* prefix, const char* path, float x, float y, float w, float h,
                         uint32_t tint, float alpha, float shadow_dx_px = 2.0f, float shadow_dy_px = 2.0f,
                         int z_base = theme::kZHudOrnament, bool flip_x = false, bool flip_y = false);

    // Fallback procedural gothic dagger when a weapon has no PNG sprite.
    void procedural_dagger(const char* prefix, float x, float y, float w, float h,
                           uint32_t tint, float alpha, int z_base = theme::kZHudOrnament);

    // Two-stage tapered hairline underline with center gilt diamond.
    void needle_rule(const char* prefix, float cx, float y, float half_inner, float half_outer,
                     float alpha, uint32_t color = theme::kGilt, int z_base = theme::kZHudOrnament);

    // Skyrim-style sneak eye around the crosshair dot. shown 0..1: crouched (the lids grow out of the
    // dot); openness 0 closed (two strokes beside the dot) .. 1 wide open with an iris; detected 0..1
    // tints it crimson.
    void stealth_eye(const char* prefix, float cx, float cy, float shown, float openness,
                     float detected, int z_base = theme::kZHudText);

private:
    struct ElementEntry {
        std::string id;
        uint64_t id_hash = 0;
        uint64_t content_hash = 0;
        uint64_t last_seen_gen = 0;
        uint8_t kind = 0;
        bool clickable = false;
        bool has_clickable = false;
        int z = 0;
        bool in_menus = false;
        bool clip_on = false;
        float clip_x = 0.0f, clip_y = 0.0f, clip_w = 0.0f, clip_h = 0.0f;
        float corner_radius = 0.0f;
        uint32_t grad_color2 = 0;
        int grad_dir = BLSE_GRADIENT_NONE;
        uint64_t path_hash = 0;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        uint32_t color = 0;
        float rotate_deg = 0.0f;
        float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
        uint64_t font_hash = 0;
        uint64_t hint_hash = 0;
        int align = 0;
        int valign = 0;
        float wrap_w = 0.0f;
        float line_spacing = 1.0f;
        uint64_t arc_hash = 0;
    };

    struct MeasureCacheEntry {
        uint64_t hash = 0;
        std::string text;
        std::string face;
        int size_px = 0;
        int weight = 0;
        int flags = 0;
        float max_width = 0.0f;
        float line_spacing = 1.0f;
        float out_w = 0.0f;
        float out_h = 0.0f;
        bool valid = false;
    };

    void vial_tube(const char* prefix, const VialBarSpec& spec, bool framed);

    // A composite drawn under one prefix, and the elements it consists of.
    struct Group {
        std::string prefix;
        uint64_t key = 0;
        uint64_t structure_gen = 0;
        int width = 0, height = 0;
        float ui_scale = 0.0f;
        std::vector<int32_t> members;
    };
    struct GroupEnd { // ends the recording keep_group started
        UiCanvas* canvas;
        ~GroupEnd() { canvas->recording_ = nullptr; }
    };
    static constexpr size_t kMaxGroups = 64;
    // True: nothing changed since `prefix` was last drawn, its elements stay as they are. False: draw it
    // (with a GroupEnd on the stack while doing so). Groups do not nest.
    bool keep_group(const char* prefix, uint64_t key);

    int32_t find_element(const char* id, uint64_t id_hash) const;
    ElementEntry* mark_and_check(const char* id, uint64_t hash, bool& changed);
    void rebuild_index();
    void index_insert(int32_t idx);
    static void forget_props(ElementEntry& e);
    void sync_common_props(ElementEntry& e, const char* id, int z, bool in_menus, const ClipRect* clip);

    const BLSE_HostAPI* host_ = nullptr;
    uint32_t lang_gen_ = 0;
    bool optical_center_ = false;
    bool force_in_menus_ = false;
    bool tx_active_ = false;
    float tx_ax_ = 0.0f, tx_ay_ = 0.0f, tx_dx_ = 0.0f, tx_dy_ = 0.0f, tx_scale_ = 1.0f;
    UiViewport vp_;
    uint64_t frame_gen_ = 0;
    std::vector<ElementEntry> elements_;
    std::vector<int32_t> index_slots_;
    std::vector<Group> groups_;
    Group* recording_ = nullptr;
    uint64_t structure_gen_ = 1; // changes when elements were removed
    std::vector<float> scratch_pts_;
    size_t frame_updates_ = 0;

    static constexpr size_t kMeasureCacheSlots = 512; // power of two
    mutable std::vector<MeasureCacheEntry> measure_cache_;
    mutable int measure_cache_w_ = 0;
    mutable int measure_cache_h_ = 0;
};

} // namespace giltui

#endif
