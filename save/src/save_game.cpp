#include "nectar/save/save_game.h"

#include <cstdio>

namespace nectar::save {

using nrbf::Value;

bool SaveGame::load(const std::uint8_t* data, std::size_t size, std::string* error) {
    root_ = -1;
    slots_.clear();
    if (!nrbf::read(data, size, &doc_, error)) return false;
    const nrbf::ClassDef* root = doc_.class_of(doc_.root);
    if (!root || root->name != "SaveData") {
        *error = "not a HuniePop save (no SaveData)";
        return false;
    }
    const Value* files = doc_.member(doc_.root, "saveFiles");
    if (!files || files->kind != Value::Kind::Object) {
        *error = "the save has no saveFiles";
        return false;
    }
    slot_array_ = files->object;
    for (const Value& v : doc_.objects[static_cast<std::size_t>(slot_array_)].values) {
        if (v.kind == Value::Kind::Object && doc_.class_of(v.object) && doc_.class_of(v.object)->name == "SaveFile") {
            slots_.push_back(v.object);
        } else {
            slots_.push_back(-1); // the PC never writes a null slot; shown as unused
        }
    }
    root_ = doc_.root;
    if (!january_format_) repair_old_slots(); // (the January build's slots never have them)
    else strip_valentine_fields();
    return true;
}

void SaveGame::strip_valentine_fields() {
    // The January 23 build's SaveFile has none of the Valentine's update's
    // fields: a save made by a later build loses them here, as that PC
    // would drop them when it saves (its class has nowhere to keep them),
    // so January's rules always see what its own save would hold (no
    // ending shown, no Alpha Mode). Out of the slots' class layout and every
    // object of it; what only they referred to isn't written again.
    static const char* const kFields[] = {"failureDateCount", "drinksGivenOut", "chatSessionCount", "endingSceneShown",
                                          "pantiesTurnedIn", "alphaModeActive", "alphaModeWins"};
    int file_def = -1;
    for (int s : slots_) {
        if (s >= 0) file_def = doc_.objects[static_cast<std::size_t>(s)].class_def;
    }
    if (file_def < 0) return;
    nrbf::ClassDef& c = doc_.classes[static_cast<std::size_t>(file_def)];
    for (const char* name : kFields) {
        const int m = c.member_index(name);
        if (m < 0) continue;
        c.members.erase(c.members.begin() + m);
        c.types.erase(c.types.begin() + m);
        for (nrbf::Object& o : doc_.objects) {
            if (o.kind == nrbf::Object::Kind::Class && o.class_def == file_def && m < static_cast<int>(o.values.size())) {
                o.values.erase(o.values.begin() + m);
            }
        }
    }
}

bool SaveGame::january_format_ = false;

void SaveGame::repair_old_slots() {
    // The PC's check of each slot as it loads: a slot from before the game
    // kept the panties turned in (no such list) gets the fields added with
    // it, at the PC's values: three counters at 1, the ending not shown,
    // the list empty, Alpha Mode off with no wins. Here the members go into
    // the slots' class layout (and every object of it), so they're there
    // to read and write.
    using nrbf::BinType;
    using nrbf::Prim;
    int file_def = -1;
    for (int s : slots_) {
        if (s >= 0) file_def = doc_.objects[static_cast<std::size_t>(s)].class_def;
    }
    if (file_def < 0) return;
    auto needs = [&](int object) {
        const Value* p = doc_.member(object, "pantiesTurnedIn");
        return !p || p->kind != Value::Kind::Object;
    };
    bool any = false;
    for (int s : slots_) any = any || (s >= 0 && needs(s));
    if (!any) return;
    // The List<int> layout (the girls' lists use it) for the new list.
    int list_def = -1;
    std::string list_name;
    for (std::size_t c = 0; c < doc_.classes.size(); ++c) {
        if (doc_.classes[c].name.rfind("System.Collections.Generic.List`1[[System.Int32", 0) == 0) {
            list_def = static_cast<int>(c);
            list_name = doc_.classes[c].name;
        }
    }
    if (list_def < 0) return; // (no list of ints anywhere: not a save the PC wrote)
    struct Added {
        const char* name;
        nrbf::TypeInfo type;
        Value value;
    };
    nrbf::TypeInfo i32, b, list;
    i32.type = b.type = BinType::Primitive;
    i32.prim = Prim::Int32;
    b.prim = Prim::Boolean;
    list.type = BinType::SystemClass;
    list.class_name = list_name;
    const Added added[] = {{"failureDateCount", i32, Value::int32(1)},  {"drinksGivenOut", i32, Value::int32(1)},
                           {"chatSessionCount", i32, Value::int32(1)},  {"endingSceneShown", b, Value::boolean(false)},
                           {"pantiesTurnedIn", list, Value::null()},    {"alphaModeActive", b, Value::boolean(false)},
                           {"alphaModeWins", i32, Value::int32(0)}};
    auto new_list = [&]() {
        nrbf::Object arr;
        arr.kind = nrbf::Object::Kind::Array;
        arr.array_record = 15;
        arr.element.type = BinType::Primitive;
        arr.element.prim = Prim::Int32;
        arr.lengths = {0};
        doc_.objects.push_back(std::move(arr));
        const int a = static_cast<int>(doc_.objects.size()) - 1;
        nrbf::Object l;
        l.kind = nrbf::Object::Kind::Class;
        l.class_def = list_def;
        l.values = {Value::ref(a), Value::int32(0), Value::int32(0)};
        doc_.objects.push_back(std::move(l));
        if (doc_.ids.size() < doc_.objects.size()) doc_.ids.resize(doc_.objects.size(), 0); // (new ids when written)
        return static_cast<int>(doc_.objects.size()) - 1;
    };
    // Missing members: added to the layout, with a value on every object of it.
    for (const Added& a : added) {
        if (doc_.classes[static_cast<std::size_t>(file_def)].member_index(a.name) >= 0) continue;
        doc_.classes[static_cast<std::size_t>(file_def)].members.push_back(a.name);
        doc_.classes[static_cast<std::size_t>(file_def)].types.push_back(a.type);
        for (std::size_t o = 0; o < doc_.objects.size(); ++o) {
            if (doc_.objects[o].kind == nrbf::Object::Kind::Class && doc_.objects[o].class_def == file_def) {
                doc_.objects[o].values.push_back(Value::null());
            }
        }
    }
    // Each slot needing it: the PC's values.
    for (int s : slots_) {
        if (s < 0 || !needs(s)) continue;
        for (const Added& a : added) {
            const Value v = a.type.type == BinType::SystemClass ? Value::ref(new_list()) : a.value;
            if (Value* m = doc_.member(s, a.name)) *m = v;
        }
    }
}

void SaveGame::write(std::vector<std::uint8_t>* out) const { nrbf::write(doc_, out); }

// ---- A new save (four reset slots, each girl's record from her definition) ----

namespace {
// mscorlib's names as Unity's Mono writes them.
constexpr const char* kInt32 = "System.Int32, mscorlib, Version=2.0.5.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e";
std::string generic(const std::string& type, const std::vector<std::string>& args) {
    std::string s = type + "[";
    for (std::size_t i = 0; i < args.size(); ++i) s += (i ? ",[" : "[") + args[i] + "]";
    return s + "]";
}
std::string game_type(const char* name) { return std::string(name) + ", Assembly-CSharp, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null"; }
} // namespace

void SaveGame::create() {
    using nrbf::BinType;
    using nrbf::Prim;
    using nrbf::TypeInfo;
    nrbf::Document d;
    d.header_id = -1;
    d.libraries.push_back({2, "Assembly-CSharp"});
    const std::string dict_ii = "System.Collections.Generic.Dictionary`2" + generic("", {kInt32, kInt32}).substr(0);
    const std::string dict_ig = "System.Collections.Generic.Dictionary`2" + generic("", {kInt32, game_type("GirlSaveData")});
    const std::string list_msg = "System.Collections.Generic.List`1" + generic("", {game_type("MessageSaveData")});
    const std::string list_int = "System.Collections.Generic.List`1" + generic("", {kInt32});
    const std::string comparer = "System.Collections.Generic.GenericEqualityComparer`1" + generic("", {kInt32});
    const std::string kvp_ii = "System.Collections.Generic.KeyValuePair`2" + generic("", {kInt32, kInt32});
    const std::string kvp_ig = "System.Collections.Generic.KeyValuePair`2" + generic("", {kInt32, game_type("GirlSaveData")});
    auto prim = [](Prim p) {
        TypeInfo t;
        t.type = BinType::Primitive;
        t.prim = p;
        return t;
    };
    auto cls = [](const std::string& name, std::int32_t lib) {
        TypeInfo t;
        t.type = BinType::Class;
        t.class_name = name;
        t.library = lib;
        return t;
    };
    auto sys = [](const std::string& name) {
        TypeInfo t;
        t.type = BinType::SystemClass;
        t.class_name = name;
        return t;
    };
    auto prim_array = [](Prim p) {
        TypeInfo t;
        t.type = BinType::PrimitiveArray;
        t.prim = p;
        return t;
    };
    auto def = [&](const std::string& name, std::int32_t lib, std::vector<std::pair<std::string, TypeInfo>> members) {
        nrbf::ClassDef c;
        c.name = name;
        c.library = lib;
        for (auto& m : members) {
            c.members.push_back(m.first);
            c.types.push_back(m.second);
        }
        d.classes.push_back(c);
        return static_cast<int>(d.classes.size()) - 1;
    };
    const TypeInfo i32 = prim(Prim::Int32), b = prim(Prim::Boolean);
    const int c_data = def("SaveData", 2, {{"settingsMusicVol", i32}, {"settingsSoundVol", i32}, {"settingsVoiceVol", i32}, {"settingsVoice", i32},
                                           {"settingsScreenFull", b}, {"settingsScreenAspect", b}, {"settingsScreenSize", i32},
                                           {"settingsLimit", i32}, {"settingsCensored", b}, {"saveFiles", cls("SaveFile[]", 2)}});
    const int c_file = def("SaveFile", 2,
                           {{"started", b}, {"tutorialComplete", b}, {"tutorialStep", i32}, {"cellphoneUnlocked", b},
                            {"settingsDifficulty", i32}, {"settingsGender", i32}, {"totalMinutesElapsed", i32}, {"currentGirl", i32},
                            {"currentLocation", i32}, {"money", i32}, {"hunie", i32}, {"successfulDateCount", i32},
                            {"traitLevels", sys(dict_ii)}, {"inventory", cls("InventoryItemSaveData[]", 2)},
                            {"gifts", cls("InventoryItemSaveData[]", 2)}, {"dateGifts", cls("InventoryItemSaveData[]", 2)},
                            {"girls", sys(dict_ig)}, {"messages", sys(list_msg)}, {"storeGifts", cls("StoreItemSaveData[]", 2)},
                            {"storeUnique", cls("StoreItemSaveData[]", 2)}, {"storeFood", cls("StoreItemSaveData[]", 2)},
                            {"storeDrinks", cls("StoreItemSaveData[]", 2)}});
    // The Valentine's update's fields (not in the January 23 build's saves).
    if (!january_format_) {
        for (auto& m : std::vector<std::pair<std::string, TypeInfo>>{
                 {"failureDateCount", i32}, {"drinksGivenOut", i32}, {"chatSessionCount", i32}, {"endingSceneShown", b},
                 {"pantiesTurnedIn", sys(list_int)}, {"alphaModeActive", b}, {"alphaModeWins", i32}}) {
            d.classes[static_cast<std::size_t>(c_file)].members.push_back(m.first);
            d.classes[static_cast<std::size_t>(c_file)].types.push_back(m.second);
        }
    }
    const int c_dict_ii = def(dict_ii, -1, {{"Version", i32}, {"Comparer", sys(comparer)}, {"HashSize", i32}, {"KeyValuePairs", sys(kvp_ii + "[]")}});
    const int c_dict_ig = def(dict_ig, -1, {{"Version", i32}, {"Comparer", sys(comparer)}, {"HashSize", i32}, {"KeyValuePairs", sys(kvp_ig + "[]")}});
    const int c_list_msg = def(list_msg, -1, {{"_items", cls("MessageSaveData[]", 2)}, {"_size", i32}, {"_version", i32}});
    const int c_list_int = def(list_int, -1, {{"_items", prim_array(Prim::Int32)}, {"_size", i32}, {"_version", i32}});
    const int c_comparer = def(comparer, -1, {});
    const int c_kvp_ii = def(kvp_ii, -1, {{"key", i32}, {"value", i32}});
    const int c_item = def("InventoryItemSaveData", 2, {{"itemId", i32}, {"presentId", i32}});
    const int c_kvp_ig = def(kvp_ig, -1, {{"key", i32}, {"value", cls("GirlSaveData", 2)}});
    const int c_store = def("StoreItemSaveData", 2, {{"itemId", i32}, {"soldOut", b}});
    const int c_girl = def("GirlSaveData", 2,
                           {{"metStatus", i32}, {"relationshipLevel", i32}, {"appetite", i32}, {"inebriation", i32}, {"dayDated", b},
                            {"photosEarned", sys(list_int)}, {"uniqueGifts", sys(list_int)}, {"collection", sys(list_int)},
                            {"hairstyles", sys(list_int)}, {"outfits", sys(list_int)}, {"hairstyle", i32}, {"outfit", i32},
                            {"details", prim_array(Prim::Boolean)}, {"recentQuizzes", sys(list_int)}, {"recentQuestions", sys(list_int)},
                            {"gotPanties", b}, {"lovePotionUsed", b}});
    (void)def("MessageSaveData", 2, {{"messageId", i32}, {"timestamp", i32}, {"viewed", b}});

    auto add = [&](nrbf::Object o) {
        d.objects.push_back(std::move(o));
        return static_cast<int>(d.objects.size()) - 1;
    };
    auto object = [&](int class_def, std::vector<Value> values, bool inline_ = false) {
        nrbf::Object o;
        o.kind = nrbf::Object::Kind::Class;
        o.class_def = class_def;
        o.values = std::move(values);
        o.inline_ = inline_;
        return add(std::move(o));
    };
    auto array = [&](std::uint8_t record, const TypeInfo& element, std::vector<Value> values) {
        nrbf::Object o;
        o.kind = nrbf::Object::Kind::Array;
        o.array_record = record;
        o.element = element;
        o.lengths = {static_cast<std::int32_t>(values.size())};
        o.values = std::move(values);
        return add(std::move(o));
    };
    const Value v0 = Value::int32(0), f = Value::boolean(false);

    const int root = object(c_data, {});
    const int files = array(7, cls("SaveFile", 2), {});
    // Shared as Mono shares them: List<int>'s empty array and the comparer.
    int empty_ints = -1, the_comparer = -1;
    auto list_of_ints = [&](std::vector<std::int32_t> items, int size, int version) {
        int arr;
        if (items.empty()) {
            if (empty_ints < 0) empty_ints = array(15, prim(Prim::Int32), {});
            arr = empty_ints;
        } else {
            std::vector<Value> vals;
            for (std::int32_t x : items) vals.push_back(Value::int32(x));
            arr = array(15, prim(Prim::Int32), vals);
        }
        return object(c_list_int, {Value::ref(arr), Value::int32(size), Value::int32(version)});
    };
    auto comparer_ref = [&]() {
        if (the_comparer < 0) the_comparer = object(c_comparer, {});
        return Value::ref(the_comparer);
    };
    std::vector<Value> slot_refs;
    for (int s = 0; s < 4; ++s) {
        const int file = object(c_file, {});
        slot_refs.push_back(Value::ref(file));
        // traitLevels: the 8 traits, each 0 (Version and HashSize as Mono leaves them).
        std::vector<Value> pairs;
        for (int t = 0; t < 8; ++t) pairs.push_back(Value::ref(object(c_kvp_ii, {Value::int32(t), v0}, true)));
        const int traits = object(c_dict_ii, {Value::int32(17), comparer_ref(), Value::int32(12),
                                              Value::ref(array(7, sys(kvp_ii), pairs))});
        auto items = [&](int count, int class_def, std::vector<Value> fields, const char* type) {
            std::vector<Value> v;
            for (int k = 0; k < count; ++k) v.push_back(Value::ref(object(class_def, fields)));
            return array(7, cls(type, 2), v);
        };
        const int inventory = items(30, c_item, {v0, v0}, "InventoryItemSaveData");
        d.objects[static_cast<std::size_t>(d.objects[static_cast<std::size_t>(inventory)].values[0].object)].values[0] = Value::int32(289);
        d.objects[static_cast<std::size_t>(d.objects[static_cast<std::size_t>(inventory)].values[1].object)].values[0] = Value::int32(290);
        const int gifts = items(6, c_item, {v0, v0}, "InventoryItemSaveData");
        const int date_gifts = items(6, c_item, {v0, v0}, "InventoryItemSaveData");
        // girls: girl ids 1..12; the secret ones (9..12) not met.
        std::vector<Value> girl_pairs;
        for (int g = 1; g <= 12; ++g) {
            std::vector<Value> details(12, f);
            const int girl = object(c_girl, {Value::int32(g >= 9 ? 0 : 1), Value::int32(1), Value::int32(6), v0, f,
                                             Value::ref(list_of_ints({}, 0, 0)), Value::ref(list_of_ints({}, 0, 0)),
                                             Value::ref(list_of_ints({}, 0, 0)), Value::ref(list_of_ints({0, 0, 0, 0}, 1, 1)),
                                             Value::ref(list_of_ints({0, 0, 0, 0}, 1, 1)), v0, v0,
                                             Value::ref(array(15, prim(Prim::Boolean), details)),
                                             Value::ref(list_of_ints({}, 0, 0)), Value::ref(list_of_ints({}, 0, 0)), f, f});
            girl_pairs.push_back(Value::ref(object(c_kvp_ig, {Value::int32(g), Value::ref(girl)}, true)));
        }
        const int girls = object(c_dict_ig, {Value::int32(25), comparer_ref(), Value::int32(37),
                                             Value::ref(array(7, sys(kvp_ig), girl_pairs))});
        const int messages = object(c_list_msg, {Value::ref(array(7, cls("MessageSaveData", 2), {})), v0, v0});
        const int store[4] = {items(12, c_store, {v0, f}, "StoreItemSaveData"), items(12, c_store, {v0, f}, "StoreItemSaveData"),
                              items(12, c_store, {v0, f}, "StoreItemSaveData"), items(12, c_store, {v0, f}, "StoreItemSaveData")};
        d.objects[static_cast<std::size_t>(file)].values = {
                f, f, Value::int32(-1), f, Value::int32(1), v0, v0, Value::int32(9), Value::int32(5), v0, v0, v0,
                Value::ref(traits), Value::ref(inventory), Value::ref(gifts), Value::ref(date_gifts), Value::ref(girls),
                Value::ref(messages), Value::ref(store[0]), Value::ref(store[1]), Value::ref(store[2]), Value::ref(store[3])};
        if (!january_format_) {
            const int panties = list_of_ints({}, 0, 0);
            for (const Value& v : {Value::int32(1), Value::int32(1), Value::int32(1), f, Value::ref(panties), f, v0})
                d.objects[static_cast<std::size_t>(file)].values.push_back(v);
        }
    }
    d.objects[static_cast<std::size_t>(files)].values = slot_refs;
    d.objects[static_cast<std::size_t>(files)].lengths = {4};
    // The new save's settings: their defaults.
    d.objects[static_cast<std::size_t>(root)].values = {Value::int32(10), Value::int32(10), Value::int32(10), v0, f, f,
                                                        Value::int32(-1), v0, Value::boolean(true), Value::ref(files)};
    d.root = root;
    // Load it as any save: its classes and slots indexed.
    std::vector<std::uint8_t> bytes;
    nrbf::write(d, &bytes);
    std::string error;
    load(bytes.data(), bytes.size(), &error);
}

int SaveGame::int_member(int object, const char* name, int fallback) const {
    const Value* v = doc_.member(object, name);
    return v && v->kind == Value::Kind::Prim ? static_cast<int>(v->i) : fallback;
}

bool SaveGame::bool_member(int object, const char* name, bool fallback) const {
    const Value* v = doc_.member(object, name);
    return v && v->kind == Value::Kind::Prim ? v->i != 0 : fallback;
}

void SaveGame::set_int(int object, const char* name, int value) {
    if (Value* v = doc_.member(object, name); v && v->kind == Value::Kind::Prim) v->i = value;
}

void SaveGame::set_bool(int object, const char* name, bool value) {
    if (Value* v = doc_.member(object, name); v && v->kind == Value::Kind::Prim) v->i = value ? 1 : 0;
}

int SaveGame::list_count(int list) const { return list >= 0 ? int_member(list, "_size") : 0; }

int SaveGame::slot_object(int index) const {
    return index >= 0 && index < slot_count() ? slots_[static_cast<std::size_t>(index)] : -1;
}

void SaveGame::list_set(int list, const std::vector<Value>& values) {
    Value* items = doc_.member(list, "_items");
    Value* size = doc_.member(list, "_size");
    if (!items || items->kind != Value::Kind::Object || !size) return;
    if (doc_.objects[static_cast<std::size_t>(items->object)].kind != nrbf::Object::Kind::Array) return;
    // A new array of its own, never the one it points at: Mono gives every
    // empty List<T> one shared empty array (and create() does as Mono), so
    // filling that in place would fill every empty list in the save (the
    // PC's List<T> grows into a new array too).
    {
        // (Its capacity kept: assign() below sizes it as before.)
        nrbf::Object own = doc_.objects[static_cast<std::size_t>(items->object)];
        doc_.objects.push_back(std::move(own));
        if (doc_.ids.size() < doc_.objects.size()) doc_.ids.resize(doc_.objects.size(), 0); // (a new id when written)
        // (The objects may have moved: the list's members looked up again.)
        items = doc_.member(list, "_items");
        size = doc_.member(list, "_size");
        items->object = static_cast<int>(doc_.objects.size()) - 1;
    }
    nrbf::Object& a = doc_.objects[static_cast<std::size_t>(items->object)];
    // An empty slot: the element type's zero (a primitive array) or null.
    Value empty;
    if (a.element.type == nrbf::BinType::Primitive || a.array_record == 15) {
        empty.kind = Value::Kind::Prim;
        empty.prim = a.element.prim;
    }
    std::size_t capacity = a.values.size();
    while (capacity < values.size()) capacity = capacity ? capacity * 2 : 4;
    a.values.assign(capacity, empty);
    for (std::size_t i = 0; i < values.size(); ++i) a.values[i] = values[i];
    if (!a.lengths.empty()) a.lengths[0] = static_cast<std::int32_t>(capacity);
    size->i = static_cast<std::int64_t>(values.size());
    if (Value* version = doc_.member(list, "_version")) ++version->i;
}

bool SaveGame::slot_bool(int index, const char* field) const {
    const int f = slot_object(index);
    return f >= 0 && bool_member(f, field);
}

int SaveGame::slot_int(int index, const char* field, int fallback) const {
    const int f = slot_object(index);
    return f >= 0 ? int_member(f, field, fallback) : fallback;
}

void SaveGame::set_slot_int(int index, const char* field, int value) {
    const int f = slot_object(index);
    if (f >= 0) set_int(f, field, value);
}

void SaveGame::set_slot_bool(int index, const char* field, bool value) {
    const int f = slot_object(index);
    if (f >= 0) set_bool(f, field, value);
}

void SaveGame::set_girl_int(int index, int girl_id, const char* field, int value) {
    const int f = slot_object(index);
    const int girl = f >= 0 ? girl_save(f, girl_id) : -1;
    if (girl >= 0) set_int(girl, field, value);
}

void SaveGame::set_girl_bool(int index, int girl_id, const char* field, bool value) {
    const int f = slot_object(index);
    const int girl = f >= 0 ? girl_save(f, girl_id) : -1;
    if (girl >= 0) set_bool(girl, field, value);
}

void SaveGame::set_girl_details(int index, int girl_id, unsigned details) {
    const int f = slot_object(index);
    const int girl = f >= 0 ? girl_save(f, girl_id) : -1;
    if (girl < 0) return;
    Value* d = doc_.member(girl, "details");
    if (!d || d->kind != Value::Kind::Object) return;
    unsigned bit = 1;
    for (Value& v : doc_.objects[static_cast<std::size_t>(d->object)].values) {
        if (v.kind == Value::Kind::Prim) v.i = (details & bit) ? 1 : 0;
        bit <<= 1;
    }
}

void SaveGame::set_girl_list(int index, int girl_id, const char* list, const std::vector<int>& values) {
    const int f = slot_object(index);
    const int girl = f >= 0 ? girl_save(f, girl_id) : -1;
    if (girl < 0) return;
    const Value* l = doc_.member(girl, list);
    if (!l || l->kind != Value::Kind::Object) return;
    std::vector<Value> v;
    for (int x : values) v.push_back(Value::int32(x));
    list_set(l->object, v);
}

void SaveGame::set_slot_int_list(int index, const char* list, const std::vector<int>& values) {
    const int f = slot_object(index);
    const Value* l = f >= 0 ? doc_.member(f, list) : nullptr;
    if (!l || l->kind != Value::Kind::Object) return;
    std::vector<Value> v;
    for (int x : values) v.push_back(Value::int32(x));
    list_set(l->object, v);
}

void SaveGame::set_item_list(int index, const char* list, const std::vector<ItemEntry>& items) {
    const int f = slot_object(index);
    const Value* arr = f >= 0 ? doc_.member(f, list) : nullptr;
    if (!arr || arr->kind != Value::Kind::Object) return;
    const std::vector<Value> values = doc_.objects[static_cast<std::size_t>(arr->object)].values;
    for (std::size_t i = 0; i < values.size() && i < items.size(); ++i) {
        if (values[i].kind != Value::Kind::Object) continue;
        set_int(values[i].object, "itemId", items[i].item);
        set_int(values[i].object, "presentId", items[i].present);
    }
}

void SaveGame::set_store_list(int index, const char* list, const std::vector<StoreEntry>& items) {
    const int f = slot_object(index);
    const Value* arr = f >= 0 ? doc_.member(f, list) : nullptr;
    if (!arr || arr->kind != Value::Kind::Object) return;
    const std::vector<Value> values = doc_.objects[static_cast<std::size_t>(arr->object)].values;
    for (std::size_t i = 0; i < values.size() && i < items.size(); ++i) {
        if (values[i].kind != Value::Kind::Object) continue;
        set_int(values[i].object, "itemId", items[i].item);
        set_bool(values[i].object, "soldOut", items[i].sold_out);
    }
}

bool SaveGame::set_messages(int index, const std::vector<MessageEntry>& list) {
    const int f = slot_object(index);
    const Value* l = f >= 0 ? doc_.member(f, "messages") : nullptr;
    if (!l || l->kind != Value::Kind::Object) return false;
    const int messages = l->object;
    // The records there now, reused in order; new ones copied from the first,
    // or (a slot with none: a new game's) made from the texts' layout.
    std::vector<int> records;
    for (const Value* v : list_items(messages)) {
        if (v->kind == Value::Kind::Object) records.push_back(v->object);
    }
    int model = records.empty() ? -1 : records.front();
    if (model < 0 && !list.empty()) {
        model = new_message_record();
        if (model < 0) return false;
        records.push_back(model);
    }
    std::vector<Value> values;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const int record = i < records.size() ? records[i] : doc_.clone(model);
        set_int(record, "messageId", list[i].id);
        set_int(record, "timestamp", list[i].timestamp);
        set_bool(record, "viewed", list[i].viewed);
        values.push_back(Value::ref(record));
    }
    list_set(messages, values);
    return true;
}

