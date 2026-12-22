#include "nectar/converter/unity_script.h"

#include "nectar/converter/generated/unity_schema.h"
#include "nectar/converter/generated/unity_schema_january23.h"
#include "nectar/converter/unity_assets.h"

#include <cstdio>
#include <cstring>

namespace nectar::converter {
namespace {

using unity_schema::Field;
using unity_schema::Kind;

// Each game build's field table (GameBuild's order), and the one in use.
struct Schema {
    const Field* fields;
    const unity_schema::Type* types;
    int type_count;
};
constexpr Schema kSchemas[] = {
    {unity_schema::kFields, unity_schema::kTypes, static_cast<int>(sizeof unity_schema::kTypes / sizeof unity_schema::kTypes[0])},
    {unity_schema::january23::kFields, unity_schema::january23::kTypes,
     static_cast<int>(sizeof unity_schema::january23::kTypes / sizeof unity_schema::january23::kTypes[0])},
};
static_assert(sizeof kSchemas / sizeof kSchemas[0] == kGameBuildCount, "a field table for each GameBuild");
GameBuild g_build = GameBuild::Current;
const Schema& schema() { return kSchemas[static_cast<int>(g_build)]; }

// Deepest level of nested custom classes Unity writes; a field whose class
// would sit deeper is left out. Unity documents "7", counting the script
// class itself; in our count (the script's own fields at 0) it is 8.
// Measured on the game's dialog scenes, which nest steps in options in
// steps: 7 leaves objects unread, 8, 9 and 10 read all 379 exactly.
constexpr int kMaxClassDepth = 8;

bool fail(std::string* error, const std::string& message) {
    if (error && error->empty()) *error = message;
    return false;
}

// Bytes a kind takes at minimum (for count sanity checks).
std::size_t min_size(Kind k) {
    switch (k) {
        case Kind::Bool: case Kind::Int8: case Kind::UInt8: return 1;
        case Kind::Char: case Kind::Int16: case Kind::UInt16: return 2;
        case Kind::Int64: case Kind::UInt64: case Kind::Double: case Kind::PPtr: case Kind::Vector2: return 8;
        case Kind::Vector3: return 12;
        case Kind::Vector4: case Kind::Quaternion: case Kind::Rect: case Kind::Color: case Kind::RectOffset: return 16;
        case Kind::Bounds: return 24;
        case Kind::Matrix4x4: return 64;
        case Kind::Class: return 1; // guards counts; a field-less class would need 0
        default: return 4;
    }
}

bool is_small(Kind k) {
    return k == Kind::Bool || k == Kind::Int8 || k == Kind::UInt8 || k == Kind::Char ||
           k == Kind::Int16 || k == Kind::UInt16;
}

void read_floats(ByteReader& r, int n, ScriptValue* v) {
    v->type = ScriptValue::Type::Floats;
    v->floats.resize(static_cast<std::size_t>(n));
    for (float& f : v->floats) f = r.f32();
}

bool read_class(ByteReader& r, int type_index, int depth, ScriptValue* out, std::string* error);

// One value of kind `k`, without the padding a top-level small field gets.
bool read_one(ByteReader& r, const Field& field, int depth, ScriptValue* v, std::string* error) {
    switch (field.kind) {
        case Kind::Bool: v->type = ScriptValue::Type::Bool; v->b = r.boolean(); break;
        case Kind::Int8: v->type = ScriptValue::Type::Int; v->i = r.i8(); break;
        case Kind::UInt8: v->type = ScriptValue::Type::UInt; v->u = r.u8(); break;
        case Kind::Char: v->type = ScriptValue::Type::UInt; v->u = r.u16(); break;
        case Kind::Int16: v->type = ScriptValue::Type::Int; v->i = r.i16(); break;
        case Kind::UInt16: v->type = ScriptValue::Type::UInt; v->u = r.u16(); break;
        case Kind::Int32: v->type = ScriptValue::Type::Int; v->i = r.i32(); break;
        case Kind::UInt32: case Kind::LayerMask: v->type = ScriptValue::Type::UInt; v->u = r.u32(); break;
        case Kind::Int64: v->type = ScriptValue::Type::Int; v->i = r.i64(); break;
        case Kind::UInt64: v->type = ScriptValue::Type::UInt; v->u = r.u64(); break;
        case Kind::Float: v->type = ScriptValue::Type::Float; v->f = r.f32(); break;
        case Kind::Double: v->type = ScriptValue::Type::Float; v->f = r.f64(); break;
        case Kind::String: v->type = ScriptValue::Type::String; v->s = r.aligned_string(); break;
        case Kind::PPtr: v->type = ScriptValue::Type::PPtr; v->pptr = read_pptr(r); break;
        case Kind::Vector2: read_floats(r, 2, v); break;
        case Kind::Vector3: read_floats(r, 3, v); break;
        case Kind::Vector4: case Kind::Quaternion: case Kind::Rect: case Kind::Color: read_floats(r, 4, v); break;
        case Kind::Matrix4x4: read_floats(r, 16, v); break;
        case Kind::Bounds: read_floats(r, 6, v); break;
        case Kind::Color32: {
            v->type = ScriptValue::Type::Bytes;
            v->bytes.resize(4);
            for (auto& b : v->bytes) b = r.u8();
            break;
        }
        case Kind::RectOffset: {
            // left, right, top, bottom
            v->type = ScriptValue::Type::Array;
            v->items.resize(4);
            for (auto& item : v->items) { item.type = ScriptValue::Type::Int; item.i = r.i32(); }
            break;
        }
        case Kind::AnimationCurve: {
            // m_Curve: keyframes (time, value, inSlope, outSlope), then pre/post infinity.
            v->type = ScriptValue::Type::Object;
            std::int32_t n = r.i32();
            if (!r.can_hold(n, 16)) return fail(error, std::string(field.name) + ": bad keyframe count");
            ScriptValue keys;
            keys.type = ScriptValue::Type::Array;
            keys.items.resize(static_cast<std::size_t>(n));
            for (auto& k : keys.items) read_floats(r, 4, &k);
            ScriptValue pre, post;
            pre.i = r.i32();
            post.i = r.i32();
            v->fields.emplace_back("m_Curve", std::move(keys));
            v->fields.emplace_back("m_PreInfinity", pre);
            v->fields.emplace_back("m_PostInfinity", post);
            break;
        }
        case Kind::Class:
            return read_class(r, field.nested, depth + 1, v, error);
        case Kind::Gradient:
        case Kind::GUIStyle:
            return fail(error, std::string(field.name) + ": kind not supported yet");
    }
    return r.ok() || fail(error, std::string(field.name) + ": read past the end");
}

bool read_field(ByteReader& r, const Field& field, int depth, ScriptValue* v, std::string* error) {
    if (!field.array) {
        if (!read_one(r, field, depth, v, error)) return false;
        if (is_small(field.kind)) r.align4();
        return r.ok() || fail(error, std::string(field.name) + ": read past the end");
    }
    std::int32_t n = r.i32();
    if (!r.can_hold(n, min_size(field.kind))) return fail(error, std::string(field.name) + ": bad array size");
    v->type = ScriptValue::Type::Array;
    v->items.resize(static_cast<std::size_t>(n));
    for (ScriptValue& item : v->items) {
        if (!read_one(r, field, depth, &item, error)) return false;
    }
    if (is_small(field.kind)) r.align4();
    return r.ok() || fail(error, std::string(field.name) + ": read past the end");
}


bool read_class(ByteReader& r, int type_index, int depth, ScriptValue* out, std::string* error) {
    out->type = ScriptValue::Type::Object;
    const unity_schema::Type& t = schema().types[type_index];
    for (int i = 0; i < t.field_count; ++i) {
        const Field& f = schema().fields[t.first_field + i];
        // Past the depth limit Unity leaves a custom-class field out
        // entirely (an array of them too: no count).
        if (f.kind == Kind::Class && depth + 1 > kMaxClassDepth) continue;
        ScriptValue v;
        if (!read_field(r, f, depth, &v, error)) return false;
        out->fields.emplace_back(f.name, std::move(v));
    }
    return true;
}

void append_escaped(const std::string& s, std::string* out) {
    out->push_back('"');
    for (char c : s) {
        unsigned char u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') { out->push_back('\\'); out->push_back(c); }
        else if (u < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", u);
            out->append(buf);
        } else out->push_back(c);
    }
    out->push_back('"');
}

void append_float(double f, std::string* out) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.9g", f);
    out->append(buf);
}

} // namespace

