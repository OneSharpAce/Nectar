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