int SaveGame::new_message_record() {
    // The texts' class: the save's own layout, or (a save written with no
    // texts at all leaves it out) the PC's, in the game's library.
    int def = -1;
    for (std::size_t c = 0; c < doc_.classes.size(); ++c) {
        if (doc_.classes[c].name == "MessageSaveData") def = static_cast<int>(c);
    }
    if (def < 0) {
        const nrbf::ClassDef* slot = slots_.empty() || slots_[0] < 0 ? nullptr : doc_.class_of(slots_[0]);
        if (!slot) return -1;
        nrbf::ClassDef d;
        d.name = "MessageSaveData";
        d.library = slot->library;
        d.members = {"messageId", "timestamp", "viewed"};
        nrbf::TypeInfo i32, b;
        i32.type = b.type = nrbf::BinType::Primitive;
        i32.prim = nrbf::Prim::Int32;
        b.prim = nrbf::Prim::Boolean;
        d.types = {i32, i32, b};
        doc_.classes.push_back(std::move(d));
        def = static_cast<int>(doc_.classes.size()) - 1;
    }
    nrbf::Object r;
    r.kind = nrbf::Object::Kind::Class;
    r.class_def = def;
    for (const nrbf::TypeInfo& t : doc_.classes[static_cast<std::size_t>(def)].types) {
        Value v;
        if (t.type == nrbf::BinType::Primitive) {
            v.kind = Value::Kind::Prim;
            v.prim = t.prim;
        }
        r.values.push_back(v);
    }
    doc_.objects.push_back(std::move(r));
    if (doc_.ids.size() < doc_.objects.size()) doc_.ids.resize(doc_.objects.size(), 0); // (a new id when written)
    return static_cast<int>(doc_.objects.size()) - 1;
}

