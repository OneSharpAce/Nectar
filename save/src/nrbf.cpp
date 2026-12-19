// [MS-NRBF] reader and writer. See nrbf.h.
//
// The writer keeps the source's record order and ids: objects written at the
// top level come back in the same sequence, inline ones (value types,
// strings) inside the first record that refers to them, libraries just
// before the first class record that needs them, the first object of each
// class layout with the full layout and later ones by reference to it
// (ClassWithId). Objects added by edits (clones) go after the others with
// new ids; objects nothing reaches any more are left out.

#include "nectar/save/nrbf.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace nectar::save::nrbf {
namespace {

enum Record : std::uint8_t {
    kHeader = 0, kClassWithId = 1, kSystemClassWithMembers = 2, kClassWithMembers = 3,
    kSystemClassWithMembersAndTypes = 4, kClassWithMembersAndTypes = 5, kBinaryObjectString = 6,
    kBinaryArray = 7, kMemberPrimitiveTyped = 8, kMemberReference = 9, kObjectNull = 10, kMessageEnd = 11,
    kBinaryLibrary = 12, kObjectNullMultiple256 = 13, kObjectNullMultiple = 14, kArraySinglePrimitive = 15,
    kArraySingleObject = 16, kArraySingleString = 17,
};

// ---- Reading ---------------------------------------------------------------------

struct Reader {
    const std::uint8_t* p;
    const std::uint8_t* end;
    std::string* error;
    bool ok = true;

    bool fail(const char* what) {
        if (ok && error) *error = what;
        ok = false;
        return false;
    }
    bool need(std::size_t n) { return static_cast<std::size_t>(end - p) >= n || fail("file ends early"); }
    std::uint8_t u8() { return need(1) ? *p++ : 0; }
    std::int32_t i32() {
        if (!need(4)) return 0;
        std::int32_t v;
        std::memcpy(&v, p, 4);
        p += 4;
        return v;
    }
    std::uint64_t u64() {
        if (!need(8)) return 0;
        std::uint64_t v;
        std::memcpy(&v, p, 8);
        p += 8;
        return v;
    }
    std::string str() { // LengthPrefixedString: 7-bit length, UTF-8
        std::uint32_t len = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const std::uint8_t b = u8();
            len |= static_cast<std::uint32_t>(b & 0x7F) << shift;
            if (!(b & 0x80)) break;
        }
        if (!need(len)) return {};
        std::string s(reinterpret_cast<const char*>(p), len);
        p += len;
        return s;
    }
};

struct Parser {
    Reader r;
    Document* doc;
    std::map<std::int32_t, int> by_id;          // NRBF object id -> object index
    std::map<std::int32_t, int> class_by_id;    // object id that defined a layout -> class index
    std::vector<std::pair<Value*, std::int32_t>> fixups; // values naming an id, resolved at the end
    std::vector<std::int32_t> object_ids;       // per object
    std::vector<int> top_order;
    int pending_nulls = 0;

    int add_object(Object o, std::int32_t id) {
        doc->objects.push_back(std::move(o));
        object_ids.push_back(id);
        const int index = static_cast<int>(doc->objects.size()) - 1;
        by_id[id] = index;
        return index;
    }

