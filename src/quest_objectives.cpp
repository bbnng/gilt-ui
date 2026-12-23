#include "quest_objectives.h"
#include "lang.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace giltui {

namespace {

std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string make_override_key(const std::string& title, int stage_id) {
    return to_lower_ascii(trim_ws(title)) + "#" + std::to_string(stage_id);
}

} // namespace

void parse_quest_objectives_override(const char* text,
                                     std::unordered_map<std::string, std::string>& out_map) {
    if (!text) return;
    const char* p = text;
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        std::string line = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        p = nl ? (nl + 1) : (p + std::strlen(p));
        line = trim_ws(line);
        if (line.empty() || line[0] == '#' || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) continue;
        const size_t p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        const size_t p2 = line.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        const std::string qtitle = trim_ws(line.substr(0, p1));
        const int st_id = std::atoi(trim_ws(line.substr(p1 + 1, p2 - p1 - 1)).c_str());
        const std::string obj = trim_ws(line.substr(p2 + 1));
        if (!qtitle.empty() && st_id > 0 && !obj.empty()) {
            out_map[make_override_key(qtitle, st_id)] = obj;
        }
    }
}

std::string condense_quest_objective(const std::string& raw_desc) {
    if (raw_desc.empty()) return {};

    // 1. Collapse newlines/tabs and drop long quoted blocks (e.g. poems/riddles > 28 chars).
    std::string clean;
    clean.reserve(raw_desc.size());
    for (size_t i = 0; i < raw_desc.size(); ++i) {
        const char c = raw_desc[i];
        if (c == '"') {
            const size_t end_q = raw_desc.find('"', i + 1);
            if (end_q != std::string::npos && (end_q - i) > 28) {
                i = end_q;
                continue;
            }
        }
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!clean.empty() && clean.back() != ' ') clean.push_back(' ');
        } else {
            clean.push_back(c);
        }
    }
    clean = trim_ws(clean);
    if (clean.empty()) return {};

    // 2. Split into sentences.
    std::vector<std::string> sentences;
    size_t start = 0;
    for (size_t i = 0; i < clean.size(); ++i) {
        const char c = clean[i];
        const bool end_punct = (c == '.' || c == '!' || c == '?');
        const bool next_sep = (i + 1 >= clean.size() || std::isspace(static_cast<unsigned char>(clean[i + 1])));
        // Don't split on honorifics like "Mr." / "Dr." / "M." / "St." / "Prof."
        if (end_punct && next_sep) {
            std::string seg = trim_ws(clean.substr(start, i - start + 1));
            std::string low = to_lower_ascii(seg);
            bool abbrev = false;
            for (const char* ab : {"mr.", "mrs.", "ms.", "dr.", "prof.", "st.", "m."}) {
                const size_t al = std::strlen(ab);
                if (low.size() >= al && low.compare(low.size() - al, al, ab) == 0 &&
                    (low.size() == al || std::isspace(static_cast<unsigned char>(low[low.size() - al - 1])))) {
                    abbrev = true;
                    break;
                }
            }
            if (!abbrev) {
                if (!seg.empty()) sentences.push_back(std::move(seg));
                start = i + 1;
            }
        }
    }
    if (start < clean.size()) {
        std::string tail = trim_ws(clean.substr(start));
        if (!tail.empty()) sentences.push_back(std::move(tail));
    }
    if (sentences.empty()) sentences.push_back(clean);

    // 3. Score sentences to find the most actionable directive (preferring later actionable sentences).
    static const char* const kActionCues[] = {
        "you need to ", "you must ", "you should ", "you are to ", "you'll need to ",
        "you have to ", "wants you to ", "asked you to ", "told you to ", "suggested you ",
        "has asked you to ", "has sent you to ", "sent you to ", "bidden you to ",
        "report back to ", "return to ", "go back to ", "go to ", "head to ",
        "speak with ", "talk to ", "meet with ", "find ", "locate ", "retrieve ",
        "deliver ", "bring ", "kill ", "destroy ", "eliminate ", "rescue ",
        "investigate ", "search ", "enter ", "infiltrate ", "activate ", "time to "
    };

    int best_idx = 0;
    int best_score = -1;
    for (int i = 0; i < static_cast<int>(sentences.size()); ++i) {
        const std::string low = to_lower_ascii(sentences[static_cast<size_t>(i)]);
        int score = 0;
        for (const char* cue : kActionCues) {
            if (low.find(cue) != std::string::npos) score += 10;
        }
        // Mild preference for concise sentences and the concluding directive sentence
        if (low.size() <= 90) score += 2;
        if (i == static_cast<int>(sentences.size()) - 1 && score > 0) score += 3;
        if (score > best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    std::string chosen = sentences[static_cast<size_t>(best_idx)];

    // 4. Convert narrative framing ("X wants you to Y" / "You need to Y") into imperative ("Y").
    static const char* const kLeadStrips[] = {
        "has asked you to ", "wants you to ", "asked you to ", "told you to ",
        "has sent you to ", "sent you to ", "has bidden you to ", "bidden you to ",
        "has given you the task of ", "has suggested you ", "suggested you ",
        "perhaps you should ", "perhaps you need to ", "you should probably ",
        "you'd best ", "you'll need to ", "you still need to ", "you need to ",
        "you must ", "you should ", "you are to ", "you have to ",
        "now you must ", "now you need to ", "time to ", "better "
    };
    const std::string low_ch = to_lower_ascii(chosen);
    for (const char* lead : kLeadStrips) {
        const size_t pos = low_ch.find(lead);
        if (pos != std::string::npos && pos < 64) {
            std::string rest = trim_ws(chosen.substr(pos + std::strlen(lead)));
            if (rest.size() >= 8) {
                chosen = std::move(rest);
                break;
            }
        }
    }

    // 5. Trim trailing period/colon and secondary subordinate clauses if still long.
    while (!chosen.empty() && (chosen.back() == '.' || chosen.back() == ':' || chosen.back() == ' ')) {
        chosen.pop_back();
    }
    // Letters beyond ASCII take two or three bytes each.
    const bool ascii = std::none_of(chosen.begin(), chosen.end(), [](char c) { return (c & 0x80) != 0; });
    const size_t kMaxLen = ascii ? 74 : 130;
    if (chosen.size() > kMaxLen) {
        const std::string lc = to_lower_ascii(chosen);
        for (const char* cut : {", which ", ", who ", ", where ", ", as ", ", because ", " - ", "; "}) {
            const size_t pos = lc.find(cut);
            if (pos != std::string::npos && pos >= 20 && pos <= kMaxLen) {
                chosen.resize(pos);
                break;
            }
        }
    }
    if (chosen.size() > kMaxLen) {
        size_t sp = chosen.rfind(' ', kMaxLen - 3);
        if (sp == std::string::npos || sp < 24) sp = kMaxLen - 3;
        chosen = lang::cut(chosen, sp);
        while (!chosen.empty() && (chosen.back() == ',' || chosen.back() == ';' || chosen.back() == ' ')) {
            chosen.pop_back();
        }
        chosen += "...";
    }
    if (!chosen.empty()) {
        chosen[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(chosen[0])));
    }
    return chosen;
}

std::string resolve_short_quest_objective(
    const std::string& quest_title,
    int stage_id,
    const std::string& fallback_desc,
    const std::unordered_map<std::string, std::string>* overrides) {
    if (overrides && !overrides->empty() && !quest_title.empty() && stage_id > 0) {
        const auto it = overrides->find(make_override_key(quest_title, stage_id));
        if (it != overrides->end() && !it->second.empty()) {
            return it->second;
        }
    }
    if (stage_id > 0) {
        if (const std::string* own = lang::objective(trim_ws(quest_title), stage_id)) return *own;
    }
    return condense_quest_objective(fallback_desc);
}

} // namespace giltui
