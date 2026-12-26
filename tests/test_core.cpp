#include "test.h"

#include "nectar/core/depth_mesh.h"
#include "nectar/core/girl_depth.h"
#include "nectar/core/photo_depth.h"
#include "nectar/core/talk.h"
#include "nectar/core/version.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstring>
#include <string>

TEST(version_matches_build) {
    CHECK(std::strcmp(nectar::core::version_string(), NECTAR_VERSION_STRING) == 0);
    CHECK(std::strlen(nectar::core::version_string()) > 0);
}

TEST(headless_stops_after_max_frames) {
    namespace plat = nectar::platform;
    plat::Options options;
    options.max_frames = 3;
    CHECK(plat::init(options));
    std::uint64_t t0 = plat::now_us();
    int frames = 0;
    while (plat::keep_running() && frames < 100) {
        nectar::gfx::end_frame();
        ++frames;
    }
    CHECK_EQ(frames, 3);
    CHECK(plat::now_us() > t0); // the simulated clock advanced
    plat::shutdown();
}

TEST(fs_reads_whole_file_and_rejects_small_buffer) {
    // ctest runs in the build's tests/ folder; the root defaults to sdroot/.
    char path[256];
    std::snprintf(path, sizeof path, "%s%s", nectar::fs::root(), "fs_test.bin");
    std::FILE* f = std::fopen(path, "wb");
    if (!f) {
        // No sdroot/ here: create it is the test runner's job (tests/CMakeLists.txt).
        CHECK(f != nullptr);
        return;
    }
    std::fputs("nectar", f);
    std::fclose(f);

    std::uint32_t size = 0;
    CHECK(nectar::fs::file_size("fs_test.bin", &size));
    CHECK_EQ(size, 6u);

    char buffer[16] = {};
    std::uint32_t got = 0;
    CHECK(nectar::fs::read_file("fs_test.bin", buffer, sizeof buffer, &got));
    CHECK_EQ(got, 6u);
    CHECK(std::memcmp(buffer, "nectar", 6) == 0);

    char small[4];
    CHECK(!nectar::fs::read_file("fs_test.bin", small, sizeof small, &got));
    CHECK(!nectar::fs::read_file("missing.bin", buffer, sizeof buffer, &got));
    std::remove(path);
}

TEST(fs_finish_write_restores_a_write_stopped_before_its_rename) {
    // write_file's last two steps: the old file deleted, the new one renamed
    // from .tmp. A power cut between them leaves only the .tmp.
    const std::string full = std::string(nectar::fs::root()) + "fs_finish.bin";
    CHECK(nectar::fs::write_file("fs_finish.bin", "old", 3));
    CHECK(!nectar::fs::finish_write("fs_finish.bin")); // (the file's there: nothing to do)
    std::FILE* f = std::fopen((full + ".tmp").c_str(), "wb");
    CHECK(f != nullptr);
    if (!f) return;
    std::fputs("new!", f);
    std::fclose(f);
    std::remove(full.c_str());
    CHECK(nectar::fs::finish_write("fs_finish.bin"));
    char buffer[8] = {};
    std::uint32_t got = 0;
    CHECK(nectar::fs::read_file("fs_finish.bin", buffer, sizeof buffer, &got));
    CHECK_EQ(got, 4u);
    CHECK(std::memcmp(buffer, "new!", 4) == 0);
    CHECK(!nectar::fs::finish_write("missing.bin")); // (no file and no .tmp)
    std::remove(full.c_str());
}

#include "nectar/core/settings.h"

TEST(settings_round_trip_and_defaults) {
    using namespace nectar::core;
    std::remove((std::string(nectar::fs::root()) + "settings.txt").c_str());
    CHECK(load_settings().wide_top); // default when missing: 800px
    Settings s;
    s.wide_top = false;
    s.music_volume = 3;
    CHECK(save_settings(s));
    CHECK(!load_settings().wide_top && load_settings().music_volume == 3);
    s.wide_top = true;
    CHECK(save_settings(s)); // replaces the existing file
    CHECK(load_settings().wide_top);
    std::remove((std::string(nectar::fs::root()) + "settings.txt").c_str());
}

