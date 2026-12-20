// Saves in another 3DS port's format (HuniePop3DS: "HPBF1"), turned into
// the PC's. That format holds the same objects and fields as the PC's save,
// each field by name with a type tag, so a new PC save (create()) gets every
// value copied in by name.
//
// The format, as read here (little-endian; a name is a 7-bit length, as
// .NET's BinaryWriter writes it, then UTF-8):
//   "HPBF1", then the root value.
//   A value is a tag byte, then:
//     0x01 bool    one byte
//     0x02 int     int32
//     0x08 array   element type name, int32 count, count tagged values
//     0x09 object  type name, int32 field count, then each field: its name
//     0x10           and a tagged value (0x10: the same, for the root)
//     0x0A list    element type name, int32 count, count tagged values
//     0x0F dict    key type name, value type name, int32 count, then
//                  count pairs of tagged key and tagged value

#include "nectar/save/save_game.h"

#include <cstring>
#include <utility>

namespace nectar::save {

using nrbf::Value;

namespace {

constexpr char kMagic[] = "HPBF1";
constexpr std::size_t kMagicSize = 5;

struct Node {
    std::uint8_t tag = 0;
    std::int32_t i = 0;  // bool (0, 1), int
    std::string type;    // object's, array's, list's element, dict's key
    std::vector<std::pair<std::string, Node>> fields; // object
    std::vector<Node> items;                          // array, list
    std::vector<std::pair<Node, Node>> pairs;         // dict
};

struct Reader {
    const std::uint8_t* p;
    const std::uint8_t* end;
    std::string error;

    bool fail(const char* what) {
        if (error.empty()) error = what;
        p = end;
        return false;
    }
    bool need(std::size_t n) { return static_cast<std::size_t>(end - p) >= n || fail("ends early"); }
    std::uint8_t u8() { return need(1) ? *p++ : 0; }
    std::int32_t i32() {
        if (!need(4)) return 0;
        std::int32_t v;
        std::memcpy(&v, p, 4);
        p += 4;
        return v;
    }
    std::string name() {
        std::uint32_t n = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const std::uint8_t b = u8();
            n |= static_cast<std::uint32_t>(b & 0x7f) << shift;
            if (!(b & 0x80)) break;
        }
        if (n > 4096 || !need(n)) {
            fail("bad name");
            return {};
        }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
    std::int32_t count() {
        const std::int32_t n = i32();
        if (n < 0 || n > (1 << 20)) {
            fail("bad count");
            return 0;
        }
        return n;
    }

    bool value(Node* out, int depth) {
        if (depth > 32) return fail("nested too deep");
        out->tag = u8();
        switch (out->tag) {
        case 0x01: out->i = u8() != 0; return error.empty();
        case 0x02: out->i = i32(); return error.empty();
        case 0x09:
        case 0x10: {
            out->type = name();
            const std::int32_t n = count();
            for (std::int32_t k = 0; k < n && error.empty(); ++k) {
                std::string field = name();
                Node v;
                if (!value(&v, depth + 1)) break;
                out->fields.emplace_back(std::move(field), std::move(v));
            }
            return error.empty();
        }
        case 0x08:
        case 0x0A: {
            out->type = name();
            const std::int32_t n = count();
            for (std::int32_t k = 0; k < n && error.empty(); ++k) {
                Node v;
                if (!value(&v, depth + 1)) break;
                out->items.push_back(std::move(v));
            }
            return error.empty();
        }
        case 0x0F: {
            out->type = name();
            (void)name(); // the value type
            const std::int32_t n = count();
            for (std::int32_t k = 0; k < n && error.empty(); ++k) {
                Node key, v;
                if (!value(&key, depth + 1) || !value(&v, depth + 1)) break;
                out->pairs.emplace_back(std::move(key), std::move(v));
            }
            return error.empty();
        }
        default: return fail("unknown value type");
        }
    }
};

bool is_scalar(const Node& n) { return n.tag == 0x01 || n.tag == 0x02; }
bool is_object(const Node& n) { return n.tag == 0x09 || n.tag == 0x10; }

} // namespace

bool SaveGame::is_hpbf(const std::uint8_t* data, std::size_t size) {
    return size >= kMagicSize && std::memcmp(data, kMagic, kMagicSize) == 0;
}

// The file's values copied into the PC save's graph: an object's fields by
// name, arrays element by element (as long as both are), lists replaced,
// dictionaries by key. Fields, keys and elements the PC save hasn't got are
// left out; the PC save's own (create()'s) stay where the file has none.
namespace {

struct Copier {
    nrbf::Document& doc;
    std::int32_t library; // the game's classes' library
    int dropped = 0;      // values with nowhere to go

