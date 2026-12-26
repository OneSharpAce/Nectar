// Main loop: the title screen (core/title_screen), the gallery and the game
// (core/location_screen) on both screens, START's menu, the frame pacing,
// and the debug overlay.
//
// Frame order: wait for vsync, update (while the GPU still draws the last
// frame), begin_frame (the GPU is done), then loads and drawing.
//
// Controls: the screens' own (title_screen.h: touch, A, D-pad, B), plus
//            START  the menu (on the missing-content notice: quit)
//            No SELECT, in any build: Luma's Rosalina menu opens with
//            L+Down+SELECT. Debug builds' on-screen overlay is set by
//            capture.txt ("overlay 1" bottom, "overlay 2" top; off without:
//            the same figures go to the log, 3dslink's terminal and
//            nectar-log.txt, every 2 s).
//
// A file capture.txt next to content/ automates input (for checking a
// build in the emulator): lines "picker N" (straight to the save picker at
// frame N), "settings N" (open Settings from the picker at frame N),
// "gallery N" (open the gallery from the picker at frame N), "continue N"
// (Continue on the picker's slot at frame N), "overlay N" (debug builds:
// the overlay, 1 bottom, 2 top), and button presses "up N",
// "down N", "left N", "right N", "a N", "b N", "l N", "r N", "y N" (that
// button pressed at frame N, e.g. to enter the hidden menus' code).

#include "nectar/core/run.h"
#include "nectar/core/game_text.h"
#include "nectar/core/save_store.h"

