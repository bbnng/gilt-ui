#ifndef GILTUI_UI_THEME_H
#define GILTUI_UI_THEME_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace giltui {

// Color format matches BLSE: 0xRRGGBBAA.
constexpr uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (static_cast<uint32_t>(r) << 24) |
           (static_cast<uint32_t>(g) << 16) |
           (static_cast<uint32_t>(b) << 8)  |
           static_cast<uint32_t>(a);
}

inline uint32_t with_alpha(uint32_t color, uint8_t a) {
    return (color & 0xFFFFFF00u) | static_cast<uint32_t>(a);
}

inline uint32_t mul_alpha(uint32_t color, float factor) {
    if (factor <= 0.0f) return color & 0xFFFFFF00u;
    if (factor >= 1.0f) return color;
    uint32_t a = static_cast<uint32_t>(std::lround(static_cast<float>(color & 0xFFu) * factor));
    if (a > 255u) a = 255u;
    return (color & 0xFFFFFF00u) | a;
}

inline uint32_t lighten_color(uint32_t color, float amount) {
    if (amount <= 0.0f) return color;
    if (amount >= 1.0f) return 0xFFFFFF00u | (color & 0xFFu);
    auto ch = [amount](uint32_t c, int shift) -> uint32_t {
        float v = static_cast<float>((c >> shift) & 0xFFu);
        uint32_t out = static_cast<uint32_t>(std::lround(v + (255.0f - v) * amount));
        return (out > 255u ? 255u : out) << shift;
    };
    return ch(color, 24) | ch(color, 16) | ch(color, 8) | (color & 0xFFu);
}