    Value primitive(Prim prim) {
        Value v;
        v.kind = Value::Kind::Prim;
        v.prim = prim;
        switch (prim) {
            case Prim::Boolean: v.i = r.u8() != 0; break;
            case Prim::Byte: v.i = r.u8(); break;
            case Prim::SByte: v.i = static_cast<std::int8_t>(r.u8()); break;
            case Prim::Char: { // one UTF-8 character
                const std::uint8_t b0 = r.u8();
                int extra = b0 < 0x80 ? 0 : b0 < 0xE0 ? 1 : b0 < 0xF0 ? 2 : 3;
                std::int64_t c = extra == 0 ? b0 : (b0 & (0x3F >> extra));
                for (int k = 0; k < extra; ++k) c = (c << 6) | (r.u8() & 0x3F);
                v.i = c;
                break;
            }
            case Prim::Int16: { const std::int32_t lo = r.u8(), hi = r.u8(); v.i = static_cast<std::int16_t>(lo | hi << 8); break; }
            case Prim::UInt16: { const std::int32_t lo = r.u8(), hi = r.u8(); v.i = lo | hi << 8; break; }
            case Prim::Int32: v.i = r.i32(); break;
            case Prim::UInt32: v.i = static_cast<std::uint32_t>(r.i32()); break;
            case Prim::Int64: case Prim::UInt64: case Prim::TimeSpan: case Prim::DateTime:
                v.i = static_cast<std::int64_t>(r.u64());
                break;
            case Prim::Single: {
                const std::int32_t bits = r.i32();
                float f;
                std::memcpy(&f, &bits, 4);
                v.d = f;
                break;
            }
            case Prim::Double: {
                const std::uint64_t bits = r.u64();
                std::memcpy(&v.d, &bits, 8);
                break;
            }
            case Prim::Decimal: case Prim::String: v.text = r.str(); break;
            default: r.fail("unknown primitive type"); break;
        }
        return v;
    }

    TypeInfo additional(BinType t) {
        TypeInfo info;
        info.type = t;
        switch (t) {
            case BinType::Primitive: case BinType::PrimitiveArray: info.prim = static_cast<Prim>(r.u8()); break;
            case BinType::SystemClass: info.class_name = r.str(); break;
            case BinType::Class:
                info.class_name = r.str();
                info.library = r.i32();
                break;
            default: break;
        }
        return info;
    }

    // ClassInfo (+ MemberTypeInfo, + library) of a full class record.
    int class_layout(std::uint8_t record, std::int32_t* object_id) {
        ClassDef def;
        *object_id = r.i32();
        def.name = r.str();
        const std::int32_t count = r.i32();
        if (count < 0 || count > 4096) {
            r.fail("bad member count");
            return -1;
        }
        for (std::int32_t k = 0; k < count; ++k) def.members.push_back(r.str());
        def.has_types = record == kSystemClassWithMembersAndTypes || record == kClassWithMembersAndTypes;
        if (def.has_types) {
            std::vector<BinType> kinds;
            for (std::int32_t k = 0; k < count; ++k) kinds.push_back(static_cast<BinType>(r.u8()));
            for (BinType t : kinds) def.types.push_back(additional(t));
        }
        def.library = (record == kClassWithMembers || record == kClassWithMembersAndTypes) ? r.i32() : -1;
        doc->classes.push_back(std::move(def));
        const int index = static_cast<int>(doc->classes.size()) - 1;
        class_by_id[*object_id] = index;
        return index;
    }

    // One member value or array element written as a record.
    Value value_record(int depth) {
        if (pending_nulls > 0) {
            --pending_nulls;
            return Value::null();
        }
        for (;;) {
            if (!r.ok) return {};
            const std::uint8_t record = r.u8();
            switch (record) {
                case kBinaryLibrary: library(); continue; // precedes the class record that needs it
                case kObjectNull: return Value::null();
                case kObjectNullMultiple256: pending_nulls = r.u8() - 1; return Value::null();
                case kObjectNullMultiple: pending_nulls = r.i32() - 1; return Value::null();
                case kMemberReference: {
                    Value v;
                    v.kind = Value::Kind::Object;
                    fixups.emplace_back(nullptr, r.i32());
                    v.object = -2 - static_cast<int>(fixups.size() - 1); // resolved later
                    return v;
                }
                case kMemberPrimitiveTyped: return primitive(static_cast<Prim>(r.u8()));
                default: {
                    const int obj = object_record(record, true, depth + 1);
                    return obj >= 0 ? Value::ref(obj) : Value{};
                }
            }
        }
    }

    void library() {
        Library lib;
        lib.id = r.i32();
        lib.name = r.str();
        doc->libraries.push_back(std::move(lib));
    }

