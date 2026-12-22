#ifndef GILTUI_CONSOLE_SCREEN_H
#define GILTUI_CONSOLE_SCREEN_H

#include "ui_primitives.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace giltui {

struct ConsoleLogEntry {
    char severity = '0'; // '0'=normal, '1'=dev, '2'=warning, '3'=error, '4'=echo
    std::string text;
};

struct ConsoleSuggestion {
    std::string name;
    bool is_cvar = false;
    std::string detail;
};

// Live right-column context info mirroring SkyUI's bottom-right console readout.
struct ConsoleContextInfo {
    bool in_level = false;
    std::string map_name;
    std::string target_name;
    std::string target_class;
    std::string clan_name;
    int health = 0;
    int max_health = 100;
    int blood = 0;
    int max_blood = 10;
    int humanity = 0;
    int masquerade = 0;
    int xp = 0;
    int money = 0;
};

class ConsoleScreen {
public:
    using ExecFn = std::function<void(const std::string&)>;
    using CompleteReqFn = std::function<void(const std::string&)>;
    using StateChangedFn = std::function<void(bool open)>;

    ConsoleScreen() = default;

    void set_callbacks(ExecFn on_exec, CompleteReqFn on_complete_req, StateChangedFn on_state_changed);
    void set_fonts(const char* display_face, const char* text_face);

    void open();
    void close();
    void toggle();
    bool is_open() const { return open_; }
    bool is_visible() const { return open_ || open_anim_ > 0.005f; }

    void push_line(char severity, const std::string& text);
    void clear_lines();
    void set_completions(std::vector<ConsoleSuggestion> items);

    void on_key(const char* key_name, bool ctrl, bool shift, bool repeat);
    void on_char(const char* utf8, size_t len);

    void update_and_draw(UiCanvas& canvas, const ConsoleContextInfo& ctx, float dt);

    // Inspection accessors for offline unit tests
    const std::string& input_text() const { return input_; }
    size_t cursor_pos() const { return caret_; }
    size_t line_count() const { return lines_.size(); }
    int scroll_offset() const { return scroll_lines_; }
    size_t history_count() const { return history_.size(); }
    size_t suggestion_count() const { return suggestions_.size(); }
    int selected_suggestion() const { return suggestion_idx_; }

private:
    static constexpr size_t kMaxLogLines = 512;
    static constexpr size_t kMaxHistory = 64;
    static constexpr size_t kMaxInputBytes = 512;

    void reset_blink() { blink_timer_ = 0.0f; }
    bool has_selection() const { return sel_anchor_ != caret_; }
    void sel_range(size_t& a, size_t& b) const;
    void delete_selection();
    void insert_utf8(const char* s, size_t n);
    size_t prev_utf8(size_t pos) const;
    size_t next_utf8(size_t pos) const;
    size_t prev_word(size_t pos) const;
    size_t next_word(size_t pos) const;
    void clear_suggestions();
    void apply_selected_suggestion();
    void submit_current_line();
    std::string active_completion_token() const;
    void copy_to_clipboard(const std::string& utf8) const;
    std::string read_from_clipboard() const;

    ExecFn on_exec_;
    CompleteReqFn on_complete_req_;
    StateChangedFn on_state_changed_;

    std::string font_display_ = theme::kFontDisplayPrimary;
    std::string font_text_ = theme::kFontTextPrimary;
    std::string font_mono_ = "Consolas";

    bool open_ = false;
    float open_anim_ = 0.0f; // 0 = closed, 1 = fully slid open
    float blink_timer_ = 0.0f;

    std::deque<ConsoleLogEntry> lines_;
    uint64_t lines_version_ = 0;
    uint64_t wrapped_version_ = UINT64_MAX;
    size_t wrapped_cols_ = 0;
    std::vector<ConsoleLogEntry> wrapped_cache_;
    int scroll_lines_ = 0; // 0 = pinned to bottom

    std::string input_;
    size_t caret_ = 0;
    size_t sel_anchor_ = 0;

    std::vector<std::string> history_;
    int history_idx_ = -1; // -1 = editing live draft
    std::string draft_backup_;

    std::vector<ConsoleSuggestion> suggestions_;
    int suggestion_idx_ = -1;
    bool waiting_tab_cycle_ = false;
    bool tab_reverse_ = false;
    std::string last_complete_prefix_;
};

} // namespace giltui

#endif
