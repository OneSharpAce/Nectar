#pragma once
// The game's interface lines from content/strings.txt and the puzzle's
// number tables from content/tables.txt: the converter finds
// them in the player's own copy of the game (formats/game_text.h,
// formats/game_tables.h), so Nectar's source carries none of them.

#include "nectar/formats/game_tables.h"
#include "nectar/formats/game_text.h"

namespace nectar::core {

using formats::GameTable;
using formats::GameText;

// Reads content_dir/strings.txt (at start; again after a reconversion).
// False if it's missing: every line is "" until it's read.
bool load_game_text(const char* content_dir);

// The line (never null; "" when strings.txt didn't have it). Read once from
// Scene::content_dir() if load_game_text hasn't been called.
const char* game_text(formats::GameText id);

// Reads content_dir/tables.txt (at start; again after a reconversion).
// False if it's missing: every value is 0 until it's read.
bool load_game_tables(const char* content_dir);
// The same from tables.txt's text (the tests' own tables).
void set_game_tables(const char* text);

// A table's value (0 when tables.txt didn't have it, or i is past its end).
// Read once from Scene::content_dir() if load_game_tables hasn't been called.
int game_table_int(formats::GameTable table, int i);
float game_table_float(formats::GameTable table, int i);

}  // namespace nectar::core