const ScriptValue* ScriptValue::field(const char* name) const {
    for (const auto& f : fields) {
        if (f.first == name) return &f.second;
    }
    return nullptr;
}

void set_game_build(GameBuild build) { g_build = build; }
GameBuild game_build() { return g_build; }

const char* game_build_name(GameBuild build) {
    switch (build) {
        case GameBuild::January23: return "January 23, 2015";
        case GameBuild::Current: break;
    }
    return "1.2.0 or later";
}

int find_schema_type(const std::string& full_name, const std::string& assembly) {
    const Schema& s = schema();
    for (int i = 0; i < s.type_count; ++i) {
        if (full_name == s.types[i].name && (assembly.empty() || assembly == s.types[i].assembly)) return i;
    }
    return -1;
}

bool read_script_fields(ByteReader& r, int type_index, ScriptValue* out, std::string* error) {
    return read_class(r, type_index, 0, out, error);
}

void append_json(const ScriptValue& v, std::string* out) {
    switch (v.type) {
        case ScriptValue::Type::Int: out->append(std::to_string(v.i)); break;
        case ScriptValue::Type::UInt: out->append(std::to_string(v.u)); break;
        case ScriptValue::Type::Float: append_float(v.f, out); break;
        case ScriptValue::Type::Bool: out->append(v.b ? "true" : "false"); break;
        case ScriptValue::Type::String: append_escaped(v.s, out); break;
        case ScriptValue::Type::PPtr:
            out->append("{\"fileID\":" + std::to_string(v.pptr.file_id) +
                        ",\"pathID\":" + std::to_string(v.pptr.path_id) + "}");
            break;
        case ScriptValue::Type::Floats:
            out->push_back('[');
            for (std::size_t i = 0; i < v.floats.size(); ++i) {
                if (i) out->push_back(',');
                append_float(v.floats[i], out);
            }
            out->push_back(']');
            break;
        case ScriptValue::Type::Bytes:
            out->push_back('[');
            for (std::size_t i = 0; i < v.bytes.size(); ++i) {
                if (i) out->push_back(',');
                out->append(std::to_string(v.bytes[i]));
            }
            out->push_back(']');
            break;
        case ScriptValue::Type::Array:
            out->push_back('[');
            for (std::size_t i = 0; i < v.items.size(); ++i) {
                if (i) out->push_back(',');
                append_json(v.items[i], out);
            }
            out->push_back(']');
            break;
        case ScriptValue::Type::Object:
            out->push_back('{');
            for (std::size_t i = 0; i < v.fields.size(); ++i) {
                if (i) out->push_back(',');
                append_escaped(v.fields[i].first, out);
                out->push_back(':');
                append_json(v.fields[i].second, out);
            }
            out->push_back('}');
            break;
    }
}

} // namespace nectar::converter