TEST(settings_bonus_drain_values_and_the_test_builds_bit) {
    using namespace nectar::core;
    const std::string path = std::string(nectar::fs::root()) + "settings.txt";
    std::remove(path.c_str());
    CHECK(load_settings().bonus_drain == BonusDrain::Normal); // the default: as the PC
    Settings s;
    for (BonusDrain d : {BonusDrain::Normal, BonusDrain::Half, BonusDrain::None}) {
        s.bonus_drain = d;
        CHECK(save_settings(s));
        CHECK(load_settings().bonus_drain == d);
    }
    // A test build's No Drain switch (cheats bit 8) reads as No Drain, the bit cleared.
    std::FILE* f = std::fopen(path.c_str(), "wb");
    CHECK(f != nullptr);
    if (!f) return;
    std::fputs("cheats=101\n", f);
    std::fclose(f);
    const Settings old = load_settings();
    CHECK(old.bonus_drain == BonusDrain::None);
    CHECK_EQ(old.cheats, 1u);
    std::remove(path.c_str());
}

TEST(settings_motion_values_and_old_names) {
    using namespace nectar::core;
    const std::string path = std::string(nectar::fs::root()) + "settings.txt";
    std::remove(path.c_str());
    CHECK(load_settings().motion == Motion::Auto); // the default
    Settings s;
    for (Motion m : {Motion::Off, Motion::Auto, Motion::Gyro}) {
        s.motion = m;
        CHECK(save_settings(s));
        CHECK(load_settings().motion == m);
    }
    // Before 2026-12-25 it was off / background / both: both moved ones are Auto now.
    for (const char* old : {"motion=background\n", "motion=both\n"}) {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fputs(old, f);
        std::fclose(f);
        CHECK(load_settings().motion == Motion::Auto);
    }
    std::remove(path.c_str());
}

TEST(settings_keep_hidden_menu_choices) {
    using namespace nectar::core;
    std::remove((std::string(nectar::fs::root()) + "settings.txt").c_str());
    Settings d = load_settings();
    CHECK(!d.hidden_menus_always && !d.girl_full_hair && d.cheats == 0 && d.mod == ModChoice::On); // defaults
    CHECK(!d.gift_column_left); // Gift Column: Right by default
    CHECK(!d.layers_3d);        // 3D Style: Curved by default
    Settings s;
    s.hidden_menus_always = true;
    s.girl_full_hair = true;
    s.gift_column_left = true;
    s.layers_3d = true;
    s.mod = ModChoice::Off;
    s.cheats = kCheatUnlimitedMoves | kCheatAlwaysDrunk | kCheatUnlimitedMunie;
    CHECK(save_settings(s));
    const Settings r = load_settings();
    CHECK(r.hidden_menus_always);
    CHECK(r.girl_full_hair);
    CHECK(r.gift_column_left);
    CHECK(r.layers_3d);
    CHECK(r.mod == ModChoice::Off);
    CHECK(r.cheats == s.cheats);
    std::remove((std::string(nectar::fs::root()) + "settings.txt").c_str());
}

#include "nectar/core/button_code.h"
#include "nectar/platform/input.h"

namespace {
int enter(const std::initializer_list<unsigned>& keys) {
    int m = 0;
    for (unsigned k : keys) m = nectar::core::button_code_step(m, k);
    return m;
}
} // namespace