    void read_values(Object& o, const ClassDef& def, int depth) {
        for (std::size_t k = 0; k < def.members.size() && r.ok; ++k) {
            if (def.has_types && def.types[k].type == BinType::Primitive) {
                o.values.push_back(primitive(def.types[k].prim));
            } else {
                o.values.push_back(value_record(depth));
            }
        }
    }

    // An object record (class, string or array); its index, or -1.
    int object_record(std::uint8_t record, bool inline_, int depth) {
        if (depth > 64) {
            r.fail("objects nested too deep");
            return -1;
        }
        Object o;
        o.inline_ = inline_;
        std::int32_t id = 0;
        switch (record) {
            case kClassWithId: {
                id = r.i32();
                auto it = class_by_id.find(r.i32());
                if (it == class_by_id.end()) {
                    r.fail("class reference to an unknown layout");
                    return -1;
                }
                o.class_def = it->second;
                break;
            }
            case kSystemClassWithMembers: case kClassWithMembers:
            case kSystemClassWithMembersAndTypes: case kClassWithMembersAndTypes:
                o.class_def = class_layout(record, &id);
                if (o.class_def < 0) return -1;
                break;
            case kBinaryObjectString:
                o.kind = Object::Kind::String;
                id = r.i32();
                o.text = r.str();
                return add_object(std::move(o), id);
            case kArraySinglePrimitive: case kArraySingleObject: case kArraySingleString: case kBinaryArray:
                return array_record(record, std::move(o), depth);
            default:
                r.fail("unexpected record");
                return -1;
        }
        // Add first (so references inside can be fixed up), then its values.
        const int index = add_object(std::move(o), id);
        Object filled;
        filled.kind = Object::Kind::Class;
        filled.inline_ = inline_;
        filled.class_def = doc->objects[static_cast<std::size_t>(index)].class_def;
        read_values(filled, doc->classes[static_cast<std::size_t>(filled.class_def)], depth);
        doc->objects[static_cast<std::size_t>(index)] = std::move(filled);
        return index;
    }

    int array_record(std::uint8_t record, Object o, int depth) {
        o.kind = Object::Kind::Array;
        o.array_record = record;
        const std::int32_t id = r.i32();
        std::int64_t count = 0;
        if (record == kBinaryArray) {
            o.binary_array_type = r.u8();
            const std::int32_t rank = r.i32();
            if (rank < 1 || rank > 32) {
                r.fail("bad array rank");
                return -1;
            }
            count = 1;
            for (std::int32_t k = 0; k < rank; ++k) {
                o.lengths.push_back(r.i32());
                count *= o.lengths.back();
            }
            if (o.binary_array_type >= 3) {
                for (std::int32_t k = 0; k < rank; ++k) o.lower_bounds.push_back(r.i32());
            }
            o.element = additional(static_cast<BinType>(r.u8()));
        } else {
            o.lengths.push_back(r.i32());
            count = o.lengths.back();
            if (record == kArraySinglePrimitive) {
                o.element.type = BinType::Primitive;
                o.element.prim = static_cast<Prim>(r.u8());
            } else {
                o.element.type = record == kArraySingleString ? BinType::String : BinType::Object;
            }
        }
        if (count < 0 || count > (1 << 22)) {
            r.fail("bad array length");
            return -1;
        }
        const int index = add_object(Object{}, id);
        const bool raw = o.element.type == BinType::Primitive;
        pending_nulls = 0;
        for (std::int64_t k = 0; k < count && r.ok; ++k) {
            o.values.push_back(raw ? primitive(o.element.prim) : value_record(depth));
        }
        if (pending_nulls != 0) r.fail("null run past the array's end");
        doc->objects[static_cast<std::size_t>(index)] = std::move(o);
        return index;
    }

