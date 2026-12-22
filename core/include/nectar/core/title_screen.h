#pragma once
// The title screen: the PC's title and load screens on two
// screens. Top: the intro (the girls slide in, the flash) and the endless
// loops. Bottom: "TOUCH TO START", then the save picker (one slot at a time,
// arrows), the Credits / Gallery / Settings / Erase buttons, and the
// Settings panel (the phone's Settings app).
//
// Timings, eases and states follow the PC's title screen, load screen,
// save file cards, Settings app and buttons; where the 3DS differs, it's
// Nectar's own change, noted where it's done.
//
// Controls: touch as the PC's mouse; also the D-pad moves a focus frame over
// the buttons and A presses it, A starts from the prompt, D-pad left/right
// past the row's end turns the slot or the Settings page (L / R turn the
// page too), B closes Settings, cancels erase mode, or goes back to the
// prompt.
//
// Hidden menus: up up down down left right left right B A anywhere on the
// title adds Nectar's hidden frames to the Settings carousel for the rest of
// the run (always, with Hidden Menus = Always Show). They borrow the PC's
// Screen View (two options) and Particle Limit (three) frames with their own
// title and labels.

#include "nectar/core/particles.h"
#include "nectar/core/button_looks.h"
#include "nectar/core/save_store.h"
#include "nectar/core/scene.h"
#include "nectar/core/settings.h"
#include "nectar/core/settings_app.h"
#include "nectar/core/swipe.h"
#include "nectar/core/tween.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/input.h"

#include <cstddef>
#include <cstdint>

namespace nectar::core {

class Sounds;
class EffectTable;

class TitleScreen {
public:
    TitleScreen(Settings* settings, SaveStore* store) : settings_(settings), store_(store) {}
    void set_sounds(Sounds* sounds) { sounds_ = sounds; }
    void set_effects(const EffectTable* effects) { effects_ = effects; }
    TitleScreen(const TitleScreen&) = delete;
    TitleScreen& operator=(const TitleScreen&) = delete;

    // Loads layouts/title.txt and the title scene, then plays the PC intro;
    // with `at_picker`, opens on the save picker instead (after a reload for
    // a new screen mode).
    bool load(bool at_picker, char* error, std::size_t error_size);
    void unload();
    bool loaded() const { return loaded_; }

    // Once per frame, before scene().update().
    void update(float dt, const input::State& in);
    // Draws the screen, then this screen's fade and placeholder text.
    void draw(gfx::Screen screen);

    Scene& scene() { return scene_; }
    // True once when a new screen mode was picked in Settings
    // (they apply at once): the app sets them up and calls load(true, ...)
    // after gfx::begin_frame(); the title comes back with Settings open.
    bool take_reload_request();
    // True once when the Gallery button was pressed: the app opens the
    // gallery (GalleryScreen) and calls return_from_gallery() when it closes.
    bool take_gallery_request();
    void return_from_gallery();
    int take_game_request();
    void return_from_location();
    void open_continue() { // capture scripts: Continue on the picker's slot
        if (state_ == State::Picker && store_->game().slot(slot_).started) start_leaving(slot_, -1);
    }
    // Debug and capture scripts: straight to the save picker; open Settings
    // from the picker (as its button does).
    void skip_to_picker();
    void open_settings() {
        if (state_ == State::Picker) start_settings_in();
    }
    void open_gallery() {
        if (state_ != State::Picker) return;
        state_ = State::Gallery;
        gallery_request_ = true;
    }
    const char* state_name() const;
    // The save picker is up and still (the HuniePop3DS offer opens over it).
    bool at_picker() const { return state_ == State::Picker; }
    // The save changed under the picker (a HuniePop3DS save imported): its
    // slot and notes shown again.
    void save_changed() {
        refresh_slot();
        set_notes();
    }

private:
    enum class State {
        Hold,        // the PC's first second (its company logo sequence's tail)
        Intro,       // the girls slide in, the flash
        LoopIn,      // the flash fades, the loops start
        Prompt,      // "TOUCH TO START"
        PickerIn,
        Picker,
        PickerOut,   // B: back to the prompt
        SettingsIn,
        Settings,
        SettingsOut,
        Leaving,     // a slot picked: everything fades, then the screen goes dark
        Placeholder, // a note in place of what can't open (Credits with an older conversion, a slot that can't start)
        Gallery,     // the gallery (its own screen) is open
        Credits,     // the credits crawl
    };
    static constexpr int kSlots = 4;