TEST(button_code_matches_konami_sequence) {
    using namespace nectar::input;
    using nectar::core::kButtonCodeLength;
    CHECK(enter({kUp, kUp, kDown, kDown, kLeft, kRight, kLeft, kRight, kB, kA}) == kButtonCodeLength);
    // Extra ups first still count (the last two are the code's start).
    CHECK(enter({kUp, kUp, kUp, kUp, kDown, kDown, kLeft, kRight, kLeft, kRight, kB, kA}) == kButtonCodeLength);
    // A slip starts it over; then the whole code works.
    CHECK(enter({kUp, kUp, kDown, kLeft}) == 0);
    CHECK(enter({kUp, kUp, kDown, kLeft, kUp, kUp, kDown, kDown, kLeft, kRight, kLeft, kRight, kB, kA}) ==
          kButtonCodeLength);
    // Nine keys: B is part of it (the title swallows that B).
    CHECK(enter({kUp, kUp, kDown, kDown, kLeft, kRight, kLeft, kRight, kB}) == kButtonCodeLength - 1);
    CHECK(enter({kUp, kUp, kDown, kDown, kLeft, kRight, kLeft, kRight, kA}) == 0);
}

#include "nectar/core/save_store.h"

TEST(censorship_menu_writes_and_removes_patch_file) {
    using namespace nectar::core;
    const std::string patch = std::string(nectar::fs::root()) + "huniepop_uncensored_patch.game";
    const std::string save = std::string(nectar::fs::root()) + "saves/HuniePopSaveData1.game";
    std::remove(patch.c_str());
    std::remove(save.c_str());
    SaveStore store; // no save on the test root: a new one made, written with the setting
    store.load();
    CHECK(store.set_uncensored(true));
    std::uint32_t size = 1;
    CHECK(nectar::fs::file_size("huniepop_uncensored_patch.game", &size) && size == 0);
    CHECK(store.uncensor_patch() && store.uncensored());
    CHECK(store.set_uncensored(false));
    CHECK(!nectar::fs::file_size("huniepop_uncensored_patch.game", &size));
    CHECK(!store.uncensor_patch());
    CHECK(store.set_uncensored(false)); // already gone: still fine
    std::remove(save.c_str());
}

#include "nectar/core/gallery_screen.h"

TEST(gallery_reads_photos_txt) {
    using namespace nectar::core;
    const char text[] =
        "# comment\n"
        "girl 12 PhotosVenusSpriteCollection Venus Venus\n"
        "photo 0 0 -1 cg_photo_venus_1 cg_photo_thumb_venus_1\n"
        "girl 4 PhotosAudreySpriteCollection Audrey Belrose\r\n"
        "photo 0 0 12 cg_photo_audrey_3 cg_photo_thumb_audrey_3\n"
        "photo 1 2 -1 cg_photo_audrey_4_dry,cg_photo_audrey_4_wet cg_photo_thumb_audrey_4,cg_photo_thumb_audrey_4_cen\n"
        "girl 10 PhotosMomoSpriteCollection Momo -N/A-\n";
    std::vector<GalleryGirl> girls;
    CHECK(parse_gallery_photos(text, sizeof text - 1, &girls));
    CHECK_EQ(static_cast<int>(girls.size()), 3);
    CHECK_EQ(girls[0].id, 4); // id order
    CHECK(girls[0].name == "Audrey Belrose");
    CHECK(girls[1].name == "Momo");  // no placeholder surname
    CHECK(girls[2].name == "Venus"); // not "Venus Venus"
    CHECK_EQ(static_cast<int>(girls[0].photos.size()), 2);
    CHECK_EQ(girls[0].photos[0].message, 12);
    CHECK(girls[0].photos[1].has_alts && girls[0].photos[1].alt_count == 2);
    CHECK(girls[0].photos[1].full.size() == 2 && girls[0].photos[1].full[1] == "cg_photo_audrey_4_wet");
    CHECK(girls[0].photos[1].thumbs[1] == "cg_photo_thumb_audrey_4_cen");
}

