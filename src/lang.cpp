#include "lang.h"
#include "blse_api.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace giltui {
namespace lang {
namespace {

using Table = std::unordered_map<std::string, std::string>;

struct Texts {
    Table interface_, objectives, items;
};

struct State {
    std::string code = "english";
    std::string source;      // what was loaded, to notice changes
    bool game_english = true;
    unsigned game_page = 1252;
    uint32_t generation = 1;
    Texts english, other;
    Table looked_up;         // text drawn -> text shown
    size_t looked_up_bytes = 0;
    bool ready = false;
    bool (*chinese_loader)() = nullptr;
    int chinese_font = -1;   // -1 not asked for yet
    Table clans;             // in the game's language, small letters -> "Brujah"
    Table stats;             // internal name -> the game's
    std::vector<std::pair<std::string, int>> notices; // small letters, kind
} st;

bool is_ascii(const char* s) {
    for (; *s; ++s) if (static_cast<unsigned char>(*s) >= 0x80) return false;
    return true;
}

std::string ascii_lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

// The next character of a UTF-8 text; 0xFFFFFFFF if the bytes are not UTF-8 (n is 1 then).
uint32_t next_char(const char* s, size_t left, size_t& n) {
    const auto b = [&](size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char c = b(0);
    n = 1;
    if (c < 0x80) return c;
    const size_t want = c >= 0xF0 && c < 0xF5 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
    if (!want || c >= 0xF5 || left < want) return 0xFFFFFFFFu;
    uint32_t cp = c & (0xFFu >> (want + 1));
    for (size_t i = 1; i < want; ++i) {
        if ((b(i) & 0xC0) != 0x80) return 0xFFFFFFFFu;
        cp = (cp << 6) | (b(i) & 0x3Fu);
    }
    n = want;
    return cp;
}

// Length of the part that is UTF-8 throughout. A character cut off at the end is not counted, and `cut_off`
// says so: a text that ends there was UTF-8 in too small a buffer.
size_t utf8_part(const std::string& s, bool& cut_off) {
    cut_off = false;
    size_t i = 0;
    while (i < s.size()) {
        size_t n = 1;
        if (next_char(s.data() + i, s.size() - i, n) == 0xFFFFFFFFu) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            const size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
            bool tail = i > 0 && want && s.size() - i < want;
            for (size_t k = i + 1; tail && k < s.size(); ++k) tail = (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80;
            cut_off = tail;
            return i;
        }
        i += n;
    }
    return i;
}

std::string from_page(const std::string& bytes, unsigned page) {
    const int n = MultiByteToWideChar(page, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0) return bytes;
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(page, 0, bytes.data(), static_cast<int>(bytes.size()), &w[0], n);
    const int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(std::max(0, m)), '\0');
    if (m > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), n, &out[0], m, nullptr, nullptr);
    return out;
}

std::string map_case(const std::string& s, DWORD how, const wchar_t* locale) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return s;
    std::wstring w(static_cast<size_t>(n), L'\0'), out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    if (LCMapStringEx(locale, how, w.data(), n, &out[0], n, nullptr, nullptr, 0) != n) return s;
    const int m = WideCharToMultiByte(CP_UTF8, 0, out.data(), n, nullptr, 0, nullptr, nullptr);
    std::string r(static_cast<size_t>(std::max(0, m)), '\0');
    if (m > 0) WideCharToMultiByte(CP_UTF8, 0, out.data(), n, &r[0], m, nullptr, nullptr);
    return r;
}

bool all_capitals(const std::string& s) {
    bool any = false;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '%') { ++i; continue; } // the mark of a number or a name
        if (c >= 'a' && c <= 'z') return false;
        any = any || (c >= 'A' && c <= 'Z');
    }
    return any;
}

// Letters in a row may stand further apart in one place than in another ("RAISE TO 3:  12 XP").
std::string one_space(std::string s) {
    s.erase(std::unique(s.begin(), s.end(), [](char a, char b) { return a == ' ' && b == ' '; }), s.end());
    return s;
}