    nrbf::Object& obj(int i) { return doc.objects[static_cast<std::size_t>(i)]; }

    void scalar(const Node& src, Value* dst) {
        if (dst->kind != Value::Kind::Prim || !is_scalar(src)) {
            ++dropped;
            return;
        }
        dst->i = src.tag == 0x01 ? (src.i ? 1 : 0) : src.i;
    }

    void value(const Node& src, Value* dst) {
        if (is_scalar(src)) return scalar(src, dst);
        if (dst->kind != Value::Kind::Object) {
            ++dropped;
            return;
        }
        const int o = dst->object;
        if (is_object(src)) return object(src, o);
        if (src.tag == 0x08) return array(src, o);
        if (src.tag == 0x0A) return list(src, o);
        if (src.tag == 0x0F) return dict(src, o);
        ++dropped;
    }

    void object(const Node& src, int o) {
        if (obj(o).kind != nrbf::Object::Kind::Class) {
            ++dropped;
            return;
        }
        for (const auto& [name, v] : src.fields) {
            const Value* m = doc.member(o, name.c_str());
            if (!m) {
                ++dropped;
                continue;
            }
            // (Copied, then written back: value() may add objects, which
            // moves the graph's objects.)
            Value copy = *m;
            value(v, &copy);
            *doc.member(o, name.c_str()) = copy;
        }
    }

    void array(const Node& src, int o) {
        if (obj(o).kind != nrbf::Object::Kind::Array) {
            ++dropped;
            return;
        }
        for (std::size_t k = 0; k < src.items.size(); ++k) {
            if (k >= obj(o).values.size()) {
                ++dropped;
                continue;
            }
            Value v = obj(o).values[k]; // (copied: value() may add objects)
            value(src.items[k], &v);
            obj(o).values[k] = v;
        }
    }

    // A new record of a game class with its members' zero values (a list's
    // first records, as for the texts of a slot with none yet).
    int record(const std::string& class_name) {
        int def = -1;
        for (std::size_t c = 0; c < doc.classes.size(); ++c) {
            if (doc.classes[c].name == class_name) def = static_cast<int>(c);
        }
        if (def < 0) return -1;
        nrbf::Object r;
        r.kind = nrbf::Object::Kind::Class;
        r.class_def = def;
        for (const nrbf::TypeInfo& t : doc.classes[static_cast<std::size_t>(def)].types) {
            Value v;
            if (t.type == nrbf::BinType::Primitive) {
                v.kind = Value::Kind::Prim;
                v.prim = t.prim;
            }
            r.values.push_back(v);
        }
        doc.objects.push_back(std::move(r));
        if (doc.ids.size() < doc.objects.size()) doc.ids.resize(doc.objects.size(), 0); // (a new id when written)
        return static_cast<int>(doc.objects.size()) - 1;
    }

