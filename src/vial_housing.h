#ifndef GILTUI_VIAL_HOUSING_H
#define GILTUI_VIAL_HOUSING_H
// Generated file: do not edit by hand.

namespace giltui {

// A tube's pre-lit brass housing image. Sizes in 1080p pixels: the housing is `length` long
// (collar to finial) and `height` tall; the image adds `margin` on every side (its drop shadow).
// The glass window runs from window_x0 to window_x1 (from the housing's left end), window_h tall,
// centred, with rounded ends. stain_path: an image of the window (dried blood) shown only on the
// empty glass, or nullptr.
struct VialHousing {
    const char* path;
    float length, height, margin;
    float window_x0, window_x1, window_h;
    const char* stain_path;
};

// A sigil image drawn centred; w x h in 1080p pixels, including its drop shadow margin.
struct SigilSprite {
    const char* path;
    float w, h;
};

constexpr VialHousing kHealthHousing{ "materials/giltui/vial_housing_health.png", 380.0f, 25.0f, 5.0f, 25.5f, 347.5f, 16.0f, nullptr };
constexpr VialHousing kBloodHousing{ "materials/giltui/vial_housing_blood.png", 286.0f, 25.0f, 5.0f, 25.5f, 253.5f, 16.0f, "materials/giltui/vial_stains_blood.png" };
constexpr VialHousing kFeedHousing{ "materials/giltui/vial_housing_feed.png", 324.0f, 19.0f, 5.0f, 32.1f, 291.9f, 12.2f, nullptr };
constexpr VialHousing kProgressHousing{ "materials/giltui/vial_housing_progress.png", 368.0f, 21.0f, 5.0f, 44.0f, 324.0f, 13.4f, nullptr };
constexpr SigilSprite kAnkhSigil{ "materials/giltui/sigil_ankh.png", 22.0f, 30.0f };
constexpr SigilSprite kDropSigil{ "materials/giltui/sigil_drop.png", 22.0f, 30.0f };

} // namespace giltui

#endif
