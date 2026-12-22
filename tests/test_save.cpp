// The save module (save/): BinaryFormatter graphs built here, since real
// saves are the player's own and never committed. tools/nectar-save check
// covers real files (a save must round-trip identical), tools/savecheck
// loads Nectar-written ones with .NET's BinaryFormatter.
#include "test.h"

#include "nectar/save/nrbf.h"
#include "nectar/save/save_game.h"

#include <string>
#include <vector>

using namespace nectar::save;
using nrbf::BinType;
using nrbf::Prim;
using nrbf::Value;

namespace {

nrbf::TypeInfo prim(Prim p) {
    nrbf::TypeInfo t;
    t.type = BinType::Primitive;
    t.prim = p;
    return t;
}
nrbf::TypeInfo of(BinType b) {
    nrbf::TypeInfo t;
    t.type = b;
    return t;
}

int add(nrbf::Document& d, nrbf::Object o) {
    d.objects.push_back(std::move(o));
    return static_cast<int>(d.objects.size()) - 1;
}

// A small SaveData: two SaveFiles (the first started), a string both share,
// and an object array with a run of nulls.
nrbf::Document make_save() {
    nrbf::Document d;
    d.libraries.push_back({2, "Assembly-CSharp, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null"});
    nrbf::ClassDef save_data;
    save_data.name = "SaveData";
    save_data.library = 2;
    save_data.members = {"settingsMusicVol", "settingsCensored", "saveFiles", "extras"};
    save_data.types = {prim(Prim::Int32), prim(Prim::Boolean), of(BinType::Object), of(BinType::Object)};
    nrbf::ClassDef save_file;
    save_file.name = "SaveFile";
    save_file.library = 2;
    save_file.members = {"started", "money", "totalMinutesElapsed", "note"};
    save_file.types = {prim(Prim::Boolean), prim(Prim::Int32), prim(Prim::Int32), of(BinType::String)};
    d.classes = {save_data, save_file};

    nrbf::Object root;
    root.class_def = 0;
    d.root = add(d, root);
    nrbf::Object shared;
    shared.kind = nrbf::Object::Kind::String;
    shared.inline_ = true;
    shared.text = "shared note";
    const int note = add(d, shared);
    auto file = [&](bool started, int money) {
        nrbf::Object f;
        f.class_def = 1;
        f.values = {Value::boolean(started), Value::int32(money), Value::int32(started ? 150120 : 0), Value::ref(note)};
        return add(d, f);
    };
    const int f0 = file(true, 99999);
    const int f1 = file(false, 0);
    nrbf::Object files;
    files.kind = nrbf::Object::Kind::Array;
    files.array_record = 16;
    files.lengths = {2};
    files.values = {Value::ref(f0), Value::ref(f1)};
    const int files_index = add(d, files);
    nrbf::Object extras;
    extras.kind = nrbf::Object::Kind::Array;
    extras.array_record = 16;
    extras.lengths = {5};
    extras.values = {Value::null(), Value::null(), Value::null(), Value::ref(note), Value::null()};
    const int extras_index = add(d, extras);
    d.objects[static_cast<std::size_t>(d.root)].values = {Value::int32(7), Value::boolean(true), Value::ref(files_index),
                                                          Value::ref(extras_index)};
    return d;
}

} // namespace

TEST(nrbf_written_graph_reads_back_and_rewrites_identically) {
    std::vector<std::uint8_t> first, second;
    nrbf::write(make_save(), &first);
    nrbf::Document read;
    std::string error;
    CHECK(nrbf::read(first.data(), first.size(), &read, &error));
    CHECK(read.class_of(read.root) && read.class_of(read.root)->name == "SaveData");
    CHECK_EQ(read.member(read.root, "settingsMusicVol")->i, 7);
    // The null run and the shared string survive.
    const Value* extras = read.member(read.root, "extras");
    CHECK(extras && extras->kind == Value::Kind::Object);
    const nrbf::Object& arr = read.objects[static_cast<std::size_t>(extras->object)];
    CHECK_EQ(arr.values.size(), 5u);
    CHECK(arr.values[0].kind == Value::Kind::Null && arr.values[2].kind == Value::Kind::Null);
    CHECK(arr.values[3].kind == Value::Kind::Object);
    nrbf::write(read, &second);
    CHECK(first == second);
}