    // Nodes, found once after a load.
    struct Nodes {
        int background, sunrise, logo, flash, clouds[2], girls[10], tokens[8];
        int prompt;
        int prompt_outline[8]; // copies behind it, 1 px off each way: follow its alpha
        // The bottom's copy of the top's art behind the prompt (layout: shared).
        int prompt_art[10]; // background, rays, icons 0..7 (copies of TitleScreenToken0..7)
        // Behind the save picker: the background and icons blurred 1 px, and
        // the plum veil (PromptBackgroundBlur, PromptIconBlur0..7, PickerVeil).
        int prompt_blur[9];
        int veil;
        int slot, slot_title, slot_money, slot_hunie, slot_percent;
        int slot_date, slot_time, slot_location, slot_girl;
        int slot_data, slot_none, slot_data_buttons, slot_none_buttons;
        int start_male, start_female, continue_button, erase_game;
        int slot_arrow_left, slot_arrow_right;
        int buttons, credits, gallery, settings, erase, cancel;
        int notes, note_version, note_censor;
        int panel, close, settings_arrow_left, settings_arrow_right, reload_note;
    };

    // The credits: the two copies (bottom, top), their crawling
    // containers, how far it's risen (px) and its height (px).
    struct Credits {
        int root = -1, inner = -1, cont[2] = {-1, -1};
        float x[2] = {160, 200}, y0[2] = {240, 480}, scale[2] = {1.6f, 1.28f};
        float risen = 0, height = 0;
        float last = 0; // the last line shown's place down the column (units)
    } credits_;
    void setup_credits();
    void show_credits(bool shown);
    void update_credits(float dt);
    bool find_nodes(char* error, std::size_t error_size);
    bool bind_settings(char* error, std::size_t error_size);
    void set_alpha(int node, float a);
    void set_group_alpha(int node, float a);
    // The prompt art from art_alpha_ and blur_mix_ (every frame).
    void apply_prompt_art();
    NodeAnim* anim(int node) { return scene_.anim(node); }

    void start_hold();
    void start_intro();
    void start_loops();
    void start_picker_in();
    void start_picker_out();
    void start_settings_in();
    void start_settings_out();
    void start_leaving(int slot, int gender);
    void show_placeholder(const char* what);
    void picker_shown();   // the picker state without animation
    void settings_shown(); // Settings open without animation (after a reload)
    static void on_phase_done(void* self);

    void refresh_slot();
    void set_notes(); // the version and censor notes (as the PC's load screen sets them)

    // Buttons: touch press, release, and the PC's state transitions.
    void handle_touch(const input::State& in);
    void press(int button);
    void apply_button_state(int button, ButtonState state);
    bool button_active(int button) const;
    void set_button_enabled(int button, bool enabled);

    Settings* settings_;
    SaveStore* store_;
    Sounds* sounds_ = nullptr;
    const EffectTable* effects_ = nullptr;
    // The press's tap (released over the button), for its ripple; a key
    // press has none.
    bool tap_ = false;
    float tap_x_ = 0, tap_y_ = 0;
    Particles particles_; // the buttons' click bursts and the tap's ripple
    SettingsApp app_;      // the Settings panel's carousel (shared with the phone)
    Swipe settings_swipe_; // its pages by swipes
    bool dot_scrub_ = false; // a finger on the Settings page dots (core/page_dots.h)
    Scene scene_;
    Tweens tweens_;
    Nodes n_{};
    State state_ = State::Hold;
    bool loaded_ = false;
    bool phase_done_ = false;
    bool reload_request_ = false;
    bool gallery_request_ = false;
    int leaving_slot_ = -1, leaving_gender_ = 0;
    int game_request_ = -1;
    // Screens drawn at full black since the request (both: 2): the game's
    // load holds the screens on the last frame drawn, so it waits for them.
    int black_draws_ = 0;
    bool erase_mode_ = false;
    bool reopen_settings_ = false; // the next load(true) opens on Settings
    float buttons_center_shift_ = 0; // px: the PC's no-game button row position (x 600 for 513)
    int slot_ = 0;   // the slot the picker shows, 0..3
    int pressed_ = -1;       // the button a touch went down on
    // Button navigation: the focus frame over the picker's
    // and the Settings' buttons (the D-pad), A pressing; the stylus hides it.
    int focus_ = -1;
    bool focus_shown_ = false;
    int roll_dir_ = 0;      // an edge roll under way: the way it went, the row it left
    float roll_y_ = 0;
    int roll_frames_ = 0;
    bool focus_art(int b, float* x0, float* y0, float* x1, float* y1) const; // the art's box (its padding taken off)
    void focus_candidates(std::vector<int>* out) const;
    void update_focus(input::State* in);
    bool was_touching_ = false;
    Tweens::Handle prompt_pulse_ = 0;
    float hold_ = 0;         // targets for the PC's "wait" tweens
    float art_alpha_ = 0;    // the bottom's copy of the top's art: how visible
    float blur_mix_ = 0;     // 0 sharp (the prompt) .. 1 blurred and veiled (the picker)
    float fade_ = 0;         // black over both screens (the PC's transition overlay)
    const char* placeholder_ = nullptr;
    float girl_home_[10][2] = {}; // the girls' places (the intro starts them off these)
    char placeholder_text_[96] = "";
    ButtonLooks looks_; // the buttons' PC transitions
    char layout_[64 * 1024];
};

} // namespace nectar::core