std::vector<const Value*> SaveGame::list_items(int list) const {
    std::vector<const Value*> out;
    if (list < 0) return out;
    const Value* items = doc_.member(list, "_items");
    if (!items || items->kind != Value::Kind::Object) return out;
    const auto& values = doc_.objects[static_cast<std::size_t>(items->object)].values;
    const int size = list_count(list);
    for (int i = 0; i < size && i < static_cast<int>(values.size()); ++i) out.push_back(&values[static_cast<std::size_t>(i)]);
    return out;
}

int SaveGame::girl_save(int f, int girl_id) const {
    // The slot's girls: a Dictionary<int, girl record>, written as KeyValuePairs.
    const Value* girls = doc_.member(f, "girls");
    if (!girls || girls->kind != Value::Kind::Object) return -1;
    const Value* pairs = doc_.member(girls->object, "KeyValuePairs");
    if (!pairs || pairs->kind != Value::Kind::Object) return -1;
    for (const Value& pair : doc_.objects[static_cast<std::size_t>(pairs->object)].values) {
        if (pair.kind != Value::Kind::Object || int_member(pair.object, "key", -1) != girl_id) continue;
        const Value* v = doc_.member(pair.object, "value");
        return v && v->kind == Value::Kind::Object ? v->object : -1;
    }
    return -1;
}