TEST(gallery_adds_bonus_photos) {
    using namespace nectar::core;
    const char photos[] =
        "girl 4 PhotosAudreySpriteCollection Audrey Belrose\n"
        "photo 0 0 12 cg_photo_audrey_3 cg_photo_thumb_audrey_3\n";
    const char bonus[] = "# bonus\nbonus 4 2 cg_photo_audrey_bonus_1,cg_photo_audrey_bonus_2 cg_photo_thumb_audrey_bonus\n"
                         "bonus 99 1 x y\n";
    std::vector<GalleryGirl> girls;
    CHECK(parse_gallery_photos(photos, sizeof photos - 1, &girls));
    parse_gallery_bonus(bonus, sizeof bonus - 1, &girls);
    CHECK_EQ(static_cast<int>(girls[0].photos.size()), 2);
    const GalleryPhoto& b = girls[0].photos[1];
    CHECK(b.bonus && b.has_alts && b.alt_count == 2);
    CHECK(b.full[1] == "cg_photo_audrey_bonus_2" && b.thumbs[0] == "cg_photo_thumb_audrey_bonus");
    // A page of its own, kept with Audrey's photos, after the girls.
    const char page[] = "page 4 cg_photo_audrey_page_1 cg_photo_thumb_audrey_page_1 10th Anniversary\n";
    parse_gallery_bonus(page, sizeof page - 1, &girls);
    CHECK_EQ(static_cast<int>(girls.size()), 2);
    CHECK(girls[1].id == -1 && girls[1].name == "10th Anniversary");
    CHECK(girls[1].collection == "PhotosAudreySpriteCollection");
    CHECK(girls[1].photos.size() == 1 && girls[1].photos[0].cover && !girls[1].photos[0].has_alts);
}

// A girl's date outfits, and a location's background for a
// daytime it has none for (the PC's rule: the first listed).
#include "nectar/core/girl.h"

TEST(girls_txt_reads_date_outfits) {
    const char text[] =
        "girl 4 GirlAudreySpriteCollection Audrey\n"
        "outfit 13 Scene Girl\n"
        "outfit 14 Thottie\n"
        "date 6 3 1\n"
        "date 12 2 0\n";
    std::vector<nectar::core::GirlDef> girls;
    CHECK(nectar::core::parse_girls(text, sizeof text - 1, &girls));
    CHECK(girls.size() == 1);
    CHECK(girls[0].dates.size() == 2);
    CHECK(girls[0].dates[0].location == 6 && girls[0].dates[0].daytime == 3 && girls[0].dates[0].outfit == 1);
    CHECK(girls[0].dates[1].location == 12 && girls[0].dates[1].outfit == 0);
}