#include "nectar/core/debug_overlay.h"
#include "nectar/core/frame_clock.h"
#include "nectar/core/frame_stats.h"
#include "nectar/core/profile.h"
#include "nectar/core/scene.h"
#include "nectar/core/settings.h"
#include "nectar/core/sound.h"
#include "nectar/core/gallery_screen.h"
#include "nectar/core/location_screen.h"
#include "nectar/core/title_screen.h"
#include "nectar/core/version.h"
#include "nectar/formats/container.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/gfx.h"
#include "nectar/core/quit_menu.h"
#include "nectar/platform/input.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace nectar::core {
namespace {

// What the content on the SD card is to this Nectar: its
// manifest's converter version against the one this Nectar reads
// (formats::kConverterVersion), so an old Nectar (an old CIA on the HOME
// Menu) never runs on newer files, nor a new one on older files. Raise
// kConverterVersion whenever the converter's output changes in a way the
// game relies on.
enum class ContentCheck { Ok, Missing, OldNectar, OldFiles };

ContentCheck check_content(std::uint32_t* have) {
    *have = 0;
    char path[128];
    std::snprintf(path, sizeof path, "%s/manifest.bin", Scene::content_dir());
    std::uint32_t size = 0;
    if (!fs::file_size(path, &size) || size == 0) return ContentCheck::Missing;
    std::vector<std::uint8_t> bytes(size);
    std::uint32_t got = 0;
    if (!fs::read_file(path, bytes.data(), size, &got)) return ContentCheck::Missing;
    const formats::FileView view{bytes.data(), got};
    if (!view.valid(formats::kKindManifest, 1)) return ContentCheck::OldFiles; // (not a manifest this Nectar knows)
    struct Info {
        std::uint32_t converter_version, file_count;
        std::uint8_t censored_version, reserved[7];
    };
    std::size_t n = 0;
    const auto* info = static_cast<const Info*>(view.section(formats::fourcc("MANI"), sizeof(Info), &n));
    if (!info || !n) return ContentCheck::OldFiles;
    *have = info->converter_version;
    if (*have > formats::kConverterVersion) return ContentCheck::OldNectar;
    if (*have < formats::kConverterVersion) return ContentCheck::OldFiles;
    return ContentCheck::Ok;
}

// The notices in place of the title (the 3DS system font, nothing from the
// SD card): missing content (pointing to Nectar Setup.exe), and content of
// another version.
void draw_notice(gfx::Screen screen, ContentCheck kind, std::uint32_t have) {
    const gfx::Color pink{0xff, 0xe6, 0xf7, 255}, white{240, 240, 240, 255}, grey{0xb2, 0xb2, 0xb2, 255},
        dim{0x80, 0x80, 0x80, 255};
    const float w = gfx::screen_width(screen);
    auto centred = [&](float y, float size, gfx::Color c, const char* text) {
        gfx::draw_text((w - gfx::text_width(size, text)) / 2, y, size, c, text);
    };
    struct Text {
        const char *line, *grey1, *grey2, *heading;
        const char* steps[3][2];
    };
    static const Text kMissing{"HuniePop's files aren't on the SD card.", "Nectar makes them from your own copy of HuniePop,",
                               "on your PC. Nothing from the game comes with it.", "To set it up:",
                               {{"On your PC, run Nectar Setup", "from the Nectar download."},
                                {"Pick where you play and press", "Convert and Install."},
                                {"Start Nectar again.", nullptr}}};
    static const Text kOldNectar{"This Nectar is older than its files.", "They were made by a newer Nectar Setup,",
                                 "so this Nectar needs updating to match.", "To update it:",
                                 {{"HOME Menu icon: install the new", "Nectar.cia (in sd:/cias) with FBI."},
                                  {"Or start Nectar from the Homebrew", "Launcher, which runs the new one."},
                                  {"Start Nectar again.", nullptr}}};
    static const Text kOldFiles{"Nectar's files are older than this Nectar.", "They were made by an older Nectar Setup,",
                                "so they need making again.", "To update them:",
                                {{"On your PC, run Nectar Setup", "from the new Nectar download."},
                                 {"Press Convert and Install.", nullptr},
                                 {"Start Nectar again.", nullptr}}};
    const Text& t = kind == ContentCheck::OldNectar ? kOldNectar : kind == ContentCheck::OldFiles ? kOldFiles : kMissing;
    if (screen == gfx::Screen::Top) {
        gfx::fill_rect(0, 0, w, gfx::kScreenHeight, {0x2a, 0x16, 0x28, 255});
        centred(50, 30, pink, "Nectar");
        centred(102, 15, white, t.line);
        centred(128, 12, grey, t.grey1);
        centred(146, 12, grey, t.grey2);
        char v[64];
        std::snprintf(v, sizeof v, "Nectar %s", version_string());
        centred(214, 10, dim, v);
        return;
    }
    gfx::fill_rect(0, 0, w, gfx::kScreenHeight, {0x1e, 0x10, 0x1d, 255});
    gfx::draw_text(20, 14, 14, pink, t.heading);
    float y = 44;
    for (int k = 0; k < 3; ++k) {
        char n[4];
        std::snprintf(n, sizeof n, "%d.", k + 1);
        gfx::draw_text(22, y, 13, pink, n);
        gfx::draw_text(42, y, 13, white, t.steps[k][0]);
        if (t.steps[k][1]) {
            gfx::draw_text(42, y + 18, 13, white, t.steps[k][1]);
            y += 44;
        } else {
            y += 26;
        }
    }
    char foot[64];
    if (kind == ContentCheck::Missing) std::snprintf(foot, sizeof foot, "Looking for: sd:/3ds/nectar/content");
    else std::snprintf(foot, sizeof foot, "This Nectar: files v%u. Its files: v%u.", static_cast<unsigned>(formats::kConverterVersion),
                       static_cast<unsigned>(have));
    gfx::draw_text(20, 178, 11, dim, foot);
    centred(212, 12, grey, "Press START to exit");
}

enum class OverlayPlace { Bottom, Top, Off };

constexpr int kLogEveryFrames = 120;
constexpr gfx::Color kClear{0, 0, 0, 255};
constexpr int kOverlayRefreshFrames = 15; // the overlay's figures change 4 times a second

// capture.txt: when to open the picker and which buttons to press.
struct CaptureScript {
    int picker_frame = -1;
    int settings_frame = -1;
    int gallery_frame = -1;
    int continue_frame = -1;
    int overlay = 0; // debug builds: 1 the bottom, 2 the top
    static constexpr int kMaxPresses = 64;
    int press_frames[kMaxPresses] = {};
    std::uint32_t press_keys[kMaxPresses] = {};
    int press_count = 0;

