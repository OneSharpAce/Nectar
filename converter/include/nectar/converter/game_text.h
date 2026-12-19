#pragma once
// content/strings.txt and content/tables.txt: the game's
// interface lines and the puzzle's number tables, found in the player's own
// Assembly-CSharp.dll by their fingerprints (formats/game_text.h,
// formats/game_tables.h).

#include <string>

namespace nectar::converter {

// data_dir: the game's HuniePop_Data folder. Writes out_dir/strings.txt:
// a comment line, then "<name> <text>" a line (the text to the line's end,
// its spaces kept). And out_dir/tables.txt: a comment line, then
// "<name> <value> ..." a line. A line or table not found is reported and left
// out; an assembly that can't be read is an error.
bool write_game_text(const std::string& data_dir, const std::string& out_dir, std::string* report, std::string* error);

}  // namespace nectar::converter