TEST(talk_txt_reads_one_girls_scenes_and_lines) {
    // Placeholder lines in talk.txt's format, two girls.
    const char text[] =
        "# test\n"
        "girl 1\n"
        "scene quiz 0\n"
        "cond 3 0 -1 -1 7 0 0\n"
        "say 0\n"
        "start 3 1 1 0\n"
        "expr 1 0 1 1 12\n"
        "voice 2.500 clip_a\n"
        "text First line\\nsecond\n"
        "endline\n"
        "options 0 1\n"
        "option Right\n"
        "trigger 5 2\n"
        "end\n"
        "option Wrong\n"
        "option2 Wrong (her)\n"
        "trigger 5 3\n"
        "end\n"
        "option Also wrong\n"
        "end\n"
        "endoptions\n"
        "branch 1\n"
        "case 2 1 0 0 4\n"
        "detail 4\n"
        "end\n"
        "case 0 0 0 0 0\n"
        "end\n"
        "endbranch\n"
        "endscene\n"
        "girl 2\n"
        "scene question 0\n"
        "say 0\n"
        "start 0 1 1 0\n"
        "text Not hers\n"
        "endline\n"
        "endscene\n"
        "hungry 9\n"
        "reactions 5\n"
        "set 0\n"
        "rline 0 1\n"
        "start 0 1 1 0\n"
        "text Hers\n"
        "endline\n"
        "rline 0 2\n"
        "start 0 1 1 0\n"
        "text The other girl's\n"
        "endline\n";
    nectar::core::TalkData d;
    std::string error;
    CHECK(nectar::core::parse_talk(text, sizeof text - 1, 1, &d, &error));
    CHECK(d.scenes.size() == 1);
    const nectar::core::TalkScene& sc = d.scenes[0];
    CHECK(sc.kind == nectar::core::TalkScene::Kind::Quiz);
    CHECK(sc.conditions.size() == 1 && sc.conditions[0].type == 3 && sc.conditions[0].detail == 7);
    CHECK(sc.steps.size() == 3);
    const nectar::core::TalkLine& ln = sc.steps[0].line;
    CHECK(ln.start.type == 3 && ln.expressions.size() == 1 && ln.expressions[0].at == 12 && ln.expressions[0].close_eyes);
    CHECK(!ln.expressions[0].eyes && ln.expressions[0].mouth);
    CHECK(ln.voice > 2.49f && ln.voice < 2.51f);
    CHECK(ln.text == "First line\nsecond");
    CHECK(sc.steps[1].kind == nectar::core::TalkStep::Kind::Options && sc.steps[1].has_best);
    CHECK(sc.steps[1].options.size() == 3 && sc.steps[1].options[1].text2 == "Wrong (her)");
    CHECK(sc.steps[1].options[0].steps.size() == 1 && sc.steps[1].options[0].steps[0].trigger == 5);
    CHECK(sc.steps[2].cases.size() == 2 && sc.steps[2].cases[0].invert && sc.steps[2].cases[0].steps[0].value == 4);
    CHECK(d.hungry == 9);
    const nectar::core::TalkReaction* r = d.reaction(5);
    CHECK(r && r->sets.size() == 1 && r->sets[0].size() == 1 && r->sets[0][0].text == "Hers");
    // A broken file says where.
    const char bad[] = "girl 1\nscene quiz 0\nsay 0\ntext x\n";
    CHECK(!nectar::core::parse_talk(bad, sizeof bad - 1, 1, &d, &error));
    CHECK(error.find("line") != std::string::npos);
}

TEST(location_background_falls_back_to_first) {
    const char text[] =
        "location 6 1 DateBackgroundCarnivalSpriteCollection 0 0 70 Corkscrew Carnival\n"
        "background 3 date_bg_carnival\n"
        "location 1 1 DateBackgroundHomeSpriteCollection 0 1 40 Your Bedroom\n"
        "background 0 home_morning\n"
        "background 1 home_morning\n"
        "background 3 home_night\n";
    std::vector<nectar::core::LocationDef> locations;
    CHECK(nectar::core::parse_locations(text, sizeof text - 1, &locations));
    CHECK(locations.size() == 2);
    CHECK(locations[0].background(0) == "date_bg_carnival"); // only night: the first for every daytime
    CHECK(locations[0].background(3) == "date_bg_carnival");
    CHECK(locations[1].background(2) == "home_morning");    // no evening: the first listed
    CHECK(locations[1].background(3) == "home_night");
    CHECK(locations[1].background_y_offset == 40);
}

// The Nude Cheats setting: saved and read back; an old
// settings.txt with the Instant Topless bit becomes Sex Start.
#include "nectar/core/settings.h"

TEST(settings_nude_cheat_round_trip_and_old_bit) {
    char path[256];
    std::snprintf(path, sizeof path, "%s%s", nectar::fs::root(), "settings.txt");
    std::FILE* f = std::fopen(path, "wb");
    if (!f) {
        CHECK(f != nullptr);
        return;
    }
    std::fputs("cheats=38\n", f); // bits 3, 4, 5: Always Full, Always Drunk, the old Instant Topless
    std::fclose(f);
    nectar::core::Settings s = nectar::core::load_settings();
    CHECK(s.nude == nectar::core::NudeCheat::SexStart);
    CHECK_EQ(s.cheats, 0x18u); // bit 5 gone
    s.nude = nectar::core::NudeCheat::Always;
    CHECK(nectar::core::save_settings(s));
    const nectar::core::Settings back = nectar::core::load_settings();
    CHECK(back.nude == nectar::core::NudeCheat::Always);
    CHECK_EQ(back.cheats, 0x18u);
    std::remove(path);
}

