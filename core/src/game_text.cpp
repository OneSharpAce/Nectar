#include "nectar/core/game_text.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nectar/core/scene.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

namespace nectar::core {
namespace {

constexpr int kCount = static_cast<int>(formats::GameText::Count);
char g_text[formats::kGameTextBytes];     // the lines, each ended by 0
std::uint16_t g_at[kCount];               // where each starts in g_text (0: "")
bool g_loaded = false;

constexpr int kTables = static_cast<int>(formats::GameTable::Count);
union TableValue {
    int i;
    float f;
};
TableValue g_values[formats::kGameTableValues]; // every table's, in kGameTables' order
std::uint16_t g_first[kTables];                 // where each table starts in g_values
std::uint8_t g_have[kTables];                   // how many values it has (0: none read)
bool g_tables_loaded = false;

int table_at(formats::GameTable table, int i) {
    if (!g_tables_loaded) load_game_tables(Scene::content_dir());
    const int t = static_cast<int>(table);
    if (t < 0 || t >= kTables || i < 0 || i >= g_have[t]) return -1;
    return g_first[t] + i;
}

}  // namespace

bool load_game_text(const char* content_dir) {
    g_loaded = true;
    g_text[0] = 0;
    for (std::uint16_t& at : g_at) at = 0;
    char path[160];
    std::snprintf(path, sizeof path, "%s/strings.txt", content_dir);
    static char file[formats::kGameTextBytes + 1024]; // (the names and the comment too)
    std::uint32_t size = 0;
    if (!fs::read_file(path, file, sizeof file - 1, &size)) {
        platform::log("strings: no %s", path);
        return false;
    }
    file[size] = 0;
    std::size_t used = 1; // (g_text[0] is the empty line)
    int found = 0;
    // "<name> <text>" a line, the text to the line's end (its spaces kept).
    for (char* line = file; line && *line;) {
        char* end = std::strchr(line, '\n');
        if (end) *end = 0;
        if (end && end > line && end[-1] == '\r') end[-1] = 0;
        const char* space = std::strchr(line, ' ');
        if (line[0] != '#' && space) {
            const std::size_t name_len = static_cast<std::size_t>(space - line);
            for (int i = 0; i < kCount; ++i) {
                const char* name = formats::kGameTexts[i].name;
                if (std::strlen(name) != name_len || std::strncmp(name, line, name_len) != 0) continue;
                const std::size_t n = std::strlen(space + 1);
                if (used + n + 1 > sizeof g_text) break;
                std::memcpy(g_text + used, space + 1, n + 1);
                g_at[i] = static_cast<std::uint16_t>(used);
                used += n + 1;
                ++found;
                break;
            }
        }
        line = end ? end + 1 : nullptr;
    }
    platform::log("strings: %d of %d lines", found, kCount);
    return true;
}

const char* game_text(formats::GameText id) {
    if (!g_loaded) load_game_text(Scene::content_dir());
    const int i = static_cast<int>(id);
    return i >= 0 && i < kCount ? g_text + g_at[i] : "";
}

void set_game_tables(const char* text) {
    g_tables_loaded = true;
    std::uint16_t first = 0;
    for (int t = 0; t < kTables; ++t) {
        g_first[t] = first;
        g_have[t] = 0;
        first = static_cast<std::uint16_t>(first + formats::kGameTables[t].count);
    }
    int found = 0;
    // "<name> <value> <value> ..." a line.
    for (const char* line = text; line && *line;) {
        const char* end = std::strchr(line, '\n');
        const char* space = std::strchr(line, ' ');
        if (line[0] != '#' && space && (!end || space < end)) {
            const std::size_t name_len = static_cast<std::size_t>(space - line);
            for (int t = 0; t < kTables; ++t) {
                const formats::GameTableEntry& e = formats::kGameTables[t];
                if (std::strlen(e.name) != name_len || std::strncmp(e.name, line, name_len) != 0) continue;
                const char* p = space;
                int n = 0;
                while (n < e.count) {
                    char* next = nullptr;
                    TableValue v;
                    if (e.is_float) v.f = std::strtof(p, &next);
                    else v.i = static_cast<int>(std::strtol(p, &next, 10));
                    if (next == p || (end && next > end)) break;
                    g_values[g_first[t] + n++] = v;
                    p = next;
                }
                if (n == e.count) {
                    g_have[t] = static_cast<std::uint8_t>(n);
                    ++found;
                }
                break;
            }
        }
        line = end ? end + 1 : nullptr;
    }
    platform::log("tables: %d of %d tables", found, kTables);
}

bool load_game_tables(const char* content_dir) {
    char path[160];
    std::snprintf(path, sizeof path, "%s/tables.txt", content_dir);
    static char file[4096]; // (each value is a few characters)
    std::uint32_t size = 0;
    if (!fs::read_file(path, file, sizeof file - 1, &size)) {
        platform::log("tables: no %s", path);
        set_game_tables("");
        return false;
    }
    file[size] = 0;
    set_game_tables(file);
    return true;
}

int game_table_int(formats::GameTable table, int i) {
    const int at = table_at(table, i);
    return at < 0 ? 0 : g_values[at].i;
}

float game_table_float(formats::GameTable table, int i) {
    const int at = table_at(table, i);
    return at < 0 ? 0.0f : g_values[at].f;
}

}  // namespace nectar::core
