#include "console_screen.h"
#include "lang.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "user32.lib")

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace giltui {
namespace {

constexpr int kZConsole = theme::kZTooltip + 40; // 940: above HUD, menus, MCM, tooltips; below ScreenTransition (980)

bool is_word_char(unsigned char c) {
    return std::isalnum(c) != 0 || c == '_' || c == '.';
}

uint32_t color_for_severity(char sev) {
    switch (sev) {
        case '4': return 0xE6D3A3FFu; // echoed user command (warm antique gold)
        case '2': return 0xE5A94CFFu; // warning (amber)
        case '3': return 0xE25B5BFFu; // error (crimson)
        case '1': return 0x9C9AA4E8u; // dev print (muted silver)
        default:  return 0xDCD7CEF2u; // normal output (soft parchment white)
    }
}

// Wraps one console entry into fixed-character display rows so long output stays readable.
void append_wrapped_rows(const ConsoleLogEntry& entry, size_t max_chars,
                         std::vector<ConsoleLogEntry>& out) {
    if (max_chars < 24) max_chars = 24;
    const std::string& s = entry.text;
    if (s.empty()) {
        out.push_back({entry.severity, ""});
        return;
    }
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t rem = s.size() - pos;
        if (rem <= max_chars) {
            out.push_back({entry.severity, s.substr(pos)});
            break;
        }
        size_t cut = pos + max_chars;
        // Prefer breaking at a space if one exists near the end of the line.
        size_t sp = s.rfind(' ', cut);
        if (sp != std::string::npos && sp > pos + max_chars / 2) {
            cut = sp;
            out.push_back({entry.severity, s.substr(pos, cut - pos)});
            pos = cut + 1;
        } else {
            // Avoid splitting mid UTF-8 multibyte sequence.
            while (cut > pos + 1 && (static_cast<unsigned char>(s[cut]) & 0xC0u) == 0x80u) --cut;
            out.push_back({entry.severity, s.substr(pos, cut - pos)});
            pos = cut;
        }
    }
}

} // namespace

void ConsoleScreen::set_callbacks(ExecFn on_exec, CompleteReqFn on_complete_req, StateChangedFn on_state_changed) {
    on_exec_ = std::move(on_exec);
    on_complete_req_ = std::move(on_complete_req);
    on_state_changed_ = std::move(on_state_changed);
}

void ConsoleScreen::set_fonts(const char* display_face, const char* text_face) {
    if (display_face && display_face[0]) font_display_ = display_face;
    if (text_face && text_face[0]) font_text_ = text_face;
}

void ConsoleScreen::open() {
    if (open_) return;
    open_ = true;
    blink_timer_ = 0.0f;
    if (on_state_changed_) on_state_changed_(true);
}

void ConsoleScreen::close() {
    if (!open_) return;
    open_ = false;
    clear_suggestions();
    if (on_state_changed_) on_state_changed_(false);
}

void ConsoleScreen::toggle() {
    if (open_) close();
    else open();
}

void ConsoleScreen::push_line(char severity, const std::string& text) {
    const bool was_pinned = (scroll_lines_ == 0);
    lines_.push_back({severity, text});
    while (lines_.size() > kMaxLogLines) lines_.pop_front();
    ++lines_version_;
    if (!was_pinned) {
        scroll_lines_ = std::min(scroll_lines_ + 1, static_cast<int>(lines_.size()));
    }
}

void ConsoleScreen::clear_lines() {
    lines_.clear();
    wrapped_cache_.clear();
    wrapped_version_ = UINT64_MAX;
    ++lines_version_;
    scroll_lines_ = 0;
}

void ConsoleScreen::set_completions(std::vector<ConsoleSuggestion> items) {
    suggestions_ = std::move(items);
    if (suggestions_.empty()) {
        suggestion_idx_ = -1;
        waiting_tab_cycle_ = false;
        return;
    }
    if (waiting_tab_cycle_) {
        waiting_tab_cycle_ = false;
        suggestion_idx_ = tab_reverse_ ? static_cast<int>(suggestions_.size()) - 1 : 0;
        apply_selected_suggestion();
    } else if (suggestion_idx_ >= static_cast<int>(suggestions_.size())) {
        suggestion_idx_ = 0;
    }
}

void ConsoleScreen::sel_range(size_t& a, size_t& b) const {
    a = std::min(sel_anchor_, caret_);
    b = std::max(sel_anchor_, caret_);
}