    void load() {
        char text[1024];
        std::uint32_t size = 0;
        if (!fs::read_file("capture.txt", text, sizeof text - 1, &size)) return;
        text[size] = 0;
        char* p = text;
        char word[16];
        int value = 0, used = 0;
        while (std::sscanf(p, "%15s %d%n", word, &value, &used) == 2) {
            if (std::strcmp(word, "picker") == 0) picker_frame = value;
            if (std::strcmp(word, "settings") == 0) settings_frame = value;
            if (std::strcmp(word, "gallery") == 0) gallery_frame = value;
            if (std::strcmp(word, "continue") == 0) continue_frame = value;
            if (std::strcmp(word, "overlay") == 0) overlay = value;
            static const struct {
                const char* name;
                std::uint32_t key;
            } kKeys[] = {{"up", input::kUp},     {"down", input::kDown}, {"left", input::kLeft},
                         {"right", input::kRight}, {"a", input::kA},       {"b", input::kB},
                         {"l", input::kL},         {"r", input::kR},       {"y", input::kY}};
            for (const auto& k : kKeys) {
                if (std::strcmp(word, k.name) == 0 && press_count < kMaxPresses) {
                    press_frames[press_count] = value;
                    press_keys[press_count++] = k.key;
                }
            }
            p += used;
        }
    }
    std::uint32_t keys_at(int frame) const {
        std::uint32_t keys = 0;
        for (int i = 0; i < press_count; ++i) {
            if (press_frames[i] == frame) keys |= press_keys[i];
        }
        return keys;
    }
};

} // namespace

