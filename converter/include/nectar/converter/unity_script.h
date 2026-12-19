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

// Index in unity_schema::kTypes of the type with this full name (and
// assembly, without ".dll"; empty matches any). -1 if absent.
int find_schema_type(const std::string& full_name, const std::string& assembly = {});

// Reads the fields of schema type `type_index` from the current position
// (after the MonoBehaviour header). False on a read error or an unsupported
// kind (error says which field).
bool read_script_fields(ByteReader& r, int type_index, ScriptValue* out, std::string* error);

// Compact JSON for checks and dumps.
void append_json(const ScriptValue& v, std::string* out);

} // namespace nectar::converter
