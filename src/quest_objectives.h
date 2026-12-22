#ifndef GILTUI_QUEST_OBJECTIVES_H
#define GILTUI_QUEST_OBJECTIVES_H

#include <string>
#include <unordered_map>

namespace giltui {

// Curated Skyrim-style short imperative objectives for all 281 active VTMB + Unofficial Patch
// quest stages, with an optional vdata/giltui/quest_objectives.txt override table and a smart
// runtime sentence condenser for custom/modded quests.

// Looks up the built-in curated short objective for (quest_title, stage_id).
// Returns nullptr if not in the built-in table.
const char* lookup_builtin_quest_objective(const std::string& quest_title, int stage_id);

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
//   2. Built-in curated table covering all 75 VTMB + Unofficial Patch quests
//   3. Smart runtime condenser on `fallback_desc`
std::string resolve_short_quest_objective(
    const std::string& quest_title,
    int stage_id,
    const std::string& fallback_desc,
    const std::unordered_map<std::string, std::string>* overrides = nullptr);

} // namespace giltui

#endif
