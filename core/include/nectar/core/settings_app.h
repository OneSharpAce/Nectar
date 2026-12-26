#pragma once
// The phone's Settings app (the PC's Settings app), shared by the title's
// Settings panel and the HunieBee phone's Settings app: the PC's frames and
// Nectar's own, then the hidden ones (up up down down left right left right
// B A, or Hidden Menus = Always Show), each drawn with one of the PC's frames.
//
// The screen that owns it finds its nodes after a load, shows and hides the
// app, routes touches and buttons to it, and acts on what a press returns (a
// reload, an amount to add, ...).

#include "nectar/core/button_looks.h"
#include "nectar/core/scene.h"
#include "nectar/core/settings.h"

#include <cstddef>

namespace nectar::core {

class SaveStore;

class SettingsApp {
public:
    // The title shows the PC's title frames (no Difficulty or Gender: the PC
    // hides them there); the game shows Difficulty and Gender too (the PC's
    // in-game frames).
    enum class Where { Title, Game };

    enum Frame {
        kFrameVolume,
        kFrameVoice,
        kFrameScreen,
        kFrameGirlScale, // Nectar's, on the Screen View frame
        kFrameStyle3D,   // Nectar's: 3D Style Curved / Layers, on the Screen View frame
        kFrameGiftColumn, // Nectar's: a date's gift column Left / Right
        kFrameMessageLight, // Nectar's: the light's colour and LED On / Off
        kFrameMotion,       // Nectar's: the drift of the place and the girls
        kFrameLimit,
        kFrameDifficulty, // the PC's, in the game
        kFrameGender,     // the PC's, in the game
        kFrameCensorship,
        // From here on only with the code (the Nude Mod too), the nude frames
        // first.
        kFrameMods,        // Nude Mod / Texture Mod: On / Off (with the mod and its .bak)
        kFrameNudeCheats,  // Nude Cheats: Normal / Sex Start / Always
        kFramePuzzleCheats,
        kFrameBonusCheats, // Bonus Round Cheats: Normal Drain / Half Drain / No Drain
        kFrameFoodCheats,  // Food & Drink Cheats
        kFrameMunieCheats,
        kFrameHunieCheats,
        kFrameHiddenMenus,
        kAllFrames
    };

    // What a press asks of the screen that owns the app.
    enum class Action {
        None,
        ScreenMode, // Screen View changed (saved): the art reloads
        ModArt,     // Nude Mod changed: the girls' art reloads
        Censorship, // written already (the patch file and the save)
        AddMunie,   // Munie Cheats' Add 1,000 / 10,000 (added_amount())
        AddHunie,   // Hunie Cheats' Add 1,000 / 10,000 (added_amount())
        GirlLook,   // Girl Scale or the Nude Cheats changed: she's shown again
        GiftColumn, // Gift Column changed: a date's column and board move
        Style3D,    // 3D Style changed: the girls drawn again in it
    };

    // Finds the app's nodes in the scene (by name: one Settings app a scene)
    // and the screen's own arrows and reload note (-1: none).
    bool bind(Scene* scene, ButtonLooks* looks, Settings* settings, SaveStore* store, Where where, int arrow_left,
              int arrow_right, int reload_note, char* error, std::size_t error_size);

    // The game's own choices (the save's difficulty and gender), shown and
    // changed on their frames; the owner saves them with the slot. nullptr:
    // none (the frames hidden). alpha: Alpha Mode (from the save): the
    // Difficulty frame shows Hard, locked, at half strength (the PC's panel
    // not interactive, its children at 0.5).
    void set_game_choices(int* difficulty, int* gender, const bool* alpha = nullptr) {
        difficulty_ = difficulty;
        gender_ = gender;
        alpha_ = alpha;
    }
    bool alpha_mode() const { return alpha_ && *alpha_; }

    // Shown: the frame (one the code or a setting may have removed goes
    // back to the first), its choices. Remembers the settings to save on
    // close if they changed.
    void open();
    // Saves the settings if they changed (settings.txt, and the PC's save).
    void close();
    // After the scene loaded again: frames show their converted text.
    void reset_text();
    // Whether the reload note may show (the title's panel is up, the phone's
    // app is shown).
    void set_note_allowed(bool allowed);

    // Two frames a page, side by side: the available frames in their order,
    // paired (Volume Control and Voice Over, Screen View and Girl Scale,
    // ...). frame(): the page's first; show_frame / jump take any frame and
    // show its page. (Nectar's own)
    int frame() const { return frame_; }
    void show_frame(int frame);
    void step(int dir); // the next available page
    // Pages by swipes: the page follows the finger (`dx` px) with the next
    // one beside it (drawn in the app's copies), as the Inventory's pages;
    // let go (dir +1 / -1) the next one carries on into place and the old one
    // out, or (dir 0) it slides back. The owner's buttons (the D-pad, and L /
    // R on the title or ZL / ZR in the phone) turn the same way from rest.
    void drag(float dx);
    void release(int dir);
    void update_slide(float dt);
    bool sliding() const { return settle_t_ >= 0; }
    void stop_slide(); // at rest at once (the app shown again)
    // The page dots touched (core/page_dots.h): the first frame of the page
    // whose dot is under (x, y) (-1 none; `scrub`: the nearest along the row),
    // and going straight to a frame's page, sliding in from its side as one
    // turn.
    int dot_at(float x, float y, bool scrub) const;
    void jump(int frame);
    void refresh();     // the chosen options, the meters