std::vector<int> SaveGame::photos_earned(int index, int girl_id) const {
    std::vector<int> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const int girl = girl_save(slots_[static_cast<std::size_t>(index)], girl_id);
    if (girl < 0) return out;
    const Value* list = doc_.member(girl, "photosEarned");
    if (!list || list->kind != Value::Kind::Object) return out;
    for (const Value* v : list_items(list->object)) {
        if (v->kind == Value::Kind::Prim) out.push_back(static_cast<int>(v->i));
    }
    return out;
}

void SaveGame::trait_levels(int index, int out[kTraits]) const {
    for (int k = 0; k < kTraits; ++k) out[k] = 0;
    const int f = slot_object(index);
    const Value* dict = f >= 0 ? doc_.member(f, "traitLevels") : nullptr;
    if (!dict || dict->kind != Value::Kind::Object) return;
    const Value* pairs = doc_.member(dict->object, "KeyValuePairs");
    if (!pairs || pairs->kind != Value::Kind::Object) return;
    for (const Value& pair : doc_.objects[static_cast<std::size_t>(pairs->object)].values) {
        if (pair.kind != Value::Kind::Object) continue;
        const int key = int_member(pair.object, "key", -1);
        if (key >= 0 && key < kTraits) out[key] = int_member(pair.object, "value", 0);
    }
}