#include "nectar/core/girl.h"

TEST(secret_girls_follow_the_pcs_rules) {
    using nectar::core::SecretCheck;
    using nectar::core::secret_girl_due;
    bool ending = false;
    SecretCheck c;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    // Kyu: locked, at the morning-after place, any girl's panties got.
    c.kyu_locked = true;
    c.at_post_bonus = true;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    c.girls_with_panties = 1;
    CHECK_EQ(secret_girl_due(c, &ending), 1);
    CHECK(!ending);
    // The ending: with Venus there, her panties, the morning, not shown yet: Kyu comes.
    c = SecretCheck{};
    c.at_post_bonus = c.with_venus = c.venus_panties = c.morning = true;
    CHECK_EQ(secret_girl_due(c, &ending), 1);
    CHECK(ending);
    c.ending_shown = true;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    // Venus: nine of the main girls and Kyu with their panties.
    c = SecretCheck{};
    c.venus_locked = c.at_post_bonus = true;
    c.main_girls_with_panties = 8;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    c.main_girls_with_panties = 9;
    CHECK_EQ(secret_girl_due(c, &ending), 2);
    // Celeste: her place, at night, the Weird Thing held.
    c = SecretCheck{};
    c.celeste_locked = c.at_alien_place = c.night = true;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    c.has_weird_thing = true;
    CHECK_EQ(secret_girl_due(c, &ending), 3);
    c.night = false;
    c.morning = true;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    // Momo: outdoors, the bag of fish tossed.
    c = SecretCheck{};
    c.momo_locked = c.outdoor = c.tossed_fish = true;
    CHECK_EQ(secret_girl_due(c, &ending), 4);
    c.outdoor = false;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
}

TEST(secret_girls_follow_the_january_builds_rules) {
    // The January 23 build: no ending; Venus at eight of the non-secret
    // girls' panties, Kyu's not counted.
    using nectar::core::SecretCheck;
    using nectar::core::secret_girl_due;
    bool ending = false;
    SecretCheck c;
    c.january = true;
    c.at_post_bonus = c.with_venus = c.venus_panties = c.morning = true;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    CHECK(!ending);
    c = SecretCheck{};
    c.january = true;
    c.venus_locked = c.at_post_bonus = true;
    c.main_girls_with_panties = 9; // (eight of them and Kyu: not enough in January)
    c.plain_girls_with_panties = 7;
    CHECK_EQ(secret_girl_due(c, &ending), 0);
    c.plain_girls_with_panties = 8;
    CHECK_EQ(secret_girl_due(c, &ending), 2);
    // Kyu as in 1.2.0: any girl's panties.
    c = SecretCheck{};
    c.january = true;
    c.kyu_locked = c.at_post_bonus = true;
    c.girls_with_panties = 1;
    CHECK_EQ(secret_girl_due(c, &ending), 1);
}

// ---- The gallery photos' depth files (core/photo_depth.h) ----
TEST(photo_depth_parses_points_and_cells) {
    const char text[] = "# a comment\n"
                        "points 3 2 12 -2\n"
                        "0H~\n"
                        "HHH\n"
                        "cells 2\n"
                        "0 0 1 1\n"
                        "1 0 1 1\n";
    nectar::core::PhotoDepth d;
    CHECK(nectar::core::parse_photo_depth(text, sizeof text - 1, &d));
    CHECK_EQ(d.cols, 3);
    CHECK_EQ(d.rows, 2);
    CHECK(d.shift.size() == 6);
    CHECK(d.shift[0] == -2.0f);                                 // '0': the base
    CHECK(d.shift[1] == 0.0f);                                  // 'H': 24 steps up
    CHECK(d.shift[2] > 4.4f && d.shift[2] < 4.6f);              // '~': 78 steps
    CHECK(d.cells.size() == 8);
    CHECK_EQ(d.cells[4], 1);
}