    // A button of the shown frame (or a meter's arrow) the touch may press.
    bool button_active(int button) const;
    // A press released over it: applies it, refreshes, returns what the
    // owner must do. The click sound and burst are the owner's.
    Action press(int button);
    int added_amount() const { return added_; } // the last AddMunie / AddHunie's amount
    // The arrows: -1 left, 1 right, 0 neither (within reach of either's
    // centre, logical px).
    int arrow_at(float x, float y) const;

    // The hidden menus' code, key by key (up down left right B A): true when
    // the key is the code's B or A, which then does nothing else. The last
    // key unlocks the hidden frames (for the rest of the run, the title and
    // the game alike) and, if `shown`, goes to the first.
    bool code_key(unsigned key, bool shown);
    bool hidden_menus_shown() const;

private:
    static constexpr int kFrames = 6; // the PC's frame nodes: Volume, Voice, Difficulty, Screen, Limit, Gender
    static constexpr int kMaxSwitches = 3;

    bool frame_available(int frame) const;
    int frame_selected(int frame) const;
    static int toggle_row(int frame);
    bool frame_toggle_on(int frame, int k) const;

    Scene* scene_ = nullptr;
    ButtonLooks* looks_ = nullptr;
    Settings* settings_ = nullptr;
    SaveStore* store_ = nullptr;
    Where where_ = Where::Title;
    int* difficulty_ = nullptr;
    const bool* alpha_ = nullptr;
    int* gender_ = nullptr;
    Settings settings_at_open_{};

    int arrow_left_ = -1, arrow_right_ = -1, reload_note_ = -1;
    // The page dots: the layout's SettingsDotOn<k> / SettingsDotOff<k>, one
    // a page, centred across; their row as laid out. (Swipes and
    // dots in place of the PC's arrows: Nectar's own)
    int dot_on_[kAllFrames] = {}, dot_off_[kAllFrames] = {};
    // The frames' nodes: the app's own and three copies (the converter
    // attaches the PC's Settings app under each): 0 the page's left
    // frame, 1 its right, 2 and 3 the page beside it while it slides. Each
    // set's frames and meters are placed in its half, at scale 1 (138 px).
    struct Set {
        int panels = -1; // SettingsPanelsContainer: the frames
        int frames[kFrames] = {};
        int frame_title[kFrames] = {};
        int switch_label[kFrames][kMaxSwitches] = {};
        int switches[kFrames][kMaxSwitches] = {};
        int switch_count[kFrames] = {};
        int switch_box[kFrames] = {};     // each frame's SettingsPanelSwitches
        float switch_box_y[kFrames] = {}; // its local y as laid out
        int meters[3] = {};               // music, sound, voice
        int meter_left[3] = {}, meter_right[3] = {}, ticks[3][10] = {};
        int frame_text[kFrames] = {-1, -1, -1, -1, -1, -1}; // per PC frame: whose title/labels it shows (-1: as converted)
        int led_shown = -1;     // Message Light: the colour its first switch names (-1: another frame's text there)
        int led_on_shown = -1;  // and its second's LED On (1) / LED Off (0)
    };
    bool bind_set(Set* set, int root, bool required, char* error, std::size_t error_size);
    void draw_frame(Set& set, int frame);    // its frame nodes, title, labels (-1: none shown)
    void refresh_set(Set& set, int frame);   // its choices and meters
    static constexpr int kSets = 4;
    Set sets_[kSets];
    int copy_[kSets] = {-1, -1, -1, -1}; // each set's root (0: the app's own; -1 none: old content)
    int right_ = -1;     // the page's right frame (-1: a page of one)
    int beside_ = -1;    // the page beside it (its first frame) copies 2 and 3 show (-1: none)
    // A page of one frame (the last, an odd count): its frame centred, the
    // page's left set (0, or 2 for the page beside) moved right by this.
    float centre_[4] = {};
    void place_set(Set& set, int side); // its frames and meters into its half (-1 left, 1 right)
    // The available frames in order, and a frame's page: its first frame,
    // and the one beside it on the page (-1: none).
    int available_frames(int* out) const;
    int page_first(int frame) const;
    int page_second(int first) const;
    int set_frame(int set) const; // the frame a set shows (-1: none)
    int jump_from_ = -1; // a dot's jump: the frame left, beside the new one as it slides in
    float slide_x_ = 0, settle_from_ = 0, settle_t_ = -1;
    void apply_slide(float x);
    int next_frame(int from, int dir) const;
    float dot_y_ = 0;
    void refresh_dots();
    bool note_allowed_ = false;

    int frame_ = 0;
    int code_matched_ = 0;
    int added_ = 0;
};

} // namespace nectar::core
