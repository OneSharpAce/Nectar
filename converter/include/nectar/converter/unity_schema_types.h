#pragma once
// Types for the generated script field table (generated/unity_schema.h,
// written by tools/unityschema).

#include <cstdint>

namespace nectar::converter::unity_schema {

// How one serialized value is written. Sizes are the bytes in the file;
// Bool/Int8/UInt8/Char/Int16/UInt16 fields are followed by padding to 4.
enum class Kind : std::uint8_t {
    Bool,       // 1
    Int8,       // 1
    UInt8,      // 1
    Char,       // 2 (UTF-16)
    Int16,      // 2
    UInt16,     // 2
    Int32,      // 4 (also enums)
    UInt32,     // 4
    Int64,      // 8
    UInt64,     // 8
    Float,      // 4
    Double,     // 8
    String,     // int32 length + UTF-8 bytes, padded to 4
    PPtr,       // int32 file ID + int32 path ID
    Vector2,    // 2 floats
    Vector3,    // 3 floats
    Vector4,    // 4 floats
    Quaternion, // 4 floats
    Rect,       // 4 floats (x, y, width, height)
    Color,      // 4 floats (r, g, b, a)
    Color32,    // 4 bytes
    Matrix4x4,  // 16 floats
    LayerMask,  // uint32
    Bounds,     // center + extent (6 floats)
    AnimationCurve,
    Gradient,
    RectOffset,
    GUIStyle,
    Class, // a [Serializable] game class, inline (Field::nested)
};

struct Field {
    const char* name;
    Kind kind;
    bool array;         // T[] or List<T>: int32 count, then the elements
    std::int16_t nested; // kTypes index when kind == Class, else -1
};

struct Type {
    const char* assembly;  // "Assembly-CSharp"
    const char* name;      // full name, e.g. "tk2dSpriteCollectionData"
    std::uint16_t first_field;
    std::uint16_t field_count;
    bool script; // a MonoBehaviour / ScriptableObject class (has MonoScript objects)
};

} // namespace nectar::converter::unity_schema
