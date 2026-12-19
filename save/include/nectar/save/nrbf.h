#pragma once
// .NET BinaryFormatter files ([MS-NRBF]), as the PC game writes its save
// (HuniePopSaveData1.game) and the Kickstarter bonus file.
//
// read() turns the stream into a graph: objects (class instances, strings,
// arrays) with their member values, the class layouts and libraries they
// were written with, and which objects were written inline. write() writes
// such a graph back the way BinaryFormatter (Unity's Mono) lays it out, so
// an unchanged graph comes back byte for byte (tested on real saves), and
// a changed one stays readable by the PC game.
//
// Allocates (vectors, strings): for load and save time, not per frame.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nectar::save::nrbf {

// [MS-NRBF] 2.1.2.3 PrimitiveTypeEnumeration.
enum class Prim : std::uint8_t {
    None = 0, Boolean = 1, Byte = 2, Char = 3, Decimal = 5, Double = 6, Int16 = 7, Int32 = 8, Int64 = 9,
    SByte = 10, Single = 11, TimeSpan = 12, DateTime = 13, UInt16 = 14, UInt32 = 15, UInt64 = 16, Null = 17,
    String = 18,
};

// [MS-NRBF] 2.1.2.2 BinaryTypeEnumeration.
enum class BinType : std::uint8_t {
    Primitive = 0, String = 1, Object = 2, SystemClass = 3, Class = 4, ObjectArray = 5, StringArray = 6,
    PrimitiveArray = 7,
};

struct TypeInfo {
    BinType type = BinType::Object;
    Prim prim = Prim::None;  // Primitive, PrimitiveArray
    std::string class_name;  // SystemClass, Class
    std::int32_t library = 0; // Class: the library's id
};

// A member value or array element.
struct Value {
    enum class Kind : std::uint8_t { Null, Prim, Object };
    Kind kind = Kind::Null;
    Prim prim = Prim::None;
    std::int64_t i = 0;  // Boolean, Byte, Char (UTF-32), integers, TimeSpan, DateTime (raw 64 bits)
    double d = 0;        // Single, Double
    std::string text;    // Decimal (as written), String primitive
    int object = -1;     // Kind::Object: index into Document::objects

    static Value null() { return {}; }
    static Value int32(std::int32_t v) {
        Value x;
        x.kind = Kind::Prim;
        x.prim = Prim::Int32;
        x.i = v;
        return x;
    }
    static Value boolean(bool v) {
        Value x;
        x.kind = Kind::Prim;
        x.prim = Prim::Boolean;
        x.i = v ? 1 : 0;
        return x;
    }
    static Value ref(int object) {
        Value x;
        x.kind = Kind::Object;
        x.object = object;
        return x;
    }
};

// A class layout: its name, library (-1: a system class, mscorlib) and
// members with their types (has_types false: written without types).
struct ClassDef {
    std::string name;
    std::int32_t library = -1;
    bool has_types = true;
    std::vector<std::string> members;
    std::vector<TypeInfo> types;
    int member_index(const char* name) const;
};

struct Object {
    enum class Kind : std::uint8_t { Class, String, Array };
    Kind kind = Kind::Class;
    // Written as part of the record that refers to it (value types,
    // strings the first time), not as a reference to a later record.
    bool inline_ = false;
    int class_def = -1;          // Class: index into Document::classes
    std::string text;            // String
    // Array: the record it was written as (7 BinaryArray, 15 primitive,
    // 16 object, 17 string), and for BinaryArray its shape.
    std::uint8_t array_record = 16;
    std::uint8_t binary_array_type = 0; // 0 single, 1 jagged, 2 rectangular, 3-5 offset
    std::vector<std::int32_t> lengths, lower_bounds;
    TypeInfo element;
    std::vector<Value> values;   // members (Class) or elements (Array)
};

struct Library {
    std::int32_t id = 0;
    std::string name;
};

struct Document {
    std::int32_t header_id = -1, major = 1, minor = 0;
    std::vector<Library> libraries;
    std::vector<ClassDef> classes;
    std::vector<Object> objects;
    int root = -1;
    // From the source file, so write() keeps them: each object's id (0 for
    // objects added since) and the order objects were written at the top level.
    std::vector<std::int32_t> ids;
    std::vector<int> top_order;

    // Member access by name (nullptr: not a class object, or no such member).
    Value* member(int object, const char* name);
    const Value* member(int object, const char* name) const;
    const ClassDef* class_of(int object) const;
    // A copy of `object` and of everything only it reaches; objects the rest
    // of the graph also reaches (like the comparer every Dictionary shares)
    // stay shared. Used to reset a save slot from an unused one. Returns the
    // copy's index.
    int clone(int object);
    // A copy of `object` from another document and of everything it reaches,
    // its classes matched to this document's by name (added when missing).
    // -1 when a class of the same name has other members. Used to erase a
    // slot when no slot is unused (a blank slot from SaveGame::create).
    int import(const Document& src, int object);
};

bool read(const std::uint8_t* data, std::size_t size, Document* out, std::string* error);
void write(const Document& doc, std::vector<std::uint8_t>* out);

// Readable outline of the graph (tools/nectar-save).
std::string dump(const Document& doc, int max_depth = 6);

} // namespace nectar::save::nrbf