    bool run() {
        if (r.u8() != kHeader) return r.fail("not a BinaryFormatter file");
        const std::int32_t root_id = r.i32();
        doc->header_id = r.i32();
        doc->major = r.i32();
        doc->minor = r.i32();
        for (;;) {
            if (!r.ok) return false;
            const std::uint8_t record = r.u8();
            if (record == kMessageEnd) break;
            if (record == kBinaryLibrary) {
                library();
                continue;
            }
            const int obj = object_record(record, false, 0);
            if (obj < 0) return false;
            top_order.push_back(obj);
        }
        // References by id: fix up (the -2 - n placeholders).
        for (Object& o : doc->objects) {
            for (Value& v : o.values) {
                if (v.kind != Value::Kind::Object || v.object > -2) continue;
                const std::int32_t id = fixups[static_cast<std::size_t>(-2 - v.object)].second;
                auto it = by_id.find(id);
                if (it == by_id.end()) return r.fail("reference to an unknown object");
                v.object = it->second;
            }
        }
        auto root = by_id.find(root_id);
        if (root == by_id.end()) return r.fail("no root object");
        doc->root = root->second;
        return true;
    }
};

// ---- Writing ---------------------------------------------------------------------

struct Writer {
    const Document& doc;
    std::vector<std::uint8_t>& out;
    std::vector<std::int32_t> ids;
    std::vector<bool> written;
    std::set<std::int32_t> libraries_written;
    std::map<int, std::int32_t> layout_owner; // class index -> id of the object written with the full layout

    void u8(std::uint8_t v) { out.push_back(v); }
    void i32(std::int32_t v) {
        std::uint8_t b[4];
        std::memcpy(b, &v, 4);
        out.insert(out.end(), b, b + 4);
    }
    void u64(std::uint64_t v) {
        std::uint8_t b[8];
        std::memcpy(b, &v, 8);
        out.insert(out.end(), b, b + 8);
    }
    void str(const std::string& s) {
        std::uint32_t len = static_cast<std::uint32_t>(s.size());
        do {
            std::uint8_t b = len & 0x7F;
            len >>= 7;
            if (len) b |= 0x80;
            u8(b);
        } while (len);
        out.insert(out.end(), s.begin(), s.end());
    }

    void primitive(const Value& v, Prim prim) {
        switch (prim) {
            case Prim::Boolean: case Prim::Byte: case Prim::SByte: u8(static_cast<std::uint8_t>(v.i)); break;
            case Prim::Char: {
                const std::uint32_t c = static_cast<std::uint32_t>(v.i);
                if (c < 0x80) {
                    u8(static_cast<std::uint8_t>(c));
                } else if (c < 0x800) {
                    u8(static_cast<std::uint8_t>(0xC0 | c >> 6));
                    u8(static_cast<std::uint8_t>(0x80 | (c & 0x3F)));
                } else if (c < 0x10000) {
                    u8(static_cast<std::uint8_t>(0xE0 | c >> 12));
                    u8(static_cast<std::uint8_t>(0x80 | ((c >> 6) & 0x3F)));
                    u8(static_cast<std::uint8_t>(0x80 | (c & 0x3F)));
                } else {
                    u8(static_cast<std::uint8_t>(0xF0 | c >> 18));
                    u8(static_cast<std::uint8_t>(0x80 | ((c >> 12) & 0x3F)));
                    u8(static_cast<std::uint8_t>(0x80 | ((c >> 6) & 0x3F)));
                    u8(static_cast<std::uint8_t>(0x80 | (c & 0x3F)));
                }
                break;
            }
            case Prim::Int16: case Prim::UInt16:
                u8(static_cast<std::uint8_t>(v.i));
                u8(static_cast<std::uint8_t>(v.i >> 8));
                break;
            case Prim::Int32: case Prim::UInt32: i32(static_cast<std::int32_t>(v.i)); break;
            case Prim::Int64: case Prim::UInt64: case Prim::TimeSpan: case Prim::DateTime:
                u64(static_cast<std::uint64_t>(v.i));
                break;
            case Prim::Single: {
                const float f = static_cast<float>(v.d);
                std::int32_t bits;
                std::memcpy(&bits, &f, 4);
                i32(bits);
                break;
            }
            case Prim::Double: {
                std::uint64_t bits;
                std::memcpy(&bits, &v.d, 8);
                u64(bits);
                break;
            }
            case Prim::Decimal: case Prim::String: str(v.text); break;
            default: break;
        }
    }