void SaveGame::set_trait_level(int index, int trait, int level) {
    const int f = slot_object(index);
    const Value* dict = f >= 0 ? doc_.member(f, "traitLevels") : nullptr;
    if (!dict || dict->kind != Value::Kind::Object) return;
    const Value* pairs = doc_.member(dict->object, "KeyValuePairs");
    if (!pairs || pairs->kind != Value::Kind::Object) return;
    for (const Value& pair : doc_.objects[static_cast<std::size_t>(pairs->object)].values) {
        if (pair.kind == Value::Kind::Object && int_member(pair.object, "key", -1) == trait) set_int(pair.object, "value", level);
    }
}

bool SaveGame::girl_look(int index, int girl_id, GirlLook* out) const {
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return false;
    const int girl = girl_save(slots_[static_cast<std::size_t>(index)], girl_id);
    if (girl < 0) return false;
    out->met_status = int_member(girl, "metStatus");
    out->hairstyle = int_member(girl, "hairstyle");
    out->outfit = int_member(girl, "outfit");
    auto ints = [&](const char* name, std::vector<int>* v) {
        v->clear();
        const Value* list = doc_.member(girl, name);
        if (!list || list->kind != Value::Kind::Object) return;
        for (const Value* x : list_items(list->object)) {
            if (x->kind == Value::Kind::Prim) v->push_back(static_cast<int>(x->i));
        }
    };
    ints("hairstyles", &out->hairstyles);
    ints("outfits", &out->outfits);
    return true;
}