int count_of(const std::string& s, const char* what) {
    int n = 0;
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += std::strlen(what)) ++n;
    return n;
}

// Quoted texts and words outside of quotes, with // comments: the game's own file format.
void parse(const std::string& raw, Texts& out) {
    const std::string text = raw.compare(0, 3, "\xEF\xBB\xBF") == 0 ? raw.substr(3) : raw;
    std::string section, key;
    bool have_key = false, inside = false;
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (c == '\n') { have_key = false; ++i; continue; } // a pair stands on one line
        if (c == '{') { inside = true; have_key = false; ++i; continue; }
        if (c == '}') { inside = false; section.clear(); ++i; continue; }
        if (c != '"') {
            if (!inside && std::isalpha(static_cast<unsigned char>(c))) {
                section.clear();
                while (i < text.size() && std::isalpha(static_cast<unsigned char>(text[i]))) section += text[i++];
                section = ascii_lower(section);
                continue;
            }
            ++i;
            continue;
        }
        std::string s;
        for (++i; i < text.size() && text[i] != '"' && text[i] != '\n'; ++i) {
            if (text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\' || text[i + 1] == 'n')) {
                ++i;
                s += text[i] == 'n' ? '\n' : text[i];
            } else if (text[i] != '\r') {
                s += text[i];
            }
        }
        if (i < text.size() && text[i] == '"') ++i;
        if (!inside) { section = ascii_lower(s); continue; }
        if (!have_key) { key = s; have_key = true; continue; }
        have_key = false;
        if (key.empty() || s.empty()) continue;
        if (section == "interface") {
            // As many numbers and names as the English text, or it can't be filled in.
            if (count_of(key, "%d") == count_of(s, "%d") && count_of(key, "%s") == count_of(s, "%s")) out.interface_[ascii_lower(one_space(key))] = key + '\0' + s;
        } else if (section == "objectives") {
            const size_t bar = key.find('|');
            if (bar == std::string::npos) continue;
            std::string quest = key.substr(0, bar);
            while (!quest.empty() && quest.back() == ' ') quest.pop_back();
            out.objectives[ascii_lower(quest) + "|" + std::to_string(std::atoi(key.c_str() + bar + 1))] = s;
        } else if (section == "items") {
            out.items[ascii_lower(key)] = s;
        }
    }
}

// An entry is "English\0translation": the English tells whether its capitals mean something ("SWAT").
bool find_in(const Table& t, const std::string& low, bool caps, std::string& out) {
    const auto it = t.find(low);
    if (it == t.end()) return false;
    const size_t z = it->second.find('\0');
    out = it->second.substr(z + 1);
    if (caps && !all_capitals(it->second.substr(0, z))) out = upper(out);
    return true;
}

bool find_text(const std::string& s, std::string& out) {
    const std::string low = ascii_lower(one_space(s));
    const bool caps = all_capitals(s);
    return find_in(st.other.interface_, low, caps, out) || find_in(st.english.interface_, low, caps, out);
}

// One phrase: as it is, else with its numbers taken out.
bool find_phrase(const std::string& s, std::string& out) {
    if (find_text(s, out)) return true;
    std::string shape;
    std::vector<std::string> numbers;
    for (size_t i = 0; i < s.size();) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) { shape += s[i++]; continue; }
        std::string n;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) n += s[i++];
        numbers.push_back(n);
        shape += "%d";
    }
    if (numbers.empty() || !find_text(shape, out)) return false;
    size_t at = 0;
    for (const std::string& n : numbers) {
        // In capitals the mark is one too.
        size_t p = out.find("%d", at);
        const size_t q = out.find("%D", at);
        p = std::min(p, q);
        if (p == std::string::npos) return false;
        out.replace(p, 2, n);
        at = p + n.size();
    }
    return true;
}