TEST(nrbf_rejects_what_is_not_binaryformatter) {
    const std::uint8_t junk[] = {'P', 'K', 3, 4, 0, 0};
    nrbf::Document d;
    std::string error;
    CHECK(!nrbf::read(junk, sizeof junk, &d, &error));
    CHECK(!error.empty());
    std::vector<std::uint8_t> bytes;
    nrbf::write(make_save(), &bytes);
    bytes.resize(bytes.size() / 2); // cut short
    CHECK(!nrbf::read(bytes.data(), bytes.size(), &d, &error));
}

TEST(save_game_slots_settings_and_erase) {
    std::vector<std::uint8_t> bytes;
    nrbf::write(make_save(), &bytes);
    SaveGame game;
    std::string error;
    CHECK(game.load(bytes.data(), bytes.size(), &error));
    CHECK_EQ(game.slot_count(), 2);
    CHECK(game.slot(0).started);
    CHECK_EQ(game.slot(0).money, 99999);
    CHECK(!game.slot(1).started);
    CHECK(game.any_started());
    CHECK_EQ(game.settings().music_volume, 7);

    SavedSettings s = game.settings();
    s.music_volume = 3;
    s.censored = false;
    game.set_settings(s);
    // Erase: the slot becomes a copy of the unused one; the shared string
    // stays one object.
    CHECK(game.erase(0));
    CHECK(!game.slot(0).started);
    CHECK_EQ(game.slot(0).money, 0);
    CHECK(!game.any_started());
    std::vector<std::uint8_t> out;
    game.write(&out);
    SaveGame again;
    CHECK(again.load(out.data(), out.size(), &error));
    CHECK(!again.slot(0).started);
    CHECK_EQ(again.settings().music_volume, 3);
    CHECK(!again.settings().censored);
    int strings = 0;
    for (const nrbf::Object& o : again.document().objects) strings += o.kind == nrbf::Object::Kind::String ? 1 : 0;
    CHECK_EQ(strings, 1);
}

TEST(save_game_erase_with_every_slot_in_use) {
    // All four started (a 3DS save): the erased slot comes from a
    // new save's blank one; the others keep their data.
    SaveGame game;
    game.create();
    for (int s = 0; s < 4; ++s) {
        game.set_slot_bool(s, "started", true);
        game.set_slot_int(s, "money", 100 + s);
    }
    CHECK(game.erase(2));
    CHECK(!game.slot(2).started);
    CHECK_EQ(game.slot(2).money, 0);
    std::vector<std::uint8_t> out;
    game.write(&out);
    SaveGame again;
    std::string error;
    CHECK(again.load(out.data(), out.size(), &error));
    CHECK_EQ(again.slot_count(), 4);
    for (int s = 0; s < 4; ++s) CHECK_EQ(again.slot(s).started, s != 2);
    CHECK_EQ(again.slot(3).money, 103);
    CHECK_EQ(again.slot(2).money, 0);
    // The blank slot is a whole one: written again, it reads the same.
    std::vector<std::uint8_t> twice;
    again.write(&twice);
    CHECK(twice == out);
}

TEST(save_game_lists_never_share_an_array) {
    // Every empty List<int> in a new save points at one shared empty array,
    // as Mono writes them: filling one must not fill the others (else the
    // photos earned are lost to the next list set).
    SaveGame game;
    game.create();
    game.set_girl_list(0, 1, "photosEarned", {2});
    game.set_girl_list(0, 2, "photosEarned", {0, 1});
    game.set_girl_list(0, 2, "uniqueGifts", {300});
    std::vector<std::uint8_t> out;
    game.write(&out);
    SaveGame again;
    std::string error;
    CHECK(again.load(out.data(), out.size(), &error));
    CHECK(again.photos_earned(0, 1) == std::vector<int>{2});
    CHECK(again.photos_earned(0, 2) == (std::vector<int>{0, 1}));
    CHECK(again.photos_earned(0, 3).empty());
    CHECK(again.photos_earned(1, 1).empty());
    SaveGame::GirlState st;
    CHECK(again.girl_state(0, 2, &st));
    CHECK_EQ(st.unique_gifts, 1);
    CHECK(again.girl_state(0, 1, &st));
    CHECK_EQ(st.unique_gifts, 0);
}

TEST(save_game_clock_text_follows_the_pc) {
    // 150120 minutes: day 105 (wraps to 15), minute 360 of it: morning, Sunday.
    CHECK(daytime(150120) == Daytime::Morning);
    CHECK_EQ(calendar_day(150120, true), 15);
    CHECK_EQ(weekday(150120, true), 6);
    CHECK(date_text(150120) == "Sunday 15");
    // Night counts as the day before.
    CHECK(daytime(1440) == Daytime::Night);
    CHECK_EQ(calendar_day(1440, true), 1);
    CHECK(date_text(0) == "Sunday");
}