std::vector<int> SaveGame::messages(int index) const {
    std::vector<int> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* list = doc_.member(slots_[static_cast<std::size_t>(index)], "messages");
    if (!list || list->kind != Value::Kind::Object) return out;
    for (const Value* v : list_items(list->object)) {
        if (v->kind == Value::Kind::Object) out.push_back(int_member(v->object, "messageId", -1));
    }
    return out;
}

std::vector<int> SaveGame::slot_int_list(int index, const char* list) const {
    std::vector<int> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* l = doc_.member(slots_[static_cast<std::size_t>(index)], list);
    if (!l || l->kind != Value::Kind::Object) return out;
    for (const Value* v : list_items(l->object)) {
        if (v->kind == Value::Kind::Prim) out.push_back(static_cast<int>(v->i));
    }
    return out;
}

bool SaveGame::girl_state(int index, int girl_id, GirlState* out) const {
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return false;
    const int girl = girl_save(slots_[static_cast<std::size_t>(index)], girl_id);
    if (girl < 0) return false;
    out->met_status = int_member(girl, "metStatus");
    out->relationship_level = int_member(girl, "relationshipLevel", 1);
    out->appetite = int_member(girl, "appetite");
    out->inebriation = int_member(girl, "inebriation");
    out->day_dated = bool_member(girl, "dayDated");
    out->love_potion_used = bool_member(girl, "lovePotionUsed");
    out->got_panties = bool_member(girl, "gotPanties");
    const Value* gifts = doc_.member(girl, "uniqueGifts");
    out->unique_gifts = gifts && gifts->kind == Value::Kind::Object ? list_count(gifts->object) : 0;
    out->unique_gift_positions.clear();
    if (gifts && gifts->kind == Value::Kind::Object) {
        for (const Value* v : list_items(gifts->object)) {
            if (v->kind == Value::Kind::Prim) out->unique_gift_positions.push_back(static_cast<int>(v->i));
        }
    }
    out->details = 0;
    if (const Value* d = doc_.member(girl, "details"); d && d->kind == Value::Kind::Object) {
        unsigned bit = 1;
        for (const Value& v : doc_.objects[static_cast<std::size_t>(d->object)].values) {
            if (v.i) out->details |= bit;
            bit <<= 1;
        }
    }
    for (const auto& [name, list] : {std::pair<const char*, std::vector<int>*>{"recentQuizzes", &out->recent_quizzes},
                                     std::pair<const char*, std::vector<int>*>{"recentQuestions", &out->recent_questions},
                                     std::pair<const char*, std::vector<int>*>{"collection", &out->collection}}) {
        list->clear();
        const Value* l = doc_.member(girl, name);
        if (!l || l->kind != Value::Kind::Object) continue;
        for (const Value* v : list_items(l->object)) list->push_back(static_cast<int>(v->i));
    }
    return true;
}