std::string look_up(const std::string& s) {
    if (st.other.interface_.empty() && st.english.interface_.empty()) return s;
    std::string out;
    if (find_phrase(s, out)) return out;
    static const char kDot[] = "\xC2\xB7"; // "Brujah · Camarilla": piece by piece
    if (s.find(kDot) == std::string::npos) return s;
    out.clear();
    size_t from = 0;
    while (from <= s.size()) {
        size_t to = s.find(kDot, from);
        if (to == std::string::npos) to = s.size();
        size_t a = from, b = to;
        while (a < b && s[a] == ' ') ++a;
        while (b > a && s[b - 1] == ' ') --b;
        const std::string piece = s.substr(a, b - a);
        std::string shown;
        out.append(s, from, a - from);
        out += !piece.empty() && find_phrase(piece, shown) ? shown : piece;
        out.append(s, b, to - b);
        if (to == s.size()) break;
        out += kDot;
        from = to + 2;
    }
    return out;
}

void take(const std::string& code_name, const std::string& english, const std::string& other, bool game_english) {
    st.code = code_name;
    st.game_english = game_english;
    st.english = Texts();
    st.other = Texts();
    parse(english, st.english);
    if (code_name != "english") parse(other, st.other);
    // English that says what the code says anyway: nothing to look up, and no time spent on it.
    for (auto it = st.english.interface_.begin(); it != st.english.interface_.end();) {
        const size_t z = it->second.find('\0');
        if (it->second.compare(0, z, it->second, z + 1, std::string::npos) == 0) it = st.english.interface_.erase(it);
        else ++it;
    }
    st.looked_up.clear();
    st.looked_up_bytes = 0;
    ++st.generation;
}

bool read(const BLSE_HostAPI* host, const char* path, std::string& out) {
    out.clear();
    if (!host || !BLSE_HOST_HAS(host, read_file) || !host->read_file) return false;
    std::vector<char> buf(512 * 1024);
    size_t size = 0;
    if (!host->read_file(host->context, path, buf.data(), buf.size(), &size)) return false;
    if (size > buf.size() && size <= 4u * 1024 * 1024) { // as much as BLSE reads
        buf.resize(size);
        if (!host->read_file(host->context, path, buf.data(), buf.size(), &size)) return false;
    }
    if (size > buf.size() && host->log) host->log((std::string("GiltUI: ") + path + " is too large, its end is missing").c_str());
    out.assign(buf.data(), std::min(size, buf.size()));
    return true;
}

unsigned page_of(const std::string& language) {
    if (language == "russian" || language == "ukrainian") return 1251;
    if (language == "turkish") return 1254;
    if (language == "chinese") return 936;
    if (language == "polish" || language == "czech" || language == "hungarian") return 1250;
    return 1252;
}


} // namespace