namespace {

// A made-up save in HuniePop3DS's format (HPBF1): a builder for its values.
struct Hpbf {
    std::vector<std::uint8_t> b;
    void name(const char* s) {
        b.push_back(static_cast<std::uint8_t>(std::string(s).size()));
        for (const char* p = s; *p; ++p) b.push_back(static_cast<std::uint8_t>(*p));
    }
    void i32(std::int32_t v) {
        for (int k = 0; k < 4; ++k) b.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(v) >> (8 * k)) & 0xff));
    }
    void integer(std::int32_t v) {
        b.push_back(0x02);
        i32(v);
    }
    void boolean(bool v) {
        b.push_back(0x01);
        b.push_back(v ? 1 : 0);
    }
    void object(std::uint8_t tag, const char* type, int fields) {
        b.push_back(tag);
        name(type);
        i32(fields);
    }
    void field(const char* n) { name(n); }
};

std::vector<std::uint8_t> make_hpbf() {
    Hpbf h;
    for (char c : std::string("HPBF1")) h.b.push_back(static_cast<std::uint8_t>(c));
    h.object(0x10, "SaveData", 3);
    h.field("settingsMusicVol");
    h.integer(4);
    h.field("settingsCensored");
    h.boolean(false);
    h.field("saveFiles");
    h.b.push_back(0x08);
    h.name("SaveFile");
    h.i32(1); // one slot: the rest stay as a new save's
    h.object(0x09, "SaveFile", 6);
    h.field("started");
    h.boolean(true);
    h.field("money");
    h.integer(1234);
    h.field("traitLevels"); // dict<int, int>: trait 2 at level 5
    h.b.push_back(0x0F);
    h.name("System.Int32");
    h.name("System.Int32");
    h.i32(1);
    h.integer(2);
    h.integer(5);
    h.field("girls"); // dict<int, girl>: girl 3's level and photos
    h.b.push_back(0x0F);
    h.name("System.Int32");
    h.name("GirlSaveData");
    h.i32(1);
    h.integer(3);
    h.object(0x09, "GirlSaveData", 2);
    h.field("relationshipLevel");
    h.integer(4);
    h.field("photosEarned");
    h.b.push_back(0x0A);
    h.name("System.Int32");
    h.i32(2);
    h.integer(1);
    h.integer(0);
    h.field("messages"); // two texts, into a list a new save has empty
    h.b.push_back(0x0A);
    h.name("MessageSaveData");
    h.i32(2);
    for (int m = 0; m < 2; ++m) {
        h.object(0x09, "MessageSaveData", 3);
        h.field("messageId");
        h.integer(10 + m);
        h.field("timestamp");
        h.integer(600 * m);
        h.field("viewed");
        h.boolean(m == 0);
    }
    h.field("noSuchField"); // not in the PC's save: left out, counted
    h.integer(7);
    return h.b;
}

} // namespace

TEST(save_game_converts_a_huniepop3ds_save) {
    const std::vector<std::uint8_t> in = make_hpbf();
    CHECK(SaveGame::is_hpbf(in.data(), in.size()));
    SaveGame game;
    std::string error;
    int dropped = -1;
    CHECK(game.load_hpbf(in.data(), in.size(), &error, &dropped));
    CHECK_EQ(dropped, 1);
    // Written as the PC's format and read back as any save.
    std::vector<std::uint8_t> out;
    game.write(&out);
    CHECK(!SaveGame::is_hpbf(out.data(), out.size()));
    SaveGame pc;
    CHECK(pc.load(out.data(), out.size(), &error));
    CHECK_EQ(pc.slot_count(), 4);
    CHECK(pc.slot(0).started);
    CHECK_EQ(pc.slot(0).money, 1234);
    CHECK(!pc.slot(1).started);
    CHECK_EQ(pc.settings().music_volume, 4);
    CHECK(!pc.settings().censored);
    CHECK_EQ(pc.settings().sound_volume, 10); // (not in the file: a new save's)
    int traits[SaveGame::kTraits];
    pc.trait_levels(0, traits);
    CHECK_EQ(traits[2], 5);
    CHECK_EQ(traits[1], 0);
    CHECK(pc.photos_earned(0, 3) == (std::vector<int>{1, 0}));
    SaveGame::GirlState st;
    CHECK(pc.girl_state(0, 3, &st));
    CHECK_EQ(st.relationship_level, 4);
    const std::vector<SaveGame::MessageEntry> texts = pc.message_list(0);
    CHECK_EQ(texts.size(), 2u);
    CHECK(texts.size() == 2 && texts[0].id == 10 && texts[0].viewed && texts[1].id == 11 && texts[1].timestamp == 600 &&
          !texts[1].viewed);
    // Its graph comes back identical, as a PC save's does.
    nrbf::Document d;
    CHECK(nrbf::read(out.data(), out.size(), &d, &error));
    std::vector<std::uint8_t> again;
    nrbf::write(d, &again);
    CHECK(again == out);
}