TEST(photo_depth_refuses_bad_files) {
    nectar::core::PhotoDepth d;
    const char short_row[] = "points 3 2 12 -2\n0H\nHHH\ncells 1\n0 0 1 1\n";
    CHECK(!nectar::core::parse_photo_depth(short_row, sizeof short_row - 1, &d));
    const char past_edge[] = "points 3 2 12 -2\n000\n000\ncells 1\n1 0 2 1\n"; // 3 columns: 2 cells across
    CHECK(!nectar::core::parse_photo_depth(past_edge, sizeof past_edge - 1, &d));
    const char few_cells[] = "points 3 2 12 -2\n000\n000\ncells 2\n0 0 1 1\n";
    CHECK(!nectar::core::parse_photo_depth(few_cells, sizeof few_cells - 1, &d));
    CHECK(d.cols == 0 && d.shift.empty());
}

TEST(photo_depth_censored_shares_its_photo) {
    char n[64];
    nectar::core::photo_depth_name("cg_photo_aiko_4_dry_cen", n, sizeof n);
    CHECK(std::strcmp(n, "cg_photo_aiko_4_dry") == 0);
    nectar::core::photo_depth_name("cg_photo_aiko_1", n, sizeof n);
    CHECK(std::strcmp(n, "cg_photo_aiko_1") == 0);
}

// ---- Depth meshes: the merge and gap-free triangles (core/depth_mesh.h) ----
TEST(depth_mesh_merges_flat_and_keeps_bumps) {
    // 5 x 3 points: flat but for a bump at (3, 1).
    float shift[15] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    std::vector<std::uint16_t> cells;
    nectar::core::merge_depth_cells(5, 3, shift, 1.0f / 8, &cells);
    // Cells cover the 4 x 2 grid once.
    int area = 0;
    for (std::size_t k = 0; k + 3 < cells.size(); k += 4) area += cells[k + 2] * cells[k + 3];
    CHECK_EQ(area, 8);
    CHECK(cells.size() / 4 < 8); // (the flat part merged)
    nectar::core::DepthMeshBuild m;
    CHECK(nectar::core::build_depth_mesh(5, 3, shift, cells.data(), static_cast<int>(cells.size() / 4), &m));
    CHECK(m.indices.size() % 3 == 0);
    // Every point a cell touches on its edge is in some triangle (no T-junction gap).
    std::vector<bool> used(m.points.size(), false);
    for (std::uint16_t i : m.indices) used[i] = true;
    for (bool u : used) CHECK(u);
}

TEST(depth_mesh_one_cell_is_two_triangles) {
    float shift[4] = {0, 1, 2, 3};
    const std::uint16_t cells[4] = {0, 0, 1, 1};
    nectar::core::DepthMeshBuild m;
    CHECK(nectar::core::build_depth_mesh(2, 2, shift, cells, 1, &m));
    CHECK_EQ(static_cast<int>(m.points.size()), 4);
    CHECK_EQ(static_cast<int>(m.indices.size()), 6);
    CHECK(m.points[3].s == 1.0f && m.points[3].t == 1.0f && m.points[3].shift == 3.0f);
    const std::uint16_t past[4] = {1, 0, 1, 1}; // (past the grid's edge)
    CHECK(!nectar::core::build_depth_mesh(2, 2, shift, past, 1, &m));
}