std::string detect(const std::string& text) {
    // The share of bytes above ASCII gives away the languages with their own letters.
    size_t high = 0, letters = 0, small_cyrillic = 0, cyrillic = 0, han = 0;
    bool cut_off = false;
    const bool utf8 = utf8_part(text, cut_off) >= text.size();
    for (size_t i = 0; i < text.size();) {
        size_t n = 1;
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c >= 0x80) {
            ++high;
            if (utf8) {
                const uint32_t cp = next_char(text.data() + i, text.size() - i, n);
                if (cp >= 0x400 && cp < 0x530) ++cyrillic;
                if (cp >= 0x4E00 && cp < 0xA000) ++han;
            } else if (c >= 0xE0) {
                ++small_cyrillic;
            }
        } else if (std::isalpha(c)) {
            ++letters;
        }
        i += n;
    }
    // Keys and comments of the game's files are English in every translation, so a third is a lot.
    if (high * 4 > letters) {
        if (utf8) return han > cyrillic ? "chinese" : cyrillic ? "russian" : "english";
        return small_cyrillic * 10 > high * 7 ? "russian" : "chinese"; // small letters: 0xE0 and up in code page 1251
    }
    const std::string low = ascii_lower(text);
    struct Sign { const char* name; const char* words[5]; };
    static const Sign kSigns[] = {
        {"english", {" the ", " you ", " and ", " your ", " of "}},
        {"german", {" der ", " und ", " nicht ", " die ", " ist "}},
        {"turkish", {" bir ", " ve ", " bu ", " i\xE7in ", " i\xC3\xA7in "}},
        {"french", {" les ", " vous ", " une ", " est ", " des "}},
        {"spanish", {" los ", " que ", " una ", " para ", " del "}},
        {"italian", {" il ", " che ", " di ", " per ", " non "}},
        {"polish", {" nie ", " na ", " si\xEA ", " si\xC4\x99 ", " jest "}},
        {"portuguese", {" os ", " voc\xEA ", " uma ", " n\xE3o ", " com "}},
    };
    const char* best = "english";
    int most = 0;
    for (const Sign& s : kSigns) {
        int n = 0;
        for (const char* w : s.words) n += count_of(low, w);
        if (n > most) { most = n; best = s.name; }
    }
    return best;
}

// The "Name0", "Name1", ... of one list in the game's strings.txt.
static std::vector<std::string> name_list(const std::string& text, const char* list) {
    std::vector<std::string> out;
    size_t at = 0;
    for (;; ++at) { // the word itself, not a comment about it
        at = text.find(list, at);
        if (at == std::string::npos) return out;
        size_t brace = text.find_first_not_of("\" \t\r\n", at + std::strlen(list));
        while (brace != std::string::npos && text.compare(brace, 2, "//") == 0) {
            brace = text.find('\n', brace);
            if (brace != std::string::npos) brace = text.find_first_not_of(" \t\r\n", brace);
        }
        if (brace != std::string::npos && text[brace] == '{') { at = brace; break; }
    }
    const size_t end = std::min(text.find('}', at), text.size());
    while (at < end) {
        const size_t eol = std::min(text.find('\n', at), end);
        size_t q[4];
        size_t from = at;
        bool whole = true;
        for (size_t& p : q) {
            p = text.find('"', from);
            if (p >= eol) { whole = false; break; }
            from = p + 1;
        }
        const size_t comment = text.find("//", at);
        if (whole && !(comment < q[0]) && ascii_lower(text.substr(q[0] + 1, 4)) == "name") {
            const size_t i = static_cast<size_t>(std::max(0, std::atoi(text.c_str() + q[0] + 5)));
            if (i < 512) {
                if (out.size() <= i) out.resize(i + 1);
                out[i] = text.substr(q[2] + 1, q[3] - q[2] - 1);
            }
        }
        at = eol + 1;
    }
    return out;
}

static std::string bare(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && static_cast<unsigned char>(s[a]) <= ' ') ++a;
    while (b > a && static_cast<unsigned char>(s[b - 1]) <= ' ') --b;
    return s.substr(a, b - a);
}

