#ifndef GILTUI_MCM_H
#define GILTUI_MCM_H

// GiltUI MCM (Mod Configuration Menu): SkyUI-inspired in-game configuration menu for both BLSE
// plugins and native .vtm loader mods, with optional mcm.json schemas, automatic smart INI discovery
// (extracting descriptions, ranges, toggles, sliders and choices from comments), comment-preserving
// atomic INI writes, and live hot-apply via console commands, cvars and the "mcm.changed" topic.

#include "ui_primitives.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace giltui {

enum class McmKind {
    Header,
    Toggle,
    Slider,
    Choice,
    Action,
    Hotkey,
};

struct McmControl {
    McmKind kind = McmKind::Toggle;
    int column = -1; // 0 = left, 1 = right, -1 = auto
    std::string section;
    std::string key;
    std::string label;
    std::string description;
    std::string value;
    std::string default_value;
    float min_val = 0.0f;
    float max_val = 1.0f;
    float step = 0.1f;
    int decimals = 2;
    std::string suffix;
    std::vector<std::string> choices;
    std::vector<std::string> choice_labels;
    std::string command;      // optional console command template (supports {value})
    std::string cvar;         // optional engine cvar to set directly
    std::string python_code;  // optional Python 2.1 code to exec live (supports {value}, {py_value}, {key}, {section})
    std::string python_var;   // optional live Python target ("G.MyFlag" or "mymod.SPEED_MULT")
    std::string button_label; // for Action buttons (default "APPLY")
    std::wstring ini_path;    // optional per-control INI override (for unified companion mods)
    std::string ini_file;     // schema "ini" of one control: a file in Bin\\loader (the control is left out if it is not there)
    bool live = false;
    bool restart = false;     // schema "live": false for this control: only read when the game starts
    bool world_command = false;
};

struct McmPage {
    std::string name;
    std::vector<McmControl> controls;
};

struct McmMod {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string kind; // "BLSE" or "VTM"
    std::wstring ini_path;
    std::string reload_command;
    bool reload_in_world = false;
    bool has_schema = false;
    bool live = false;
    bool enabled = true;
    std::vector<McmPage> pages;
};

struct McmApplyEvent {
    const McmMod* mod = nullptr;
    const McmControl* control = nullptr;
    bool is_action = false;
    bool saved_ini = false;
};

// Pure helpers (exposed for offline unit tests).
std::string mcm_humanize_key(const std::string& raw);
std::string mcm_format_number(float v, int decimals);
std::string mcm_update_ini_text(const std::string& content, const std::string& section,
                                const std::string& key, const std::string& new_value);
bool mcm_read_ini_value(const std::string& content, const std::string& section,
                        const std::string& key, std::string& out);
bool mcm_parse_schema_json(const std::string& json_text, const std::string& ini_text, McmMod& out);
// Controls with their own "ini": reads their values from loader_dir (ends with a backslash).
void mcm_resolve_control_inis(const std::wstring& loader_dir, McmMod& mod);
bool mcm_parse_ini_auto(const std::string& ini_text, McmMod& mod);
bool mcm_parse_python_auto(const std::string& py_text, const std::string& module_name,
                           const std::string& overrides_ini_text, McmMod& mod);
std::string mcm_python_literal(const std::string& value, McmKind kind, int decimals);
std::string mcm_build_python_var_snippet(const std::string& python_var, const std::string& value,
                                         McmKind kind, int decimals);
std::string mcm_build_python_overrides_script(const std::string& overrides_ini_text);
void mcm_read_python_overrides(McmMod& mod, const std::string& overrides_ini_text);
bool mcm_save_control(const McmMod& mod, const McmControl& ctrl); // into the .ini its value belongs to
std::vector<McmMod> mcm_scan_loader_dir(const std::wstring& loader_dir,
                                        const std::vector<McmMod>* dynamic_mods = nullptr);
bool mcm_write_ini_file(const std::wstring& path, const std::string& section,
                        const std::string& key, const std::string& value);
std::wstring mcm_python_overrides_path(const std::wstring& loader_dir);
bool mcm_read_text_file(const std::wstring& path, std::string& out);

class McmScreen {
public:
    using ApplyCallback = std::function<void(const McmApplyEvent&)>;

    void set_fonts(const char* text_face, const char* caps_face) {
        if (text_face) text_face_ = text_face;
        if (caps_face) caps_face_ = caps_face;
    }

    void set_apply_callback(ApplyCallback cb) { on_apply_ = std::move(cb); }

    void open(const std::wstring& loader_dir, const std::vector<McmMod>* dynamic_mods = nullptr);
    void open_with_mods(std::vector<McmMod> mods); // for offline tests / custom sources
    bool select_mod_and_page(const char* mod_id, const char* page_name = nullptr);
    void close();
    bool is_open() const { return open_; }

    void set_status(const std::string& msg, bool live_ok = true);

    // Draws the MCM overlay (with force_in_menus = true). Pass live normalized mouse (mx, my)
    // and whether MOUSE1 is currently held so sliders drag smoothly at frame rate.
    void draw(UiCanvas& canvas, float dt, float mouse_x, float mouse_y, bool mouse1_down);

    // Input handlers (return true if consumed).
    bool on_hud_click(const char* id, const char* btn, float norm_x, float norm_y);
    void on_hud_hover(const char* id);
    bool on_key(const char* key);

    const std::vector<McmMod>& mods() const { return mods_; }
    int selected_mod() const { return selected_mod_; }
    int selected_page() const { return selected_page_; }
    bool is_capturing_hotkey() const { return capturing_ctrl_ >= 0; }

private:
    struct LayoutItem {
        int ctrl_index = -1;
        int column = 0; // 0 or 1
        float y = 0.0f; // ref px from top of scroll content
        float h = 46.0f;
    };

    void rebuild_page_layout();
    void apply_control(McmMod& mod, McmControl& ctrl, bool is_action);
    void reset_current_page_defaults();
    void update_slider_from_norm_x(int ctrl_index, float norm_x, const UiViewport& vp, bool commit);
    float step_hot(const char* key, bool hot_now, float dt);

    const char* text_face_ = "GiltUI Text";
    const char* caps_face_ = "GiltUI Caps";
    ApplyCallback on_apply_;

    bool open_ = false;
    float appear_ = 0.0f;
    std::vector<McmMod> mods_;
    int selected_mod_ = -1;
    int selected_page_ = 0;
    float side_scroll_ = 0.0f;
    float side_max_scroll_ = 0.0f;
    float content_scroll_ = 0.0f;
    float content_max_scroll_ = 0.0f;
    std::vector<LayoutItem> layout_;
    std::string hovered_id_;
    int hovered_ctrl_ = -1;
    int dragging_ctrl_ = -1;
    int capturing_ctrl_ = -1;
    float capture_pulse_ = 0.0f;
    float last_drag_val_ = 0.0f;
    UiViewport last_vp_;
    std::unordered_map<uint64_t, float> hot_;

    std::string status_msg_;
    bool status_live_ = true;
    float status_timer_ = 0.0f;
};

} // namespace giltui

#endif