TEST(save_game_rejects_a_broken_huniepop3ds_save) {
    std::vector<std::uint8_t> in = make_hpbf();
    SaveGame game;
    std::string error;
    in.resize(in.size() - 3); // cut short
    CHECK(!game.load_hpbf(in.data(), in.size(), &error));
    CHECK(!game.loaded());
    CHECK(!error.empty());
    const std::uint8_t pc_save[] = {0, 1, 0, 0, 0};
    CHECK(!SaveGame::is_hpbf(pc_save, sizeof pc_save));
}

#include "nectar/core/save_store.h"
#include "nectar/platform/fs.h"

#include <cstdio>

TEST(save_store_offers_and_imports_a_huniepop3ds_save) {
    using nectar::core::SaveStore;
    namespace fs = nectar::fs;
    const char* other = "../HuniePop3DS/data/save/HuniePopSaveData1.game";
    const char* mine = "saves/HuniePopSaveData1.game";
    const char* copy = "saves/HuniePopSaveData1.game.HPBF1";
    auto clean = [&]() {
        fs::remove_file(other);
        fs::remove_file(mine);
        fs::remove_file(copy);
        fs::remove_file("saves/HuniePopSaveData1.game.bak");
    };
    clean();
    std::uint32_t size = 0;
    {
        // None there: nothing offered.
        SaveStore store;
        store.load();
        CHECK(!store.other_port_offer());
    }
    {
        // Its HPBF1 format: offered; imported, converted, the original kept.
        const std::vector<std::uint8_t> hpbf = make_hpbf();
        CHECK(fs::write_file(other, hpbf.data(), static_cast<std::uint32_t>(hpbf.size())));
        SaveStore store;
        store.load();
        CHECK(store.other_port_offer());
        CHECK(store.import_other_port());
        CHECK(store.game().slot(0).started);
        CHECK_EQ(store.game().slot(0).money, 1234);
        CHECK(fs::file_size(copy, &size) && size == hpbf.size());
        CHECK(fs::file_size(other, &size) && size == hpbf.size()); // (only read)
        // Written in the PC's format: the next run reads it, and with a
        // started slot of its own, nothing is offered.
        SaveStore next;
        next.load();
        CHECK(next.has_save() && next.game().slot(0).started);
        CHECK(!next.other_port_offer());
    }
    clean();
    {
        // The PC's format there: offered and taken as it is.
        SaveGame pc;
        pc.create();
        pc.set_slot_bool(1, "started", true);
        pc.set_slot_int(1, "money", 777);
        std::vector<std::uint8_t> bytes;
        pc.write(&bytes);
        CHECK(fs::write_file(other, bytes.data(), static_cast<std::uint32_t>(bytes.size())));
        SaveStore store;
        store.load();
        CHECK(store.other_port_offer());
        CHECK(store.import_other_port());
        CHECK(store.game().slot(1).started);
        CHECK_EQ(store.game().slot(1).money, 777);
        CHECK(!fs::file_size(copy, &size)); // (no HPBF1 original to keep)
    }
    clean();
    {
        // A save with no started slot isn't worth offering.
        SaveGame empty;
        empty.create();
        std::vector<std::uint8_t> bytes;
        empty.write(&bytes);
        CHECK(fs::write_file(other, bytes.data(), static_cast<std::uint32_t>(bytes.size())));
        SaveStore store;
        store.load();
        CHECK(!store.other_port_offer());
    }
    clean();
}