    void type_additional(const TypeInfo& t) {
        switch (t.type) {
            case BinType::Primitive: case BinType::PrimitiveArray: u8(static_cast<std::uint8_t>(t.prim)); break;
            case BinType::SystemClass: str(t.class_name); break;
            case BinType::Class:
                str(t.class_name);
                i32(t.library);
                break;
            default: break;
        }
    }

    void library_for(std::int32_t id) {
        if (id < 0 || libraries_written.count(id)) return;
        for (const Library& lib : doc.libraries) {
            if (lib.id != id) continue;
            u8(kBinaryLibrary);
            i32(lib.id);
            str(lib.name);
            libraries_written.insert(id);
            return;
        }
    }

    // A value written as a record (members not typed as primitives, array
    // elements of object/string type).
    void value_record(const Value& v) {
        if (v.kind == Value::Kind::Null) {
            u8(kObjectNull);
            return;
        }
        if (v.kind == Value::Kind::Prim) {
            u8(kMemberPrimitiveTyped);
            u8(static_cast<std::uint8_t>(v.prim));
            primitive(v, v.prim);
            return;
        }
        const Object& o = doc.objects[static_cast<std::size_t>(v.object)];
        if (o.inline_ && !written[static_cast<std::size_t>(v.object)]) {
            object(v.object);
            return;
        }
        u8(kMemberReference);
        i32(ids[static_cast<std::size_t>(v.object)]);
    }

    void object(int index) {
        written[static_cast<std::size_t>(index)] = true;
        const Object& o = doc.objects[static_cast<std::size_t>(index)];
        const std::int32_t id = ids[static_cast<std::size_t>(index)];
        if (o.kind == Object::Kind::String) {
            u8(kBinaryObjectString);
            i32(id);
            str(o.text);
            return;
        }
        if (o.kind == Object::Kind::Array) {
            array(o, id);
            return;
        }
        const ClassDef& def = doc.classes[static_cast<std::size_t>(o.class_def)];
        auto owner = layout_owner.find(o.class_def);
        if (owner != layout_owner.end()) {
            u8(kClassWithId);
            i32(id);
            i32(owner->second);
        } else {
            layout_owner[o.class_def] = id;
            const bool system = def.library < 0;
            if (!system) library_for(def.library);
            for (const TypeInfo& t : def.types) {
                if (t.type == BinType::Class) library_for(t.library);
            }
            u8(def.has_types ? (system ? kSystemClassWithMembersAndTypes : kClassWithMembersAndTypes)
                             : (system ? kSystemClassWithMembers : kClassWithMembers));
            i32(id);
            str(def.name);
            i32(static_cast<std::int32_t>(def.members.size()));
            for (const std::string& m : def.members) str(m);
            if (def.has_types) {
                for (const TypeInfo& t : def.types) u8(static_cast<std::uint8_t>(t.type));
                for (const TypeInfo& t : def.types) type_additional(t);
            }
            if (!system) i32(def.library);
        }
        for (std::size_t k = 0; k < def.members.size() && k < o.values.size(); ++k) {
            if (def.has_types && def.types[k].type == BinType::Primitive) primitive(o.values[k], def.types[k].prim);
            else value_record(o.values[k]);
        }
    }

    void array(const Object& o, std::int32_t id) {
        if (o.element.type == BinType::Class) library_for(o.element.library);
        u8(o.array_record);
        i32(id);
        if (o.array_record == kBinaryArray) {
            u8(o.binary_array_type);
            i32(static_cast<std::int32_t>(o.lengths.size()));
            for (std::int32_t n : o.lengths) i32(n);
            for (std::int32_t n : o.lower_bounds) i32(n);
            u8(static_cast<std::uint8_t>(o.element.type));
            type_additional(o.element);
        } else {
            i32(static_cast<std::int32_t>(o.values.size()));
            if (o.array_record == kArraySinglePrimitive) u8(static_cast<std::uint8_t>(o.element.prim));
        }
        if (o.element.type == BinType::Primitive) {
            for (const Value& v : o.values) primitive(v, o.element.prim);
            return;
        }
        // Runs of nulls: one ObjectNull, or a counted record.
        for (std::size_t k = 0; k < o.values.size();) {
            std::size_t run = 0;
            while (k + run < o.values.size() && o.values[k + run].kind == Value::Kind::Null) ++run;
            if (run == 0) {
                value_record(o.values[k]);
                ++k;
            } else if (run == 1) {
                u8(kObjectNull);
                ++k;
            } else if (run < 256) {
                u8(kObjectNullMultiple256);
                u8(static_cast<std::uint8_t>(run));
                k += run;
            } else {
                u8(kObjectNullMultiple);
                i32(static_cast<std::int32_t>(run));
                k += run;
            }
        }
    }
};

