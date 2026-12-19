#pragma once
// The puzzle's number tables that are in the game's code rather than its
// assets: the PC's affection goals, trait multipliers,
// power-token chances and the tutorial's starting board (a column a table,
// each column's token ids from the bottom up). Nectar's source keeps none of
// their values, only each table's fingerprint (FNV-1a of its values as
// 4-byte little-endian numbers, the way the assembly stores them). The
// converter finds them in the player's
// HuniePop_Data/Managed/Assembly-CSharp.dll and writes content/tables.txt;
// the game reads that file at start (core/game_text.h).
// Shared by the converter and the runtime.

#include <cstddef>
#include <cstdint>

#include "nectar/formats/game_text.h"

namespace nectar::formats {

enum class GameTable : std::uint8_t {
    DateAffectionGoals, AlphaAffectionGoals,
    TraitLevelMultipliers, PassionLevelMultipliers, MaxPassionLevels, SensitivityMultipliers,
    PowerTokenMultipliers, PowerChanceThree, PowerChanceFour, PowerChanceFive,
    TutorialColumn1, TutorialColumn2, TutorialColumn3, TutorialColumn4,
    TutorialColumn5, TutorialColumn6, TutorialColumn7, TutorialColumn8,
    Count
};

struct GameTableEntry {
    const char* name;     // the key in tables.txt
    bool is_float;        // floats, or whole numbers
    std::uint8_t count;   // how many values
    std::uint32_t hash;   // FNV-1a of the values as 4-byte little-endian numbers
};

// In GameTable's order.
inline constexpr GameTableEntry kGameTables[] = {
    {"DateAffectionGoals", false, 48, 0x1F9E910Cu},
    {"AlphaAffectionGoals", false, 100, 0xEE9506D1u},
    {"TraitLevelMultipliers", true, 7, 0x32BD3B58u},
    {"PassionLevelMultipliers", true, 7, 0x32BD3B58u},
    {"MaxPassionLevels", false, 7, 0xAB390007u},
    {"SensitivityMultipliers", true, 7, 0xF83E11B4u},
    {"PowerTokenMultipliers", true, 7, 0xAC926C85u},
    {"PowerChanceThree", true, 7, 0x3F2D79BEu},
    {"PowerChanceFour", true, 7, 0xB3B6F717u},
    {"PowerChanceFive", true, 7, 0x7A986F1Au},
    {"TutorialColumn1", false, 16, 0xF808FF3Bu},
    {"TutorialColumn2", false, 7, 0xF82DE491u},
    {"TutorialColumn3", false, 11, 0xC188A120u},
    {"TutorialColumn4", false, 7, 0xA0B7F962u},
    {"TutorialColumn5", false, 11, 0x1B0C560Fu},
    {"TutorialColumn6", false, 11, 0x67713E87u},
    {"TutorialColumn7", false, 8, 0x9D21CC71u},
    {"TutorialColumn8", false, 8, 0x88069B6Du},
};
static_assert(sizeof kGameTables / sizeof kGameTables[0] == static_cast<std::size_t>(GameTable::Count),
              "kGameTables must list every GameTable");

// All the tables' values together, in the runtime.
inline constexpr std::size_t kGameTableValues = [] {
    std::size_t n = 0;
    for (const GameTableEntry& e : kGameTables) n += e.count;
    return n;
}();

}  // namespace nectar::formats