TEST(save_game_texts_write_into_a_slot_with_none) {
    // A new save's slots have no texts (no record to copy): the first ones
    // are made from the texts' layout.
    SaveGame game;
    game.create();
    CHECK(game.set_messages(0, {{5, 30, false}, {1, 0, true}}));
    std::vector<std::uint8_t> out;
    game.write(&out);
    SaveGame again;
    std::string error;
    CHECK(again.load(out.data(), out.size(), &error));
    const std::vector<SaveGame::MessageEntry> texts = again.message_list(0);
    CHECK_EQ(texts.size(), 2u);
    CHECK(texts.size() == 2 && texts[0].id == 5 && texts[0].timestamp == 30 && !texts[0].viewed && texts[1].id == 1 &&
          texts[1].viewed);
    CHECK(again.message_list(1).empty());
}

TEST(save_game_repairs_a_slot_from_before_alpha_mode) {
    // A save from an older PC build: its slots' layout without the fields
    // Alpha Mode added. Loading gives them the PC's values.
    SaveGame game;
    game.create();
    game.set_slot_int(0, "failureDateCount", 7);
    nrbf::Document& d = game.document();
    int file_def = -1;
    for (std::size_t c = 0; c < d.classes.size(); ++c) {
        if (d.classes[c].name == "SaveFile") file_def = static_cast<int>(c);
    }
    CHECK(file_def >= 0);
    const char* gone[] = {"failureDateCount", "drinksGivenOut", "chatSessionCount", "endingSceneShown",
                          "pantiesTurnedIn",  "alphaModeActive", "alphaModeWins"};
    for (const char* name : gone) {
        nrbf::ClassDef& c = d.classes[static_cast<std::size_t>(file_def)];
        const int k = c.member_index(name);
        CHECK(k >= 0);
        c.members.erase(c.members.begin() + k);
        c.types.erase(c.types.begin() + k);
        for (nrbf::Object& o : d.objects) {
            if (o.kind == nrbf::Object::Kind::Class && o.class_def == file_def) o.values.erase(o.values.begin() + k);
        }
    }
    std::vector<std::uint8_t> old;
    game.write(&old);
    SaveGame loaded;
    std::string error;
    CHECK(loaded.load(old.data(), old.size(), &error));
    for (int s = 0; s < 4; ++s) {
        CHECK_EQ(loaded.slot_int(s, "failureDateCount", -5), 1);
        CHECK_EQ(loaded.slot_int(s, "drinksGivenOut", -5), 1);
        CHECK_EQ(loaded.slot_int(s, "chatSessionCount", -5), 1);
        CHECK_EQ(loaded.slot_int(s, "alphaModeWins", -5), 0);
        CHECK(!loaded.slot_bool(s, "endingSceneShown"));
        CHECK(loaded.slot_int_list(s, "pantiesTurnedIn").empty());
    }
    // Writable now, and it reads back.
    loaded.set_slot_bool(0, "endingSceneShown", true);
    loaded.set_slot_int_list(0, "pantiesTurnedIn", {3});
    std::vector<std::uint8_t> out;
    loaded.write(&out);
    SaveGame again;
    CHECK(again.load(out.data(), out.size(), &error));
    CHECK(again.slot_bool(0, "endingSceneShown"));
    CHECK(again.slot_int_list(0, "pantiesTurnedIn") == std::vector<int>{3});
    CHECK(again.slot_int_list(1, "pantiesTurnedIn").empty());

    // The January 23 build's format: that save loads without them (as
    // that PC would keep it), and a new save is made without them.
    SaveGame::set_january_format(true);
    SaveGame jan;
    CHECK(jan.load(out.data(), out.size(), &error));
    CHECK(!jan.slot_bool(0, "endingSceneShown"));
    CHECK_EQ(jan.slot_int(0, "alphaModeWins", -5), -5);
    std::vector<std::uint8_t> jan_bytes;
    jan.write(&jan_bytes);
    SaveGame fresh;
    fresh.create();
    std::vector<std::uint8_t> fresh_bytes;
    fresh.write(&fresh_bytes);
    SaveGame::set_january_format(false);
    for (const std::vector<std::uint8_t>* bytes : {&jan_bytes, &fresh_bytes}) {
        SaveGame plain; // (read as it is: 1.2.0's reading would add them back)
        SaveGame::set_january_format(true);
        CHECK(plain.load(bytes->data(), bytes->size(), &error));
        SaveGame::set_january_format(false);
        const nrbf::ClassDef* file = nullptr;
        for (const nrbf::ClassDef& c : plain.document().classes) {
            if (c.name == "SaveFile") file = &c;
        }
        CHECK(file != nullptr);
        for (const char* name : gone) CHECK(file->member_index(name) < 0);
        CHECK_EQ(plain.slot_count(), 4);
    }
    CHECK_EQ(fresh.slot_int(0, "money", -1), 0);
}
