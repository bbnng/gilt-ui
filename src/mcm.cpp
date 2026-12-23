#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "mcm.h"
#include "lang.h"
#include "ui_kit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_set>

namespace giltui {

namespace {

constexpr int kZMcm = theme::kZMenuBase + 160; // above FrontEnd menu & dialogs, below ScreenTransition
constexpr const char* kMcmLogoPath = "materials/giltui/frontend/mcm_logo.png";
constexpr const char* kGlowPath = "materials/giltui/menu_glow.png";

// Layout in 1920x1080 MenuFrame reference coordinates
constexpr float kFrameX = 118.0f;
constexpr float kFrameY = 66.0f;
constexpr float kFrameW = 1684.0f;
constexpr float kFrameH = 948.0f;

constexpr float kHeadH = 74.0f;
constexpr float kBodyTop = kFrameY + kHeadH + 14.0f;   // 154
constexpr float kBodyBot = kFrameY + kFrameH - 104.0f; // 910
constexpr float kBodyH = kBodyBot - kBodyTop;          // 756

constexpr float kSideX = kFrameX + 22.0f;              // 140
constexpr float kSideW = 316.0f;
constexpr float kSideDivX = kSideX + kSideW + 18.0f;   // 474

constexpr float kPaneX = kSideDivX + 24.0f;            // 498
constexpr float kPaneRight = kFrameX + kFrameW - 36.0f;// 1766
constexpr float kPaneW = kPaneRight - kPaneX;          // 1268
constexpr float kColGap = 44.0f;
constexpr float kColW = (kPaneW - kColGap - 22.0f) * 0.5f; // ~601
constexpr float kCol0X = kPaneX;
constexpr float kCol1X = kPaneX + kColW + kColGap;
constexpr float kColDivX = kPaneX + kColW + kColGap * 0.5f;
constexpr float kScrollBarX = kPaneRight - 8.0f;

constexpr float kRowH = 48.0f;
constexpr float kHeaderH = 44.0f;
constexpr float kSideRowH = 46.0f;

// Slider geometry inside a column (relative to column X)
constexpr float kSliderMinusOff = kColW - 214.0f;
constexpr float kSliderTrackOff = kColW - 186.0f;
constexpr float kSliderTrackW = 104.0f;
constexpr float kSliderPlusOff = kColW - 76.0f;

constexpr uint32_t kGilt = 0xC9A35CFFu;
constexpr uint32_t kGiltHi = 0xEAD08EFFu;
constexpr uint32_t kGiltDim = 0x8F7546CCu;
constexpr uint32_t kGlowCol = 0xD9B36A42u; // Main Menu soft blurry gilt hover glow
constexpr uint32_t kHair = 0xC9A35C36u;
constexpr uint32_t kBone = 0xEAE0CCFFu;
constexpr uint32_t kMuted = 0xB8AD99E6u;
constexpr uint32_t kDim = 0x8A7F6EC8u;
constexpr uint32_t kLiveCol = 0x86C88EFFu;
constexpr uint32_t kRestartCol = 0xD49B5EFFu;
constexpr uint32_t kBloodLo = 0x7A0E16FFu;
constexpr uint32_t kBloodHi = 0xD02A34FFu;

struct InMenusScope {
    UiCanvas& c;
    explicit InMenusScope(UiCanvas& canvas) : c(canvas) { c.set_force_in_menus(true); c.set_optical_center(true); }
    ~InMenusScope() { c.set_force_in_menus(false); c.set_optical_center(false); }
    InMenusScope(const InMenusScope&) = delete;
    InMenusScope& operator=(const InMenusScope&) = delete;
};

float smooth01(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::string trim_str(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string to_lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string to_upper(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

bool ieq(const std::string& a, const std::string& b) {
    return a.size() == b.size() && _stricmp(a.c_str(), b.c_str()) == 0;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

bool read_text_file(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart >= 0 && sz.QuadPart <= (1LL << 20);
    if (ok && sz.QuadPart > 0) {
        out.resize(static_cast<size_t>(sz.QuadPart));
        DWORD got = 0;
        ok = ReadFile(h, &out[0], static_cast<DWORD>(out.size()), &got, nullptr) != 0 && got == out.size();
        out.resize(ok ? got : 0);
    }
    CloseHandle(h);
    if (ok && out.size() >= 2 &&
        ((static_cast<unsigned char>(out[0]) == 0xFF && static_cast<unsigned char>(out[1]) == 0xFE) ||
         (static_cast<unsigned char>(out[0]) == 0xFE && static_cast<unsigned char>(out[1]) == 0xFF))) {
        out.clear();
        return false;
    }
    return ok;
}

void ensure_parent_dirs(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos || slash == 0) return;
    const std::wstring dir = path.substr(0, slash);
    size_t i = 0;
    if (dir.size() >= 2 && dir[1] == L':') i = 2;
    else if (dir.size() >= 2 && (dir[0] == L'\\' || dir[0] == L'/') && (dir[1] == L'\\' || dir[1] == L'/')) {
        // UNC path: skip \\server\share
        const size_t s1 = dir.find_first_of(L"\\/", 2);
        if (s1 == std::wstring::npos) return;
        const size_t s2 = dir.find_first_of(L"\\/", s1 + 1);
        if (s2 == std::wstring::npos) return;
        i = s2;
    }
    while (i < dir.size()) {
        while (i < dir.size() && (dir[i] == L'\\' || dir[i] == L'/')) ++i;
        const size_t next = dir.find_first_of(L"\\/", i);
        const std::wstring part = (next == std::wstring::npos) ? dir : dir.substr(0, next);
        if (!part.empty()) CreateDirectoryW(part.c_str(), nullptr);
        if (next == std::wstring::npos) break;
        i = next + 1;
    }
}

bool write_text_file_atomic(const std::wstring& path, const std::string& text) {
    ensure_parent_dirs(path);
    const std::wstring tmp = path + L".mcm.tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = text.empty() || (WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size());
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool file_exists_w(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool dir_has_ext_w(const std::wstring& dir, const wchar_t* ext_pattern) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + ext_pattern).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            found = true;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

bool is_blse_kind(const std::string& kind) {
    return kind.compare(0, 4, "BLSE") == 0 || ieq(kind, "PY");
}

std::string normalize_kind_tag(const std::string& raw) {
    const std::string u = to_upper(trim_str(raw));
    if (u == "PY" || u == "PYTHON") return "BLSE \xC2\xB7 PY";
    if (u == "DLL" || u == "PLUGIN") return "BLSE \xC2\xB7 DLL";
    return u;
}

std::string format_blse_kind(bool has_dll, bool has_py) {
    if (has_dll && has_py) return "BLSE \xC2\xB7 DLL/PY";
    if (has_dll) return "BLSE \xC2\xB7 DLL";
    if (has_py) return "BLSE \xC2\xB7 PY";
    return "BLSE";
}

std::string strip_inline_comment(const std::string& raw_val) {
    bool in_quote = false;
    for (size_t i = 0; i < raw_val.size(); ++i) {
        if (raw_val[i] == '"') in_quote = !in_quote;
        if (!in_quote && raw_val[i] == ';') return trim_str(raw_val.substr(0, i));
    }
    return trim_str(raw_val);
}

std::string extract_inline_comment(const std::string& raw_val) {
    bool in_quote = false;
    for (size_t i = 0; i < raw_val.size(); ++i) {
        if (raw_val[i] == '"') in_quote = !in_quote;
        if (!in_quote && raw_val[i] == ';') return trim_str(raw_val.substr(i + 1));
    }
    return {};
}

bool parse_number(const std::string& s, float& out, bool& is_float) {
    const std::string t = trim_str(s);
    if (t.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0' || !std::isfinite(v)) return false;
    out = static_cast<float>(v);
    is_float = (t.find('.') != std::string::npos || t.find('e') != std::string::npos || t.find('E') != std::string::npos);
    return true;
}

bool parse_bool_val(const std::string& s) {
    const std::string l = to_lower(trim_str(s));
    return l == "1" || l == "true" || l == "yes" || l == "on";
}

// Extracts "(min to max, default X)" or "(min-max)" patterns from INI comments.
bool extract_range_from_comment(const std::string& desc, float& out_min, float& out_max, std::string& out_def) {
    const std::string low = to_lower(desc);
    // Look for "<num> to <num>"
    for (size_t i = 0; i < low.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(low[i])) &&
            !(low[i] == '-' && i + 1 < low.size() && std::isdigit(static_cast<unsigned char>(low[i + 1]))))
            continue;
        char* end1 = nullptr;
        const double v1 = std::strtod(low.c_str() + i, &end1);
        if (end1 == low.c_str() + i) continue;
        size_t pos = static_cast<size_t>(end1 - low.c_str());
        while (pos < low.size() && low[pos] == ' ') ++pos;
        size_t sep_len = 0;
        if (pos + 2 <= low.size() && low.compare(pos, 2, "to") == 0 &&
            (pos + 2 == low.size() || !std::isalpha(static_cast<unsigned char>(low[pos + 2])))) {
            sep_len = 2;
        } else if (pos + 2 <= low.size() && low.compare(pos, 2, "..") == 0) {
            sep_len = 2;
        } else if (pos < low.size() && low[pos] == '-' && pos > 0 && low[pos - 1] != ' ') {
            sep_len = 1;
        }
        if (sep_len == 0) { i = pos; continue; }
        pos += sep_len;
        while (pos < low.size() && low[pos] == ' ') ++pos;
        char* end2 = nullptr;
        const double v2 = std::strtod(low.c_str() + pos, &end2);
        if (end2 > low.c_str() + pos && v2 > v1) {
            out_min = static_cast<float>(v1);
            out_max = static_cast<float>(v2);
            // Try to find "default <num>" nearby
            const size_t dpos = low.find("default", static_cast<size_t>(end2 - low.c_str()));
            if (dpos != std::string::npos && dpos < static_cast<size_t>(end2 - low.c_str()) + 32) {
                size_t p = dpos + 7;
                while (p < low.size() && (low[p] == ' ' || low[p] == ':' || low[p] == '=')) ++p;
                char* end3 = nullptr;
                const double vd = std::strtod(low.c_str() + p, &end3);
                if (end3 > low.c_str() + p && std::isfinite(vd)) {
                    out_def = desc.substr(p, static_cast<size_t>(end3 - (low.c_str() + p)));
                }
            }
            return true;
        }
    }
    return false;
}

// Extracts "In-game: <cmd> ..." live command hints from comments (like Auspex Audio).
void extract_ingame_command(const std::string& desc, McmControl& ctrl) {
    const std::string low = to_lower(desc);
    const size_t p = low.find("in-game:");
    if (p == std::string::npos) return;
    std::string rest = trim_str(desc.substr(p + 8));
    // Cut at period or newline if any
    const size_t nl = rest.find_first_of("\r\n");
    if (nl != std::string::npos) rest = trim_str(rest.substr(0, nl));
    if (rest.empty()) return;

    // Split tokens
    std::vector<std::string> toks;
    size_t i = 0;
    while (i < rest.size()) {
        while (i < rest.size() && rest[i] == ' ') ++i;
        size_t s = i;
        while (i < rest.size() && rest[i] != ' ') ++i;
        if (i > s) toks.push_back(rest.substr(s, i - s));
    }
    if (toks.empty()) return;
    const std::string& cmd = toks[0];
    if (cmd.size() < 2) return;

    // Check for "sa_tweaks dialogue_glass 0 / 1"
    if (toks.size() >= 3 && toks[1].find('/') == std::string::npos &&
        !std::isdigit(static_cast<unsigned char>(toks[1][0])) && toks[2] != "/") {
        ctrl.command = cmd + " " + toks[1] + " {value}";
        ctrl.live = true;
        return;
    }
    // Check for "sa_reverb_mode hybrid / parametric"
    if (toks.size() >= 4 && toks[2] == "/" &&
        std::isalpha(static_cast<unsigned char>(toks[1][0])) &&
        std::isalpha(static_cast<unsigned char>(toks[3][0]))) {
        ctrl.kind = McmKind::Choice;
        ctrl.choices = {toks[1], toks[3]};
        ctrl.choice_labels = {mcm_humanize_key(toks[1]), mcm_humanize_key(toks[3])};
        ctrl.command = cmd + " {value}";
        ctrl.live = true;
        return;
    }
    // Special case: "sa_reverb 1 0.55" for reverb_wet
    if (ieq(cmd, "sa_reverb") && toks.size() >= 3 && toks[1] == "1" && toks[2].find('.') != std::string::npos) {
        ctrl.command = "sa_reverb 1 {value}";
        ctrl.live = true;
        return;
    }
    ctrl.command = cmd + " {value}";
    ctrl.live = true;
}

float choose_step(float mn, float mx, bool is_float) {
    const float span = mx - mn;
    if (!is_float) {
        if (span <= 24.0f) return 1.0f;
        if (span <= 100.0f) return 2.0f;
        if (span <= 512.0f) return 16.0f;
        if (span <= 2048.0f) return 64.0f;
        return 128.0f;
    }
    if (span <= 0.6f) return 0.02f;
    if (span <= 2.5f) return 0.05f;
    if (span <= 10.0f) return 0.1f;
    if (span <= 50.0f) return 0.5f;
    return 1.0f;
}

std::string prettify_mod_id(const std::string& id) {
    static const struct { const char* raw; const char* pretty; } kKnown[] = {
        {"giltui", "GiltUI"},
        {"auspex_audio", "Auspex Audio"},
        {"jolt_ragdolls", "Dead Weight"},
        {"sprint", "Sprint"},
        {"engine_fixes", "Engine Fixes & Tweaks"},
        {"engine_fixes_intro", "Engine Fixes Intro"},
        {"advanced_character_creation", "Advanced Character Creation"},
        {"memory_expansion", "Memory Expansion"},
        {"vtmb-tweaks", "VTMB Tweaks"},
        {"ant2684-fixes-adjustments", "Ant2684 Fixes & Adjustments"},
        {"protean-frenzy-improved", "Protean & Frenzy Improved"},
        {"wesp-fixes", "Wesp Fixes"},
        {"loader", "VTM Loader"},
    };
    for (const auto& k : kKnown) {
        if (ieq(id, k.raw)) return k.pretty;
    }
    return mcm_humanize_key(id);
}

// ---- Minimal self-contained JSON parser (for mod-supplied mcm.json schemas)
struct JVal {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JVal> arr;
    std::map<std::string, JVal> obj;

    const JVal* get(const char* k) const {
        if (type != Object) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string str_or(const char* k, const std::string& def = "") const {
        const JVal* v = get(k);
        if (!v) return def;
        if (v->type == String) return v->str;
        if (v->type == Number) return mcm_format_number(static_cast<float>(v->num), std::floor(v->num) == v->num ? 0 : 2);
        if (v->type == Bool) return v->b ? "1" : "0";
        return def;
    }
    bool bool_or(const char* k, bool def = false) const {
        const JVal* v = get(k);
        if (!v) return def;
        if (v->type == Bool) return v->b;
        if (v->type == Number) return v->num != 0.0;
        if (v->type == String) return parse_bool_val(v->str);
        return def;
    }
    float float_or(const char* k, float def = 0.0f) const {
        const JVal* v = get(k);
        if (!v) return def;
        if (v->type == Number) return static_cast<float>(v->num);
        if (v->type == String) return static_cast<float>(std::atof(v->str.c_str()));
        return def;
    }
    int int_or(const char* k, int def = 0) const {
        const JVal* v = get(k);
        if (!v) return def;
        if (v->type == Number) return static_cast<int>(std::lround(v->num));
        if (v->type == String) return std::atoi(v->str.c_str());
        return def;
    }
};

struct JsonParser {
    const std::string& s;
    size_t p = 0;

    void skip_ws() {
        while (p < s.size()) {
            const char c = s[p];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++p; continue; }
            if (c == '/' && p + 1 < s.size() && s[p + 1] == '/') {
                while (p < s.size() && s[p] != '\n') ++p;
                continue;
            }
            break;
        }
    }

    static bool parse_hex4(const std::string& str, size_t at, uint32_t& out) {
        if (at + 4 > str.size()) return false;
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i) {
            const char c = str[at + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        out = v;
        return true;
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    bool parse_str(std::string& out) {
        skip_ws();
        if (p >= s.size() || s[p] != '"') return false;
        ++p;
        out.clear();
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') return true;
            if (c == '\\' && p < s.size()) {
                char e = s[p++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(s, p, cp)) return false;
                        p += 4;
                        if (cp >= 0xD800u && cp <= 0xDBFFu && p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                            uint32_t lo = 0;
                            if (parse_hex4(s, p + 2, lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                                p += 6;
                            }
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_val(JVal& out, int depth = 0) {
        if (depth > 24) return false;
        skip_ws();
        if (p >= s.size()) return false;
        const char c = s[p];
        if (c == '"') {
            out.type = JVal::String;
            return parse_str(out.str);
        }
        if (c == '{') {
            out.type = JVal::Object;
            ++p;
            skip_ws();
            if (p < s.size() && s[p] == '}') { ++p; return true; }
            while (p < s.size()) {
                std::string k;
                if (!parse_str(k)) return false;
                skip_ws();
                if (p >= s.size() || s[p] != ':') return false;
                ++p;
                JVal v;
                if (!parse_val(v, depth + 1)) return false;
                out.obj[std::move(k)] = std::move(v);
                skip_ws();
                if (p < s.size() && s[p] == ',') { ++p; skip_ws(); if (p < s.size() && s[p] == '}') { ++p; return true; } continue; }
                if (p < s.size() && s[p] == '}') { ++p; return true; }
                return false;
            }
            return false;
        }
        if (c == '[') {
            out.type = JVal::Array;
            ++p;
            skip_ws();
            if (p < s.size() && s[p] == ']') { ++p; return true; }
            while (p < s.size()) {
                JVal v;
                if (!parse_val(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                skip_ws();
                if (p < s.size() && s[p] == ',') { ++p; skip_ws(); if (p < s.size() && s[p] == ']') { ++p; return true; } continue; }
                if (p < s.size() && s[p] == ']') { ++p; return true; }
                return false;
            }
            return false;
        }
        if (s.compare(p, 4, "true") == 0) { out.type = JVal::Bool; out.b = true; p += 4; return true; }
        if (s.compare(p, 5, "false") == 0) { out.type = JVal::Bool; out.b = false; p += 5; return true; }
        if (s.compare(p, 4, "null") == 0) { out.type = JVal::Null; p += 4; return true; }
        if (c != '-' && !(c >= '0' && c <= '9')) return false;
        char* end = nullptr;
        const double num = std::strtod(s.c_str() + p, &end);
        if (end == s.c_str() + p || !std::isfinite(num)) return false;
        out.type = JVal::Number;
        out.num = num;
        p = static_cast<size_t>(end - s.c_str());
        return true;
    }
};

std::string truncate_str(const std::string& s, size_t max_chars) {
    size_t cp_count = 0;
    for (unsigned char b : s) {
        if ((b & 0xC0u) != 0x80u) ++cp_count;
    }
    if (cp_count <= max_chars) return s;
    const size_t keep = (max_chars <= 3) ? max_chars : (max_chars - 3);
    size_t cut = 0;
    size_t seen = 0;
    while (cut < s.size()) {
        const unsigned char b = static_cast<unsigned char>(s[cut]);
        if ((b & 0xC0u) != 0x80u) {
            if (seen == keep) break;
            ++seen;
        }
        ++cut;
    }
    return (max_chars <= 3) ? s.substr(0, cut) : (s.substr(0, cut) + "...");
}

} // namespace

// ---------------------------------------------------------------- Pure helpers

std::string mcm_humanize_key(const std::string& raw) {
    std::string s = trim_str(raw);
    if (s.empty()) return s;
    // Strip Hungarian prefix like "bNoTracers" or "fGravity" or "iMaxCount"
    if (s.size() >= 3 && (s[0] == 'b' || s[0] == 'f' || s[0] == 'i' || s[0] == 'n') &&
        std::isupper(static_cast<unsigned char>(s[1]))) {
        s = s.substr(1);
    }
    std::string out;
    out.reserve(s.size() + 8);
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '_' || c == '-') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            continue;
        }
        if (i > 0 && std::isupper(static_cast<unsigned char>(c))) {
            const char prev = s[i - 1];
            const bool prev_lower = std::islower(static_cast<unsigned char>(prev)) != 0;
            const bool next_lower = (i + 1 < s.size()) && (std::islower(static_cast<unsigned char>(s[i + 1])) != 0);
            if ((prev_lower || (std::isupper(static_cast<unsigned char>(prev)) && next_lower)) &&
                !out.empty() && out.back() != ' ') {
                out.push_back(' ');
            }
        }
        if (out.empty() || out.back() == ' ') {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string mcm_format_number(float v, int decimals) {
    char buf[64] = {};
    decimals = std::clamp(decimals, 0, 4);
    if (decimals == 0) {
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::lround(v)));
    } else {
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, static_cast<double>(v));
        // Trim unnecessary trailing zeros only when decimals > 1? Keep fixed decimals for crisp alignment
        // except remove "-0.00" sign glitch.
        if (buf[0] == '-' && std::fabs(v) < 0.00005f) return buf + 1;
    }
    return buf;
}

bool mcm_read_ini_value(const std::string& content, const std::string& section,
                        const std::string& key, std::string& out) {
    size_t pos = 0;
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        pos = 3;
    }
    std::string cur_sec;
    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        if (nl == std::string::npos) nl = content.size();
        std::string line = content.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = nl + 1;

        const std::string t = trim_str(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t[0] == '[') {
            const size_t rb = t.find(']');
            if (rb != std::string::npos) cur_sec = trim_str(t.substr(1, rb - 1));
            continue;
        }
        if (!ieq(cur_sec, section)) continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_str(t.substr(0, eq));
        if (!ieq(k, key)) continue;
        std::string val = strip_inline_comment(t.substr(eq + 1));
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
        out = val;
        return true;
    }
    return false;
}

std::string mcm_update_ini_text(const std::string& content, const std::string& section,
                                const std::string& key, const std::string& new_value) {
    const std::string eol = (content.find("\r\n") != std::string::npos || content.empty()) ? "\r\n" : "\n";
    std::string bom;
    size_t start = 0;
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        bom = content.substr(0, 3);
        start = 3;
    }
    std::vector<std::string> lines;
    while (start <= content.size()) {
        const size_t nl = content.find('\n', start);
        if (nl == std::string::npos) {
            if (start < content.size()) lines.push_back(content.substr(start));
            break;
        }
        std::string line = content.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        start = nl + 1;
    }

    std::string cur_sec;
    int sec_insert_at = -1;
    bool updated = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string t = trim_str(lines[i]);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t[0] == '[') {
            const size_t rb = t.find(']');
            if (rb != std::string::npos) {
                cur_sec = trim_str(t.substr(1, rb - 1));
                if (ieq(cur_sec, section)) sec_insert_at = static_cast<int>(i) + 1;
            }
            continue;
        }
        if (ieq(cur_sec, section)) {
            sec_insert_at = static_cast<int>(i) + 1;
            const size_t eq = lines[i].find('=');
            if (eq != std::string::npos) {
                const std::string k = trim_str(lines[i].substr(0, eq));
                if (ieq(k, key)) {
                    // Preserve original indentation, spacing around '=', and any trailing '; comment'.
                    const std::string lhs = lines[i].substr(0, eq + 1);
                    const std::string rhs = lines[i].substr(eq + 1);
                    std::string lead_sp;
                    size_t p = 0;
                    while (p < rhs.size() && (rhs[p] == ' ' || rhs[p] == '\t')) { lead_sp.push_back(rhs[p]); ++p; }
                    std::string tail_comment;
                    bool in_q = false;
                    for (size_t j = p; j < rhs.size(); ++j) {
                        if (rhs[j] == '"') in_q = !in_q;
                        if (!in_q && rhs[j] == ';') {
                            // Keep spaces before ';' as well
                            size_t cstart = j;
                            while (cstart > p && (rhs[cstart - 1] == ' ' || rhs[cstart - 1] == '\t')) --cstart;
                            tail_comment = rhs.substr(cstart);
                            break;
                        }
                    }
                    lines[i] = lhs + lead_sp + new_value + tail_comment;
                    updated = true;
                    break;
                }
            }
        }
    }

    if (!updated) {
        const std::string pair_line = key + " = " + new_value;
        if (sec_insert_at >= 0) {
            lines.insert(lines.begin() + sec_insert_at, pair_line);
        } else {
            if (!lines.empty() && !lines.back().empty()) lines.emplace_back("");
            lines.push_back("[" + section + "]");
            lines.push_back(pair_line);
        }
    }

    std::string out = bom;
    for (size_t i = 0; i < lines.size(); ++i) {
        out += lines[i];
        out += eol;
    }
    return out;
}

bool mcm_read_text_file(const std::wstring& path, std::string& out) {
    return read_text_file(path, out);
}

std::wstring mcm_python_overrides_path(const std::wstring& loader_dir) {
    if (loader_dir.empty()) return {};
    std::wstring root = loader_dir;
    if (root.back() != L'\\' && root.back() != L'/') root.push_back(L'\\');
    return root + L"blse\\config\\mcm_python_overrides.ini";
}

bool mcm_write_ini_file(const std::wstring& path, const std::string& section,
                        const std::string& key, const std::string& value) {
    if (path.empty() || section.empty() || key.empty()) return false;
    std::string cur;
    // A file that is there but cannot be read (UTF-16, very large, locked) must not be replaced by this one setting.
    if (!read_text_file(path, cur) && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    const std::string next = mcm_update_ini_text(cur, section, key, value);
    return write_text_file_atomic(path, next);
}

static bool valid_py_ident(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    const unsigned char c0 = static_cast<unsigned char>(s[0]);
    if (!std::isalpha(c0) && c0 != '_') return false;
    for (size_t i = 1; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (!std::isalnum(c) && c != '_') return false;
    }
    return true;
}

static std::string py_escape_single(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '\\' || c == '\'') out.push_back('\\');
        if (c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

std::string mcm_python_literal(const std::string& value, McmKind kind, int decimals) {
    if (kind == McmKind::Toggle) {
        return parse_bool_val(value) ? "1" : "0";
    }
    if (kind == McmKind::Slider) {
        float num = 0.0f;
        bool is_f = false;
        if (parse_number(value, num, is_f)) {
            return mcm_format_number(num, decimals);
        }
    }
    float num = 0.0f;
    bool is_f = false;
    if (parse_number(value, num, is_f)) {
        return trim_str(value);
    }
    return "'" + py_escape_single(value) + "'";
}

std::string mcm_build_python_var_snippet(const std::string& python_var, const std::string& value,
                                         McmKind kind, int decimals) {
    const size_t dot = python_var.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= python_var.size()) return {};
    const std::string mod = python_var.substr(0, dot);
    const std::string attr = python_var.substr(dot + 1);
    if (!valid_py_ident(mod) || !valid_py_ident(attr)) return {};
    const std::string lit = mcm_python_literal(value, kind, decimals);

    if (mod == "G") {
        // VTMB save-game global dictionary G
        return "try:\n"
               "    import __main__\n"
               "    if hasattr(__main__, 'G'): __main__.G['" + attr + "'] = " + lit + "\n"
               "except:\n"
               "    pass\n";
    }
    // Check both BLSE's prefixed script module ("blsemod_<mod>") and plain module name ("<mod>").
    // If the module defines on_mcm_change(key, value) or on_mcm_reload(), call it live too.
    return "try:\n"
           "    import sys\n"
           "    for _mn in ('blsemod_" + mod + "', '" + mod + "'):\n"
           "        _m = sys.modules.get(_mn)\n"
           "        if _m is not None:\n"
           "            setattr(_m, '" + attr + "', " + lit + ")\n"
           "            if hasattr(_m, 'on_mcm_change') and callable(_m.on_mcm_change):\n"
           "                _m.on_mcm_change('" + attr + "', " + lit + ")\n"
           "            elif hasattr(_m, 'on_mcm_reload') and callable(_m.on_mcm_reload):\n"
           "                _m.on_mcm_reload()\n"
           "except:\n"
           "    pass\n";
}

// Settings of mods without an .ini are kept in mcm_python_overrides.ini, which is replayed at the start as
// [module] variable = value: under the names in python_var, whatever section and key the page gives them.
// (Not variables of G: those are saved with the game.)
static bool python_override_name(const McmControl& c, std::string& module, std::string& variable) {
    const size_t dot = c.python_var.find('.');
    if (dot == std::string::npos) return false;
    module = c.python_var.substr(0, dot);
    variable = c.python_var.substr(dot + 1);
    return module != "G" && valid_py_ident(module) && valid_py_ident(variable);
}
static bool is_python_overrides(const std::wstring& path) {
    static const wchar_t kName[] = L"mcm_python_overrides.ini";
    const size_t n = std::size(kName) - 1;
    return path.size() >= n && _wcsicmp(path.c_str() + path.size() - n, kName) == 0;
}
void mcm_read_python_overrides(McmMod& mod, const std::string& overrides_ini_text) {
    std::string module, variable, v;
    for (auto& page : mod.pages)
        for (auto& c : page.controls)
            if (c.ini_file.empty() && python_override_name(c, module, variable) && mcm_read_ini_value(overrides_ini_text, module, variable, v)) c.value = v;
}

std::string mcm_build_python_overrides_script(const std::string& overrides_ini_text) {
    if (overrides_ini_text.empty()) return {};
    std::string script;
    size_t pos = 0;
    if (overrides_ini_text.size() >= 3 &&
        static_cast<unsigned char>(overrides_ini_text[0]) == 0xEF &&
        static_cast<unsigned char>(overrides_ini_text[1]) == 0xBB &&
        static_cast<unsigned char>(overrides_ini_text[2]) == 0xBF) {
        pos = 3;
    }
    std::string cur_sec;
    while (pos < overrides_ini_text.size()) {
        size_t nl = overrides_ini_text.find('\n', pos);
        if (nl == std::string::npos) nl = overrides_ini_text.size();
        std::string line = overrides_ini_text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = nl + 1;
        const std::string t = trim_str(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t[0] == '[') {
            const size_t rb = t.find(']');
            if (rb != std::string::npos) cur_sec = trim_str(t.substr(1, rb - 1));
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos || eq == 0 || cur_sec.empty()) continue;
        const std::string k = trim_str(t.substr(0, eq));
        std::string v = strip_inline_comment(t.substr(eq + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        if (!valid_py_ident(cur_sec) || !valid_py_ident(k)) continue;
        // Pass Choice so mcm_python_literal emits exact trimmed numeric literals without 2-decimal truncation.
        script += mcm_build_python_var_snippet(cur_sec + "." + k, v, McmKind::Choice, 0);
    }
    return script;
}

void mcm_resolve_control_inis(const std::wstring& loader_dir, McmMod& mod) {
    for (auto& page : mod.pages) {
        auto& cs = page.controls;
        for (size_t i = 0; i < cs.size();) {
            McmControl& c = cs[i];
            std::string text, value;
            if (c.ini_file.empty()) { ++i; continue; }
            c.ini_path = loader_dir + utf8_to_wide(c.ini_file);
            if (mcm_read_text_file(c.ini_path, text)) {
                if (mcm_read_ini_value(text, c.section, c.key, value)) c.value = value;
                ++i;
                continue;
            }
            // Not installed: out with it, and with its heading if nothing else is under it.
            const bool last = i + 1 == cs.size() || cs[i + 1].kind == McmKind::Header;
            cs.erase(cs.begin() + static_cast<std::ptrdiff_t>(i));
            if (last && i > 0 && cs[i - 1].kind == McmKind::Header) cs.erase(cs.begin() + static_cast<std::ptrdiff_t>(--i));
        }
    }
}

bool mcm_parse_schema_json(const std::string& json_text, const std::string& ini_text, McmMod& out) {
    JVal root;
    JsonParser parser{json_text, 0};
    if (!parser.parse_val(root) || root.type != JVal::Object) return false;

    const std::string id_override = root.str_or("id");
    if (!id_override.empty() && out.id.empty()) out.id = id_override;
    const std::string name = root.str_or("name");
    if (!name.empty()) out.name = name;
    const std::string kind_override = root.str_or("kind");
    if (!kind_override.empty()) out.kind = normalize_kind_tag(kind_override);
    const std::string ver = root.str_or("version");
    if (!ver.empty()) out.version = ver;
    const std::string auth = root.str_or("author");
    if (!auth.empty()) out.author = auth;
    const std::string desc = root.str_or("description");
    if (!desc.empty()) out.description = desc;
    out.reload_command = root.str_or("reload_command", out.reload_command);
    out.reload_in_world = root.bool_or("reload_in_world", out.reload_in_world);
    out.live = root.bool_or("live", !out.reload_command.empty() || out.live);
    out.has_schema = true;

    const JVal* pages = root.get("pages");
    if (!pages || pages->type != JVal::Array) return false;
    out.pages.clear();
    for (const JVal& pj : pages->arr) {
        if (pj.type != JVal::Object) continue;
        McmPage page;
        page.name = pj.str_or("name", "Settings");
        const JVal* ctrls = pj.get("controls");
        if (ctrls && ctrls->type == JVal::Array) {
            for (const JVal& cj : ctrls->arr) {
                if (cj.type != JVal::Object) continue;
                McmControl c;
                const std::string ty = to_lower(cj.str_or("type", "toggle"));
                if (ty == "header") c.kind = McmKind::Header;
                else if (ty == "slider") c.kind = McmKind::Slider;
                else if (ty == "choice" || ty == "dropdown" || ty == "enum") c.kind = McmKind::Choice;
                else if (ty == "action" || ty == "button") c.kind = McmKind::Action;
                else if (ty == "hotkey" || ty == "keybind" || ty == "key") c.kind = McmKind::Hotkey;
                else c.kind = McmKind::Toggle;

                c.column = cj.int_or("column", -1);
                c.section = cj.str_or("section", out.id);
                c.key = cj.str_or("key");
                c.label = cj.str_or("label", mcm_humanize_key(c.key));
                c.description = cj.str_or("description");
                c.default_value = cj.str_or("default", c.kind == McmKind::Toggle ? "1" : "0");
                c.value = c.default_value;
                c.min_val = cj.float_or("min", 0.0f);
                c.max_val = cj.float_or("max", 1.0f);
                if (c.max_val < c.min_val) std::swap(c.min_val, c.max_val);
                c.step = cj.float_or("step", 0.1f);
                if (!(c.step > 0.0f)) c.step = 0.1f;
                c.decimals = std::clamp(cj.int_or("decimals", (std::fabs(c.step - std::round(c.step)) < 0.001f) ? 0 : 2), 0, 4);
                c.suffix = cj.str_or("suffix");
                c.command = cj.str_or("command");
                c.cvar = cj.str_or("cvar");
                c.python_code = cj.str_or("python");
                c.python_var = cj.str_or("python_var");
                c.button_label = cj.str_or("button", "APPLY");
                c.world_command = cj.bool_or("world_command", out.reload_in_world);
                c.live = cj.bool_or("live", out.live || !c.command.empty() || !c.cvar.empty() ||
                                            !c.python_code.empty() || !c.python_var.empty() || !out.reload_command.empty());
                c.restart = !cj.bool_or("live", true);
                c.ini_file = cj.str_or("ini");
                if (c.ini_file.find_first_of("\\/:") != std::string::npos) c.ini_file.clear();
                if (!c.python_code.empty() || !c.python_var.empty()) out.live = true;

                if (const JVal* ch = cj.get("choices"); ch && ch->type == JVal::Array) {
                    for (const JVal& item : ch->arr) {
                        if (item.type == JVal::String) c.choices.push_back(item.str);
                        else if (item.type == JVal::Number) c.choices.push_back(mcm_format_number(static_cast<float>(item.num), 0));
                    }
                }
                if (const JVal* cl = cj.get("labels"); cl && cl->type == JVal::Array) {
                    for (const JVal& item : cl->arr) {
                        if (item.type == JVal::String) c.choice_labels.push_back(item.str);
                    }
                }

                // Auto-promote legacy key-binding Choice controls (e.g. Sprint Key) to interactive Hotkey capture.
                if (c.kind == McmKind::Choice && !c.choices.empty()) {
                    const std::string lk = to_lower(c.key);
                    const bool key_named = (lk == "key" || lk.find("_key") != std::string::npos || lk.find("hotkey") != std::string::npos);
                    if (key_named) {
                        int key_like = 0;
                        for (const auto& ch : c.choices) {
                            const std::string u = to_upper(ch);
                            if (u == "ALT" || u == "SHIFT" || u == "CTRL" || u == "TAB" || u == "SPACE" ||
                                u == "CAPS" || u == "CAPSLOCK" || u.compare(0, 5, "MOUSE") == 0 ||
                                (u.size() == 1 && std::isalnum(static_cast<unsigned char>(u[0]))) ||
                                (u.size() >= 2 && u[0] == 'F' && std::isdigit(static_cast<unsigned char>(u[1])))) {
                                ++key_like;
                            }
                        }
                        if (key_like * 2 >= static_cast<int>(c.choices.size())) {
                            c.kind = McmKind::Hotkey;
                        }
                    }
                }

                // Populate live value from the INI file on disk when present.
                if (c.kind != McmKind::Header && c.kind != McmKind::Action && !c.section.empty() && !c.key.empty()) {
                    std::string disk_val;
                    if (mcm_read_ini_value(ini_text, c.section, c.key, disk_val)) {
                        c.value = disk_val;
                    }
                }
                page.controls.push_back(std::move(c));
            }
        }
        if (!page.controls.empty()) out.pages.push_back(std::move(page));
    }
    return !out.pages.empty();
}

bool mcm_parse_ini_auto(const std::string& ini_text, McmMod& mod) {
    size_t pos = 0;
    if (ini_text.size() >= 3 && static_cast<unsigned char>(ini_text[0]) == 0xEF &&
        static_cast<unsigned char>(ini_text[1]) == 0xBB && static_cast<unsigned char>(ini_text[2]) == 0xBF) {
        pos = 3;
    }

    // Built-in live reload hooks for known installed mods even without mcm.json.
    if (ieq(mod.id, "giltui")) {
        mod.live = true;
    } else if (ieq(mod.id, "sprint")) {
        mod.reload_command = "sprint reload";
        mod.live = true;
    } else if (ieq(mod.id, "jolt_ragdolls")) {
        mod.reload_command = "jolt_reload";
        mod.reload_in_world = true;
        mod.live = true;
    } else if (ieq(mod.id, "engine_fixes")) {
        mod.live = true;
    }

    std::string cur_sec;
    std::string pending_comment;
    std::map<std::string, size_t> page_by_sec;
    mod.pages.clear();

    auto ensure_page = [&](const std::string& sec) -> McmPage& {
        const std::string low = to_lower(sec);
        auto it = page_by_sec.find(low);
        if (it != page_by_sec.end()) return mod.pages[it->second];
        page_by_sec[low] = mod.pages.size();
        McmPage p;
        p.name = mcm_humanize_key(sec);
        mod.pages.push_back(std::move(p));
        return mod.pages.back();
    };

    while (pos < ini_text.size()) {
        size_t nl = ini_text.find('\n', pos);
        if (nl == std::string::npos) nl = ini_text.size();
        std::string line = ini_text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = nl + 1;

        const std::string t = trim_str(line);
        if (t.empty()) {
            pending_comment.clear();
            continue;
        }
        if (t[0] == ';' || t[0] == '#') {
            std::string ct = trim_str(t.substr(1));
            // Skip decorative separator lines like "; ====" or "; --- Foo ---"
            if (ct.size() >= 4 && (ct[0] == '=' || ct.compare(0, 3, "---") == 0)) {
                pending_comment.clear();
                continue;
            }
            if (!ct.empty()) {
                if (!pending_comment.empty()) pending_comment += " ";
                pending_comment += ct;
            }
            continue;
        }
        if (t[0] == '[') {
            const size_t rb = t.find(']');
            if (rb != std::string::npos) {
                cur_sec = trim_str(t.substr(1, rb - 1));
                pending_comment.clear();
            }
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos || eq == 0 || cur_sec.empty()) {
            pending_comment.clear();
            continue;
        }
        const std::string key = trim_str(t.substr(0, eq));
        const std::string rhs = t.substr(eq + 1);
        std::string val = strip_inline_comment(rhs);
        const std::string inline_c = extract_inline_comment(rhs);
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);

        std::string desc = pending_comment;
        if (!inline_c.empty()) {
            if (!desc.empty()) desc += " ";
            desc += inline_c;
        }
        pending_comment.clear();

        // Hide internal IPC port from Memory Expansion's Split page (auto-selected by the loader).
        if (ieq(mod.id, "memory_expansion") && ieq(cur_sec, "split") && ieq(key, "port")) {
            continue;
        }

        McmControl c;
        c.section = cur_sec;
        c.key = key;
        c.label = mcm_humanize_key(key);
        c.description = desc;
        c.value = val;
        c.default_value = val;
        c.live = mod.live && !(ieq(mod.id, "engine_fixes") && ieq(cur_sec, "startup"));
        c.world_command = mod.reload_in_world;

        // Parse explicit "In-game:" live command hints from comments (e.g. Auspex Audio)
        extract_ingame_command(desc, c);
        if (c.live) mod.live = true;

        float num = 0.0f;
        bool is_float = false;
        const std::string low_val = to_lower(val);
        const std::string low_key = to_lower(key);
        const std::string low_desc = to_lower(desc);

        if (c.kind == McmKind::Choice && !c.choices.empty()) {
            // Already populated by extract_ingame_command
        } else if (low_val == "true" || low_val == "false") {
            c.kind = McmKind::Toggle;
            c.value = (low_val == "true") ? "1" : "0";
            c.default_value = c.value;
        } else if (parse_number(val, num, is_float)) {
            float mn = 0.0f, mx = 1.0f;
            std::string def_s;
            const bool has_range = extract_range_from_comment(desc, mn, mx, def_s);
            const bool looks_bool = !is_float && (val == "0" || val == "1") && !has_range &&
                                    low_key.find("max_") == std::string::npos &&
                                    low_key.find("_mb") == std::string::npos &&
                                    low_key.find("seconds") == std::string::npos &&
                                    low_key.find("radius") == std::string::npos &&
                                    low_key.find("samples") == std::string::npos &&
                                    low_key.find("rays") == std::string::npos &&
                                    low_key.find("port") == std::string::npos &&
                                    low_key.find("fps") == std::string::npos &&
                                    low_key.find("policy") == std::string::npos &&
                                    low_key.find("shadows") == std::string::npos;
            if (looks_bool) {
                c.kind = McmKind::Toggle;
            } else {
                c.kind = McmKind::Slider;
                if (has_range) {
                    c.min_val = std::min(mn, num);
                    c.max_val = std::max(mx, num);
                    if (!def_s.empty()) c.default_value = def_s;
                } else if (is_float || low_key.find("scale") != std::string::npos ||
                           low_key.find("mult") != std::string::npos || low_key.find("factor") != std::string::npos ||
                           low_key.find("damping") != std::string::npos || low_key.find("friction") != std::string::npos ||
                           low_key.find("volume") != std::string::npos || low_key.find("wet") != std::string::npos ||
                           low_key.find("relax") != std::string::npos || low_key.find("share") != std::string::npos ||
                           low_key.find("lift") != std::string::npos || low_key.find("restitution") != std::string::npos) {
                    is_float = true;
                    c.min_val = 0.0f;
                    c.max_val = std::max(2.0f, std::ceil(num * 2.0f));
                } else {
                    c.min_val = 0.0f;
                    c.max_val = (num <= 10.0f) ? 20.0f : (num <= 64.0f ? 128.0f : std::ceil(num * 2.0f));
                }
                c.step = choose_step(c.min_val, c.max_val, is_float);
                c.decimals = is_float ? (c.step < 0.1f ? 2 : 1) : 0;
                if (low_key.find("seconds") != std::string::npos || low_key.find("_time") != std::string::npos) c.suffix = "s";
                else if (low_key.find("scale") != std::string::npos || low_key.find("mult") != std::string::npos || low_key.find("factor") != std::string::npos) c.suffix = "x";
                else if (low_key.find("_mb") != std::string::npos) c.suffix = " MB";
            }
        } else if (low_key == "key" || low_key.find("_key") != std::string::npos || low_key.find("hotkey") != std::string::npos) {
            c.kind = McmKind::Hotkey;
            c.value = to_upper(val);
            c.default_value = c.value;
            if (ieq(mod.id, "sprint")) { c.command = "sprint_key {value}"; c.live = true; }
        } else {
            // Free-form string (e.g. sofa_file path): skip empty non-enum string paths so UI stays crisp & interactive.
            if (val.empty()) continue;
            c.kind = McmKind::Choice;
            c.choices = {val};
            if (low_desc.find("0 =") != std::string::npos || low_desc.find("off") != std::string::npos) {
                c.choices.push_back("");
            }
        }

        ensure_page(cur_sec).controls.push_back(std::move(c));
    }

    // Drop any empty pages and insert a clean section header at the top of each auto page.
    mod.pages.erase(std::remove_if(mod.pages.begin(), mod.pages.end(),
                                   [](const McmPage& p) { return p.controls.empty(); }),
                    mod.pages.end());
    for (auto& page : mod.pages) {
        McmControl hdr;
        hdr.kind = McmKind::Header;
        hdr.column = 0;
        hdr.label = page.name;
        page.controls.insert(page.controls.begin(), std::move(hdr));
    }
    return !mod.pages.empty();
}

bool mcm_parse_python_auto(const std::string& py_text, const std::string& module_name,
                           const std::string& overrides_ini_text, McmMod& mod) {
    if (!valid_py_ident(module_name)) return false;
    size_t pos = 0;
    if (py_text.size() >= 3 && static_cast<unsigned char>(py_text[0]) == 0xEF &&
        static_cast<unsigned char>(py_text[1]) == 0xBB && static_cast<unsigned char>(py_text[2]) == 0xBF) {
        pos = 3;
    }

    auto is_config_ident = [](const std::string& k) -> bool {
        if (k.size() < 3 || k[0] == '_' || !valid_py_ident(k)) return false;
        static const char* const kSkip[] = {
            "VERSION", "AUTHOR", "NAME", "TITLE", "MOD_NAME", "DESCRIPTION", "LICENSE",
            "TOPIC", "PREFIX", "LOG_PREFIX", "MOD_ID", "PLUGIN_NAME",
        };
        for (const char* s : kSkip) if (ieq(k, s)) return false;
        bool all_upper = true;
        bool has_alpha = false;
        for (char c : k) {
            if (std::isalpha(static_cast<unsigned char>(c))) {
                has_alpha = true;
                if (std::islower(static_cast<unsigned char>(c))) all_upper = false;
            }
        }
        if (all_upper && has_alpha) return true;
        const std::string l = to_lower(k);
        return l.compare(0, 7, "config_") == 0 || l.compare(0, 7, "enable_") == 0 ||
               l.compare(0, 6, "allow_") == 0 || l.compare(0, 4, "use_") == 0 ||
               l.compare(0, 4, "max_") == 0 || l.compare(0, 4, "min_") == 0;
    };

    McmPage page;
    page.name = "Script Settings";
    McmControl hdr;
    hdr.kind = McmKind::Header;
    hdr.column = 0;
    hdr.label = mod.name.empty() ? mcm_humanize_key(module_name) : mod.name;
    page.controls.push_back(std::move(hdr));

    std::string pending_comment;
    char triple_quote = 0; // 0, '"', or '\''
    while (pos < py_text.size()) {
        size_t nl = py_text.find('\n', pos);
        if (nl == std::string::npos) nl = py_text.size();
        std::string raw = py_text.substr(pos, nl - pos);
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        pos = nl + 1;

        // Track triple-quoted docstrings accurately without letting '#' comments or mismatched quotes desync state.
        const bool started_in_doc = (triple_quote != 0);
        bool touched_triple = started_in_doc;
        char single_quote = 0;
        for (size_t i = 0; i < raw.size(); ++i) {
            const char ch = raw[i];
            if (triple_quote != 0) {
                if (ch == '\\' && i + 1 < raw.size()) { ++i; continue; }
                if (ch == triple_quote && i + 2 < raw.size() && raw[i + 1] == triple_quote && raw[i + 2] == triple_quote) {
                    triple_quote = 0;
                    i += 2;
                }
                continue;
            }
            if (single_quote != 0) {
                if (ch == '\\' && i + 1 < raw.size()) { ++i; continue; }
                if (ch == single_quote) single_quote = 0;
                continue;
            }
            if (ch == '#') break;
            if (ch == '"' || ch == '\'') {
                if (i + 2 < raw.size() && raw[i + 1] == ch && raw[i + 2] == ch) {
                    triple_quote = ch;
                    touched_triple = true;
                    i += 2;
                } else {
                    single_quote = ch;
                }
            }
        }
        if (touched_triple) { pending_comment.clear(); continue; }

        const std::string t = trim_str(raw);
        if (t.empty()) { pending_comment.clear(); continue; }
        // Only top-level (unindented) comments & assignments count.
        if (raw[0] == ' ' || raw[0] == '\t') { pending_comment.clear(); continue; }
        if (raw[0] == '#') {
            std::string ct = trim_str(raw.substr(1));
            if (ct.size() >= 4 && (ct[0] == '=' || ct.compare(0, 3, "---") == 0)) {
                pending_comment.clear();
                continue;
            }
            if (!ct.empty()) {
                if (!pending_comment.empty()) pending_comment += " ";
                pending_comment += ct;
            }
            continue;
        }

        // Stop scanning comments across def/class/import/if
        if (t.compare(0, 4, "def ") == 0 || t.compare(0, 6, "class ") == 0 ||
            t.compare(0, 7, "import ") == 0 || t.compare(0, 5, "from ") == 0) {
            pending_comment.clear();
            continue;
        }

        const size_t eq = raw.find('=');
        if (eq == std::string::npos || eq == 0 || (eq + 1 < raw.size() && raw[eq + 1] == '=')) {
            pending_comment.clear();
            continue;
        }
        const std::string key = trim_str(raw.substr(0, eq));
        if (!is_config_ident(key)) { pending_comment.clear(); continue; }

        // Split RHS value and optional inline '# comment'
        const std::string rhs_all = raw.substr(eq + 1);
        std::string rhs_val;
        std::string inline_c;
        char quote_ch = 0;
        for (size_t i = 0; i < rhs_all.size(); ++i) {
            const char ch = rhs_all[i];
            if (quote_ch) {
                if (ch == '\\' && i + 1 < rhs_all.size()) { ++i; continue; }
                if (ch == quote_ch) quote_ch = 0;
            } else {
                if (ch == '\'' || ch == '"') quote_ch = ch;
                else if (ch == '#') {
                    rhs_val = trim_str(rhs_all.substr(0, i));
                    inline_c = trim_str(rhs_all.substr(i + 1));
                    break;
                }
            }
        }
        if (rhs_val.empty() && inline_c.empty()) rhs_val = trim_str(rhs_all);

        std::string desc = pending_comment;
        if (!inline_c.empty()) {
            if (!desc.empty()) desc += " ";
            desc += inline_c;
        }
        pending_comment.clear();

        if (rhs_val.empty()) continue;

        McmControl c;
        c.section = module_name;
        c.key = key;
        c.label = mcm_humanize_key(key);
        c.description = desc;
        c.python_var = module_name + "." + key;
        c.live = true;
        c.world_command = true;

        float num = 0.0f;
        bool is_float = false;
        const std::string low_val = to_lower(rhs_val);
        const std::string low_key = to_lower(key);

        if (low_val == "true" || low_val == "false") {
            c.kind = McmKind::Toggle;
            c.value = (low_val == "true") ? "1" : "0";
            c.default_value = c.value;
        } else if (parse_number(rhs_val, num, is_float)) {
            float mn = 0.0f, mx = 1.0f;
            std::string def_s;
            const bool has_range = extract_range_from_comment(desc, mn, mx, def_s);
            const bool looks_bool = !is_float && (rhs_val == "0" || rhs_val == "1") && !has_range &&
                                    low_key.find("max_") == std::string::npos &&
                                    low_key.find("min_") == std::string::npos &&
                                    low_key.find("count") == std::string::npos &&
                                    low_key.find("seconds") == std::string::npos;
            c.value = rhs_val;
            c.default_value = rhs_val;
            if (looks_bool) {
                c.kind = McmKind::Toggle;
            } else {
                c.kind = McmKind::Slider;
                if (has_range) {
                    c.min_val = std::min(mn, num);
                    c.max_val = std::max(mx, num);
                    if (!def_s.empty()) c.default_value = def_s;
                } else if (is_float || low_key.find("mult") != std::string::npos ||
                           low_key.find("scale") != std::string::npos || low_key.find("chance") != std::string::npos ||
                           low_key.find("rate") != std::string::npos || low_key.find("factor") != std::string::npos) {
                    is_float = true;
                    c.min_val = 0.0f;
                    c.max_val = std::max(2.0f, std::ceil(num * 2.0f));
                } else {
                    c.min_val = 0.0f;
                    c.max_val = (num <= 10.0f) ? 20.0f : std::ceil(num * 2.0f);
                }
                c.step = choose_step(c.min_val, c.max_val, is_float);
                c.decimals = is_float ? (c.step < 0.1f ? 2 : 1) : 0;
            }
        } else {
            // Skip complex expressions, dicts, lists, calls, or path strings.
            continue;
        }

        // Overlay saved override from mcm_python_overrides.ini if present.
        std::string saved_v;
        if (mcm_read_ini_value(overrides_ini_text, c.section, c.key, saved_v)) {
            c.value = saved_v;
        }
        page.controls.push_back(std::move(c));
    }

    if (page.controls.size() <= 1) return false; // only header, no configurable constants
    mod.live = true;
    mod.pages.clear();
    mod.pages.push_back(std::move(page));
    return true;
}

// Languages that came with other mods, or that the player added: choices of GiltUI's language setting.
static void add_found_languages(const std::wstring& mods_dir, const std::unordered_set<std::string>& disabled, std::vector<McmMod>& mods) {
    McmControl* setting = nullptr;
    for (auto& m : mods)
        for (auto& p : m.pages)
            for (auto& c : p.controls)
                if (ieq(m.id, "giltui") && c.kind == McmKind::Choice && ieq(c.section, "Language") && ieq(c.key, "language")) setting = &c;
    if (!setting) return;
    setting->choice_labels.resize(setting->choices.size());
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((mods_dir + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        if (disabled.count(to_lower(wide_to_utf8(fd.cFileName)))) continue;
        const std::wstring dir = mods_dir + fd.cFileName + L"\\vdata\\giltui\\languages\\";
        WIN32_FIND_DATAW lf{};
        HANDLE l = FindFirstFileW((dir + L"*.txt").c_str(), &lf);
        if (l == INVALID_HANDLE_VALUE) continue;
        do {
            const std::string file = to_lower(wide_to_utf8(lf.cFileName));
            if (file.size() <= 4 || file.compare(file.size() - 4, 4, ".txt") != 0) continue;
            const std::string code = file.substr(0, file.size() - 4);
            bool known = false;
            for (const auto& c : setting->choices) known = known || ieq(c, code);
            std::string text;
            if (known || !lang::valid_name(code) || !read_text_file(dir + lf.cFileName, text)) continue;
            const std::string name = lang::name_in(text);
            if (name.empty() && text.find('{') == std::string::npos) continue; // no language file (a readme)
            setting->choices.push_back(code);
            setting->choice_labels.push_back(name.empty() ? prettify_mod_id(code) : name);
        } while (FindNextFileW(l, &lf));
        FindClose(l);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

std::vector<McmMod> mcm_scan_loader_dir(const std::wstring& loader_dir,
                                        const std::vector<McmMod>* dynamic_mods) {
    std::vector<McmMod> mods;
    if (loader_dir.empty()) {
        if (dynamic_mods) mods = *dynamic_mods;
        return mods;
    }
    std::wstring root = loader_dir;
    if (root.back() != L'\\' && root.back() != L'/') root.push_back(L'\\');

    const std::wstring py_ovr_path = mcm_python_overrides_path(root);
    std::string py_ovr_text;
    read_text_file(py_ovr_path, py_ovr_text);

    // Parse blse\mods\loadorder.txt for disabled BLSE mods (lines prefixed with '-').
    std::unordered_set<std::string> disabled_blse_mods;
    {
        std::string lo_text;
        if (read_text_file(root + L"blse\\mods\\loadorder.txt", lo_text)) {
            size_t pos = 0;
            if (lo_text.size() >= 3 && static_cast<unsigned char>(lo_text[0]) == 0xEF &&
                static_cast<unsigned char>(lo_text[1]) == 0xBB && static_cast<unsigned char>(lo_text[2]) == 0xBF) {
                pos = 3;
            }
            while (pos < lo_text.size()) {
                size_t nl = lo_text.find('\n', pos);
                if (nl == std::string::npos) nl = lo_text.size();
                std::string line = lo_text.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                pos = nl + 1;
                const std::string t = trim_str(line);
                if (t.size() > 1 && t[0] == '-') {
                    const std::string name = to_lower(trim_str(t.substr(1)));
                    if (!name.empty()) disabled_blse_mods.insert(name);
                }
            }
        }
    }

    std::unordered_set<std::string> seen_ids;

    // 1. BLSE mod folders: <loader>\blse\mods\<folder>\*
    const std::wstring mods_dir = root + L"blse\\mods\\";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((mods_dir + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.cFileName[0] == L'.') continue;
            const std::wstring folder_name = fd.cFileName;
            const std::wstring folder_path = mods_dir + folder_name + L"\\";
            const std::string id = wide_to_utf8(folder_name);

            McmMod m;
            m.id = id;
            m.name = prettify_mod_id(id);
            m.enabled = (disabled_blse_mods.count(to_lower(id)) == 0);
            const bool has_dll = dir_has_ext_w(folder_path + L"blse\\plugins\\", L"*.dll");
            const bool has_py = dir_has_ext_w(folder_path + L"blse\\scripts\\", L"*.py");
            m.kind = format_blse_kind(has_dll, has_py);

            // Read mod.ini metadata if present.
            std::string mod_meta;
            if (read_text_file(folder_path + L"mod.ini", mod_meta)) {
                std::string v;
                if (mcm_read_ini_value(mod_meta, "mod", "name", v) && !v.empty()) m.name = v;
                if (mcm_read_ini_value(mod_meta, "mod", "version", v)) m.version = v;
                if (mcm_read_ini_value(mod_meta, "mod", "author", v)) m.author = v;
                if (mcm_read_ini_value(mod_meta, "mod", "description", v)) m.description = v;
            }

            // Locate the mod's settings INI (<folder>.ini, else first non-mod.ini *.ini).
            std::wstring ini_path = folder_path + folder_name + L".ini";
            if (!file_exists_w(ini_path)) {
                ini_path.clear();
                WIN32_FIND_DATAW ifd{};
                HANDLE ih = FindFirstFileW((folder_path + L"*.ini").c_str(), &ifd);
                if (ih != INVALID_HANDLE_VALUE) {
                    do {
                        if (ifd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                        std::wstring ifn = ifd.cFileName;
                        if (ifn.size() <= 4 || _wcsicmp(ifn.c_str() + ifn.size() - 4, L".ini") != 0) continue;
                        if (_wcsicmp(ifn.c_str(), L"mod.ini") == 0) continue;
                        ini_path = folder_path + ifn;
                        break;
                    } while (FindNextFileW(ih, &ifd));
                    FindClose(ih);
                }
            }
            m.ini_path = ini_path;

            std::string ini_text;
            if (!ini_path.empty()) read_text_file(ini_path, ini_text);

            // Prefer optional mcm.json schema when present.
            bool loaded = false;
            std::string schema_text;
            if (read_text_file(folder_path + L"mcm.json", schema_text)) {
                // Schema may specify a custom "ini" filename inside the mod folder.
                JVal tmp;
                JsonParser jp{schema_text, 0};
                if (jp.parse_val(tmp) && tmp.type == JVal::Object) {
                    const std::string custom_ini = tmp.str_or("ini");
                    if (!custom_ini.empty()) {
                        m.ini_path = folder_path + utf8_to_wide(custom_ini);
                        read_text_file(m.ini_path, ini_text);
                    }
                }
                if (m.ini_path.empty()) {
                    m.ini_path = py_ovr_path;
                    ini_text = py_ovr_text;
                }
                loaded = mcm_parse_schema_json(schema_text, ini_text, m);
                if (loaded && m.ini_path == py_ovr_path) mcm_read_python_overrides(m, py_ovr_text);
            }
            if (!loaded && !ini_text.empty()) {
                loaded = mcm_parse_ini_auto(ini_text, m);
            }
            if (loaded) mcm_resolve_control_inis(root, m);
            // If a BLSE mod with an INI/schema also ships Python scripts, check whether its scripts
            // handle live MCM reloads ("mcm.changed" subscription or on_mcm_reload/on_mcm_change).
            if (loaded && has_py) {
                const std::wstring sc_dir = folder_path + L"blse\\scripts\\";
                WIN32_FIND_DATAW sfd{};
                HANDLE sh = FindFirstFileW((sc_dir + L"*.py").c_str(), &sfd);
                if (sh != INVALID_HANDLE_VALUE) {
                    bool listens_mcm = false;
                    std::string reload_mod_stem;
                    do {
                        if (sfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                        std::wstring sfn = sfd.cFileName;
                        if (sfn.size() <= 3 || _wcsicmp(sfn.c_str() + sfn.size() - 3, L".py") != 0) continue;
                        std::string py_src;
                        if (!read_text_file(sc_dir + sfn, py_src)) continue;
                        if (py_src.find("'mcm.changed'") != std::string::npos ||
                            py_src.find("\"mcm.changed\"") != std::string::npos) {
                            listens_mcm = true;
                            break;
                        }
                        if (reload_mod_stem.empty() &&
                            (py_src.find("def on_mcm_reload") != std::string::npos ||
                             py_src.find("def on_mcm_change") != std::string::npos)) {
                            const std::string stem = wide_to_utf8(sfn.substr(0, sfn.size() - 3));
                            if (valid_py_ident(stem)) reload_mod_stem = stem;
                        }
                    } while (FindNextFileW(sh, &sfd));
                    FindClose(sh);

                    if (listens_mcm || !reload_mod_stem.empty()) {
                        m.live = true;
                        const std::string py_hook = listens_mcm ? std::string() : (
                            "import sys\n"
                            "for _mn in ('blsemod_" + reload_mod_stem + "', '" + reload_mod_stem + "'):\n"
                            "    _m = sys.modules.get(_mn)\n"
                            "    if _m is not None:\n"
                            "        if hasattr(_m, 'on_mcm_change') and callable(_m.on_mcm_change):\n"
                            "            _m.on_mcm_change('{key}', {py_value})\n"
                            "        elif hasattr(_m, 'on_mcm_reload') and callable(_m.on_mcm_reload):\n"
                            "            _m.on_mcm_reload()\n");
                        for (auto& pg : m.pages) {
                            for (auto& c : pg.controls) {
                                if (c.kind == McmKind::Header || c.kind == McmKind::Action) continue;
                                c.live = !c.restart;
                                // Not for a setting that waits for a restart. A variable of a script calls the function already, one of G does not.
                                const bool calls_it = !c.python_var.empty() && c.python_var.compare(0, 2, "G.") != 0;
                                if (c.live && !py_hook.empty() && c.python_code.empty() && !calls_it) c.python_code = py_hook;
                            }
                        }
                    }
                }
            }
            // Fallback for Python-only BLSE mods: scan <folder>\blse\scripts\*.py
            if (!loaded) {
                const std::wstring sc_dir = folder_path + L"blse\\scripts\\";
                WIN32_FIND_DATAW sfd{};
                HANDLE sh = FindFirstFileW((sc_dir + L"*.py").c_str(), &sfd);
                if (sh != INVALID_HANDLE_VALUE) {
                    do {
                        if (sfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                        std::wstring sfn = sfd.cFileName;
                        if (sfn.size() <= 3 || _wcsicmp(sfn.c_str() + sfn.size() - 3, L".py") != 0) continue;
                        const std::string stem = wide_to_utf8(sfn.substr(0, sfn.size() - 3));
                        std::string py_src;
                        if (!read_text_file(sc_dir + sfn, py_src)) continue;
                        McmMod pm = m;
                        pm.kind = format_blse_kind(has_dll, true);
                        pm.ini_path = py_ovr_path;
                        if (mcm_parse_python_auto(py_src, stem, py_ovr_text, pm)) {
                            m = std::move(pm);
                            loaded = true;
                            break;
                        }
                    } while (FindNextFileW(sh, &sfd));
                    FindClose(sh);
                }
            }
            if (loaded) {
                seen_ids.insert(to_lower(m.id));
                if (!m.ini_path.empty() && m.ini_path != py_ovr_path) {
                    const size_t sl = m.ini_path.find_last_of(L"\\/");
                    const std::wstring base = (sl == std::wstring::npos) ? m.ini_path : m.ini_path.substr(sl + 1);
                    if (base.size() > 4 && _wcsicmp(base.c_str() + base.size() - 4, L".ini") == 0) {
                        seen_ids.insert(to_lower(wide_to_utf8(base.substr(0, base.size() - 4))));
                    }
                }
                mods.push_back(std::move(m));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    add_found_languages(mods_dir, disabled_blse_mods, mods);

    // 2. Loose BLSE configs: <loader>\blse\config\*.ini
    const std::wstring cfg_dir = root + L"blse\\config\\";
    h = FindFirstFileW((cfg_dir + L"*.ini").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring fn = fd.cFileName;
            if (fn.size() <= 4 || _wcsicmp(fn.c_str() + fn.size() - 4, L".ini") != 0) continue;
            const std::string stem = wide_to_utf8(fn.substr(0, fn.size() - 4));
            if (ieq(stem, "mcm_python_overrides") || seen_ids.count(to_lower(stem))) continue;
            std::string ini_text;
            if (!read_text_file(cfg_dir + fn, ini_text)) continue;
            McmMod m;
            m.id = stem;
            m.name = prettify_mod_id(stem);
            const std::wstring wstem = fn.substr(0, fn.size() - 4);
            const bool loose_dll = file_exists_w(root + L"blse\\plugins\\" + wstem + L".dll");
            const bool loose_py = file_exists_w(root + L"blse\\scripts\\" + wstem + L".py");
            m.kind = format_blse_kind(loose_dll, loose_py);
            m.ini_path = cfg_dir + fn;
            if (mcm_parse_ini_auto(ini_text, m)) {
                seen_ids.insert(to_lower(m.id));
                mods.push_back(std::move(m));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    // 3. Loose BLSE Python scripts: <loader>\blse\scripts\*.py (plus optional <stem>.mcm.json)
    const std::wstring py_dir = root + L"blse\\scripts\\";
    h = FindFirstFileW((py_dir + L"*.py").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring fn = fd.cFileName;
            if (fn.size() <= 3 || _wcsicmp(fn.c_str() + fn.size() - 3, L".py") != 0) continue;
            const std::string stem = wide_to_utf8(fn.substr(0, fn.size() - 3));
            if (!valid_py_ident(stem) || seen_ids.count(to_lower(stem))) continue;
            McmMod m;
            m.id = stem;
            m.name = prettify_mod_id(stem);
            m.kind = "BLSE \xC2\xB7 PY";
            m.ini_path = py_ovr_path;

            bool loaded = false;
            std::string schema_text;
            if (read_text_file(py_dir + fn.substr(0, fn.size() - 3) + L".mcm.json", schema_text)) {
                loaded = mcm_parse_schema_json(schema_text, py_ovr_text, m);
                if (loaded) mcm_read_python_overrides(m, py_ovr_text);
            }
            if (!loaded) {
                std::string py_src;
                if (read_text_file(py_dir + fn, py_src)) {
                    loaded = mcm_parse_python_auto(py_src, stem, py_ovr_text, m);
                }
            }
            if (loaded) {
                seen_ids.insert(to_lower(m.id));
                mods.push_back(std::move(m));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    // 4. Native .vtm mods: <loader>\*.ini
    h = FindFirstFileW((root + L"*.ini").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring fn = fd.cFileName;
            if (fn.size() <= 4 || _wcsicmp(fn.c_str() + fn.size() - 4, L".ini") != 0) continue;
            const std::string stem = wide_to_utf8(fn.substr(0, fn.size() - 4));
            if (ieq(stem, "localization") || seen_ids.count(to_lower(stem))) continue;

            std::string ini_text;
            if (!read_text_file(root + fn, ini_text)) continue;
            McmMod m;
            m.id = stem;
            m.name = prettify_mod_id(stem);
            m.kind = "VTM";
            m.ini_path = root + fn;
            if (!ieq(stem, "loader")) {
                const std::wstring vtm_path = root + fn.substr(0, fn.size() - 4) + L".vtm";
                m.enabled = file_exists_w(vtm_path);
            }

            bool loaded = false;
            std::string schema_text;
            if (read_text_file(root + fn.substr(0, fn.size() - 4) + L".mcm.json", schema_text)) {
                loaded = mcm_parse_schema_json(schema_text, ini_text, m);
            }
            if (!loaded) {
                loaded = mcm_parse_ini_auto(ini_text, m);
            }
            if (loaded) {
                seen_ids.insert(to_lower(m.id));
                // Unify Engine Fixes quick-startup .vtm companion into the BLSE Engine Fixes entry as a new section.
                bool merged = false;
                if (ieq(stem, "engine_fixes_intro")) {
                    for (auto& existing : mods) {
                        if (!ieq(existing.id, "engine_fixes")) continue;
                        for (auto& pg : m.pages) {
                            pg.name = "Quick Startup";
                            for (auto& c : pg.controls) {
                                if (c.kind == McmKind::Header) {
                                    c.label = "Quick Startup";
                                } else {
                                    c.ini_path = m.ini_path;
                                    c.live = false;
                                }
                            }
                            auto ins = existing.pages.end();
                            for (auto it = existing.pages.begin(); it != existing.pages.end(); ++it) {
                                if (ieq(it->name, "Startup")) { ins = it + 1; break; }
                            }
                            existing.pages.insert(ins, std::move(pg));
                        }
                        merged = true;
                        break;
                    }
                }
                if (!merged) mods.push_back(std::move(m));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    // 5. Merge dynamically registered mods (from blse.publish("mcm.register", json_str))
    if (dynamic_mods) {
        for (const auto& dm : *dynamic_mods) {
            McmMod copy = dm;
            if (copy.ini_path.empty()) copy.ini_path = py_ovr_path;
            // Refresh live values from its INI on disk
            std::string ini_text;
            if (!copy.ini_path.empty() && read_text_file(copy.ini_path, ini_text)) {
                for (auto& pg : copy.pages) {
                    for (auto& c : pg.controls) {
                        if (c.kind == McmKind::Header || c.kind == McmKind::Action) continue;
                        std::string sv;
                        if (mcm_read_ini_value(ini_text, c.section, c.key, sv)) c.value = sv;
                    }
                }
                if (copy.ini_path == py_ovr_path) mcm_read_python_overrides(copy, ini_text);
            }
            bool replaced = false;
            for (auto& existing : mods) {
                if (ieq(existing.id, copy.id)) {
                    existing = std::move(copy);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) mods.push_back(std::move(copy));
        }
    }

    // Sort: GiltUI first, then live BLSE mods (DLL/PY), then other BLSE mods, then VTM mods.
    std::sort(mods.begin(), mods.end(), [](const McmMod& a, const McmMod& b) {
        auto rank = [](const McmMod& m) {
            if (ieq(m.id, "giltui")) return 0;
            if (is_blse_kind(m.kind) && m.live) return 1;
            if (is_blse_kind(m.kind)) return 2;
            return 3;
        };
        const int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return mods;
}

// ---------------------------------------------------------------- McmScreen UI

void McmScreen::open(const std::wstring& loader_dir, const std::vector<McmMod>* dynamic_mods) {
    open_with_mods(mcm_scan_loader_dir(loader_dir, dynamic_mods));
}

void McmScreen::open_with_mods(std::vector<McmMod> mods) {
    mods_ = std::move(mods);
    open_ = true;
    appear_ = 0.0f;
    selected_mod_ = -1;
    selected_page_ = 0;
    side_scroll_ = 0.0f;
    content_scroll_ = 0.0f;
    hovered_id_.clear();
    hovered_ctrl_ = -1;
    dragging_ctrl_ = -1;
    capturing_ctrl_ = -1;
    capture_pulse_ = 0.0f;
    status_msg_.clear();
    status_timer_ = 0.0f;
    layout_.clear();
    hot_.clear();
}

bool McmScreen::select_mod_and_page(const char* mod_id, const char* page_name) {
    if (!open_ || !mod_id || !mod_id[0]) return false;
    for (int i = 0; i < static_cast<int>(mods_.size()); ++i) {
        if (_stricmp(mods_[static_cast<size_t>(i)].id.c_str(), mod_id) == 0) {
            selected_mod_ = i;
            selected_page_ = 0;
            if (page_name && page_name[0]) {
                const auto& pages = mods_[static_cast<size_t>(i)].pages;
                for (int p = 0; p < static_cast<int>(pages.size()); ++p) {
                    if (_stricmp(pages[static_cast<size_t>(p)].name.c_str(), page_name) == 0) {
                        selected_page_ = p;
                        break;
                    }
                }
            }
            side_scroll_ = 0.0f;
            rebuild_page_layout();
            return true;
        }
    }
    return false;
}

void McmScreen::close() {
    open_ = false;
    dragging_ctrl_ = -1;
    capturing_ctrl_ = -1;
    capture_pulse_ = 0.0f;
    hovered_id_.clear();
    hovered_ctrl_ = -1;
    hot_.clear();
}

float McmScreen::step_hot(const char* key, bool hot_now, float dt) {
    uint64_t h = 14695981039346656037ULL;
    if (key) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(key); *p; ++p) {
            h ^= static_cast<uint64_t>(*p);
            h *= 1099511628211ULL;
        }
    }
    float& v = hot_[h];
    v = exp_lerp(v, hot_now ? 1.0f : 0.0f, 14.0f, dt);
    if (v < 0.004f && !hot_now) v = 0.0f;
    else if (v > 0.996f && hot_now) v = 1.0f;
    return v;
}

void McmScreen::set_status(const std::string& msg, bool live_ok) {
    status_msg_ = msg;
    status_live_ = live_ok;
    status_timer_ = 3.2f;
}

void McmScreen::rebuild_page_layout() {
    layout_.clear();
    content_scroll_ = 0.0f;
    content_max_scroll_ = 0.0f;
    hovered_ctrl_ = -1;
    dragging_ctrl_ = -1;
    capturing_ctrl_ = -1;
    capture_pulse_ = 0.0f;
    if (selected_mod_ < 0 || selected_mod_ >= static_cast<int>(mods_.size())) return;
    const auto& mod = mods_[static_cast<size_t>(selected_mod_)];
    if (selected_page_ < 0 || selected_page_ >= static_cast<int>(mod.pages.size())) return;
    const auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;

    // Check if any control explicitly specifies column 0/1.
    bool has_explicit_cols = false;
    for (const auto& c : ctrls) {
        if (c.column == 1) { has_explicit_cols = true; break; }
    }

    float y_col[2] = {10.0f, 10.0f};
    if (has_explicit_cols) {
        int cur_col = 0;
        for (int i = 0; i < static_cast<int>(ctrls.size()); ++i) {
            const auto& c = ctrls[static_cast<size_t>(i)];
            if (c.column == 0 || c.column == 1) cur_col = c.column;
            if (c.kind == McmKind::Header && y_col[cur_col] > 10.0f) y_col[cur_col] += 14.0f;
            const float h = (c.kind == McmKind::Header) ? kHeaderH : kRowH;
            layout_.push_back({i, cur_col, y_col[cur_col], h});
            y_col[cur_col] += h;
        }
    } else {
        // Auto-balance evenly into 2 SkyUI columns (keep leading Header in column 0, balance controls cleanly).
        const int n = static_cast<int>(ctrls.size());
        const int split_at = (n <= 8) ? n : ((n + 1) / 2);
        for (int i = 0; i < n; ++i) {
            const auto& c = ctrls[static_cast<size_t>(i)];
            const int col = (i < split_at) ? 0 : 1;
            if (c.kind == McmKind::Header && y_col[col] > 10.0f) y_col[col] += 14.0f;
            const float h = (c.kind == McmKind::Header) ? kHeaderH : kRowH;
            layout_.push_back({i, col, y_col[col], h});
            y_col[col] += h;
        }
    }
    const float max_y = std::max(y_col[0], y_col[1]) + 16.0f;
    content_max_scroll_ = std::max(0.0f, max_y - kBodyH);
}

bool mcm_save_control(const McmMod& mod, const McmControl& ctrl) {
    const std::wstring& ini = !ctrl.ini_path.empty() ? ctrl.ini_path : mod.ini_path;
    std::string section = ctrl.section, key = ctrl.key, module, variable;
    if (is_python_overrides(ini) && python_override_name(ctrl, module, variable)) {
        section = module;
        key = variable;
    }
    return !ini.empty() && !section.empty() && !key.empty() && mcm_write_ini_file(ini, section, key, ctrl.value);
}

void McmScreen::apply_control(McmMod& mod, McmControl& ctrl, bool is_action) {
    const bool saved = !is_action && mcm_save_control(mod, ctrl);
    if (on_apply_) {
        on_apply_({&mod, &ctrl, is_action, saved});
    } else if (is_action) {
        set_status(lang::fill("Executed: %s", {lang::tr(ctrl.label)}), true);
    } else if (ctrl.live) {
        set_status(lang::fill("Applied live: %s = %s", {lang::tr(ctrl.label), ctrl.value}), true);
    } else if (saved) {
        set_status("Saved to INI (restart game to apply)", false);
    }
}

void McmScreen::reset_current_page_defaults() {
    if (selected_mod_ < 0 || selected_mod_ >= static_cast<int>(mods_.size())) return;
    auto& mod = mods_[static_cast<size_t>(selected_mod_)];
    if (selected_page_ < 0 || selected_page_ >= static_cast<int>(mod.pages.size())) return;
    auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;
    int changed = 0;
    for (auto& c : ctrls) {
        if (c.kind == McmKind::Header || c.kind == McmKind::Action) continue;
        if (c.default_value.empty() || c.value == c.default_value) continue;
        c.value = c.default_value;
        apply_control(mod, c, false);
        ++changed;
    }
    if (changed > 0) set_status("Reset " + std::to_string(changed) + " setting(s) to default", mod.live);
    else set_status("Page is already at default values", true);
}

void McmScreen::update_slider_from_norm_x(int ctrl_index, float norm_x, const UiViewport& vp, bool commit) {
    if (selected_mod_ < 0 || selected_mod_ >= static_cast<int>(mods_.size())) return;
    auto& mod = mods_[static_cast<size_t>(selected_mod_)];
    if (selected_page_ < 0 || selected_page_ >= static_cast<int>(mod.pages.size())) return;
    auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;
    if (ctrl_index < 0 || ctrl_index >= static_cast<int>(ctrls.size())) return;
    auto& c = ctrls[static_cast<size_t>(ctrl_index)];
    if (c.kind != McmKind::Slider) return;

    int col = 0;
    for (const auto& item : layout_) {
        if (item.ctrl_index == ctrl_index) { col = item.column; break; }
    }
    const MenuFrame mf(vp);
    const float col_x = (col == 0) ? kCol0X : kCol1X;
    const float ref_x = mf.to_ref_x(norm_x);
    const float frac = clampf((ref_x - (col_x + kSliderTrackOff)) / kSliderTrackW, 0.0f, 1.0f);
    const float span = std::max(0.0001f, c.max_val - c.min_val);
    const float step = std::max(0.0001f, c.step);
    float raw = c.min_val + frac * span;
    float snapped = c.min_val + std::round((raw - c.min_val) / step) * step;
    snapped = clampf(snapped, c.min_val, c.max_val);

    const std::string formatted = mcm_format_number(snapped, c.decimals);
    const bool val_changed = (formatted != c.value);
    c.value = formatted;
    if (commit && (val_changed || std::fabs(snapped - last_drag_val_) > step * 0.25f)) {
        last_drag_val_ = snapped;
        apply_control(mod, c, false);
    }
}

void McmScreen::draw(UiCanvas& canvas, float dt, float mouse_x, float mouse_y, bool mouse1_down) {
    if (!open_) return;
    last_vp_ = canvas.viewport();
    appear_ = std::min(1.0f, appear_ + dt / 0.20f);
    if (status_timer_ > 0.0f) status_timer_ = std::max(0.0f, status_timer_ - dt);

    // Handle active slider dragging smoothly every frame while button remains held.
    if (dragging_ctrl_ >= 0) {
        if (mouse1_down) {
            update_slider_from_norm_x(dragging_ctrl_, mouse_x, last_vp_, true);
        } else {
            dragging_ctrl_ = -1;
        }
    }
    (void)mouse_y;

    const MenuFrame mf(last_vp_);
    const float a = smooth01(appear_);
    InMenusScope scope(canvas);

    // Subtle full-screen dim behind the MCM frame so the blurred world frames it softly.
    canvas.box("mcm.dim", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x06040688u, a), 0, kZMcm);

    // Main gothic gilt-cornered panel frame.
    draw_panel_frame(canvas, mf, "mcm.frm", mf.x(kFrameX), mf.y(kFrameY), mf.dw(kFrameW), mf.dh(kFrameH), a, kZMcm + 1, 62.0f);

    auto mod_dot_color = [](const McmMod& m) -> uint32_t {
        if (!m.enabled) return 0x7A7470FFu;                                // Grey: disabled
        const std::string u = to_upper(m.kind);
        if (u.find("DLL") != std::string::npos) return 0x5EC872FFu;       // Green: BLSE native DLL
        if (u.find("PY") != std::string::npos)  return 0xEA943AFFu;       // Orange: Python BLSE
        if (u == "VTM")                         return 0xD8424AFFu;       // Red: VTM mod
        return kGiltDim;
    };
    auto mod_full_category = [](const McmMod& m) -> std::string {
        const std::string u = to_upper(m.kind);
        std::string cat;
        if (u.find("DLL") != std::string::npos && u.find("PY") != std::string::npos) cat = "BLSE DLL / PYTHON";
        else if (u.find("DLL") != std::string::npos) cat = "BLSE DLL";
        else if (u.find("PY") != std::string::npos)  cat = "BLSE PYTHON";
        else if (u == "VTM")                         cat = "VTM MOD";
        else                                         cat = u.empty() ? "BLSE MOD" : u;
        if (!m.enabled) cat += "  \xC2\xB7  DISABLED";
        return cat;
    };

    // Top banner title (only when viewing a specific mod; splash screen omits "MOD CONFIGURATION").
    const bool has_mod = (selected_mod_ >= 0 && selected_mod_ < static_cast<int>(mods_.size()));
    const float body_top = has_mod ? kBodyTop : (kFrameY + 28.0f);
    const float body_h = kBodyBot - body_top;
    if (has_mod) {
        const auto& mod = mods_[static_cast<size_t>(selected_mod_)];
        std::string top_title = lang::upper(lang::tr(mod.name));
        if (selected_page_ >= 0 && selected_page_ < static_cast<int>(mod.pages.size())) {
            top_title += "   \xC2\xB7   " + lang::upper(lang::tr(mod.pages[static_cast<size_t>(selected_page_)].name));
        }
        const float title_cy = kFrameY + kHeadH * 0.5f;
        const float cx = kFrameX + kFrameW * 0.5f;
        const int title_px = mf.font(21.0f);
        const float tw = text_w_ref(canvas, mf, top_title.c_str(), title_px, caps_face_, 700);
        canvas.diamond("mcm.tl", mf.x(cx - tw * 0.5f - 22.0f), mf.y(title_cy), mf.dh(4.2f), mul_alpha(kGilt, a), 0, kZMcm + 5);
        canvas.diamond("mcm.tr", mf.x(cx + tw * 0.5f + 22.0f), mf.y(title_cy), mf.dh(4.2f), mul_alpha(kGilt, a), 0, kZMcm + 5);
        canvas.text("mcm.title", top_title.c_str(), mf.x(cx), mf.y(title_cy), mul_alpha(kGiltHi, a), title_px, caps_face_, 700, 0, 1, 1, kZMcm + 6);

        // Full mod category badge with colored dot in the top-left corner of the header bar.
        const uint32_t cat_col = mod_dot_color(mod);
        const std::string cat_txt = mod_full_category(mod);
        canvas.circle("mcm.cat.d", mf.x(kSideX + 14.0f), mf.y(title_cy), mf.dh(4.2f),
                      mul_alpha(cat_col, a), mul_alpha(0x0A080AE0u, a), kZMcm + 6);
        canvas.text("mcm.cat.t", cat_txt.c_str(), mf.x(kSideX + 28.0f), mf.y(title_cy),
                    mul_alpha(cat_col, a * 0.92f), mf.font(12.0f), caps_face_, 700, 0, 0, 1, kZMcm + 6);

        // Live / restart status pill on top right (reflects current page's controls).
        int live_ctrls = 0, total_ctrls = 0;
        if (selected_page_ >= 0 && selected_page_ < static_cast<int>(mod.pages.size())) {
            for (const auto& c : mod.pages[static_cast<size_t>(selected_page_)].controls) {
                if (c.kind == McmKind::Header || c.kind == McmKind::Action) continue;
                ++total_ctrls;
                if (c.live) ++live_ctrls;
            }
        }
        const bool page_live = (total_ctrls > 0) ? (live_ctrls > 0) : mod.live;
        const bool page_mixed = (live_ctrls > 0 && live_ctrls < total_ctrls);
        const char* badge = page_mixed ? "PARTIAL LIVE" : (page_live ? "LIVE APPLY" : "SAVES TO INI");
        const uint32_t bcol = page_live ? kLiveCol : kRestartCol;
        canvas.diamond("mcm.bdg.d", mf.x(kPaneRight - 196.0f), mf.y(title_cy), mf.dh(3.4f), mul_alpha(bcol, a), 0, kZMcm + 6);
        canvas.text("mcm.bdg.t", badge, mf.x(kPaneRight - 184.0f), mf.y(title_cy), mul_alpha(bcol, a * 0.92f),
                    mf.font(12.0f), caps_face_, 700, 0, 0, 1, kZMcm + 6);

        canvas.box("mcm.hr.t", mf.x(kFrameX + 24.0f), mf.y(kFrameY + kHeadH), mf.dw(kFrameW - 48.0f), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZMcm + 4);
    }

    // Footer horizontal hairline + sidebar vertical divider.
    canvas.box("mcm.hr.b", mf.x(kFrameX + 24.0f), mf.y(kBodyBot + 8.0f), mf.dw(kFrameW - 48.0f), mf.dh(1.0f), mul_alpha(kHair, a), 0, kZMcm + 4);
    canvas.box("mcm.vr.s", mf.x(kSideDivX), mf.y(body_top - 4.0f), mf.dw(1.0f), mf.dh(body_h + 4.0f), mul_alpha(kHair, a), 0, kZMcm + 4);

    // Clickable scroll backdrops for sidebar and settings pane so mouse wheel works everywhere inside them.
    canvas.box("mcm.side.bg", mf.x(kSideX), mf.y(body_top), mf.dw(kSideW + 10.0f), mf.dh(body_h), 0x00000000u, 0, kZMcm + 3);
    canvas.clickable("mcm.side.bg", true);
    canvas.box("mcm.pane.bg", mf.x(kPaneX), mf.y(body_top), mf.dw(kPaneW), mf.dh(body_h), 0x00000000u, 0, kZMcm + 3);
    canvas.clickable("mcm.pane.bg", true);

    const float side_clip_l = kSideX - 16.0f;
    const float side_clip_r = kSideDivX - 2.0f;
    const ClipRect side_clip{true, mf.x(side_clip_l), mf.y(body_top - 4.0f), mf.dw(side_clip_r - side_clip_l), mf.dh(body_h + 8.0f)};
    const ClipRect pane_clip{true, mf.x(kPaneX - 18.0f), mf.y(body_top - 4.0f), mf.dw(kPaneW + 36.0f), mf.dh(body_h + 8.0f)};

    char id[48];
    const float side_cx = kSideX + kSideW * 0.5f;
    if (!has_mod) {
        // ---- Left sidebar: Mod List (centered rows with colored category dot)
        const float total_side = static_cast<float>(mods_.size()) * kSideRowH + 28.0f;
        side_max_scroll_ = std::max(0.0f, total_side - body_h);
        side_scroll_ = clampf(side_scroll_, 0.0f, side_max_scroll_);

        for (int i = 0; i < static_cast<int>(mods_.size()); ++i) {
            const float ry = body_top + 14.0f + static_cast<float>(i) * kSideRowH - side_scroll_;
            if (ry + kSideRowH < body_top || ry > kBodyBot) continue;
            const auto& m = mods_[static_cast<size_t>(i)];
            std::snprintf(id, sizeof(id), "mcm.m%d", i);
            const bool hot = (hovered_id_ == id);
            const float h = step_hot(id, hot, dt);
            const float rh = kSideRowH - 4.0f;
            canvas.box(id, mf.x(kSideX), mf.y(ry), mf.dw(kSideW), mf.dh(rh),
                       0x00000000u, 0, kZMcm + 5, 0.0f, 0, BLSE_GRADIENT_NONE, true, side_clip);
            canvas.clickable(id, true);

            const float mid_y = ry + rh * 0.5f;
            constexpr float kDotR = 4.2f;
            constexpr float kDotGap = 10.0f;
            const int name_px = mf.font(17.5f);
            const float max_name_w = std::max(120.0f, kSideW - 44.0f);
            std::string disp = truncate_str(m.name, 26);
            float nw = text_w_ref(canvas, mf, disp.c_str(), name_px, text_face_, 400);
            for (size_t cap = 25; cap >= 12 && nw > max_name_w; --cap) {
                disp = truncate_str(m.name, cap);
                nw = text_w_ref(canvas, mf, disp.c_str(), name_px, text_face_, 400);
            }
            const float unit_w = (kDotR * 2.0f) + kDotGap + nw;
            const float unit_x0 = side_cx - unit_w * 0.5f;
            const float dot_cx = unit_x0 + kDotR;
            const float name_x = unit_x0 + (kDotR * 2.0f) + kDotGap;

            if (h > 0.01f && mid_y >= body_top + 6.0f && mid_y <= kBodyBot - 6.0f) {
                char sid[48];
                const float gw = std::min(kSideW + 18.0f, std::max(190.0f, unit_w + 110.0f));
                const float gh = 64.0f;
                std::snprintf(sid, sizeof(sid), "mcm.m%d.g", i);
                canvas.sprite(sid, kGlowPath, mf.x(side_cx - gw * 0.5f), mf.y(mid_y - gh * 0.5f), mf.dw(gw), mf.dh(gh),
                              mul_alpha(kGlowCol, a * h), kZMcm + 5, 0.0f, true, 0.0f, 0.0f, 1.0f, 1.0f, side_clip);
                std::snprintf(sid, sizeof(sid), "mcm.m%d.u", i);
                const float uw = unit_w * h;
                canvas.box(sid, mf.x(side_cx - uw * 0.5f), mf.y(mid_y + 14.0f), mf.dw(uw), mf.dh(1.0f),
                           mul_alpha(0xE6C47CA8u, a * h), 0, kZMcm + 6, 0.0f, 0,
                           BLSE_GRADIENT_NONE, true, side_clip);
            }

            // Colored status/type dot beside centered mod name (Green=BLSE DLL, Orange=BLSE PY, Red=VTM, Grey=Disabled)
            if (mid_y >= body_top + 6.0f && mid_y <= kBodyBot - 6.0f) {
                std::snprintf(id, sizeof(id), "mcm.m%d.dot", i);
                const uint32_t dcol = mod_dot_color(m);
                canvas.circle(id, mf.x(dot_cx), mf.y(mid_y), mf.dh(kDotR + 0.6f * h),
                              mul_alpha(dcol, a * (0.86f + 0.14f * h)),
                              mul_alpha(0x0A080AE0u, a), kZMcm + 6);
            }

            std::snprintf(id, sizeof(id), "mcm.m%d.n", i);
            const uint32_t base_col = m.enabled ? kBone : kDim;
            canvas.text(id, disp.c_str(), mf.x(name_x), mf.y(mid_y),
                        mul_alpha(lerp_color(base_col, kGiltHi, h), a), name_px, text_face_, 400, 0, 0, 1,
                        kZMcm + 6, 0.0f, 1.0f, true, side_clip);
        }

        // ---- Right pane: Gothic MCM Splash Screen with user's gold MCM logo
        const float sp_cx = kPaneX + kPaneW * 0.5f;
        const float sp_cy = body_top + body_h * 0.44f;
        const float logo_sz = 264.0f;
        canvas.sprite("mcm.logo.sh", kMcmLogoPath, mf.x(sp_cx - logo_sz * 0.5f + 3.0f), mf.y(sp_cy - logo_sz * 0.5f - 36.0f + 5.0f),
                      mf.dw(logo_sz), mf.dh(logo_sz), mul_alpha(0x00000090u, a), kZMcm + 5);
        canvas.sprite("mcm.logo", kMcmLogoPath, mf.x(sp_cx - logo_sz * 0.5f), mf.y(sp_cy - logo_sz * 0.5f - 36.0f),
                      mf.dw(logo_sz), mf.dh(logo_sz), mul_alpha(0xFFFFFFFFu, a), kZMcm + 6);

        canvas.text("mcm.sp.t", "GILTUI  MCM", mf.x(sp_cx), mf.y(sp_cy + 132.0f),
                    mul_alpha(kGiltHi, a), mf.font(26.0f), caps_face_, 700, 0, 1, 1, kZMcm + 6);
        canvas.box("mcm.sp.r", mf.x(sp_cx - 170.0f), mf.y(sp_cy + 162.0f), mf.dw(340.0f), mf.dh(1.0f),
                   mul_alpha(kGilt, a * 0.55f), 0, kZMcm + 5);
        char sub[64];
        std::snprintf(sub, sizeof(sub), "%u  MOD%s  DETECTED",
                      static_cast<unsigned>(mods_.size()), mods_.size() == 1 ? "" : "S");
        canvas.text("mcm.sp.s", sub, mf.x(sp_cx), mf.y(sp_cy + 190.0f),
                    mul_alpha(kMuted, a), mf.font(14.0f), caps_face_, 400, 0, 1, 1, kZMcm + 6);
    } else {
        // ---- Mod selected: Left sidebar shows Mod Header (click to go back) + Pages with soft Main Menu glow
        const auto& mod = mods_[static_cast<size_t>(selected_mod_)];
        const bool back_hot = (hovered_id_ == "mcm.back");
        const float bh = step_hot("mcm.back", back_hot, dt);
        canvas.box("mcm.back", mf.x(kSideX), mf.y(body_top + 4.0f), mf.dw(kSideW), mf.dh(48.0f),
                   0x00000000u, 0, kZMcm + 5);
        canvas.clickable("mcm.back", true);
        const float bgx0 = kSideX - 10.0f;
        const float bgx1 = 2.0f * side_cx - bgx0; // the same middle as the pages below
        canvas.sprite("mcm.back.g", kGlowPath, mf.x(bgx0), mf.y(body_top + 27.0f - 29.0f),
                      mf.dw(bgx1 - bgx0), mf.dh(58.0f), mul_alpha(kGlowCol, a * (0.45f + 0.55f * bh)), kZMcm + 5);
        canvas.box("mcm.back.hb", mf.x(kSideX), mf.y(body_top + 51.0f), mf.dw(kSideW), mf.dh(1.0f),
                   mul_alpha(0xC9A35C18u, a), 0, kZMcm + 6, 0.0f,
                   mul_alpha(lerp_color(0xC9A35C70u, 0xEAD08ECCu, bh), a), BLSE_GRADIENT_HORIZONTAL);
        canvas.text("mcm.back.a", "\xE2\x86\x90", mf.x(kSideX + 14.0f - 3.0f * bh), mf.y(body_top + 28.0f),
                    mul_alpha(lerp_color(kGilt, kGiltHi, bh), a), mf.font(18.0f), text_face_, 700, 0, 0, 1, kZMcm + 6);
        const std::string mtitle = truncate_str(mod.name, 19);
        // In the middle like the pages below; only a long name moves right, clear of the arrow.
        const float title_w = text_w_ref(canvas, mf, mtitle.c_str(), mf.font(17.0f), caps_face_, 700);
        const float title_cx = std::max(side_cx, kSideX + 40.0f + title_w * 0.5f);
        canvas.text("mcm.back.n", mtitle.c_str(), mf.x(title_cx), mf.y(body_top + 28.0f),
                    mul_alpha(kGiltHi, a), mf.font(17.0f), caps_face_, 700, 0, 1, 1, kZMcm + 6);

        const float pages_top = body_top + 56.0f;
        const float pages_h = kBodyBot - pages_top;
        const float total_pages = static_cast<float>(mod.pages.size()) * kSideRowH + 28.0f;
        side_max_scroll_ = std::max(0.0f, total_pages - pages_h);
        side_scroll_ = clampf(side_scroll_, 0.0f, side_max_scroll_);
        const ClipRect pside_clip{true, mf.x(side_clip_l), mf.y(pages_top), mf.dw(side_clip_r - side_clip_l), mf.dh(pages_h + 4.0f)};

        for (int i = 0; i < static_cast<int>(mod.pages.size()); ++i) {
            const float ry = pages_top + 14.0f + static_cast<float>(i) * kSideRowH - side_scroll_;
            if (ry + kSideRowH < pages_top || ry > kBodyBot) continue;
            std::snprintf(id, sizeof(id), "mcm.p%d", i);
            const bool active = (i == selected_page_);
            const bool hot = (hovered_id_ == id);
            const float h = step_hot(id, active || hot, dt);
            const float rh = kSideRowH - 4.0f;
            canvas.box(id, mf.x(kSideX), mf.y(ry), mf.dw(kSideW), mf.dh(rh),
                       0x00000000u, 0, kZMcm + 5, 0.0f, 0, BLSE_GRADIENT_NONE, true, pside_clip);
            canvas.clickable(id, true);

            const float mid_y = ry + rh * 0.5f;
            const std::string pname = truncate_str(mod.pages[static_cast<size_t>(i)].name, 22);
            const int ppx = mf.font(17.5f);
            const float pw = text_w_ref(canvas, mf, pname.c_str(), ppx, text_face_, 400);
            if (h > 0.01f && mid_y >= pages_top + 6.0f && mid_y <= kBodyBot - 6.0f) {
                char sid[48];
                const float gw = std::min(kSideW + 18.0f, std::max(180.0f, pw + 110.0f));
                const float gh = 64.0f;
                std::snprintf(sid, sizeof(sid), "mcm.p%d.g", i);
                canvas.sprite(sid, kGlowPath, mf.x(side_cx - gw * 0.5f), mf.y(mid_y - gh * 0.5f), mf.dw(gw), mf.dh(gh),
                              mul_alpha(kGlowCol, a * h * (active ? 1.0f : 0.72f)), kZMcm + 5, 0.0f, true,
                              0.0f, 0.0f, 1.0f, 1.0f, pside_clip);
                const float d_off = std::min(kSideW * 0.5f - 10.0f, pw * 0.5f + 16.0f);
                std::snprintf(sid, sizeof(sid), "mcm.p%d.dl", i);
                canvas.diamond(sid, mf.x(side_cx - d_off), mf.y(mid_y), mf.dh(active ? 3.8f : 3.0f),
                               mul_alpha(active ? kGiltHi : kGilt, a * h), 0, kZMcm + 6);
                std::snprintf(sid, sizeof(sid), "mcm.p%d.dr", i);
                canvas.diamond(sid, mf.x(side_cx + d_off), mf.y(mid_y), mf.dh(active ? 3.8f : 3.0f),
                               mul_alpha(active ? kGiltHi : kGilt, a * h), 0, kZMcm + 6);
                std::snprintf(sid, sizeof(sid), "mcm.p%d.u", i);
                const float uw = pw * h;
                canvas.box(sid, mf.x(side_cx - uw * 0.5f), mf.y(mid_y + 14.0f), mf.dw(uw), mf.dh(1.0f),
                           mul_alpha(active ? 0xEAD08EC0u : 0xC9A35C88u, a * h), 0, kZMcm + 6, 0.0f, 0,
                           BLSE_GRADIENT_NONE, true, pside_clip);
            }
            std::snprintf(id, sizeof(id), "mcm.p%d.t", i);
            canvas.text(id, pname.c_str(), mf.x(side_cx), mf.y(mid_y),
                        mul_alpha(active ? kGiltHi : lerp_color(kMuted, kGiltHi, h * 0.85f), a), ppx,
                        text_face_, active ? 700 : 400, 0, 1, 1, kZMcm + 6, 0.0f, 1.0f, true, pside_clip);
        }

        // ---- Right pane: Two-column Settings Grid
        canvas.box("mcm.vr.c", mf.x(kColDivX), mf.y(kBodyTop + 8.0f), mf.dw(1.0f), mf.dh(kBodyH - 16.0f),
                   mul_alpha(0xC9A35C22u, a), 0, kZMcm + 4);

        content_scroll_ = clampf(content_scroll_, 0.0f, content_max_scroll_);
        if (selected_page_ >= 0 && selected_page_ < static_cast<int>(mod.pages.size())) {
            const auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;
            for (const auto& item : layout_) {
                const float ry = kBodyTop + item.y - content_scroll_;
                if (ry + item.h < kBodyTop - 4.0f || ry > kBodyBot + 4.0f) continue;
                const auto& c = ctrls[static_cast<size_t>(item.ctrl_index)];
                const float cx0 = (item.column == 0) ? kCol0X : kCol1X;
                const float mid_y = ry + item.h * 0.5f;
                const int ci = item.ctrl_index;

                if (c.kind == McmKind::Header) {
                    const std::string ht = lang::upper(lang::tr(c.label));
                    const int hpx = mf.font(15.0f);
                    const float hw = text_w_ref(canvas, mf, ht.c_str(), hpx, caps_face_, 700);
                    std::snprintf(id, sizeof(id), "mcm.c%d.h", ci);
                    canvas.text(id, ht.c_str(), mf.x(cx0 + 4.0f), mf.y(mid_y), mul_alpha(kGilt, a),
                                hpx, caps_face_, 700, 0, 0, 1, kZMcm + 6, 0.0f, 1.0f, true, pane_clip);
                    const float dx = cx0 + 18.0f + hw;
                    if (dx + 24.0f < cx0 + kColW) {
                        if (mid_y >= kBodyTop + 6.0f && mid_y <= kBodyBot - 6.0f) {
                            std::snprintf(id, sizeof(id), "mcm.c%d.hd", ci);
                            canvas.diamond(id, mf.x(dx), mf.y(mid_y), mf.dh(3.4f), mul_alpha(kGilt, a * 0.85f), 0, kZMcm + 6);
                        }
                        std::snprintf(id, sizeof(id), "mcm.c%d.hr", ci);
                        canvas.box(id, mf.x(dx + 12.0f), mf.y(mid_y - 0.5f), mf.dw((cx0 + kColW) - (dx + 16.0f)), mf.dh(1.0f),
                                   mul_alpha(0xC9A35C66u, a), 0, kZMcm + 5, 0.0f, mul_alpha(0xC9A35C0Cu, a),
                                   BLSE_GRADIENT_HORIZONTAL, true, pane_clip);
                    }
                    continue;
                }

                // Row hit area & Main Menu soft blurry radial glow on hover
                std::snprintf(id, sizeof(id), "mcm.r%d", ci);
                const bool hot = (hovered_ctrl_ == ci) || (dragging_ctrl_ == ci);
                const float rh = step_hot(id, hot, dt);
                const float rrh = item.h - 4.0f;
                canvas.box(id, mf.x(cx0), mf.y(ry + 2.0f), mf.dw(kColW), mf.dh(rrh),
                           0x00000000u, 0, kZMcm + 5, 0.0f, 0, BLSE_GRADIENT_NONE, true, pane_clip);
                canvas.clickable(id, true);
                if (rh > 0.01f) {
                    char sid[48];
                    std::snprintf(sid, sizeof(sid), "mcm.r%d.g", ci);
                    const float gw = kColW + 24.0f, gh = 62.0f;
                    canvas.sprite(sid, kGlowPath, mf.x(cx0 + kColW * 0.5f - gw * 0.5f), mf.y(mid_y - gh * 0.5f),
                                  mf.dw(gw), mf.dh(gh), mul_alpha(0xD9B36A34u, a * rh), kZMcm + 5, 0.0f, true,
                                  0.0f, 0.0f, 1.0f, 1.0f, pane_clip);
                }

                // Label on left of row
                const size_t max_lbl = (c.kind == McmKind::Slider) ? 26u : 30u;
                std::string lbl = lang::tr(c.label);
                int lbl_px = mf.font(17.5f);
                if (lbl == c.label) {
                    lbl = truncate_str(lbl, max_lbl);
                } else { // other languages need more room: smaller letters rather than half a word
                    const float room = c.kind == McmKind::Slider ? kSliderMinusOff - 20.0f : kColW - (c.kind == McmKind::Toggle ? 96.0f : c.kind == McmKind::Hotkey ? 146.0f : c.kind == McmKind::Action ? 164.0f : 216.0f);
                    lbl_px = fit_px(canvas, mf, lbl.c_str(), 17.5f, text_face_, 700, room);
                }
                std::snprintf(id, sizeof(id), "mcm.c%d.l", ci);
                canvas.text(id, lbl.c_str(), mf.x(cx0 + 12.0f), mf.y(mid_y),
                            mul_alpha(hot ? kBone : kMuted, a), lbl_px, text_face_,
                            hot ? 700 : 400, 0, 0, 1, kZMcm + 6, 0.0f, 1.0f, true, pane_clip);

                const bool in_vclip = (mid_y >= kBodyTop + 10.0f && mid_y <= kBodyBot - 10.0f);
                if (c.kind == McmKind::Toggle) {
                    const bool on = parse_bool_val(c.value);
                    const float box_cx = cx0 + kColW - 24.0f;
                    if (in_vclip) {
                        std::snprintf(id, sizeof(id), "mcm.c%d.to", ci);
                        canvas.diamond(id, mf.x(box_cx), mf.y(mid_y), mf.dh(9.5f),
                                       mul_alpha(on ? 0x261B10EEu : 0x100C0AE0u, a),
                                       mul_alpha(on ? kGiltHi : kGiltDim, a), kZMcm + 6);
                        if (on) {
                            std::snprintf(id, sizeof(id), "mcm.c%d.ti", ci);
                            canvas.diamond(id, mf.x(box_cx), mf.y(mid_y), mf.dh(5.2f),
                                           mul_alpha(kGiltHi, a), 0, kZMcm + 7);
                        }
                    }
                    std::snprintf(id, sizeof(id), "mcm.c%d.tv", ci);
                    canvas.text(id, on ? "ON" : "OFF", mf.x(box_cx - 22.0f), mf.y(mid_y),
                                mul_alpha(on ? kGiltHi : kDim, a), mf.font(12.5f), caps_face_,
                                700, 0, 2, 1, kZMcm + 6, 0.0f, 1.0f, true, pane_clip);
                } else if (c.kind == McmKind::Slider) {
                    const float cur = static_cast<float>(std::atof(c.value.c_str()));
                    const float span = std::max(0.0001f, c.max_val - c.min_val);
                    const float frac = clampf((cur - c.min_val) / span, 0.0f, 1.0f);

                    // '-' button
                    std::snprintf(id, sizeof(id), "mcm.sm%d", ci);
                    const bool mhot = (hovered_id_ == id);
                    draw_step_button(canvas, mf, id, false, mf.x(cx0 + kSliderMinusOff + 11.0f), mf.y(mid_y), 22.0f,
                                     mul_alpha(mhot ? 0x342618EEu : 0x16110DE0u, a), mul_alpha(mhot ? kGiltHi : kGiltDim, a * 0.7f),
                                     mul_alpha(mhot ? kGiltHi : kBone, a), mf.dh(2.0f), kZMcm + 6, true, pane_clip);
                    canvas.clickable(id, true);

                    // Interactive track hit box
                    std::snprintf(id, sizeof(id), "mcm.sl%d", ci);
                    canvas.box(id, mf.x(cx0 + kSliderTrackOff), mf.y(mid_y - 13.0f), mf.dw(kSliderTrackW), mf.dh(26.0f),
                               0x00000000u, 0, kZMcm + 6, 0.0f, 0, BLSE_GRADIENT_NONE, true, pane_clip);
                    canvas.clickable(id, true);

                    // Track line, crimson-gilt fill, diamond knob
                    std::snprintf(id, sizeof(id), "mcm.sl%d.tr", ci);
                    canvas.box(id, mf.x(cx0 + kSliderTrackOff), mf.y(mid_y - 2.0f), mf.dw(kSliderTrackW), mf.dh(4.0f),
                               mul_alpha(0x2A2018E8u, a), mul_alpha(0xC9A35C38u, a), kZMcm + 6, mf.dh(2.0f), 0,
                               BLSE_GRADIENT_NONE, true, pane_clip);
                    if (frac > 0.005f) {
                        std::snprintf(id, sizeof(id), "mcm.sl%d.fl", ci);
                        canvas.box(id, mf.x(cx0 + kSliderTrackOff), mf.y(mid_y - 2.0f), mf.dw(kSliderTrackW * frac), mf.dh(4.0f),
                                   mul_alpha(kBloodLo, a), 0, kZMcm + 7, mf.dh(2.0f), mul_alpha(kBloodHi, a),
                                   BLSE_GRADIENT_HORIZONTAL, true, pane_clip);
                    }
                    if (in_vclip) {
                        std::snprintf(id, sizeof(id), "mcm.sl%d.kn", ci);
                        canvas.diamond(id, mf.x(cx0 + kSliderTrackOff + kSliderTrackW * frac), mf.y(mid_y),
                                       mf.dh(hot ? 6.2f : 5.0f), mul_alpha(hot ? kGiltHi : kGilt, a),
                                       mul_alpha(0x160C0CFFu, a), kZMcm + 8);
                    }

                    // '+' button
                    std::snprintf(id, sizeof(id), "mcm.sp%d", ci);
                    const bool phot = (hovered_id_ == id);
                    draw_step_button(canvas, mf, id, true, mf.x(cx0 + kSliderPlusOff + 11.0f), mf.y(mid_y), 22.0f,
                                     mul_alpha(phot ? 0x342618EEu : 0x16110DE0u, a), mul_alpha(phot ? kGiltHi : kGiltDim, a * 0.7f),
                                     mul_alpha(phot ? kGiltHi : kBone, a), mf.dh(2.0f), kZMcm + 6, true, pane_clip);
                    canvas.clickable(id, true);

                    // Formatted numeric readout on far right
                    std::string val_txt = mcm_format_number(cur, c.decimals) + c.suffix;
                    std::snprintf(id, sizeof(id), "mcm.c%d.v", ci);
                    canvas.text(id, val_txt.c_str(), mf.x(cx0 + kColW - 8.0f), mf.y(mid_y),
                                mul_alpha(hot ? kGiltHi : kBone, a), mf.font(15.5f), text_face_, 700, 0, 2, 1,
                                kZMcm + 7, 0.0f, 1.0f, true, pane_clip);
                } else if (c.kind == McmKind::Choice) {
                    // Find pretty label for current choice
                    std::string shown = c.value;
                    for (size_t k = 0; k < c.choices.size(); ++k) {
                        if (ieq(c.choices[k], c.value)) {
                            if (k < c.choice_labels.size() && !c.choice_labels[k].empty()) shown = c.choice_labels[k];
                            break;
                        }
                    }
                    if (shown.empty()) shown = "Default";
                    shown = truncate_str(lang::upper(lang::tr(shown)), 16);

                    std::snprintf(id, sizeof(id), "mcm.cp%d", ci);
                    const bool lhot = (hovered_id_ == id);
                    canvas.box(id, mf.x(cx0 + kColW - 196.0f), mf.y(mid_y - 12.0f), mf.dw(24.0f), mf.dh(24.0f),
                               mul_alpha(lhot ? 0x342618EEu : 0x00000000u, a), 0, kZMcm + 6, mf.dh(2.0f), 0,
                               BLSE_GRADIENT_NONE, true, pane_clip);
                    canvas.clickable(id, true);
                    std::snprintf(id, sizeof(id), "mcm.cp%d.t", ci);
                    canvas.text(id, "\xE2\x97\x82", mf.x(cx0 + kColW - 184.0f), mf.y(mid_y),
                                mul_alpha(lhot ? kGiltHi : kGiltDim, a), mf.font(14.0f), text_face_, 700, 0, 1, 1, kZMcm + 7, 0.0f, 1.0f, true, pane_clip);

                    std::snprintf(id, sizeof(id), "mcm.cn%d", ci);
                    const bool rhot = (hovered_id_ == id);
                    canvas.box(id, mf.x(cx0 + kColW - 28.0f), mf.y(mid_y - 12.0f), mf.dw(24.0f), mf.dh(24.0f),
                               mul_alpha(rhot ? 0x342618EEu : 0x00000000u, a), 0, kZMcm + 6, mf.dh(2.0f), 0,
                               BLSE_GRADIENT_NONE, true, pane_clip);
                    canvas.clickable(id, true);
                    std::snprintf(id, sizeof(id), "mcm.cn%d.t", ci);
                    canvas.text(id, "\xE2\x96\xB8", mf.x(cx0 + kColW - 16.0f), mf.y(mid_y),
                                mul_alpha(rhot ? kGiltHi : kGiltDim, a), mf.font(14.0f), text_face_, 700, 0, 1, 1, kZMcm + 7, 0.0f, 1.0f, true, pane_clip);

                    std::snprintf(id, sizeof(id), "mcm.c%d.v", ci);
                    canvas.text(id, shown.c_str(), mf.x(cx0 + kColW - 100.0f), mf.y(mid_y),
                                mul_alpha(hot ? kGiltHi : kBone, a), fit_px(canvas, mf, shown.c_str(), 13.5f, caps_face_, 700, 136.0f), caps_face_, 700, 0, 1, 1,
                                kZMcm + 7, 0.0f, 1.0f, true, pane_clip);
                } else if (c.kind == McmKind::Hotkey) {
                    const bool is_cap = (capturing_ctrl_ == ci);
                    std::string shown = c.value.empty() ? "UNBOUND" : to_upper(c.value);
                    shown = truncate_str(shown, 12);
                    std::snprintf(id, sizeof(id), "mcm.hk%d", ci);
                    const bool khot = (hovered_id_ == id) || hot || is_cap;
                    const float kw = 116.0f, kh = 28.0f;
                    const float kx = cx0 + kColW - kw - 6.0f;
                    canvas.box(id, mf.x(kx), mf.y(mid_y - kh * 0.5f), mf.dw(kw), mf.dh(kh),
                               mul_alpha(is_cap ? 0x3A2A16F2u : (khot ? 0x2A1F14EEu : 0x16110DE0u), a),
                               mul_alpha(is_cap ? kGiltHi : (khot ? kGilt : kGiltDim), a * (khot ? 0.95f : 0.65f)),
                               kZMcm + 6, mf.dh(3.0f), 0, BLSE_GRADIENT_NONE, true, pane_clip);
                    canvas.clickable(id, true);
                    std::snprintf(id, sizeof(id), "mcm.hk%d.t", ci);
                    canvas.text(id, is_cap ? "PRESS KEY..." : shown.c_str(),
                                mf.x(kx + kw * 0.5f), mf.y(mid_y),
                                mul_alpha(is_cap ? kGiltHi : (khot ? kGiltHi : kBone), a),
                                mf.font(13.0f), caps_face_, 700, 0, 1, 1,
                                kZMcm + 7, 0.0f, 1.0f, true, pane_clip);
                } else if (c.kind == McmKind::Action) {
                    const std::string bl = lang::upper(lang::tr(c.button_label.empty() ? std::string("APPLY") : c.button_label));
                    std::snprintf(id, sizeof(id), "mcm.ac%d", ci);
                    const bool bhot = (hovered_id_ == id) || hot;
                    const float ah = step_hot(id, bhot, dt);
                    const float bcx = cx0 + kColW - 71.0f;
                    const int bpx = fit_px(canvas, mf, bl.c_str(), 13.5f, caps_face_, 400, 132.0f);
                    const float bw = text_w_ref(canvas, mf, bl.c_str(), bpx, caps_face_, 400);
                    canvas.box(id, mf.x(cx0 + kColW - 140.0f), mf.y(mid_y - 16.0f), mf.dw(136.0f), mf.dh(32.0f),
                               0x00000000u, 0, kZMcm + 6, 0.0f, 0, BLSE_GRADIENT_NONE, true, pane_clip);
                    canvas.clickable(id, true);
                    if (ah > 0.01f && in_vclip) {
                        char sid[48];
                        std::snprintf(sid, sizeof(sid), "mcm.ac%d.g", ci);
                        const float agx1 = std::min(kPaneRight + 14.0f, bcx + (bw + 110.0f) * 0.5f);
                        const float agx0 = std::max(cx0 - 8.0f, bcx - (bw + 110.0f) * 0.5f);
                        const float gh = 56.0f;
                        canvas.sprite(sid, kGlowPath, mf.x(agx0), mf.y(mid_y - gh * 0.5f), mf.dw(agx1 - agx0), mf.dh(gh),
                                      mul_alpha(kGlowCol, a * ah), kZMcm + 6, 0.0f, true, 0.0f, 0.0f, 1.0f, 1.0f, pane_clip);
                        std::snprintf(sid, sizeof(sid), "mcm.ac%d.dl", ci);
                        canvas.diamond(sid, mf.x(bcx - bw * 0.5f - 14.0f), mf.y(mid_y), mf.dh(3.0f), mul_alpha(kGiltHi, a * ah), 0, kZMcm + 7);
                        std::snprintf(sid, sizeof(sid), "mcm.ac%d.dr", ci);
                        canvas.diamond(sid, mf.x(bcx + bw * 0.5f + 14.0f), mf.y(mid_y), mf.dh(3.0f), mul_alpha(kGiltHi, a * ah), 0, kZMcm + 7);
                        std::snprintf(sid, sizeof(sid), "mcm.ac%d.u", ci);
                        const float uh = bw * 0.5f * ah;
                        canvas.line(sid, mf.x(bcx - uh), mf.y(mid_y + 12.0f), mf.x(bcx + uh), mf.y(mid_y + 12.0f),
                                    mul_alpha(0xC9A35C90u, a * ah), 1, kZMcm + 7);
                    }
                    std::snprintf(id, sizeof(id), "mcm.ac%d.t", ci);
                    canvas.text(id, bl.c_str(), mf.x(bcx), mf.y(mid_y),
                                mul_alpha(lerp_color(kBone, kGiltHi, ah), a), bpx, caps_face_, 400, 0, 1, 1,
                                kZMcm + 7, 0.0f, 1.0f, true, pane_clip);
                }
            }
        }

        // Scrollbar on right edge when content overflows.
        if (content_max_scroll_ > 1.0f) {
            const float sb_top = kBodyTop + 10.0f;
            const float sb_h = kBodyH - 20.0f;
            canvas.box("mcm.sb.tr", mf.x(kScrollBarX), mf.y(sb_top), mf.dw(4.0f), mf.dh(sb_h),
                       mul_alpha(0xC9A35C22u, a), 0, kZMcm + 5, mf.dh(2.0f));
            const float vis_ratio = clampf(kBodyH / (kBodyH + content_max_scroll_), 0.12f, 0.90f);
            const float thumb_h = sb_h * vis_ratio;
            const float thumb_y = sb_top + (sb_h - thumb_h) * (content_scroll_ / content_max_scroll_);
            canvas.box("mcm.sb.th", mf.x(kScrollBarX), mf.y(thumb_y), mf.dw(4.0f), mf.dh(thumb_h),
                       mul_alpha(kGilt, a * 0.85f), 0, kZMcm + 6, mf.dh(2.0f));
        }
    }

    // ---- Footer bar: hovered description / status toast + Defaults + Close buttons
    const float foot_y = kBodyBot + 20.0f;
    const float foot_cy = kBodyBot + 54.0f;
    std::string foot_main;
    std::string foot_meta;

    if (status_timer_ > 0.0f && !status_msg_.empty()) {
        foot_main = status_msg_;
        foot_meta = status_live_ ? "Applied immediately" : "Written to disk — restart game for native hook changes";
    } else if (has_mod && hovered_ctrl_ >= 0 && selected_page_ >= 0 &&
               selected_page_ < static_cast<int>(mods_[static_cast<size_t>(selected_mod_)].pages.size())) {
        const auto& mod = mods_[static_cast<size_t>(selected_mod_)];
        const auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;
        if (hovered_ctrl_ < static_cast<int>(ctrls.size())) {
            const auto& c = ctrls[static_cast<size_t>(hovered_ctrl_)];
            foot_main = lang::tr(c.description.empty() ? c.label : c.description);
            if (!c.section.empty() && !c.key.empty()) {
                foot_meta = "[" + c.section + "] " + c.key;
                if (!c.default_value.empty()) foot_meta += "   \xC2\xB7   " + lang::fill("Default: %s", {c.default_value});
                foot_meta += "   \xC2\xB7   " + lang::tr(std::string((c.live || mod.live) && !c.restart ? "Live" : "Restart to apply"));
            }
        }
    }

    const uint32_t fcol = (status_timer_ > 0.0f) ? (status_live_ ? kLiveCol : kRestartCol) : kBone;
    if (!foot_main.empty()) {
        // Two lines fit above the small print; only what is longer than that is cut.
        constexpr float kFootW = 1220.0f, kFootMax = 2.0f * kFootW - 160.0f; // less what wrapping leaves empty
        const int foot_px = mf.font(16.5f);
        float foot_w = text_w_ref(canvas, mf, foot_main.c_str(), foot_px, text_face_, 400);
        const auto is_start = [](char ch) { return (ch & 0xC0) != 0x80; }; // of a character
        for (size_t cap = static_cast<size_t>(std::count_if(foot_main.begin(), foot_main.end(), is_start)); foot_w > kFootMax && cap > 40;) {
            cap = std::min(cap - 1, static_cast<size_t>(static_cast<float>(cap) * kFootMax / foot_w));
            foot_main = truncate_str(foot_main, cap);
            foot_w = text_w_ref(canvas, mf, foot_main.c_str(), foot_px, text_face_, 400);
        }
        canvas.text("mcm.ft.d", foot_main.c_str(), mf.x(kFrameX + 32.0f), mf.y(foot_y + (foot_w > kFootW ? 0.0f : 4.0f)),
                    mul_alpha(fcol, a), foot_px, text_face_, 400, 0, 0, 0, kZMcm + 6, mf.dw(kFootW), 1.05f);
    }
    if (!foot_meta.empty()) {
        canvas.text("mcm.ft.m", truncate_str(foot_meta, 120).c_str(), mf.x(kFrameX + 32.0f), mf.y(foot_y + 56.0f),
                    mul_alpha(kDim, a), mf.font(12.5f), caps_face_, 400, 0, 0, 1, kZMcm + 6);
    }

    // Footer buttons: Main Menu soft blurry glow style (DEFAULTS when viewing a mod page + CLOSE)
    auto draw_glow_btn = [&](const char* bid, const char* label, float cx_ref) {
        const bool is_hot = (hovered_id_ == bid);
        const float h = step_hot(bid, is_hot, dt);
        const int bpx = mf.font(16.0f);
        const float lw = text_w_ref(canvas, mf, label, bpx, caps_face_, 400);
        const float hit_w = std::max(146.0f, lw + 64.0f);
        canvas.box(bid, mf.x(cx_ref - hit_w * 0.5f), mf.y(foot_cy - 20.0f), mf.dw(hit_w), mf.dh(40.0f),
                   0x00000000u, 0, kZMcm + 6);
        canvas.clickable(bid, true);
        char sid[48];
        if (h > 0.01f) {
            std::snprintf(sid, sizeof(sid), "%s.g", bid);
            const float gw = lw + 220.0f, gh = 84.0f;
            canvas.sprite(sid, kGlowPath, mf.x(cx_ref - gw * 0.5f), mf.y(foot_cy - gh * 0.5f), mf.dw(gw), mf.dh(gh),
                          mul_alpha(kGlowCol, a * h), kZMcm + 6);
            const float dx = lw * 0.5f + 18.0f;
            std::snprintf(sid, sizeof(sid), "%s.dl", bid);
            canvas.diamond(sid, mf.x(cx_ref - dx), mf.y(foot_cy), mf.dh(3.4f), mul_alpha(kGiltHi, a * h), 0, kZMcm + 7);
            std::snprintf(sid, sizeof(sid), "%s.dr", bid);
            canvas.diamond(sid, mf.x(cx_ref + dx), mf.y(foot_cy), mf.dh(3.4f), mul_alpha(kGiltHi, a * h), 0, kZMcm + 7);
            std::snprintf(sid, sizeof(sid), "%s.u", bid);
            const float uh = lw * 0.5f * h;
            canvas.line(sid, mf.x(cx_ref - uh), mf.y(foot_cy + 14.0f), mf.x(cx_ref + uh), mf.y(foot_cy + 14.0f),
                        mul_alpha(0xC9A35C90u, a * h), 1, kZMcm + 7);
        }
        std::snprintf(sid, sizeof(sid), "%s.sh", bid);
        canvas.text(sid, label, mf.x(cx_ref + 1.5f), mf.y(foot_cy + 1.5f), mul_alpha(0x000000B0u, a),
                    bpx, caps_face_, 400, 0, 1, 1, kZMcm + 6);
        std::snprintf(sid, sizeof(sid), "%s.t", bid);
        canvas.text(sid, label, mf.x(cx_ref), mf.y(foot_cy),
                    mul_alpha(lerp_color(kBone, kGiltHi, h), a), bpx, caps_face_, 400, 0, 1, 1, kZMcm + 7);
    };
    if (has_mod) {
        draw_glow_btn("mcm.def", "DEFAULTS", kPaneRight - 238.0f);
    }
    draw_glow_btn("mcm.close", "CLOSE", kPaneRight - 78.0f);

    // ---- Interactive Hotkey Capture Modal
    if (capturing_ctrl_ >= 0 && has_mod && selected_page_ >= 0 &&
        selected_page_ < static_cast<int>(mods_[static_cast<size_t>(selected_mod_)].pages.size())) {
        const auto& ctrls = mods_[static_cast<size_t>(selected_mod_)].pages[static_cast<size_t>(selected_page_)].controls;
        if (capturing_ctrl_ < static_cast<int>(ctrls.size())) {
            capture_pulse_ += dt;
            const auto& c = ctrls[static_cast<size_t>(capturing_ctrl_)];
            const float pulse = 0.62f + 0.38f * (0.5f + 0.5f * std::sin(capture_pulse_ * 3.8f));

            // Full-screen scrim blocks underlying clicks and cancels on click
            canvas.box("mcm.cap.dim", 0.0f, 0.0f, 1.0f, 1.0f, mul_alpha(0x050406C4u, a), 0, kZMcm + 20);
            canvas.clickable("mcm.cap.dim", true);

            const float cw = 540.0f, ch = 216.0f;
            const float cx = 960.0f - cw * 0.5f;
            const float cy = 540.0f - ch * 0.5f;
            canvas.box("mcm.cap.bg", mf.x(cx), mf.y(cy), mf.dw(cw), mf.dh(ch),
                       mul_alpha(0x0E0A0EF4u, a), mul_alpha(kGilt, a * 0.90f), kZMcm + 22, mf.dh(4.0f));
            canvas.box("mcm.cap.in", mf.x(cx + 8.0f), mf.y(cy + 8.0f), mf.dw(cw - 16.0f), mf.dh(ch - 16.0f),
                       0x00000000u, mul_alpha(0xC9A35C3Cu, a), kZMcm + 23, mf.dh(2.0f));

            // Header caption with diamond ornaments
            canvas.diamond("mcm.cap.dl", mf.x(960.0f - 102.0f), mf.y(cy + 38.0f), mf.dh(3.4f), mul_alpha(kGilt, a), 0, kZMcm + 24);
            canvas.diamond("mcm.cap.dr", mf.x(960.0f + 102.0f), mf.y(cy + 38.0f), mf.dh(3.4f), mul_alpha(kGilt, a), 0, kZMcm + 24);
            canvas.text("mcm.cap.hd", "REBIND  HOTKEY", mf.x(960.0f), mf.y(cy + 38.0f),
                        mul_alpha(kGilt, a), mf.font(13.5f), caps_face_, 700, 0, 1, 1, kZMcm + 24);

            // Control label
            const std::string clbl = truncate_str(lang::tr(c.label), 34);
            canvas.text("mcm.cap.lb", clbl.c_str(), mf.x(960.0f), mf.y(cy + 80.0f),
                        mul_alpha(kBone, a), mf.font(25.0f), text_face_, 700, 0, 1, 1, kZMcm + 24);

            // Subtle divider
            canvas.box("mcm.cap.hr", mf.x(cx + 56.0f), mf.y(cy + 108.0f), mf.dw(cw - 112.0f), mf.dh(1.0f),
                       mul_alpha(0xC9A35C50u, a), 0, kZMcm + 23);

            // Pulsing prompt
            canvas.text("mcm.cap.pr", "Press the desired key...", mf.x(960.0f), mf.y(cy + 140.0f),
                        mul_alpha(kGiltHi, a * pulse), mf.font(19.0f), text_face_, 400, BLSE_FONT_ITALIC, 1, 1, kZMcm + 24);

            // Current binding + cancel hint
            const std::string cur_k = c.value.empty() ? "None" : to_upper(c.value);
            const std::string hint = lang::fill("Current: %s", {lang::tr(cur_k)}) + "   \xC2\xB7   " + lang::tr(std::string("ESC or click to cancel"));
            canvas.text("mcm.cap.ht", hint.c_str(), mf.x(960.0f), mf.y(cy + 182.0f),
                        mul_alpha(kDim, a), mf.font(12.5f), caps_face_, 400, 0, 1, 1, kZMcm + 24);
        } else {
            capturing_ctrl_ = -1;
        }
    }
}

void McmScreen::on_hud_hover(const char* id) {
    if (!open_) return;
    hovered_id_ = id ? id : "";
    hovered_ctrl_ = -1;
    if (!id || std::strncmp(id, "mcm.", 4) != 0) return;
    const char* s = id + 4;
    if (s[0] == 'r' && std::isdigit(static_cast<unsigned char>(s[1]))) {
        hovered_ctrl_ = std::atoi(s + 1);
    } else if ((std::strncmp(s, "sl", 2) == 0 || std::strncmp(s, "sm", 2) == 0 || std::strncmp(s, "sp", 2) == 0 ||
                std::strncmp(s, "cp", 2) == 0 || std::strncmp(s, "cn", 2) == 0 || std::strncmp(s, "ac", 2) == 0 ||
                std::strncmp(s, "hk", 2) == 0) &&
               std::isdigit(static_cast<unsigned char>(s[2]))) {
        hovered_ctrl_ = std::atoi(s + 2);
    }
}

bool McmScreen::on_hud_click(const char* id, const char* btn, float norm_x, float norm_y) {
    if (!open_ || !id || !btn) return false;
    (void)norm_y;

    // While capturing a hotkey, clicking with MOUSE1 cancels capture and swallows clicks behind the modal.
    if (capturing_ctrl_ >= 0) {
        if (_stricmp(btn, "MOUSE1") == 0) {
            capturing_ctrl_ = -1;
            capture_pulse_ = 0.0f;
            set_status("Hotkey rebind cancelled", true);
        }
        return true;
    }

    // Mouse wheel scrolling over sidebar or settings pane
    const bool wheel_up = (_stricmp(btn, "MWHEELUP") == 0);
    const bool wheel_dn = (_stricmp(btn, "MWHEELDOWN") == 0);
    if (wheel_up || wheel_dn) {
        const float delta = wheel_up ? -72.0f : 72.0f;
        const MenuFrame mf(last_vp_);
        const float ref_x = mf.to_ref_x(norm_x);
        if (ref_x < kSideDivX) {
            side_scroll_ = clampf(side_scroll_ + delta, 0.0f, side_max_scroll_);
        } else {
            content_scroll_ = clampf(content_scroll_ + delta, 0.0f, content_max_scroll_);
        }
        return true;
    }

    if (_stricmp(btn, "MOUSE1") != 0) return false;
    if (std::strncmp(id, "mcm.", 4) != 0) return false;
    const char* s = id + 4;

    if (std::strcmp(s, "close") == 0) {
        close();
        return true;
    }
    if (std::strcmp(s, "back") == 0) {
        selected_mod_ = -1;
        selected_page_ = 0;
        side_scroll_ = 0.0f;
        rebuild_page_layout();
        return true;
    }
    if (std::strcmp(s, "def") == 0) {
        reset_current_page_defaults();
        return true;
    }

    // Select a mod from sidebar
    if (s[0] == 'm' && std::isdigit(static_cast<unsigned char>(s[1]))) {
        const int idx = std::atoi(s + 1);
        if (idx >= 0 && idx < static_cast<int>(mods_.size())) {
            selected_mod_ = idx;
            selected_page_ = 0;
            side_scroll_ = 0.0f;
            rebuild_page_layout();
        }
        return true;
    }

    // Select a page from sidebar
    if (s[0] == 'p' && std::isdigit(static_cast<unsigned char>(s[1]))) {
        const int idx = std::atoi(s + 1);
        if (selected_mod_ >= 0 && selected_mod_ < static_cast<int>(mods_.size())) {
            const auto& mod = mods_[static_cast<size_t>(selected_mod_)];
            if (idx >= 0 && idx < static_cast<int>(mod.pages.size())) {
                selected_page_ = idx;
                rebuild_page_layout();
            }
        }
        return true;
    }

    if (selected_mod_ < 0 || selected_mod_ >= static_cast<int>(mods_.size())) return true;
    auto& mod = mods_[static_cast<size_t>(selected_mod_)];
    if (selected_page_ < 0 || selected_page_ >= static_cast<int>(mod.pages.size())) return true;
    auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;

    // Slider track click -> start smooth drag + immediate snap
    if (std::strncmp(s, "sl", 2) == 0 && std::isdigit(static_cast<unsigned char>(s[2]))) {
        const int ci = std::atoi(s + 2);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size()) && ctrls[static_cast<size_t>(ci)].kind == McmKind::Slider) {
            dragging_ctrl_ = ci;
            last_drag_val_ = -999999.0f;
            update_slider_from_norm_x(ci, norm_x, last_vp_, true);
        }
        return true;
    }

    // Slider '-' / '+' nudge buttons
    if ((std::strncmp(s, "sm", 2) == 0 || std::strncmp(s, "sp", 2) == 0) && std::isdigit(static_cast<unsigned char>(s[2]))) {
        const bool plus = (s[1] == 'p');
        const int ci = std::atoi(s + 2);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size()) && ctrls[static_cast<size_t>(ci)].kind == McmKind::Slider) {
            auto& c = ctrls[static_cast<size_t>(ci)];
            float cur = static_cast<float>(std::atof(c.value.c_str()));
            cur = clampf(cur + (plus ? c.step : -c.step), c.min_val, c.max_val);
            c.value = mcm_format_number(cur, c.decimals);
            apply_control(mod, c, false);
        }
        return true;
    }

    // Choice prev/next buttons
    if ((std::strncmp(s, "cp", 2) == 0 || std::strncmp(s, "cn", 2) == 0) && std::isdigit(static_cast<unsigned char>(s[2]))) {
        const bool next = (s[1] == 'n');
        const int ci = std::atoi(s + 2);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size()) && ctrls[static_cast<size_t>(ci)].kind == McmKind::Choice) {
            auto& c = ctrls[static_cast<size_t>(ci)];
            if (!c.choices.empty()) {
                int pos = 0;
                for (int k = 0; k < static_cast<int>(c.choices.size()); ++k) {
                    if (ieq(c.choices[static_cast<size_t>(k)], c.value)) { pos = k; break; }
                }
                const int n = static_cast<int>(c.choices.size());
                pos = (pos + (next ? 1 : n - 1)) % n;
                c.value = c.choices[static_cast<size_t>(pos)];
                apply_control(mod, c, false);
            }
        }
        return true;
    }

    // Hotkey pill click -> open press-any-key capture prompt
    if (std::strncmp(s, "hk", 2) == 0 && std::isdigit(static_cast<unsigned char>(s[2]))) {
        const int ci = std::atoi(s + 2);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size()) && ctrls[static_cast<size_t>(ci)].kind == McmKind::Hotkey) {
            capturing_ctrl_ = ci;
            capture_pulse_ = 0.0f;
        }
        return true;
    }

    // Action button
    if (std::strncmp(s, "ac", 2) == 0 && std::isdigit(static_cast<unsigned char>(s[2]))) {
        const int ci = std::atoi(s + 2);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size()) && ctrls[static_cast<size_t>(ci)].kind == McmKind::Action) {
            apply_control(mod, ctrls[static_cast<size_t>(ci)], true);
        }
        return true;
    }

    // Clicking anywhere on a Toggle or Choice row toggles / cycles it
    if (s[0] == 'r' && std::isdigit(static_cast<unsigned char>(s[1]))) {
        const int ci = std::atoi(s + 1);
        if (ci >= 0 && ci < static_cast<int>(ctrls.size())) {
            auto& c = ctrls[static_cast<size_t>(ci)];
            if (c.kind == McmKind::Toggle) {
                c.value = parse_bool_val(c.value) ? "0" : "1";
                apply_control(mod, c, false);
            } else if (c.kind == McmKind::Choice && c.choices.size() > 1) {
                int pos = 0;
                for (int k = 0; k < static_cast<int>(c.choices.size()); ++k) {
                    if (ieq(c.choices[static_cast<size_t>(k)], c.value)) { pos = k; break; }
                }
                pos = (pos + 1) % static_cast<int>(c.choices.size());
                c.value = c.choices[static_cast<size_t>(pos)];
                apply_control(mod, c, false);
            } else if (c.kind == McmKind::Hotkey) {
                capturing_ctrl_ = ci;
                capture_pulse_ = 0.0f;
            } else if (c.kind == McmKind::Action) {
                apply_control(mod, c, true);
            }
        }
        return true;
    }

    return true;
}

bool McmScreen::on_key(const char* key) {
    if (!open_ || !key || !*key) return false;
    if (capturing_ctrl_ >= 0) {
        if (_stricmp(key, "ESCAPE") == 0) {
            capturing_ctrl_ = -1;
            capture_pulse_ = 0.0f;
            set_status("Hotkey rebind cancelled", true);
            return true;
        }
        if (_stricmp(key, "MOUSE1") == 0 || _stricmp(key, "MWHEELUP") == 0 ||
            _stricmp(key, "MWHEELDOWN") == 0 || _stricmp(key, "KEY0") == 0) {
            return true;
        }
        if (selected_mod_ >= 0 && selected_mod_ < static_cast<int>(mods_.size())) {
            auto& mod = mods_[static_cast<size_t>(selected_mod_)];
            if (selected_page_ >= 0 && selected_page_ < static_cast<int>(mod.pages.size())) {
                auto& ctrls = mod.pages[static_cast<size_t>(selected_page_)].controls;
                if (capturing_ctrl_ < static_cast<int>(ctrls.size()) &&
                    ctrls[static_cast<size_t>(capturing_ctrl_)].kind == McmKind::Hotkey) {
                    auto& c = ctrls[static_cast<size_t>(capturing_ctrl_)];
                    std::string bound = to_upper(key);
                    c.value = bound;
                    capturing_ctrl_ = -1;
                    capture_pulse_ = 0.0f;
                    apply_control(mod, c, false);
                    set_status(lang::fill("%s bound to %s", {lang::tr(c.label), bound}), c.live || mod.live);
                    return true;
                }
            }
        }
        capturing_ctrl_ = -1;
        capture_pulse_ = 0.0f;
        return true;
    }
    if (_stricmp(key, "ESCAPE") == 0) {
        if (selected_mod_ >= 0) {
            selected_mod_ = -1;
            selected_page_ = 0;
            side_scroll_ = 0.0f;
            rebuild_page_layout();
        } else {
            close();
        }
        return true;
    }
    if (_stricmp(key, "BACKSPACE") == 0 && selected_mod_ >= 0) {
        selected_mod_ = -1;
        selected_page_ = 0;
        side_scroll_ = 0.0f;
        rebuild_page_layout();
        return true;
    }
    return true;
}

} // namespace giltui