int run(const platform::Options& options) {
    namespace plat = nectar::platform;
    if (!plat::init(options)) return 1;

    const plat::Info& info = plat::info();
    plat::log("Nectar %s (%s), New model: %s, 800px top: %s%s", version_string(), info.name,
              info.is_new_model ? "yes" : "no", info.has_wide_top ? "yes" : "no",
              info.emulator == 2 ? ", in Azahar" : info.emulator == 1 ? ", in Citra" : info.emulator ? ", in an emulator" : "");

    // Static: large fixed-size state, kept off the stack.
    static FrameClock clock;
    static FrameStats stats;
    static char lines[kOverlayLines][kOverlayLineLength];
    static char status[kOverlayLineLength];
    static char error[256];
    OverlayPlace overlay = OverlayPlace::Off;

    static Settings settings;
    settings = load_settings();
    gfx::set_top_wide(settings.wide_top); // before the first frame: applies now
    plat::log("settings: screen %s", gfx::top_wide() ? "800px" : "400px");

    // The PC save (saves/ on the SD card): its settings are the PC's, its
    // censor flag follows the PC's rule.
    static SaveStore store;
    store.load();
    store.apply_uncensor_rule();
    // The save's settings taken up (at the start, and after an import).
    auto take_saved_settings = [&]() {
        if (!store.has_save()) return;
        const save::SavedSettings saved = store.game().settings();
        settings.music_volume = saved.music_volume;
        settings.sound_volume = saved.sound_volume;
        settings.voice_volume = saved.voice_volume;
        settings.voice = static_cast<VoiceMode>(saved.voice == 1 ? 1 : 0);
        settings.particles = static_cast<ParticleLimit>(saved.limit >= 0 && saved.limit <= 2 ? saved.limit : 0);
    };
    take_saved_settings();

    // The game's sounds (sound packs; played as the PC's audio plays them).
    static Sounds sounds;
    sounds.init(&settings);
    static TitleScreen title(&settings, &store);
    static GalleryScreen gallery(&settings, &store);
    title.set_sounds(&sounds);
    // The particle emitters and sprite groups (effects.txt): click bursts, ripples.
    static EffectTable effects;
    effects.load();
    title.set_effects(&effects);
    gallery.set_sounds(&sounds);
    // The game's place: a new one for each game session, so nothing of a
    // session carries into the next (Return to Title ends it, as the PC's
    // quit; Continue starts afresh).
    static std::unique_ptr<LocationScreen> location_box;
    LocationScreen* location = nullptr;
    auto fresh_location = [&]() {
        location_box.reset();
        location_box = std::make_unique<LocationScreen>(&settings, &store);
        location = location_box.get();
        location->set_effects(&effects);
        location->set_sounds(&sounds);
    };
    fresh_location();
    int game_open_slot = -1;            // Continue: the game opens with this slot
    bool location_close_pending = false;
    QuitMenu quit_menu;
    bool menu_swallow_touch = false;
    bool offer_checked = false; // HuniePop3DS's save: looked for once a run, as the picker first opens
    // The texture mod the converter found (content/mod.txt). With both
    // versions converted, the Mods choice decides where the mod's girl art
    // loads (below); with only the mod's, its art is the girls' own sheets.
    load_content_mod(Scene::content_dir());
    load_game_text(Scene::content_dir()); // (the game's interface lines, content/strings.txt)
    load_game_tables(Scene::content_dir()); // (the puzzle's number tables, content/tables.txt)
    if (content_mod().state != ContentMod::State::None) {
        plat::log("texture mod: %s%s%s (%s)", content_mod().name, content_mod().author[0] ? " by " : "", content_mod().author,
                  content_mod().state == ContentMod::State::Both ? "switchable" : "its art only");
    }
    // The mod's sheets load only for a girl's bonus-round look: the location
    // picks them (LocationScreen::open), so no scene loads them by default.
    auto apply_mod = [&]() { Scene::set_mod(""); };
    apply_mod();
    bool gallery_open_pending = false, gallery_close_pending = false;
    // The content's version first: files of another version aren't read at
    // all, the notice in place of the title.
    std::uint32_t content_have = 0;
    const ContentCheck content = check_content(&content_have);
    if (content == ContentCheck::OldNectar || content == ContentCheck::OldFiles) {
        plat::log("content: files v%u, this Nectar reads v%u: the notice shown (%s)", static_cast<unsigned>(content_have),
                  static_cast<unsigned>(formats::kConverterVersion), content == ContentCheck::OldNectar ? "Nectar older" : "files older");
    } else if (!title.load(false, error, sizeof error)) {
        plat::log("title: %s", error);
    } else {
        plat::log("title loaded: %.2f MB of textures", title.scene().texture_bytes() / 1048576.0);
    }
    // No content on the SD card (the setup not run, or its folder not copied),
    // or content of another version: the notice in place of the title.
    const bool no_content = content != ContentCheck::Ok && !title.loaded();
    if (content == ContentCheck::Missing && no_content) plat::log("no content at %s: the notice shown", Scene::content_dir());

    static CaptureScript script;
    script.load();
    if (script.press_count) plat::log("capture.txt: %d button press(es)", script.press_count);
#ifndef NDEBUG
    overlay = script.overlay == 1 ? OverlayPlace::Bottom : script.overlay == 2 ? OverlayPlace::Top : OverlayPlace::Off;
#endif

    // Reloads and texture moves wait for begin_frame: the GPU may still be
    // drawing from the textures until then.
    bool reload_pending = false;
    bool place_pending = title.loaded();
    std::uint64_t last_start = 0;
    std::uint32_t frame = 0;
    FrameSummary shown_frames = stats.summary();
    plat::MemoryStats shown_memory = plat::memory_stats();
    profile::Summary shown_profile;
    while (plat::keep_running()) {
        gfx::wait_frame();
        const std::uint64_t start = plat::now_us();
        clock.tick(start);

        input::poll();
        const input::State& in = input::state();
        // START: the menu. The missing-content notice quits at once ("Press
        // START to exit").
        const bool menu_was_open = quit_menu.is_open();
        if (!menu_was_open && (in.pressed & input::kStart)) {
            if (no_content) plat::request_quit();
            else if (location->active()) {
                if (location->menu_allowed() && quit_menu.open(&location->scene())) location->set_menu_paused(true);
            } else if (title.loaded()) {
                // The title's (and over the gallery, which keeps the title loaded).
                if (!quit_menu.open(&title.scene())) plat::log("menu: the title has no Menu* nodes (convert again)");
            }
        } else if (!menu_was_open && !offer_checked && title.loaded() && !location->active() && title.at_picker()) {
            // The picker's first time up: HuniePop3DS's save offered (when
            // Nectar has no started slot and it has one), in START's box.
            offer_checked = true;
            if (store.other_port_offer() && !quit_menu.open(&title.scene(), "Offer")) {
                plat::log("menu: the title has no Offer* nodes (convert again)");
            }
        } else if (menu_was_open) {
            const QuitMenu::Action action = quit_menu.update(in);
            if (!quit_menu.is_open()) {
                if (location->active()) location->set_menu_paused(false);
                // A touch that closed it (outside the bubble, or on a button)
                // doesn't reach the screen under it.
                menu_swallow_touch = in.touch.down;
            }
            if (action == QuitMenu::Action::ExitGame) plat::request_quit();
            if (action == QuitMenu::Action::LoadSave && store.import_other_port()) {
                take_saved_settings();
                title.save_changed();
            }
            if (action == QuitMenu::Action::NotNow) plat::log("save: HuniePop3DS's save not loaded (Not Now)");
            if (action == QuitMenu::Action::ReturnToTitle && location->active()) {
                plat::log("menu: back to the title (not saved since the last travel)");
                location_close_pending = true;
            }
        }
        // While it's up (and the frame it opens or closes) the screens stand
        // still: no update, no input (as the PC's pause, the music aside).
        const bool menu_frozen = menu_was_open || quit_menu.is_open();
        // (ZL turns pages, not the New 3DS's clock; the fast clock stays on.)
        if (static_cast<int>(frame) == script.picker_frame) title.skip_to_picker();
        if (static_cast<int>(frame) == script.settings_frame) title.open_settings();
        if (static_cast<int>(frame) == script.gallery_frame) title.open_gallery();
        if (static_cast<int>(frame) == script.continue_frame) title.open_continue();
        input::State scripted = in;
        scripted.pressed |= script.keys_at(static_cast<int>(frame));
        if (menu_swallow_touch) {
            if (in.touch.down) scripted.touch.down = false;
            else menu_swallow_touch = false;
        }
        // Motion Gyro: the gyroscope on only in the game with it chosen (it
        // draws power); its turn reaches the location's pan with the input.
        input::set_gyro(settings.motion == Motion::Gyro && location->active());
        if (menu_frozen) {
            // (Nothing: the screens wait under the menu.)
        } else if (location->active()) {
            location->update(clock.dt(), scripted);
            if (location->take_close_request()) location_close_pending = true;
            // Screen View in the phone: the mode now, the top's art between frames.
            if (location->take_screen_mode_request()) gfx::set_top_wide(settings.wide_top);
        } else if (gallery.active()) {
            gallery.update(clock.dt(), scripted);
            if (gallery.take_close_request()) gallery_close_pending = true;
        } else {
            title.update(clock.dt(), scripted);
        }
        sounds.update();
        if (title.take_reload_request()) reload_pending = true;
        if (title.take_gallery_request()) gallery_open_pending = true;
        if (const int s = title.take_game_request(); s >= 0) game_open_slot = s;
        if (reload_pending) {
            // The screen mode takes effect at begin_frame; the sheets for it
            // load after.
            gfx::set_top_wide(settings.wide_top);
        }
        title.scene().update(); // positions once per frame, for both screens
        if (gallery.active()) gallery.scene().update();
        if (location->active()) location->scene().update();

        // The overlay's figures refresh a few times a second (readable, and
        // the unchanged lines aren't laid out again).
        if (frame % kOverlayRefreshFrames == 0) {
            shown_frames = stats.summary();
            shown_memory = plat::memory_stats();
            shown_profile = profile::summary();
        }
        int line_count = 0;
        if (overlay != OverlayPlace::Off || frame % kLogEveryFrames == kLogEveryFrames - 1) {
            // The screen in front: the location's, the gallery's or the title's.
            const Scene& shown = location->active() ? location->scene() : gallery.active() ? gallery.scene() : title.scene();
            std::snprintf(status, sizeof status, "%s  tex %.1f MB  hidden %d",
                          location->active() ? "location"
                          : gallery.active() ? "gallery"
                          : title.loaded()   ? title.state_name()
                                             : "not loaded",
                          shown.texture_bytes() / 1048576.0,
                          shown.layers_covered(gfx::Screen::Top) + shown.layers_covered(gfx::Screen::Bottom));
            OverlayData d{version_string(), info.name, info.is_new_model, plat::fast_cpu(), gfx::top_wide(),
                          shown_frames, shown_memory, status, title.loaded() ? "" : error};
            line_count = format_overlay(d, lines);
            if (line_count < kOverlayLines) profile::format_overlay(shown_profile, lines[line_count++], kOverlayLineLength);
        }
        const std::uint64_t update_end = plat::now_us();

        gfx::begin_frame(); // the GPU finished the last frame
        const std::uint64_t draw_start = plat::now_us();

        if (reload_pending) {
            reload_pending = false;
            plat::log("reloading the title: screen %s", gfx::top_wide() ? "800px" : "400px");
            if (!title.load(true, error, sizeof error)) plat::log("title: %s", error);
            title.scene().update();
            place_pending = title.loaded();
        }
        // The gallery's loads and frees wait for begin_frame too.
        // The title is freed while in the game (its 16 MB) and loaded again,
        // at the save picker, on the way back.
        auto back_to_title = [&]() {
            if (!title.loaded()) {
                if (!title.load(true, error, sizeof error)) plat::log("title: %s", error);
                title.scene().update();
                place_pending = title.loaded();
            }
            title.return_from_location();
        };
        if (location_close_pending) {
            location_close_pending = false;
            location->close();
            fresh_location(); // (the session over: a new place for the next)
            // The PC's quit: what wasn't saved (since the last save point) is gone.
            store.discard_unsaved();
            back_to_title();
        }
        if (game_open_slot >= 0) {
            const int slot = game_open_slot;
            game_open_slot = -1;
            if (title.loaded()) title.unload();
            apply_mod();
            if (!location->open_game(slot, error, sizeof error)) {
                plat::log("game: %s", error);
                location->close();
                fresh_location();
                back_to_title();
            } else {
                plat::log("game opened: %.2f MB of textures", location->scene().texture_bytes() / 1048576.0);
            }
        }
        if (location->active()) location->between_frames();
        if (gallery_open_pending) {
            gallery_open_pending = false;
            if (!gallery.open(error, sizeof error)) {
                plat::log("gallery: %s", error);
                title.return_from_gallery();
            } else {
                plat::log("gallery opened: %.2f MB of textures", gallery.scene().texture_bytes() / 1048576.0);
            }
        }
        if (gallery_close_pending) {
            gallery_close_pending = false;
            gallery.close();
            title.return_from_gallery();
        }
        if (gallery.active()) gallery.between_frames();
        if (place_pending) {
            place_pending = false;
            const std::uint32_t moved = title.scene().move_hot_textures();
            plat::log("fast memory: %.2f MB of textures moved, %.2f MB free", moved / 1048576.0,
                      gfx::fast_memory_free() / 1048576.0);
        }

        // The top screen; with the 3D slider up, once for each eye, every
        // node shifted by its layout depth=.
        const float slider = gfx::stereo();
        for (int eye = 0; eye < (slider > 0 ? 2 : 1); ++eye) {
            if (eye == 0) gfx::begin_screen(gfx::Screen::Top, kClear);
            else gfx::begin_top_right(kClear);
            Scene::set_eye_shift(eye == 0 ? slider : -slider);
            if (location->active()) location->draw(gfx::Screen::Top);
            else if (gallery.active()) gallery.draw(gfx::Screen::Top);
            else if (no_content) draw_notice(gfx::Screen::Top, content, content_have);
            else title.draw(gfx::Screen::Top);
            quit_menu.draw(gfx::Screen::Top);
            if (overlay == OverlayPlace::Top) draw_overlay(gfx::Screen::Top, lines, line_count);
        }
        Scene::set_eye_shift(0);

        gfx::begin_screen(gfx::Screen::Bottom, kClear);
        if (quit_menu.is_open()) {
            // Under the menu the bottom's background alone: the place's blur
            // in the game, the title's gradient on the title and gallery.
            if (location->active()) location->scene().draw_backdrop(gfx::Screen::Bottom, location->bottom_background());
            else title.scene().draw_backdrop(gfx::Screen::Bottom, -1); // (the gallery's too: the title's gradient)
            quit_menu.draw(gfx::Screen::Bottom);
        } else if (location->active()) location->draw(gfx::Screen::Bottom);
        else if (gallery.active()) gallery.draw(gfx::Screen::Bottom);
        else if (no_content) draw_notice(gfx::Screen::Bottom, content, content_have);
        else title.draw(gfx::Screen::Bottom);
        if (!title.loaded() && !location->active() && !no_content) gfx::draw_text(4, 200, 11, {255, 200, 200, 255}, error);
        if (overlay == OverlayPlace::Bottom) draw_overlay(gfx::Screen::Bottom, lines, line_count);

        // CPU time: the update and the drawing, not the waits between.
        const std::uint64_t draw_end = plat::now_us();
        const float cpu_ms = ((update_end - start) + (draw_end - draw_start)) / 1000.0f;
        profile::add(profile::kUpdate, update_end - start);
        profile::add(profile::kDraw, draw_end - draw_start);
        gfx::end_frame();
        profile::set_count(profile::kQuads, gfx::quads_this_frame());
        profile::set_count(profile::kBatches, gfx::batches_this_frame());
        profile::add(profile::kIssue, static_cast<std::uint64_t>(gfx::batch_issue_ms_this_frame() * 1000.0f));
        profile::end_frame();

        if (frame > 0) stats.add({(start - last_start) / 1000.0f, cpu_ms, gfx::last_gpu_ms()});
        last_start = start;
        ++frame;

        if (frame % kLogEveryFrames == 0) {
            OverlayData d{version_string(), info.name, info.is_new_model, plat::fast_cpu(), gfx::top_wide(),
                          stats.summary(), plat::memory_stats(), status, ""};
            int n = format_overlay(d, lines);
            for (int i = 1; i < n - 1; ++i) plat::log("%s", lines[i]); // timings, memory, state
            char phases_avg[256], phases_worst[256];
            profile::format_log(profile::summary(), phases_avg, sizeof phases_avg, phases_worst, sizeof phases_worst);
            plat::log("%s", phases_avg);
            plat::log("%s", phases_worst);
        }
    }

    location->close();
    gallery.close();
    title.unload();
    sounds.shutdown();
    plat::log("Ran %lu frames.", static_cast<unsigned long>(frame));
    plat::shutdown();
    return 0;
}

} // namespace nectar::core