void reach(const Document& doc, int index, std::vector<bool>* seen) {
    std::vector<int> stack{index};
    while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        if (i < 0 || (*seen)[static_cast<std::size_t>(i)]) continue;
        (*seen)[static_cast<std::size_t>(i)] = true;
        for (const Value& v : doc.objects[static_cast<std::size_t>(i)].values) {
            if (v.kind == Value::Kind::Object) stack.push_back(v.object);
        }
    }
}

} // namespace

// ---- Document ----------------------------------------------------------------------

int ClassDef::member_index(const char* name) const {
    for (std::size_t k = 0; k < members.size(); ++k) {
        if (members[k] == name) return static_cast<int>(k);
    }
    return -1;
}

const ClassDef* Document::class_of(int object) const {
    if (object < 0 || object >= static_cast<int>(objects.size())) return nullptr;
    const Object& o = objects[static_cast<std::size_t>(object)];
    return o.kind == Object::Kind::Class ? &classes[static_cast<std::size_t>(o.class_def)] : nullptr;
}

Value* Document::member(int object, const char* name) {
    const ClassDef* def = class_of(object);
    if (!def) return nullptr;
    const int k = def->member_index(name);
    Object& o = objects[static_cast<std::size_t>(object)];
    return k >= 0 && k < static_cast<int>(o.values.size()) ? &o.values[static_cast<std::size_t>(k)] : nullptr;
}

const Value* Document::member(int object, const char* name) const {
    return const_cast<Document*>(this)->member(object, name);
}

int Document::clone(int object) {
    // What the rest of the graph reaches without going through `object`.
    std::vector<bool> shared(objects.size(), false);
    {
        std::vector<int> stack{root};
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            if (i < 0 || i == object || shared[static_cast<std::size_t>(i)]) continue;
            shared[static_cast<std::size_t>(i)] = true;
            for (const Value& v : objects[static_cast<std::size_t>(i)].values) {
                if (v.kind == Value::Kind::Object) stack.push_back(v.object);
            }
        }
    }
    std::map<int, int> copied;
    std::vector<int> todo{object};
    while (!todo.empty()) {
        const int i = todo.back();
        todo.pop_back();
        if (copied.count(i) || (i != object && shared[static_cast<std::size_t>(i)])) continue;
        objects.push_back(objects[static_cast<std::size_t>(i)]);
        copied[i] = static_cast<int>(objects.size()) - 1;
        if (ids.size() < objects.size()) ids.resize(objects.size(), 0); // a new object: new id when written
        for (const Value& v : objects[static_cast<std::size_t>(i)].values) {
            if (v.kind == Value::Kind::Object) todo.push_back(v.object);
        }
    }
    for (const auto& [from, to] : copied) {
        (void)from;
        for (Value& v : objects[static_cast<std::size_t>(to)].values) {
            if (v.kind != Value::Kind::Object) continue;
            auto it = copied.find(v.object);
            if (it != copied.end()) v.object = it->second; // else shared: keeps pointing at it
        }
    }
    return copied[object];
}