// ---- The girls' depth files (core/girl_depth.h) ----
TEST(girl_depth_parses_and_composes) {
    const char text[] = "# a comment\n"
                        "girl-depth 1\n"
                        "grid 10 20 12.5 4 3\n"
                        "shift 0.5 1.6 2.5\n"
                        "patch body 0 0 4 3\n"
                        "0000\n"
                        "0<<0\n"
                        "0000\n"
                        "patch outfit_1 1 1 2 2\n"
                        "x.\n"
                        "..\n";
    nectar::core::GirlDepth d;
    CHECK(nectar::core::parse_girl_depth(text, sizeof text - 1, &d));
    CHECK_EQ(d.cols, 4);
    CHECK_EQ(d.rows, 3);
    CHECK(d.x0 == 10.0f && d.spacing == 12.5f);
    CHECK(d.patches.size() == 2);
    CHECK(d.patches[1].depth[1] == nectar::core::GirlDepth::kNone);
    std::vector<float> shift;
    const int both[2] = {0, 1};
    CHECK(nectar::core::compose_girl_depth(d, both, 2, &shift));
    CHECK(shift.size() == 12);
    CHECK(shift[0] == 0.5f);                  // the body's 0
    CHECK(shift[1 * 4 + 2] > 0.5f);           // the body's '<' (12 steps: 0.2)
    CHECK(shift[1 * 4 + 1] > shift[1 * 4 + 2]); // the outfit's 'x' over it
    // Eased under its nearest: never past 2.5.
    CHECK(d.shift(10.0f) <= 2.5f && d.shift(10.0f) > 2.4f);
}

TEST(girl_depth_fills_from_the_nearest_covered_point) {
    const char text[] = "girl-depth 1\ngrid 0 0 1 3 2\nshift 0 1 9\npatch a 0 0 1 1\nx\n";
    nectar::core::GirlDepth d;
    CHECK(nectar::core::parse_girl_depth(text, sizeof text - 1, &d));
    std::vector<float> shift;
    const int a[1] = {0};
    CHECK(nectar::core::compose_girl_depth(d, a, 1, &shift));
    CHECK(shift.size() == 6);
    if (shift.size() == 6) CHECK(shift[2] == shift[0] && shift[5] == shift[0]); // (across, and down)
    const int none[1] = {5};
    CHECK(!nectar::core::compose_girl_depth(d, none, 1, &shift));
}

TEST(girl_depth_refuses_bad_files) {
    nectar::core::GirlDepth d;
    const char past_edge[] = "girl-depth 1\ngrid 0 0 1 3 2\nshift 0 1 2\npatch a 2 0 2 1\n00\n";
    CHECK(!nectar::core::parse_girl_depth(past_edge, sizeof past_edge - 1, &d));
    const char short_row[] = "girl-depth 1\ngrid 0 0 1 3 2\nshift 0 1 2\npatch a 0 0 3 1\n00\n";
    CHECK(!nectar::core::parse_girl_depth(short_row, sizeof short_row - 1, &d));
    const char bad_char[] = "girl-depth 1\ngrid 0 0 1 3 2\nshift 0 1 2\npatch a 0 0 1 1\n!\n";
    CHECK(!nectar::core::parse_girl_depth(bad_char, sizeof bad_char - 1, &d));
    CHECK(d.patches.empty() && d.cols == 0);
}

TEST(photo_open_index_follows_refresh_big_photo) {
    // The PC gallery's pick as a photo opens (no alternate asked for),
    // Tiffany's 4th: dry_cen, wet_cen, dry, wet.
    nectar::core::GalleryPhoto p;
    p.full = {"dry_cen", "wet_cen", "dry", "wet"};
    p.has_alts = true;
    p.alt_count = 4;
    CHECK_EQ(nectar::core::photo_open_index(p, true, false), 0);  // censored: the first
    CHECK_EQ(nectar::core::photo_open_index(p, false, false), 3); // uncensored, male: the last
    CHECK_EQ(nectar::core::photo_open_index(p, false, true), 2);  // female: the third
    nectar::core::GalleryPhoto one;
    one.full = {"only"};
    CHECK_EQ(nectar::core::photo_open_index(one, false, false), 0); // no alternates
}