void ConsoleScreen::delete_selection() {
    if (!has_selection()) return;
    size_t a = 0, b = 0;
    sel_range(a, b);
    input_.erase(a, b - a);
    caret_ = sel_anchor_ = a;
}

void ConsoleScreen::insert_utf8(const char* s, size_t n) {
    if (!s || n == 0) return;
    delete_selection();
    // Filter out control characters (CR/LF/NUL/TAB).
    std::string clean;
    clean.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ch = static_cast<unsigned char>(s[i]);
        if (ch < 0x20u || ch == 0x7Fu) continue;
        clean.push_back(static_cast<char>(ch));
    }
    if (clean.empty()) return;
    const size_t room = (input_.size() < kMaxInputBytes) ? (kMaxInputBytes - input_.size()) : 0;
    if (room == 0) return;
    if (clean.size() > room) {
        size_t cut = room;
        while (cut > 0 && (static_cast<unsigned char>(clean[cut]) & 0xC0u) == 0x80u) --cut;
        clean.resize(cut);
    }
    input_.insert(caret_, clean);
    caret_ += clean.size();
    sel_anchor_ = caret_;
    history_idx_ = -1;
    clear_suggestions();
    reset_blink();
}

size_t ConsoleScreen::prev_utf8(size_t pos) const {
    if (pos == 0) return 0;
    --pos;
    while (pos > 0 && (static_cast<unsigned char>(input_[pos]) & 0xC0u) == 0x80u) --pos;
    return pos;
}

size_t ConsoleScreen::next_utf8(size_t pos) const {
    if (pos >= input_.size()) return input_.size();
    ++pos;
    while (pos < input_.size() && (static_cast<unsigned char>(input_[pos]) & 0xC0u) == 0x80u) ++pos;
    return pos;
}

size_t ConsoleScreen::prev_word(size_t pos) const {
    while (pos > 0 && !is_word_char(static_cast<unsigned char>(input_[pos - 1]))) pos = prev_utf8(pos);
    while (pos > 0 && is_word_char(static_cast<unsigned char>(input_[pos - 1]))) pos = prev_utf8(pos);
    return pos;
}

size_t ConsoleScreen::next_word(size_t pos) const {
    while (pos < input_.size() && is_word_char(static_cast<unsigned char>(input_[pos]))) pos = next_utf8(pos);
    while (pos < input_.size() && !is_word_char(static_cast<unsigned char>(input_[pos]))) pos = next_utf8(pos);
    return pos;
}

void ConsoleScreen::clear_suggestions() {
    suggestions_.clear();
    suggestion_idx_ = -1;
    waiting_tab_cycle_ = false;
    last_complete_prefix_.clear();
}

std::string ConsoleScreen::active_completion_token() const {
    size_t start = 0;
    while (start < input_.size() && input_[start] == ' ') ++start;
    size_t end = input_.find(' ', start);
    if (end == std::string::npos) end = input_.size();
    return input_.substr(start, end - start);
}

void ConsoleScreen::apply_selected_suggestion() {
    if (suggestion_idx_ < 0 || suggestion_idx_ >= static_cast<int>(suggestions_.size())) return;
    const std::string& pick = suggestions_[static_cast<size_t>(suggestion_idx_)].name;
    size_t start = 0;
    while (start < input_.size() && input_[start] == ' ') ++start;
    size_t end = input_.find(' ', start);
    if (end == std::string::npos) {
        input_ = pick;
        caret_ = sel_anchor_ = input_.size();
    } else {
        input_.replace(start, end - start, pick);
        caret_ = sel_anchor_ = start + pick.size();
    }
    reset_blink();
}

void ConsoleScreen::submit_current_line() {
    std::string trimmed = input_;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();

    input_.clear();
    caret_ = sel_anchor_ = 0;
    history_idx_ = -1;
    draft_backup_.clear();
    clear_suggestions();
    scroll_lines_ = 0;
    reset_blink();

    if (trimmed.empty()) return;

    if (history_.empty() || history_.back() != trimmed) {
        history_.push_back(trimmed);
        if (history_.size() > kMaxHistory) history_.erase(history_.begin());
    }

    push_line('4', "> " + trimmed);

    if (on_exec_) on_exec_(trimmed);
}