int SaveGame::inventory_count(int index) const {
    // An item slot with an item: its itemId not 0.
    int n = 0;
    for (int id : array_item_ids(index, "inventory", "itemId")) n += id != 0 ? 1 : 0;
    return n;
}

int SaveGame::store_in_stock(int index) const {
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return 0;
    const Value* arr = doc_.member(slots_[static_cast<std::size_t>(index)], "storeGifts");
    if (!arr || arr->kind != Value::Kind::Object) return 0;
    const nrbf::Object& a = doc_.objects[static_cast<std::size_t>(arr->object)];
    if (a.kind != nrbf::Object::Kind::Array) return 0;
    int n = 0;
    for (const Value& v : a.values) {
        if (v.kind == Value::Kind::Object && !bool_member(v.object, "soldOut")) ++n;
    }
    return n;
}

std::vector<int> SaveGame::array_item_ids(int index, const char* array, const char* field) const {
    std::vector<int> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* arr = doc_.member(slots_[static_cast<std::size_t>(index)], array);
    if (!arr || arr->kind != Value::Kind::Object) return out;
    const nrbf::Object& a = doc_.objects[static_cast<std::size_t>(arr->object)];
    if (a.kind != nrbf::Object::Kind::Array) return out;
    for (const Value& v : a.values) out.push_back(v.kind == Value::Kind::Object ? int_member(v.object, field, 0) : 0);
    return out;
}

std::vector<int> SaveGame::gifts(int index) const {
    std::vector<int> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* arr = doc_.member(slots_[static_cast<std::size_t>(index)], "gifts");
    if (!arr || arr->kind != Value::Kind::Object) return out;
    const nrbf::Object& a = doc_.objects[static_cast<std::size_t>(arr->object)];
    if (a.kind != nrbf::Object::Kind::Array) return out;
    for (const Value& v : a.values) {
        out.push_back(v.kind == Value::Kind::Object ? int_member(v.object, "itemId", 0) : 0);
    }
    return out;
}

std::vector<SaveGame::ItemEntry> SaveGame::item_list(int index, const char* list) const {
    std::vector<ItemEntry> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* arr = doc_.member(slots_[static_cast<std::size_t>(index)], list);
    if (!arr || arr->kind != Value::Kind::Object) return out;
    const nrbf::Object& a = doc_.objects[static_cast<std::size_t>(arr->object)];
    if (a.kind != nrbf::Object::Kind::Array) return out;
    for (const Value& v : a.values) {
        ItemEntry e;
        if (v.kind == Value::Kind::Object) {
            e.item = int_member(v.object, "itemId", 0);
            e.present = int_member(v.object, "presentId", 0);
        }
        out.push_back(e);
    }
    return out;
}

std::vector<SaveGame::StoreEntry> SaveGame::store_list(int index, const char* list) const {
    std::vector<StoreEntry> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* arr = doc_.member(slots_[static_cast<std::size_t>(index)], list);
    if (!arr || arr->kind != Value::Kind::Object) return out;
    const nrbf::Object& a = doc_.objects[static_cast<std::size_t>(arr->object)];
    if (a.kind != nrbf::Object::Kind::Array) return out;
    for (const Value& v : a.values) {
        StoreEntry e;
        if (v.kind == Value::Kind::Object) {
            e.item = int_member(v.object, "itemId", 0);
            e.sold_out = bool_member(v.object, "soldOut");
        }
        out.push_back(e);
    }
    return out;
}

std::vector<SaveGame::MessageEntry> SaveGame::message_list(int index) const {
    std::vector<MessageEntry> out;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return out;
    const Value* list = doc_.member(slots_[static_cast<std::size_t>(index)], "messages");
    if (!list || list->kind != Value::Kind::Object) return out;
    for (const Value* v : list_items(list->object)) {
        if (v->kind != Value::Kind::Object) continue;
        MessageEntry e;
        e.id = int_member(v->object, "messageId", -1);
        e.timestamp = int_member(v->object, "timestamp", 0);
        e.viewed = bool_member(v->object, "viewed");
        out.push_back(e);
    }
    return out;
}

bool SaveGame::any_started() const {
    for (int i = 0; i < slot_count(); ++i) {
        if (slot(i).started) return true;
    }
    return false;
}

SlotSummary SaveGame::slot(int index) const {
    SlotSummary s;
    if (index < 0 || index >= slot_count() || slots_[static_cast<std::size_t>(index)] < 0) return s;
    const int f = slots_[static_cast<std::size_t>(index)];
    s.started = bool_member(f, "started");
    s.gender = int_member(f, "settingsGender");
    s.difficulty = int_member(f, "settingsDifficulty");
    s.minutes = int_member(f, "totalMinutesElapsed");
    s.girl = int_member(f, "currentGirl");
    s.location = int_member(f, "currentLocation");
    s.money = int_member(f, "money");
    s.hunie = int_member(f, "hunie");
    s.percent = percent_complete(f);
    s.tutorial_complete = bool_member(f, "tutorialComplete", true);
    s.tutorial_step = int_member(f, "tutorialStep", 3);
    s.cellphone_unlocked = bool_member(f, "cellphoneUnlocked", true);
    return s;
}