int Document::import(const Document& src, int object) {
    if (object < 0 || object >= static_cast<int>(src.objects.size())) return -1;
    // Libraries by name: src's id -> this document's (added when missing).
    auto library = [&](std::int32_t src_id) -> std::int32_t {
        if (src_id < 0) return src_id;
        const std::string* name = nullptr;
        for (const Library& l : src.libraries) {
            if (l.id == src_id) name = &l.name;
        }
        if (!name) return src_id;
        std::int32_t top = 0;
        for (const Library& l : libraries) {
            if (l.name == *name) return l.id;
            top = std::max(top, l.id);
        }
        // (A fresh id above every library and object id this document has.)
        for (std::int32_t id : ids) top = std::max(top, id);
        libraries.push_back({top + 1, *name});
        return top + 1;
    };
    std::map<int, int> class_map;
    auto class_of_src = [&](int c) -> int {
        auto it = class_map.find(c);
        if (it != class_map.end()) return it->second;
        const ClassDef& s = src.classes[static_cast<std::size_t>(c)];
        int found = -1;
        for (std::size_t k = 0; k < classes.size(); ++k) {
            if (classes[k].name == s.name) {
                found = classes[k].members == s.members ? static_cast<int>(k) : -2;
                break;
            }
        }
        if (found == -1) {
            ClassDef d = s;
            if (d.library >= 0) d.library = library(d.library);
            for (TypeInfo& t : d.types) {
                if (t.type == BinType::Class) t.library = library(t.library);
            }
            classes.push_back(d);
            found = static_cast<int>(classes.size()) - 1;
        }
        class_map[c] = found;
        return found;
    };
    // Every object it reaches, copied once.
    std::map<int, int> copied;
    std::vector<int> todo{object};
    while (!todo.empty()) {
        const int i = todo.back();
        todo.pop_back();
        if (copied.count(i)) continue;
        Object o = src.objects[static_cast<std::size_t>(i)];
        if (o.kind == Object::Kind::Class) {
            o.class_def = class_of_src(o.class_def);
            if (o.class_def < 0) return -1;
        }
        if (o.element.type == BinType::Class) o.element.library = library(o.element.library);
        objects.push_back(std::move(o));
        copied[i] = static_cast<int>(objects.size()) - 1;
        if (ids.size() < objects.size()) ids.resize(objects.size(), 0); // new ids when written
        for (const Value& v : src.objects[static_cast<std::size_t>(i)].values) {
            if (v.kind == Value::Kind::Object && v.object >= 0) todo.push_back(v.object);
        }
    }
    for (const auto& [from, to] : copied) {
        (void)from;
        for (Value& v : objects[static_cast<std::size_t>(to)].values) {
            if (v.kind == Value::Kind::Object && v.object >= 0) v.object = copied[v.object];
        }
    }
    return copied[object];
}

// ---- read / write -----------------------------------------------------------------------

bool read(const std::uint8_t* data, std::size_t size, Document* out, std::string* error) {
    *out = Document{};
    Parser parser{Reader{data, data + size, error}, out, {}, {}, {}, {}, {}, 0};
    if (!parser.run()) return false;
    out->ids = parser.object_ids;
    out->top_order = parser.top_order;
    return true;
}

void write(const Document& doc, std::vector<std::uint8_t>* out) {
    out->clear();
    Writer w{doc, *out, {}, {}, {}, {}};
    // Ids: the source's, new objects (id 0) after the largest.
    w.ids.assign(doc.objects.size(), 0);
    std::int32_t next = 1;
    for (std::size_t i = 0; i < doc.objects.size() && i < doc.ids.size(); ++i) {
        w.ids[i] = doc.ids[i];
        if (w.ids[i] >= next) next = w.ids[i] + 1;
    }
    for (const Library& lib : doc.libraries) {
        if (lib.id >= next) next = lib.id + 1;
    }
    for (std::size_t i = 0; i < doc.objects.size(); ++i) {
        if (w.ids[i] == 0) w.ids[i] = next++;
    }
    w.written.assign(doc.objects.size(), false);
    std::vector<bool> reachable(doc.objects.size(), false);
    reach(doc, doc.root, &reachable);

    w.u8(kHeader);
    w.i32(w.ids[static_cast<std::size_t>(doc.root)]);
    w.i32(doc.header_id);
    w.i32(doc.major);
    w.i32(doc.minor);
    // The source's top-level order, then new top-level objects.
    std::vector<int> order = doc.top_order.empty() ? std::vector<int>{doc.root} : doc.top_order;
    for (std::size_t i = 0; i < doc.objects.size(); ++i) {
        const bool added = i >= doc.ids.size() || doc.ids[i] == 0;
        if (added && !doc.objects[i].inline_) order.push_back(static_cast<int>(i));
    }
    for (int i : order) {
        if (i < 0 || i >= static_cast<int>(doc.objects.size())) continue;
        if (!reachable[static_cast<std::size_t>(i)] || w.written[static_cast<std::size_t>(i)]) continue;
        w.object(i);
    }
    // Inline objects whose first reference went away but that something still
    // reaches: written at the top level.
    for (std::size_t i = 0; i < doc.objects.size(); ++i) {
        if (reachable[i] && !w.written[i]) w.object(static_cast<int>(i));
    }
    w.u8(kMessageEnd);
}

