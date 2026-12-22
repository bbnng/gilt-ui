#ifndef GILTUI_LAYOUT_CONFIG_H
#define GILTUI_LAYOUT_CONFIG_H

#include "blse_api.h"
#include "ui_primitives.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace giltui {

enum class LayoutMode {
    None = 0,
    Hud,
    Inventory,
    QuickLoot,
};

enum class LayoutSlot : size_t {
    // HUD elements (9)
    Vitals = 0,
    Combat,
    WeaponList,
    Toasts,
    HumanityLost,
    Feeding,
    QuestBanner,
    Subtitles,
    StatusEffects,
    // Inventory & Barter panes (3)
    InvList,
    InvStage,
    InvDetail,
    // QuickLoot floating card (1)
    QuickLoot,
    Count
};

constexpr size_t kLayoutSlotCount = static_cast<size_t>(LayoutSlot::Count);

struct LayoutTransform {
    float dx = 0.0f;    // Offset in 1920x1080 reference pixels
    float dy = 0.0f;    // Offset in 1920x1080 reference pixels
    float scale = 1.0f; // Uniform scale multiplier (0.50 .. 1.80)
    float dw = 0.0f;    // Width delta in 1920x1080 ref px (for edge-resizable windows like InvList)
    float dh = 0.0f;    // Height delta in 1920x1080 ref px (for edge-resizable windows like InvList)
    bool flip_x = false; // Mirror element horizontally (e.g. put Health & Blood on right edge)
    bool flip_y = false; // Mirror element vertically

    bool is_default() const {
        return std::fabs(dx) < 0.25f && std::fabs(dy) < 0.25f &&
               std::fabs(scale - 1.0f) < 0.004f &&
               std::fabs(dw) < 0.5f && std::fabs(dh) < 0.5f &&
               !flip_x && !flip_y;
    }
    void reset() {
        dx = 0.0f;
        dy = 0.0f;
        scale = 1.0f;
        dw = 0.0f;
        dh = 0.0f;
        flip_x = false;
        flip_y = false;
    }
    void clamp();
};

struct LayoutSlotMeta {
    LayoutSlot slot;
    LayoutMode mode;
    const char* key;         // INI key prefix (e.g. "vitals")
    const char* label;       // Human-readable label shown in Layout Editor
    float min_scale;
    float max_scale;
    bool resizable_wh;       // Supports independent width/height edge dragging
};

struct LayoutScreenRect {
    float x = 0.0f;        // Normalized screen left (0..1)
    float y = 0.0f;        // Normalized screen top (0..1)
    float w = 0.0f;        // Normalized screen width
    float h = 0.0f;        // Normalized screen height
    float anchor_x = 0.0f; // Normalized transform pivot X (before dx)
    float anchor_y = 0.0f; // Normalized transform pivot Y (before dy)
    float dx_norm = 0.0f;  // Normalized translation X
    float dy_norm = 0.0f;  // Normalized translation Y
    float scale = 1.0f;
};

struct LayoutConfig {
    std::array<LayoutTransform, kLayoutSlotCount> slots{};
    std::string active_preset = "Default";

    LayoutTransform& get(LayoutSlot s) { return slots[static_cast<size_t>(s)]; }
    const LayoutTransform& get(LayoutSlot s) const { return slots[static_cast<size_t>(s)]; }

    void reset_all();
    void reset_mode(LayoutMode mode);

    std::string serialize_ini() const;
    bool parse_ini(const std::string& text);

    void load_from_host_ini(const BLSE_HostAPI* host, const char* mod_name);
    void save_to_host_ini(const BLSE_HostAPI* host, const char* mod_name) const;
};

const LayoutSlotMeta& layout_slot_meta(LayoutSlot slot);
std::vector<LayoutSlot> layout_slots_for_mode(LayoutMode mode);

// Computes the transformed normalized screen bounding box & transform pivot for a slot.
LayoutScreenRect layout_slot_rect(LayoutSlot slot, const UiViewport& vp, const LayoutConfig& cfg);

// Computes the 1920x1080 reference-pixel bounds (x0, y0, x1, y1) of the Inventory/Barter list window
// incorporating any user width/height edge resize (dw, dh).
void layout_inv_list_bounds(const LayoutConfig* cfg, float& out_x0, float& out_y0, float& out_x1, float& out_y1);

// Converts normalized screen delta (dnx, dny) to reference-pixel delta (ddx, ddy) for a slot.
void layout_norm_delta_to_ref(LayoutSlot slot, const UiViewport& vp, float dnx, float dny, float& out_ddx, float& out_ddy);

// Preset file management (<loader>\blse\mods\giltui\presets\<name>.ini).
std::wstring layout_presets_dir(const std::wstring& loader_dir);
std::vector<std::string> layout_list_presets(const std::wstring& loader_dir);
bool layout_save_preset(const std::wstring& loader_dir, const std::string& preset_name, const LayoutConfig& cfg);
bool layout_load_preset(const std::wstring& loader_dir, const std::string& preset_name, LayoutConfig& cfg);
std::string layout_sanitize_preset_name(const std::string& raw);

// RAII scope that applies a LayoutSlot's (dx, dy, scale) transform to all UiCanvas primitives drawn within.
class LayoutTransformScope {
public:
    LayoutTransformScope(UiCanvas& canvas, LayoutSlot slot, const LayoutConfig* cfg);
    ~LayoutTransformScope();
    LayoutTransformScope(const LayoutTransformScope&) = delete;
    LayoutTransformScope& operator=(const LayoutTransformScope&) = delete;

private:
    UiCanvas& canvas_;
    bool prev_active_ = false;
    float prev_ax_ = 0.0f, prev_ay_ = 0.0f, prev_dx_ = 0.0f, prev_dy_ = 0.0f, prev_scale_ = 1.0f;
};

} // namespace giltui

#endif
