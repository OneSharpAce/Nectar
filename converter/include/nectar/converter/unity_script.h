#pragma once
// Reads a MonoBehaviour/ScriptableObject's script fields with the generated
// schema (generated/unity_schema.h) into a value tree. PC converter only:
// the tree is for converting and checking, never shipped to the console.

#include "nectar/converter/byte_reader.h"
#include "nectar/converter/unity_file.h"
#include "nectar/converter/unity_schema_types.h"

#include <string>
#include <utility>
#include <vector>

namespace nectar::converter {

struct ScriptValue {
    enum class Type : std::uint8_t { Int, UInt, Float, Bool, String, PPtr, Floats, Bytes, Array, Object };
    Type type = Type::Int;
    std::int64_t i = 0;
    std::uint64_t u = 0;
    double f = 0;
    bool b = false;
    std::string s;
    PPtr pptr;
    std::vector<float> floats;            // Vector2/3/4, Quaternion, Rect, Color, Matrix4x4, Bounds
    std::vector<std::uint8_t> bytes;      // Color32
    std::vector<ScriptValue> items;       // Array
    std::vector<std::pair<std::string, ScriptValue>> fields; // Object

    const ScriptValue* field(const char* name) const;
};

// The game build whose scripts are read: their serialized fields differ
// between builds (generated/unity_schema*.h, one table each). Current: the
// Valentine's update and later (1.2.0); January23: the January 23, 2015
// build (the speedrun version), with fewer fields. Chosen once per run by
// detect_game_build (unity_scene.h), before anything is read.
enum class GameBuild : std::uint8_t { Current = 0, January23 = 1 };
constexpr int kGameBuildCount = 2;
void set_game_build(GameBuild build);
GameBuild game_build();
const char* game_build_name(GameBuild build); // for logs and reports

// Index in the current build's field table of the type with this full name (and
// assembly, without ".dll"; empty matches any). -1 if absent.
int find_schema_type(const std::string& full_name, const std::string& assembly = {});

// Reads the fields of schema type `type_index` from the current position
// (after the MonoBehaviour header). False on a read error or an unsupported
// kind (error says which field).
bool read_script_fields(ByteReader& r, int type_index, ScriptValue* out, std::string* error);

// Compact JSON for checks and dumps.
void append_json(const ScriptValue& v, std::string* out);

} // namespace nectar::converter