void read_game_names(const std::string& strings_raw, const std::string& stats_raw) {
    st.clans.clear();
    st.stats.clear();
    st.notices.clear();
    const std::string strings = from_game(strings_raw), stats = from_game(stats_raw);
    static const char* const kClans[] = {"", "Brujah", "Gangrel", "Malkavian", "Nosferatu", "Toreador", "Tremere", "Ventrue"};
    const auto clans = name_list(strings, "ClanStrs");
    for (size_t i = 1; i < clans.size() && i < 8; ++i)
        if (!bare(clans[i]).empty()) st.clans[search_key(bare(clans[i]))] = kClans[i];
    // Places in the list: 27, 28 effects; 63, 64 Obfuscate's timer. "123" stands for texts the game does not use.
    const auto lines = name_list(strings, "Infobar_Strings");
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string s = search_key(bare(lines[i]));
        if (s.size() >= 6 && !(i >= 30 && i <= 41)) st.notices.push_back({s, i == 27 || i == 28 || i == 63 || i == 64 ? 1 : 2});
    }
    std::string name;
    for (size_t at = 0; at < stats.size();) {
        const size_t eol = std::min(stats.find('\n', at), stats.size());
        std::string field[2];
        size_t from = at;
        for (std::string& f : field) {
            const size_t a = stats.find('"', from);
            const size_t b = a < eol ? stats.find('"', a + 1) : std::string::npos;
            if (b >= eol) break;
            f = stats.substr(a + 1, b - a - 1);
            from = b + 1;
        }
        const std::string key = ascii_lower(field[0]);
        if (key == "name") name = bare(field[1]);
        else if (key == "internalname" && !name.empty()) { st.stats.emplace(ascii_lower(field[1]), name); name.clear(); }
        at = eol + 1;
    }
}

std::string english_clan(const std::string& name) {
    const std::string s = bare(name);
    if (st.clans.empty()) return s;
    const auto it = st.clans.find(search_key(s));
    return it != st.clans.end() ? it->second : s;
}

std::string game_stat(const std::string& internal_name) {
    const auto it = st.stats.find(ascii_lower(internal_name));
    return it != st.stats.end() ? it->second : std::string();
}

int notice_kind(const std::string& line) {
    if (st.notices.empty()) return 0;
    const std::string s = search_key(line);
    for (const auto& n : st.notices) if (s.compare(0, n.first.size(), n.first) == 0) return n.second;
    return 0;
}

void set_chinese_font_loader(bool (*loader)()) {
    st.chinese_loader = loader;
    st.chinese_font = -1;
}

bool ready() { return st.ready; }

bool load(const BLSE_HostAPI* host, const std::string& wanted) {
    static std::string game; // the game's own language does not change while it runs
    if (game.empty()) {
        std::string a, b;
        read(host, "vdata/system/quests_santamonica.txt", a);
        read(host, "vdata/system/stats.txt", b);
        if (a.empty() && b.empty()) return false;
        // Only what stands in quotes, and without comments (English in every translation).
        std::string quoted;
        a += "\n" + b;
        for (size_t i = 0; i < a.size();) {
            size_t end = a.find('\n', i);
            if (end == std::string::npos) end = a.size();
            const size_t q3 = a.find('"', i);
            if (q3 < end) {
                const size_t key_end = a.find('"', q3 + 1);
                const size_t from = key_end < end ? a.find('"', key_end + 1) : std::string::npos;
                const size_t to = from < end ? a.find('"', from + 1) : std::string::npos;
                if (to < end) quoted.append(a, from + 1, to - from - 1).append(" ");
            }
            i = end + 1;
        }
        game = detect(quoted);
        st.game_page = page_of(game);
        if (game != "english") {
            std::string strings;
            read(host, "vdata/system/strings.txt", strings);
            read_game_names(strings, b);
        }
        st.ready = true;
    }
    std::string name = ascii_lower(wanted);
    if (!valid_name(name) || name == "auto") {
        name = game;
        char set[40] = {};
        if (BLSE_HOST_HAS(host, ini_get) && host->ini_get &&
            host->ini_get(host->context, "blse", "Translations", "language", set, sizeof(set), nullptr)) {
            const std::string blse = ascii_lower(set);
            if (valid_name(blse) && blse != "auto") name = blse;
        }
    }
    std::string english, other;
    read(host, "vdata/giltui/languages/english.txt", english);
    if (name != "english" && !read(host, ("vdata/giltui/languages/" + name + ".txt").c_str(), other)) name = "english";
    std::string source = name + '\n' + english + '\n' + other;
    if (source == st.source) return false;
    st.source = std::move(source);
    take(name, english, other, game == "english");
    if (host->log) {
        const std::string line = "GiltUI: language " + name + " (" + std::to_string(st.other.interface_.size()) + " texts, " +
                                 std::to_string(st.other.objectives.size()) + " objectives, " + std::to_string(st.other.items.size()) +
                                 " item descriptions); the game's own texts are " + game;
        host->log(line.c_str());
    }
    return true;
}