inline uint32_t lerp_color(uint32_t a, uint32_t b, float t) {
    if (a == b || t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    auto ch = [t](uint32_t ca, uint32_t cb, int shift) -> uint32_t {
        float va = static_cast<float>((ca >> shift) & 0xFFu);
        float vb = static_cast<float>((cb >> shift) & 0xFFu);
        uint32_t v = static_cast<uint32_t>(std::lround(va + (vb - va) * t));
        return (v > 255u ? 255u : v) << shift;
    };
    return ch(a, b, 24) | ch(a, b, 16) | ch(a, b, 8) | ch(a, b, 0);
}

inline float clampf(float v, float lo, float hi) {
    return std::clamp(v, lo, hi);
}

// Frame-rate independent exponential smoothing toward target.
inline float exp_lerp(float current, float target, float speed, float dt) {
    if (current == target || dt <= 0.0f) return current;
    float factor = 1.0f - std::exp(-speed * dt);
    float next = current + (target - current) * factor;
    if (std::fabs(target - next) < 0.0005f) return target;
    return next;
}

// GiltUI's palette and typography.
namespace theme {

// Typography (privately registered OFL fonts with clean stock fallbacks; zero Segoe UI)
constexpr const char* kFontDisplayPrimary  = "Cinzel";
constexpr const char* kFontDisplayFallback = "Palatino Linotype";
constexpr const char* kFontDetailPrimary   = "Cormorant Garamond";
constexpr const char* kFontDetailFallback  = "Georgia";
// Menu fonts: Cormorant Garamond Medium with lining digits, and Cinzel with
// letter spacing for small capital labels (never for numbers: its 1 looks like a Roman I).
constexpr const char* kFontTextPrimary     = "GiltUI Text";
constexpr const char* kFontCapsPrimary     = "GiltUI Caps";
// Modernized stylized dialogue fonts (built from SIL OFL Google Fonts).
constexpr const char* kFontDlgSeduction    = "GiltUI Seduction";
constexpr const char* kFontDlgIntimidation = "GiltUI Intimidation";
constexpr const char* kFontDlgPresence     = "GiltUI Presence";
constexpr const char* kFontDlgDominate     = "GiltUI Dominate";
constexpr const char* kFontDlgMadness      = "GiltUI Madness";

// Core bone, ivory & gilt tokens
constexpr uint32_t kBone              = 0xE8DCC4F0u; // Numerals, ankh, target name
constexpr uint32_t kBoneDim           = 0xA89B8ED0u; // Reserve ammo, secondary detail
constexpr uint32_t kToastDetail       = 0xD8CCB6E0u; // Cormorant italic detail
constexpr uint32_t kWeaponTint        = 0xE6DAC0F2u; // Unified weapon silhouette tint

constexpr uint32_t kIvoryTop          = 0xE4D6B8FFu; // Health blade top gradient
constexpr uint32_t kIvoryBot          = 0x9C8A68FFu; // Health blade bottom gradient
constexpr uint32_t kHealthLowTop      = 0xB41A22FFu; // Health below 35%
constexpr uint32_t kHealthLowBot      = 0x640E14FFu;
constexpr uint32_t kSheenIvory        = 0xFFF6E055u;
constexpr uint32_t kTrailIvory        = 0x8A6A3870u;

// Vial liquids (body = the deep middle, rim = light through the thin layer along the walls)
constexpr uint32_t kBloodBody         = 0x44070EFFu;
constexpr uint32_t kBloodRim          = 0xD01A26E8u;
// Health is blue, as in the original game's HUD (and it stands apart from the brass and the red blood).
constexpr uint32_t kHealthBody        = 0x061A46FFu;
constexpr uint32_t kHealthRim         = 0x4C94E8E0u;
constexpr uint32_t kHealthBubble      = 0xB4DCFF70u;
constexpr uint32_t kHealthShimmer     = 0x9CCCFF60u;
constexpr uint32_t kHealthMeniscus    = 0xA8D6FF98u;
constexpr uint32_t kHealthTrail       = 0x2A4E8A70u; // Just-lost health, a darker blue
constexpr uint32_t kHealthLowBody     = 0x3E0608FFu;
constexpr uint32_t kHealthLowRim      = 0xB41822E0u;

constexpr uint32_t kArterialTop       = 0xC4141FFFu; // Blood blade top gradient
constexpr uint32_t kArterialBot       = 0x5A0610FFu; // Blood blade bottom gradient
constexpr uint32_t kBloodPulse        = 0xB81824FFu;
constexpr uint32_t kSheenBlood        = 0xFF6A6A50u;
constexpr uint32_t kTrailBlood        = 0x5A101878u; // Dark, congealed same-hue trail
constexpr uint32_t kBloodDropFill     = 0xB0121CFFu;
constexpr uint32_t kBloodDropGleam    = 0xFF9A9A78u;
constexpr uint32_t kBloodTick         = 0x0A0507C0u;

constexpr uint32_t kTrack             = 0x0B07098Cu; // Empty blade interior
constexpr uint32_t kMedallionBack     = 0x0B0709E6u; // Medallion obsidian disc
constexpr uint32_t kGilt              = 0xC9A35CF0u; // Crossguards, bezel, hairlines
constexpr uint32_t kGiltCaption       = 0xD9B46BF0u; // Discipline caption
constexpr uint32_t kGiltFaint         = 0xC9A35C48u; // Blade outline
constexpr uint32_t kInk               = 0x00000078u; // Subtle 1px contact drop shadows
constexpr uint32_t kSpriteShadow      = 0x000000A0u; // Weapon drop shadow
constexpr uint32_t kFeather           = 0x00000018u; // Single feathered underlay step
constexpr uint32_t kAlarm             = 0xB41622FFu; // Empty clip, detected, broken Masquerade

// Status rosary (Masquerade & Humanity)
constexpr uint32_t kSealIntactBorder  = 0xD4AF66D8u;
constexpr uint32_t kSealBrokenFill    = 0x9A1420F0u;
constexpr uint32_t kSealBrokenBorder  = 0xB81E2AFFu;
constexpr uint32_t kHumanityFilled    = 0xD9CBADE0u;
constexpr uint32_t kHumanityEmpty     = 0x766A6280u;

constexpr const char* kMedallionGlowPath   = "materials/giltui/medallion_glow.png";
constexpr const char* kVialGlassBodyPath   = "materials/giltui/vial_glass_body.png";
constexpr const char* kVialGlassCapPath    = "materials/giltui/vial_glass_cap.png";
constexpr const char* kVialRimPath         = "materials/giltui/vial_fluid_rim.png";
constexpr const char* kVialRimCapPath      = "materials/giltui/vial_fluid_rim_cap.png";
constexpr const char* kHudShadowPath       = "materials/giltui/hud_shadow.png";
constexpr const char* kHudShadow9Path      = "materials/giltui/hud_shadow9.png";
constexpr const char* kVialShimmerPath     = "materials/giltui/vial_liquid_shimmer.png";

// Stealth predator eye
constexpr uint32_t kStealthHidden     = 0x8FA894B0u;
constexpr uint32_t kStealthCaution    = 0xD4A24CE8u;
constexpr uint32_t kStealthDetected   = kAlarm;
constexpr uint32_t kEyeInk            = 0xF0E6D2E6u; // Sneak eye lids and iris (same bone as the crosshair dot)
constexpr uint32_t kEyeDetected       = 0xB81822F5u; // Deep blood crimson once detected / assassination execute
constexpr uint32_t kEyeShade          = 0x00000058u; // Dark edge under the strokes for contrast

// Z-layer bands
constexpr int kZFeather               = 90;
constexpr int kZHudBase               = 100;
constexpr int kZHudFill               = 110;
constexpr int kZHudOrnament           = 120;
constexpr int kZHudText               = 130;
constexpr int kZToast                 = 200;
constexpr int kZMenuBase              = 500;
constexpr int kZTooltip               = 900;

} // namespace theme
} // namespace giltui

#endif