// The PC's completion percent: per girl, relationship, photos, details,
// collection, outfits and hairstyles, each capped; then each sum divided.
int SaveGame::percent_complete(int f) const {
    const Value* girls = doc_.member(f, "girls");
    if (!girls || girls->kind != Value::Kind::Object) return 0;
    const Value* pairs = doc_.member(girls->object, "KeyValuePairs");
    if (!pairs || pairs->kind != Value::Kind::Object) return 0;
    auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    auto object_of = [&](int obj, const char* name) {
        const Value* v = doc_.member(obj, name);
        return v && v->kind == Value::Kind::Object ? v->object : -1;
    };
    int relationship = 0, photos = 0, details = 0, collection = 0, looks = 0;
    for (const Value& pair : doc_.objects[static_cast<std::size_t>(pairs->object)].values) {
        if (pair.kind != Value::Kind::Object) continue;
        const int girl = object_of(pair.object, "value");
        if (girl < 0) continue;
        relationship += clamp(int_member(girl, "relationshipLevel") - 1, 0, 4);
        photos += clamp(list_count(object_of(girl, "photosEarned")), 0, 4);
        const int d = object_of(girl, "details");
        if (d >= 0) {
            for (const Value& v : doc_.objects[static_cast<std::size_t>(d)].values) details += v.i ? 1 : 0;
        }
        collection += clamp(list_count(object_of(girl, "collection")), 0, 24);
        looks += clamp(list_count(object_of(girl, "outfits")) - 1, 0, 4) +
                 clamp(list_count(object_of(girl, "hairstyles")) - 1, 0, 4);
    }
    return relationship / 2 + photos / 2 + details / 6 + collection / 12 + looks / 24;
}

SavedSettings SaveGame::settings() const {
    SavedSettings s;
    if (!loaded()) return s;
    s.music_volume = int_member(root_, "settingsMusicVol", 10);
    s.sound_volume = int_member(root_, "settingsSoundVol", 10);
    s.voice_volume = int_member(root_, "settingsVoiceVol", 10);
    s.voice = int_member(root_, "settingsVoice");
    s.limit = int_member(root_, "settingsLimit");
    s.censored = bool_member(root_, "settingsCensored", true);
    return s;
}

void SaveGame::set_settings(const SavedSettings& s) {
    if (!loaded()) return;
    set_int(root_, "settingsMusicVol", s.music_volume);
    set_int(root_, "settingsSoundVol", s.sound_volume);
    set_int(root_, "settingsVoiceVol", s.voice_volume);
    set_int(root_, "settingsVoice", s.voice);
    set_int(root_, "settingsLimit", s.limit);
    set_bool(root_, "settingsCensored", s.censored);
}

bool SaveGame::erase(int index) {
    if (index < 0 || index >= slot_count()) return false;
    int unused = -1;
    for (int i = 0; i < slot_count() && unused < 0; ++i) {
        const int f = slots_[static_cast<std::size_t>(i)];
        if (i != index && f >= 0 && !bool_member(f, "started")) unused = f;
    }
    int copy = -1;
    if (unused >= 0) {
        copy = doc_.clone(unused);
    } else {
        // Every other slot in use (all four started): a blank slot as the
        // PC's reset leaves it, from a new save.
        SaveGame blank;
        blank.create();
        if (blank.slot_count() < 1) return false;
        copy = doc_.import(blank.doc_, blank.slots_[0]);
        if (copy < 0) return false;
    }
    // The copy takes the erased slot's place in the array; the old slot's
    // objects are no longer reached and aren't written.
    doc_.objects[static_cast<std::size_t>(slot_array_)].values[static_cast<std::size_t>(index)] = Value::ref(copy);
    // The PC writes each slot as its own top-level record after the array.
    doc_.objects[static_cast<std::size_t>(copy)].inline_ = false;
    slots_[static_cast<std::size_t>(index)] = copy;
    return true;
}

// ---- The PC's clock ---------------------------------------------------------------

namespace {
constexpr int kMinutesPerDay = 1440;
int day_minutes(int minutes) { return minutes % kMinutesPerDay; }
int calendar_day_raw(int minutes, bool night_same_day) {
    int day = minutes / kMinutesPerDay + 1;
    if (night_same_day && daytime(minutes) == Daytime::Night) --day;
    return day;
}
} // namespace

Daytime daytime(int minutes) {
    const int m = day_minutes(minutes);
    if (m < 360) return Daytime::Night;
    if (m < 720) return Daytime::Morning;
    if (m < 1080) return Daytime::Afternoon;
    return Daytime::Evening;
}

int calendar_day(int minutes, bool night_same_day) {
    int day = calendar_day_raw(minutes, night_same_day);
    while (day > 30) day -= 30;
    return day;
}

int weekday(int minutes, bool night_same_day) {
    const int w = (calendar_day_raw(minutes, night_same_day) - 1) % 7;
    return w >= 0 ? w : 6; // the PC's fallback is Sunday
}

const char* daytime_text(Daytime d) {
    switch (d) {
        case Daytime::Morning: return "Morning";
        case Daytime::Afternoon: return "Afternoon";
        case Daytime::Evening: return "Evening";
        case Daytime::Night: return "Night";
    }
    return "";
}

std::string date_text(int minutes) {
    static const char* const kDays[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    std::string text = kDays[weekday(minutes, true)];
    const int day = calendar_day(minutes, true);
    if (day > 0) {
        char buf[16];
        std::snprintf(buf, sizeof buf, " %02d", day);
        text += buf;
    }
    return text;
}

} // namespace nectar::save