bool valid_name(const std::string& s) {
    if (s.empty() || s.size() > 32) return false;
    for (const char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') return false;
    return true;
}

std::string name_in(const std::string& file) {
    // Language { "name" "Deutsch" }, near the top.
    const std::string head = file.substr(0, 4096);
    size_t at = head.find("\"name\"");
    while (at != std::string::npos) { // not one in a comment
        const size_t line = head.rfind('\n', at) + 1; // npos + 1 is 0
        const size_t comment = head.find("//", line);
        if (comment == std::string::npos || comment > at) break;
        at = head.find("\"name\"", at + 6);
    }
    if (at == std::string::npos) return "";
    at = head.find('"', at + 6);
    const size_t end = at == std::string::npos ? at : head.find_first_of("\"\r\n", at + 1);
    return end == std::string::npos || head[end] != '"' ? "" : head.substr(at + 1, end - at - 1);
}

void load_texts(const std::string& code_name, const std::string& english, const std::string& other, bool game_english) {
    st.source.clear();
    take(code_name, english, other, game_english);
}

const std::string& code() { return st.code; }
uint32_t generation() { return st.generation; }
bool game_is_english() { return st.game_english; }

const char* tr(const char* text) {
    if (!text || !text[0]) return text;
    const bool nothing_to_look_up = st.other.interface_.empty() && st.english.interface_.empty();
    if (nothing_to_look_up && is_ascii(text)) return text;
    const std::string s(text);
    const auto it = st.looked_up.find(s);
    if (it != st.looked_up.end()) return it->second.c_str();
    std::string shown = look_up(from_game(s));
    st.looked_up_bytes += s.size() + shown.size();
    return st.looked_up.emplace(s, std::move(shown)).first->second.c_str();
}

std::string tr(const std::string& text) { return tr(text.c_str()); }

void trim_cache() {
    if (st.looked_up.size() < 6000 && st.looked_up_bytes < 1024 * 1024) return;
    st.looked_up.clear();
    st.looked_up_bytes = 0;
}

std::string fill(const char* text, std::initializer_list<std::string> parts) {
    std::string out;
    const std::string pattern = tr(text);
    auto part = parts.begin();
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '%' && i + 1 < pattern.size() && (pattern[i + 1] == 's' || pattern[i + 1] == 'S') && part != parts.end()) {
            out += from_game(*part++);
            ++i;
        } else {
            out += pattern[i];
        }
    }
    return out;
}

std::string upper(const std::string& s) {
    if (st.code != "turkish" && is_ascii(s.c_str())) {
        std::string out = s;
        for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        return out;
    }
    std::string in = from_game(s);
    for (size_t at = 0; (at = in.find("\xC3\x9F", at)) != std::string::npos; at += 2) in.replace(at, 2, "SS");
    // Turkish: i becomes a capital with its dot.
    return st.code == "turkish" ? map_case(in, LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, L"tr-TR") : map_case(in, LCMAP_UPPERCASE, L"");
}

std::string lower(const std::string& s) {
    // Turkish: I becomes the i without a dot, and the I with a dot becomes i.
    if (st.code == "turkish") return map_case(from_game(s), LCMAP_LOWERCASE | LCMAP_LINGUISTIC_CASING, L"tr-TR");
    return is_ascii(s.c_str()) ? ascii_lower(s) : map_case(from_game(s), LCMAP_LOWERCASE, L"");
}