void ConsoleScreen::copy_to_clipboard(const std::string& utf8) const {
    if (utf8.empty()) return;
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wlen <= 0) return;
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(wlen + 1) * sizeof(wchar_t))) {
        if (auto* p = static_cast<wchar_t*>(GlobalLock(h))) {
            MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), p, wlen);
            p[wlen] = L'\0';
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

std::string ConsoleScreen::read_from_clipboard() const {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* wp = static_cast<const wchar_t*>(GlobalLock(h))) {
            const int ulen = WideCharToMultiByte(CP_UTF8, 0, wp, -1, nullptr, 0, nullptr, nullptr);
            if (ulen > 1) {
                out.resize(static_cast<size_t>(ulen));
                const int written = WideCharToMultiByte(CP_UTF8, 0, wp, -1, out.data(), ulen, nullptr, nullptr);
                if (written > 1) out.resize(static_cast<size_t>(written - 1));
                else out.clear();
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

void ConsoleScreen::on_char(const char* utf8, size_t len) {
    if (!open_ || !utf8 || len == 0) return;
    insert_utf8(utf8, len);
}

void ConsoleScreen::on_key(const char* key_name, bool ctrl, bool shift, bool repeat) {
    if (!open_ || !key_name || !key_name[0]) return;
    reset_blink();

    auto is = [&](const char* k) { return _stricmp(key_name, k) == 0; };

    if (is("ESCAPE")) {
        if (repeat) return;
        if (!suggestions_.empty()) {
            clear_suggestions();
        } else if (!input_.empty()) {
            input_.clear();
            caret_ = sel_anchor_ = 0;
            history_idx_ = -1;
        } else {
            close();
        }
        return;
    }

    if (is("ENTER") || is("KP_ENTER")) {
        if (repeat) return;
        submit_current_line();
        return;
    }

    if (is("TAB")) {
        if (!suggestions_.empty()) {
            const int n = static_cast<int>(suggestions_.size());
            if (suggestion_idx_ < 0) suggestion_idx_ = shift ? (n - 1) : 0;
            else suggestion_idx_ = (suggestion_idx_ + (shift ? n - 1 : 1)) % n;
            apply_selected_suggestion();
            return;
        }
        const std::string token = active_completion_token();
        last_complete_prefix_ = token;
        waiting_tab_cycle_ = true;
        tab_reverse_ = shift;
        if (on_complete_req_) on_complete_req_(token);
        return;
    }

    if (is("BACKSPACE")) {
        if (has_selection()) {
            delete_selection();
        } else if (caret_ > 0) {
            const size_t prev = ctrl ? prev_word(caret_) : prev_utf8(caret_);
            input_.erase(prev, caret_ - prev);
            caret_ = sel_anchor_ = prev;
        }
        history_idx_ = -1;
        clear_suggestions();
        return;
    }

    if (is("DEL") || is("KP_DEL")) {
        if (has_selection()) {
            delete_selection();
        } else if (caret_ < input_.size()) {
            const size_t next = ctrl ? next_word(caret_) : next_utf8(caret_);
            input_.erase(caret_, next - caret_);
            sel_anchor_ = caret_;
        }
        history_idx_ = -1;
        clear_suggestions();
        return;
    }

    if (is("LEFTARROW") || is("KP_LEFTARROW")) {
        if (!shift && has_selection()) {
            size_t a = 0, b = 0;
            sel_range(a, b);
            caret_ = sel_anchor_ = a;
        } else {
            caret_ = ctrl ? prev_word(caret_) : prev_utf8(caret_);
            if (!shift) sel_anchor_ = caret_;
        }
        return;
    }

    if (is("RIGHTARROW") || is("KP_RIGHTARROW")) {
        if (!shift && has_selection()) {
            size_t a = 0, b = 0;
            sel_range(a, b);
            caret_ = sel_anchor_ = b;
        } else {
            caret_ = ctrl ? next_word(caret_) : next_utf8(caret_);
            if (!shift) sel_anchor_ = caret_;
        }
        return;
    }

    if (is("HOME") || is("KP_HOME")) {
        if (ctrl) {
            scroll_lines_ = static_cast<int>(lines_.size());
            return;
        }
        caret_ = 0;
        if (!shift) sel_anchor_ = caret_;
        return;
    }

    if (is("END") || is("KP_END")) {
        if (ctrl) {
            scroll_lines_ = 0;
            return;
        }
        caret_ = input_.size();
        if (!shift) sel_anchor_ = caret_;
        return;
    }

    if (is("UPARROW") || is("KP_UPARROW")) {
        if (history_.empty()) return;
        clear_suggestions();
        if (history_idx_ < 0) {
            draft_backup_ = input_;
            history_idx_ = static_cast<int>(history_.size()) - 1;
        } else if (history_idx_ > 0) {
            --history_idx_;
        }
        input_ = history_[static_cast<size_t>(history_idx_)];
        caret_ = sel_anchor_ = input_.size();
        return;
    }

    if (is("DOWNARROW") || is("KP_DOWNARROW")) {
        if (history_idx_ < 0) return;
        clear_suggestions();
        if (history_idx_ + 1 < static_cast<int>(history_.size())) {
            ++history_idx_;
            input_ = history_[static_cast<size_t>(history_idx_)];
        } else {
            history_idx_ = -1;
            input_ = draft_backup_;
        }
        caret_ = sel_anchor_ = input_.size();
        return;
    }

    if (is("PGUP") || is("KP_PGUP")) {
        scroll_lines_ += 10;
        return;
    }
    if (is("PGDN") || is("KP_PGDN")) {
        scroll_lines_ = std::max(0, scroll_lines_ - 10);
        return;
    }
    if (is("MWHEELUP")) {
        scroll_lines_ += 3;
        return;
    }
    if (is("MWHEELDOWN")) {
        scroll_lines_ = std::max(0, scroll_lines_ - 3);
        return;
    }

    if (ctrl && !repeat) {
        if (is("a")) {
            sel_anchor_ = 0;
            caret_ = input_.size();
        } else if (is("c") || is("x")) {
            std::string clip;
            if (has_selection()) {
                size_t a = 0, b = 0;
                sel_range(a, b);
                clip = input_.substr(a, b - a);
                if (is("x")) {
                    delete_selection();
                    history_idx_ = -1;
                    clear_suggestions();
                }
            } else {
                clip = input_;
            }
            copy_to_clipboard(clip);
        } else if (is("v")) {
            const std::string clip = read_from_clipboard();
            if (!clip.empty()) insert_utf8(clip.c_str(), clip.size());
        } else if (is("l")) {
            clear_lines();
        }
    }
}

void ConsoleScreen::update_and_draw(UiCanvas& canvas, const ConsoleContextInfo& ctx, float dt) {
    dt = clampf(dt, 0.0f, 0.05f);
    const float target = open_ ? 1.0f : 0.0f;
    if (open_) {
        open_anim_ = std::min(1.0f, open_anim_ + dt / 0.14f);
        blink_timer_ += dt;
    } else {
        open_anim_ = std::max(0.0f, open_anim_ - dt / 0.11f);
    }

    if (open_anim_ <= 0.005f) {
        open_anim_ = 0.0f;
        return;
    }
    (void)target;

    const UiViewport& vp = canvas.viewport();
    const float u = clampf(open_anim_, 0.0f, 1.0f);
    const float ease = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
    const float a = ease;

    // SkyUI-inspired bottom-docked full-width obsidian drawer (~37% height at 1080p)
    const float panel_h = vp.ry(396.0f);
    const float slide_y = (1.0f - ease) * panel_h;
    const float panel_y = 1.0f - panel_h + slide_y;

    // Soft top feather shadow above the drawer edge
    const float feather_h = vp.ry(26.0f);
    canvas.box("con.sh", 0.0f, panel_y - feather_h, 1.0f, feather_h,
               0x00000000u, 0, kZConsole, 0.0f,
               mul_alpha(0x050407B0u, a), BLSE_GRADIENT_VERTICAL, true);

    // Main translucent obsidian drawer backdrop
    canvas.box("con.bg", 0.0f, panel_y, 1.0f, panel_h + vp.ry(4.0f),
               mul_alpha(0x09080CE4u, a), 0, kZConsole + 1, 0.0f,
               mul_alpha(0x050408F2u, a), BLSE_GRADIENT_VERTICAL, true);

    // Crisp gilt top hairline + faint inner sheen (matches GiltUI gothic aesthetic + SkyUI clean cut)
    canvas.line("con.top", 0.0f, panel_y, 1.0f, panel_y,
                mul_alpha(0xC9A35CA4u, a), vp.line_px(1.5f), kZConsole + 2, true);
    canvas.line("con.top2", 0.0f, panel_y + vp.ry(2.0f), 1.0f, panel_y + vp.ry(2.0f),
                mul_alpha(0xF2E8D418u, a), 1, kZConsole + 2, true);

    // Column geometry
    const float pad_x       = vp.rx(34.0f);
    const float right_col_w = vp.rx(340.0f);
    const float gap_x       = vp.rx(28.0f);
    const float log_x       = pad_x;
    const float log_w       = std::max(vp.rx(320.0f), 1.0f - pad_x * 2.0f - right_col_w - gap_x);
    const float sep_x       = log_x + log_w + gap_x * 0.5f;
    const float right_edge  = 1.0f - pad_x;

    const float input_h     = vp.ry(40.0f);
    const float input_y     = panel_y + panel_h - input_h;
    const float log_top_y   = panel_y + vp.ry(14.0f);
    const bool show_sugg    = !suggestions_.empty();
    const float sugg_h      = show_sugg ? vp.ry(26.0f) : 0.0f;
    const float log_bot_y   = input_y - vp.ry(8.0f) - (show_sugg ? sugg_h + vp.ry(4.0f) : 0.0f);
    const float log_h       = std::max(vp.ry(40.0f), log_bot_y - log_top_y);

    // Subtle vertical divider between left output log and right-aligned context info
    canvas.line("con.vsep", sep_x, panel_y + vp.ry(18.0f), sep_x, input_y - vp.ry(12.0f),
                mul_alpha(0xC9A35C24u, a), 1, kZConsole + 2, true);

    // Subtle input divider hairline spanning full width
    canvas.line("con.isep", pad_x, input_y, right_edge, input_y,
                mul_alpha(0xC9A35C44u, a), 1, kZConsole + 2, true);

    // ---------------------------------------------------------------- Left: Scrollable Log Output
    const int log_font_px = vp.font_px(15.0f);
    const float row_h = vp.ry(20.0f);
    const int max_vis_rows = std::max(1, static_cast<int>(std::floor(log_h / row_h)));

    // Estimate characters per row cleanly from Consolas glyph width
    float char_w = 0.0f, char_h = 0.0f;
    if (!canvas.measure_text("MMMMMMMMMM", log_font_px, font_mono_.c_str(), 400, 0, char_w, char_h) || char_w <= 0.0f) {
        char_w = vp.rx(84.0f);
    }
    const float single_cw = char_w * 0.1f;
    const size_t wrap_cols = static_cast<size_t>(std::clamp(static_cast<int>((log_w - vp.rx(16.0f)) / std::max(0.0005f, single_cw)), 32, 180));

    if (wrapped_version_ != lines_version_ || wrapped_cols_ != wrap_cols) {
        wrapped_cache_.clear();
        wrapped_cache_.reserve(lines_.size() + 16);
        for (const auto& entry : lines_) {
            append_wrapped_rows(entry, wrap_cols, wrapped_cache_);
        }
        wrapped_version_ = lines_version_;
        wrapped_cols_ = wrap_cols;
    }

    const int total_rows = static_cast<int>(wrapped_cache_.size());
    const int max_scroll = std::max(0, total_rows - max_vis_rows);
    if (scroll_lines_ > max_scroll) scroll_lines_ = max_scroll;
    if (scroll_lines_ < 0) scroll_lines_ = 0;

    const int end_row = total_rows - scroll_lines_;
    const int start_row = std::max(0, end_row - max_vis_rows);
    const int shown_rows = std::max(0, end_row - start_row);

    const ClipRect log_clip{ true, log_x, log_top_y, log_w - vp.rx(10.0f), log_h };
    char lid[24];
    for (int i = 0; i < shown_rows; ++i) {
        const auto& row = wrapped_cache_[static_cast<size_t>(start_row + i)];
        if (row.text.empty()) continue;
        // Anchor rows upward from bottom of log area so short logs sit naturally right above the input line (like SkyUI)
        const float ry = log_bot_y - static_cast<float>(shown_rows - i) * row_h;
        std::snprintf(lid, sizeof(lid), "con.ln.%d", i);
        canvas.text(lid, row.text.c_str(), log_x, ry,
                    mul_alpha(color_for_severity(row.severity), a),
                    log_font_px, font_mono_.c_str(), 400, 0, 0, 0,
                    kZConsole + 3, 0.0f, 1.0f, true, log_clip);
    }

    // Thin scrollbar track + thumb when output overflows visible height
    if (max_scroll > 0) {
        const float sb_w = vp.rx(3.0f);
        const float sb_x = log_x + log_w - sb_w;
        canvas.box("con.sb.tr", sb_x, log_top_y, sb_w, log_h,
                   mul_alpha(0xFFFFFF16u, a), 0, kZConsole + 2, 0.0f, 0, BLSE_GRADIENT_NONE, true);
        const float thumb_frac = clampf(static_cast<float>(max_vis_rows) / static_cast<float>(total_rows), 0.10f, 1.0f);
        const float thumb_h = std::max(vp.ry(18.0f), log_h * thumb_frac);
        const float scroll_frac = 1.0f - (static_cast<float>(scroll_lines_) / static_cast<float>(max_scroll));
        const float thumb_y = log_top_y + (log_h - thumb_h) * scroll_frac;
        canvas.box("con.sb.th", sb_x, thumb_y, sb_w, thumb_h,
                   mul_alpha(0xC9A35CC8u, a), 0, kZConsole + 3, 0.0f, 0, BLSE_GRADIENT_NONE, true);
    }

    if (scroll_lines_ > 0) {
        char badge[64];
        std::snprintf(badge, sizeof(badge), "\xE2\x86\x93 %d newer  \xC2\xB7  Ctrl+End", scroll_lines_);
        canvas.text("con.scrb", badge, log_x + log_w - vp.rx(12.0f), log_top_y,
                    mul_alpha(0xC9A35CE0u, a), vp.font_px(12.5f), font_mono_.c_str(), 400, 0,
                    2, 0, kZConsole + 4, 0.0f, 1.0f, true);
    }

    // ---------------------------------------------------------------- Inline Tab Autocomplete Strip
    if (show_sugg) {
        const float sy = input_y - vp.ry(6.0f) - sugg_h;
        canvas.box("con.ac.bg", log_x, sy, log_w, sugg_h,
                   mul_alpha(0x110E16E4u, a), mul_alpha(0xC9A35C40u, a), kZConsole + 3,
                   vp.ry(2.0f), 0, BLSE_GRADIENT_NONE, true);

        const int ac_font = vp.font_px(13.5f);
        const int total_s = static_cast<int>(suggestions_.size());
        const int max_chips = std::min(5, total_s);
        int window_start = 0;
        if (suggestion_idx_ >= max_chips) window_start = suggestion_idx_ - max_chips + 1;

        float cx = log_x + vp.rx(10.0f);
        const float max_x = log_x + log_w - vp.rx(220.0f);
        char cid[24];
        for (int i = 0; i < max_chips; ++i) {
            const int idx = window_start + i;
            if (idx >= total_s) break;
            const auto& item = suggestions_[static_cast<size_t>(idx)];
            const bool active = (idx == suggestion_idx_);
            float tw = 0.0f, th = 0.0f;
            canvas.measure_text(item.name.c_str(), ac_font, font_mono_.c_str(), active ? 700 : 400, 0, tw, th);
            if (tw <= 0.0f) tw = static_cast<float>(item.name.size()) * single_cw;
            if (i > 0 && cx + tw > max_x) break;
            if (active) {
                canvas.box("con.ac.hl", cx - vp.rx(5.0f), sy + vp.ry(3.0f),
                           tw + vp.rx(10.0f), sugg_h - vp.ry(6.0f),
                           mul_alpha(0xC9A35C30u, a), mul_alpha(0xC9A35C88u, a), kZConsole + 4,
                           vp.ry(2.0f), 0, BLSE_GRADIENT_NONE, true);
            }
            std::snprintf(cid, sizeof(cid), "con.ac.%d", i);
            canvas.text(cid, item.name.c_str(), cx, sy + sugg_h * 0.5f,
                        mul_alpha(active ? 0xF0D898FFu : 0xB8B0A4E0u, a),
                        ac_font, font_mono_.c_str(), active ? 700 : 400, 0, 0, 1,
                        kZConsole + 5, 0.0f, 1.0f, true);
            cx += tw + vp.rx(18.0f);
        }

        // Show active CVar current value or command help on the right of the autocomplete strip
        if (suggestion_idx_ >= 0 && suggestion_idx_ < total_s) {
            const auto& sel = suggestions_[static_cast<size_t>(suggestion_idx_)];
            std::string note;
            if (sel.is_cvar) {
                note = sel.detail.empty() ? "cvar" : ("= " + sel.detail);
            } else if (!sel.detail.empty()) {
                note = sel.detail;
            }
            if (note.size() > 38) {
                size_t cut = 35;
                while (cut > 0 && (static_cast<unsigned char>(note[cut]) & 0xC0u) == 0x80u) --cut;
                note.resize(cut);
                note += "...";
            }
            if (!note.empty()) {
                canvas.text("con.ac.dt", note.c_str(), log_x + log_w - vp.rx(10.0f), sy + sugg_h * 0.5f,
                            mul_alpha(0x9C9488E0u, a), vp.font_px(12.5f), font_mono_.c_str(), 400, 0,
                            2, 1, kZConsole + 5, 0.0f, 1.0f, true);
            }
        }
    }

    // ---------------------------------------------------------------- Command Input Line
    const int in_font_px = vp.font_px(16.0f);
    const float in_cy = input_y + input_h * 0.5f;
    canvas.text("con.prm", "\xE2\x80\xBA", log_x, in_cy,
                mul_alpha(theme::kGilt, a), vp.font_px(18.0f), font_mono_.c_str(), 700, 0,
                0, 1, kZConsole + 4, 0.0f, 1.0f, true);

    const float text_x = log_x + vp.rx(18.0f);
    const float text_max_w = std::max(vp.rx(120.0f), log_w - vp.rx(22.0f));
    const ClipRect in_clip{ true, text_x - vp.rx(2.0f), input_y + vp.ry(2.0f), text_max_w + vp.rx(6.0f), input_h - vp.ry(4.0f) };

    // Measure prefix up to caret for accurate blinking bar + horizontal scrolling on long lines
    float caret_dx = 0.0f, dummy_h = 0.0f;
    if (caret_ > 0) {
        const std::string pfx = input_.substr(0, caret_);
        if (!canvas.measure_text(pfx.c_str(), in_font_px, font_mono_.c_str(), 400, 0, caret_dx, dummy_h)) {
            caret_dx = static_cast<float>(pfx.size()) * single_cw;
        }
    }
    const float scroll_x = (caret_dx > text_max_w - vp.rx(12.0f)) ? (caret_dx - (text_max_w - vp.rx(12.0f))) : 0.0f;

    // Selection highlight rectangle
    if (has_selection()) {
        size_t sa = 0, sb = 0;
        sel_range(sa, sb);
        float xa = 0.0f, xb = 0.0f;
        if (sa > 0) {
            const std::string pa = input_.substr(0, sa);
            if (!canvas.measure_text(pa.c_str(), in_font_px, font_mono_.c_str(), 400, 0, xa, dummy_h))
                xa = static_cast<float>(pa.size()) * single_cw;
        }
        if (sb > 0) {
            const std::string pb = input_.substr(0, sb);
            if (!canvas.measure_text(pb.c_str(), in_font_px, font_mono_.c_str(), 400, 0, xb, dummy_h))
                xb = static_cast<float>(pb.size()) * single_cw;
        }
        canvas.box("con.sel", text_x + xa - scroll_x, in_cy - vp.ry(10.0f),
                   std::max(vp.rx(2.0f), xb - xa), vp.ry(20.0f),
                   mul_alpha(0x8C222A98u, a), 0, kZConsole + 3, 0.0f, 0, BLSE_GRADIENT_NONE, true, in_clip);
    }

    if (!input_.empty()) {
        canvas.text("con.in", input_.c_str(), text_x - scroll_x, in_cy,
                    mul_alpha(0xF4EEE2FFu, a), in_font_px, font_mono_.c_str(), 400, 0,
                    0, 1, kZConsole + 4, 0.0f, 1.0f, true, in_clip);
    } else {
        canvas.text("con.hint", "Enter command...", text_x, in_cy,
                    mul_alpha(0x7C756C90u, a), in_font_px, font_mono_.c_str(), 400, 0,
                    0, 1, kZConsole + 4, 0.0f, 1.0f, true, in_clip);
    }

    // Crisp blinking vertical caret (solid while typing, blinks smoothly at ~1Hz when idle)
    const bool show_caret = open_ && (std::fmod(blink_timer_, 1.04f) < 0.58f);
    if (show_caret) {
        const float cx = text_x + caret_dx - scroll_x;
        canvas.box("con.car", cx, in_cy - vp.ry(9.5f), vp.rx(1.6f), vp.ry(19.0f),
                   mul_alpha(0xE8D49CFFu, a), 0, kZConsole + 5, 0.0f, 0, BLSE_GRADIENT_NONE, true, in_clip);
    }

    // ---------------------------------------------------------------- Right: Live SkyUI-Style Context Readout
    float ry = panel_y + vp.ry(18.0f);
    const float r_step = vp.ry(21.0f);
    const int r_title_px = vp.font_px(17.5f);
    const int r_body_px = vp.font_px(14.0f);
    const ClipRect r_clip{ true, sep_x + vp.rx(8.0f), panel_y + vp.ry(8.0f), right_edge - (sep_x + vp.rx(8.0f)) + vp.rx(4.0f), input_y - panel_y - vp.ry(14.0f) };

    if (ctx.in_level) {
        const std::string title = !ctx.target_name.empty() ? ctx.target_name
                                : (!ctx.map_name.empty() ? ctx.map_name : "In World");
        canvas.text("con.r.t", title.c_str(), right_edge, ry,
                    mul_alpha(0xEDE2CCFFu, a), r_title_px, font_text_.c_str(), 600, 0,
                    2, 0, kZConsole + 3, 0.0f, 1.0f, true, r_clip);
        ry += vp.ry(26.0f);

        auto draw_r = [&](const char* id, const std::string& line, uint32_t col = 0xBDB5A8E4u) {
            if (line.empty()) return;
            canvas.text(id, line.c_str(), right_edge, ry, mul_alpha(col, a), r_body_px,
                        font_mono_.c_str(), 400, 0, 2, 0, kZConsole + 3, 0.0f, 1.0f, true, r_clip);
            ry += r_step;
        };

        if (!ctx.target_name.empty() && !ctx.target_class.empty()) {
            draw_r("con.r.tc", lang::fill("Target: %s", {lang::tr(ctx.target_class)}), 0xC9B382E8u);
        }
        if (!ctx.map_name.empty()) {
            draw_r("con.r.mp", lang::fill("Map: %s", {lang::tr(ctx.map_name)}));
        }
        if (!ctx.clan_name.empty()) {
            draw_r("con.r.cl", lang::fill("Clan: %s", {lang::tr(ctx.clan_name)}));
        }
        char buf[96];
        std::snprintf(buf, sizeof(buf), "Health: %d/%d   Blood: %d/%d",
                      ctx.health, ctx.max_health, ctx.blood, ctx.max_blood);
        draw_r("con.r.vb", buf);
        std::snprintf(buf, sizeof(buf), "Humanity: %d   Masquerade: %d/5",
                      ctx.humanity, ctx.masquerade);
        draw_r("con.r.hm", buf);
        std::snprintf(buf, sizeof(buf), "XP: %d   Money: $%d", ctx.xp, ctx.money);
        draw_r("con.r.xm", buf);
    } else {
        canvas.text("con.r.t", "Developer Console", right_edge, ry,
                    mul_alpha(0xEDE2CCFFu, a), r_title_px, font_text_.c_str(), 600, 0,
                    2, 0, kZConsole + 3, 0.0f, 1.0f, true, r_clip);
        ry += vp.ry(26.0f);
        canvas.text("con.r.s1", "State: Main Menu", right_edge, ry,
                    mul_alpha(0xBDB5A8E4u, a), r_body_px, font_mono_.c_str(), 400, 0,
                    2, 0, kZConsole + 3, 0.0f, 1.0f, true, r_clip);
        ry += r_step;
        canvas.text("con.r.s2", "Type 'blse' or 'help'", right_edge, ry,
                    mul_alpha(0x989086D0u, a), r_body_px, font_mono_.c_str(), 400, 0,
                    2, 0, kZConsole + 3, 0.0f, 1.0f, true, r_clip);
    }

    // Subtle right-aligned keybind legend along the bottom input bar
    canvas.text("con.leg", "Tab Complete  \xC2\xB7  \xE2\x86\x91\xE2\x86\x93 History  \xC2\xB7  PgUp/Dn Scroll  \xC2\xB7  ~ Close",
                right_edge, in_cy, mul_alpha(0x888078C8u, a), vp.font_px(12.5f),
                font_mono_.c_str(), 400, 0, 2, 1, kZConsole + 4, 0.0f, 1.0f, true);
}

} // namespace giltui