    void list(const Node& src, int o) {
        const Value* items = doc.member(o, "_items");
        const Value* size = doc.member(o, "_size");
        if (!items || items->kind != Value::Kind::Object || !size || size->kind != Value::Kind::Prim ||
            obj(items->object).kind != nrbf::Object::Kind::Array) {
            ++dropped;
            return;
        }
        // An array of its own (never the one it points at: Mono shares one
        // empty array between empty lists), its element type kept; records
        // made for objects.
        nrbf::Object own = obj(items->object);
        const bool prims = own.element.type == nrbf::BinType::Primitive || own.array_record == 15;
        std::vector<Value> values;
        for (const Node& n : src.items) {
            if (prims && is_scalar(n)) {
                Value v;
                v.kind = Value::Kind::Prim;
                v.prim = own.element.prim;
                v.i = n.tag == 0x01 ? (n.i ? 1 : 0) : n.i;
                values.push_back(v);
            } else if (!prims && is_object(n)) {
                const int r = record(n.type);
                if (r < 0) {
                    ++dropped;
                    continue;
                }
                object(n, r);
                values.push_back(Value::ref(r));
            } else {
                ++dropped;
            }
        }
        // As List<T> holds them: its capacity doubled from 4, nulls (or
        // zeros) past the end.
        Value empty;
        if (prims) {
            empty.kind = Value::Kind::Prim;
            empty.prim = own.element.prim;
        }
        std::size_t capacity = values.empty() ? own.values.size() : 4;
        while (capacity < values.size()) capacity *= 2;
        own.values.assign(capacity, empty);
        for (std::size_t k = 0; k < values.size(); ++k) own.values[k] = values[k];
        if (!own.lengths.empty()) own.lengths[0] = static_cast<std::int32_t>(capacity);
        own.inline_ = false;
        doc.objects.push_back(std::move(own));
        if (doc.ids.size() < doc.objects.size()) doc.ids.resize(doc.objects.size(), 0);
        doc.member(o, "_items")->object = static_cast<int>(doc.objects.size()) - 1;
        doc.member(o, "_size")->i = static_cast<std::int64_t>(values.size());
        if (Value* version = doc.member(o, "_version")) version->i = static_cast<std::int64_t>(values.size());
    }

    void dict(const Node& src, int o) {
        const Value* pairs = doc.member(o, "KeyValuePairs");
        if (!pairs || pairs->kind != Value::Kind::Object) {
            ++dropped;
            return;
        }
        const int arr = pairs->object;
        for (const auto& [key, v] : src.pairs) {
            int pair = -1;
            for (const Value& p : obj(arr).values) {
                if (p.kind != Value::Kind::Object) continue;
                const Value* k = doc.member(p.object, "key");
                if (k && k->kind == Value::Kind::Prim && is_scalar(key) && k->i == key.i) pair = p.object;
            }
            const Value* dst = pair >= 0 ? doc.member(pair, "value") : nullptr;
            if (!dst) {
                ++dropped;
                continue;
            }
            Value copy = *dst; // (written back after: value() may move the objects)
            value(v, &copy);
            *doc.member(pair, "value") = copy;
        }
    }
};

} // namespace

bool SaveGame::load_hpbf(const std::uint8_t* data, std::size_t size, std::string* error, int* dropped) {
    root_ = -1;
    slots_.clear();
    if (!is_hpbf(data, size)) {
        *error = "not an HPBF1 save";
        return false;
    }
    Reader r{data + kMagicSize, data + size, {}};
    Node root;
    if (!r.value(&root, 0)) {
        *error = "HPBF1 save: " + r.error;
        return false;
    }
    if (r.p != r.end) {
        *error = "HPBF1 save: data after its end";
        return false;
    }
    if (!is_object(root) || root.type != "SaveData") {
        *error = "HPBF1 save: not a HuniePop save (no SaveData)";
        return false;
    }
    create();
    if (!loaded()) {
        *error = "a new save couldn't be made";
        return false;
    }
    const nrbf::ClassDef* slot_def = slots_.empty() ? nullptr : doc_.class_of(slots_[0]);
    Copier c{doc_, slot_def ? slot_def->library : 2};
    // (The texts' class: a new save has no texts, so its layout isn't written.)
    bool has_message_class = false;
    for (const nrbf::ClassDef& d : doc_.classes) has_message_class = has_message_class || d.name == "MessageSaveData";
    if (!has_message_class) {
        nrbf::ClassDef d;
        d.name = "MessageSaveData";
        d.library = c.library;
        d.members = {"messageId", "timestamp", "viewed"};
        nrbf::TypeInfo i32, b;
        i32.type = b.type = nrbf::BinType::Primitive;
        i32.prim = nrbf::Prim::Int32;
        b.prim = nrbf::Prim::Boolean;
        d.types = {i32, i32, b};
        doc_.classes.push_back(std::move(d));
    }
    c.object(root, doc_.root);
    if (dropped) *dropped = c.dropped;
    // Written and read back as any save: checks the graph and indexes it.
    std::vector<std::uint8_t> bytes;
    write(&bytes);
    if (!load(bytes.data(), bytes.size(), error)) {
        *error = "HPBF1 save: the converted save doesn't read back (" + *error + ")";
        root_ = -1;
        slots_.clear();
        return false;
    }
    return true;
}

} // namespace nectar::save