std::string search_key(const std::string& s) {
    if (is_ascii(s.c_str())) return ascii_lower(s);
    std::string out = from_game(s);
    // All four Turkish i's are the same letter here: item names can be English while the player types Turkish.
    for (const char* i : {"\xC4\xB0", "\xC4\xB1"})
        for (size_t at = 0; (at = out.find(i, at)) != std::string::npos; ++at) out.replace(at, 2, "i");
    return map_case(out, LCMAP_LOWERCASE, L"");
}

std::string tracked(const std::string& text) {
    const std::string s = upper(tr(from_game(text)));
    if (has_chinese(s.c_str())) return s;
    std::string out;
    out.reserve(s.size() * 2);
    for (size_t i = 0; i < s.size();) {
        size_t n = 1;
        next_char(s.data() + i, s.size() - i, n);
        out.append(s, i, n);
        const bool space = s[i] == ' ';
        i += n;
        if (i < s.size() && !space) out += ' ';
    }
    return out;
}

std::string from_game(const std::string& bytes) {
    if (is_ascii(bytes.c_str())) return bytes;
    bool cut_off = false;
    const size_t good = utf8_part(bytes, cut_off);
    if (good >= bytes.size()) return bytes;
    return cut_off ? bytes.substr(0, good) : from_page(bytes, st.game_page);
}

std::string cut(const std::string& s, size_t bytes) {
    if (s.size() <= bytes) return s;
    while (bytes > 0 && (static_cast<unsigned char>(s[bytes]) & 0xC0) == 0x80) --bytes;
    return s.substr(0, bytes);
}

const std::string* objective(const std::string& quest, int stage) {
    const std::string key = ascii_lower(quest) + "|" + std::to_string(stage);
    auto it = st.other.objectives.find(key);
    if (it != st.other.objectives.end()) return &it->second;
    if (!st.game_english) return nullptr;
    it = st.english.objectives.find(key);
    return it != st.english.objectives.end() ? &it->second : nullptr;
}

const std::string* item(const std::string& classname) {
    const std::string key = ascii_lower(classname);
    auto it = st.other.items.find(key);
    if (it != st.other.items.end()) return &it->second;
    if (!st.game_english) return nullptr;
    it = st.english.items.find(key);
    return it != st.english.items.end() ? &it->second : nullptr;
}

bool has_chinese(const char* s) {
    // Han characters and full-width punctuation: U+3000..U+9FFF and U+FF00..U+FFEF, lead bytes 0xE3..0xE9, 0xEF.
    for (; *s; ++s) {
        const unsigned char c = static_cast<unsigned char>(*s);
        if ((c >= 0xE3 && c <= 0xE9) || (c == 0xEF && static_cast<unsigned char>(s[1]) >= 0xBC)) return true;
    }
    return false;
}

const char* face_for(const char* text, const char* face) {
    if (!text || !face || is_ascii(text)) return face;
    if (has_chinese(text)) {
        if (st.chinese_font < 0) st.chinese_font = !st.chinese_loader || st.chinese_loader() ? 1 : 0;
        return st.chinese_font ? "GiltUI Han" : "Microsoft YaHei";
    }
    bool cyrillic = false, beyond_latin1 = false;
    for (const char* p = text; *p; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        cyrillic = cyrillic || (c >= 0xD0 && c <= 0xD2);
        beyond_latin1 = beyond_latin1 || (c >= 0xC4 && c <= 0xC8);
    }
    if (cyrillic && std::strcmp(face, "Cinzel") == 0) return "GiltUI Titles";
    // The faces of special replies have no Cyrillic, and Dominate's no letters beyond Western Europe.
    if (cyrillic || beyond_latin1) {
        for (const char* f : {"GiltUI Seduction", "GiltUI Intimidation", "GiltUI Presence", "GiltUI Dominate", "GiltUI Madness"})
            if (std::strcmp(face, f) == 0 && (cyrillic || std::strcmp(f, "GiltUI Dominate") == 0)) return "GiltUI Text";
    }
    return face;
}

} // namespace lang
} // namespace giltui
