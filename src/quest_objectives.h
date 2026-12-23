#ifndef GILTUI_QUEST_OBJECTIVES_H
#define GILTUI_QUEST_OBJECTIVES_H

#include <string>
#include <unordered_map>

namespace giltui {

// Short one-line objectives for the quest banner: GiltUI's own for the quests of the game and the
// Unofficial Patch (in the language files), an optional vdata/giltui/quest_objectives.txt for the quests
// of other mods, and a runtime sentence condenser for the rest.

// Parses optional override lines of the form:
//   QuestTitle | StageId | Short Objective Text
// Lines starting with '#' or '//' are ignored.
void parse_quest_objectives_override(const char* text,
                                     std::unordered_map<std::string, std::string>& out_map);

// Smart fallback condenser for unknown/modded quests: turns a multi-sentence VTMB journal
// paragraph into a crisp single-line imperative objective (<= 74 chars).
std::string condense_quest_objective(const std::string& raw_desc);

// Full resolution order:
//   1. User/mod override map (`vdata/giltui/quest_objectives.txt`)
//   2. The "Objectives" of the language files (vdata/giltui/languages; see lang.h)
//   3. Smart runtime condenser on `fallback_desc`
std::string resolve_short_quest_objective(
    const std::string& quest_title,
    int stage_id,
    const std::string& fallback_desc,
    const std::unordered_map<std::string, std::string>* overrides = nullptr);

} // namespace giltui

#endif