// ---- dump --------------------------------------------------------------------------------

namespace {
void dump_value(const Document& doc, const Value& v, int depth, int max_depth, std::set<int>* shown, std::string* s);

void dump_object(const Document& doc, int index, int depth, int max_depth, std::set<int>* shown, std::string* s) {
    const Object& o = doc.objects[static_cast<std::size_t>(index)];
    const std::string pad(static_cast<std::size_t>(depth) * 2, ' ');
    char buf[160];
    if (o.kind == Object::Kind::String) {
        *s += "\"" + o.text + "\"";
        return;
    }
    if (shown->count(index)) {
        std::snprintf(buf, sizeof buf, "(see #%d)", index);
        *s += buf;
        return;
    }
    shown->insert(index);
    if (o.kind == Object::Kind::Array) {
        std::snprintf(buf, sizeof buf, "#%d array[%zu]%s", index, o.values.size(), o.inline_ ? " inline" : "");
        *s += buf;
        if (depth >= max_depth) return;
        const std::size_t show = o.values.size() < 12 ? o.values.size() : 12;
        for (std::size_t k = 0; k < show; ++k) {
            *s += "\n" + pad + "  [" + std::to_string(k) + "] ";
            dump_value(doc, o.values[k], depth + 1, max_depth, shown, s);
        }
        if (show < o.values.size()) *s += "\n" + pad + "  ...";
        return;
    }
    const ClassDef& def = doc.classes[static_cast<std::size_t>(o.class_def)];
    std::snprintf(buf, sizeof buf, "#%d %s%s", index, def.name.c_str(), o.inline_ ? " inline" : "");
    *s += buf;
    if (depth >= max_depth) return;
    for (std::size_t k = 0; k < def.members.size() && k < o.values.size(); ++k) {
        *s += "\n" + pad + "  " + def.members[k] + " = ";
        dump_value(doc, o.values[k], depth + 1, max_depth, shown, s);
    }
}

void dump_value(const Document& doc, const Value& v, int depth, int max_depth, std::set<int>* shown, std::string* s) {
    if (v.kind == Value::Kind::Null) {
        *s += "null";
    } else if (v.kind == Value::Kind::Prim) {
        if (v.prim == Prim::Single || v.prim == Prim::Double) *s += std::to_string(v.d);
        else if (v.prim == Prim::String || v.prim == Prim::Decimal) *s += v.text;
        else if (v.prim == Prim::Boolean) *s += v.i ? "true" : "false";
        else *s += std::to_string(v.i);
    } else {
        dump_object(doc, v.object, depth, max_depth, shown, s);
    }
}
} // namespace

std::string dump(const Document& doc, int max_depth) {
    std::string s;
    std::set<int> shown;
    s += "libraries:";
    for (const Library& lib : doc.libraries) s += "\n  " + std::to_string(lib.id) + " " + lib.name;
    s += "\nroot: ";
    if (doc.root >= 0) dump_object(doc, doc.root, 0, max_depth, &shown, &s);
    s += "\n";
    return s;
}

} // namespace nectar::save::nrbf
