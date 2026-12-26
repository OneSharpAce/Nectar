#include "nectar/core/settings_app.h"

#include "nectar/core/button_code.h"
#include "nectar/core/page_dots.h"
#include "nectar/core/save_store.h"
#include "nectar/platform/input.h"
#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstring>

namespace nectar::core {

namespace {

constexpr float kArrowReach = 22.0f; // touch distance from an arrow's center (px)
// The pages' slide (swipes, as the Inventory's pages): a page's width
// beside the next (px), and the settle into place (s, out cubic), the
// Inventory's (Swipe).
constexpr float kPageWidth = 300.0f, kSettle = 0.18f;
constexpr float kHalfGap = 70.0f; // a page's frame centre, each side of the middle (px)

// The hidden frames' code, entered once for the whole run (the title and the
// game alike).
bool g_hidden_unlocked = false;

// The carousel's frames (SettingsApp::Frame): which PC frame draws each, and
// the title and labels the others put on it. The PC frames others borrow
// (Screen View, Particle Limit) name their own text, to put it back.
struct FrameInfo {
    int base;          // the PC frame node it uses (0..5)
    const char* title; // nullptr: as converted
    const char* labels[3];
    int options;       // switches shown
    bool toggles;      // each option on/off by itself (the cheats)
};
constexpr FrameInfo kFrameInfo[] = {
    {0, nullptr, {}, 0, false},
    {1, nullptr, {}, 2, false},
    {3, "Screen View", {"800px", "400px"}, 2, false},
    // Nectar's: the girls' size; no reload, so no note.
    {3, "Girl Scale", {"Default", "Full Hair"}, 2, false},
    // Nectar's: how the 3D slider shapes the girls and the gallery photos.
    // Only with a 3D screen.
    {3, "3D Style", {"Curved", "Layers"}, 2, false},
    // Nectar's: which side of the board a date's gift column and phone slot
    // are on.
    {3, "Gift Column", {"Left", "Right"}, 2, false},
    // Nectar's: the console's light at a text. Its colour (the light's and
    // the HunieBee word's pulse) in the first switch, its name in the colour,
    // a tap the next colour round; LED On / Off in the second, a toggle (the
    // cheats' chosen look while on). Labels set by refresh_set.
    {3, "Message Light", {nullptr, nullptr}, 2, false},
    // Nectar's: the PC's mouse pan, on its own or by the gyroscope.
    {4, "Motion", {"Off", "Auto", "Gyro"}, 3, false},
    {4, "Particle Limit", {"High", "Medium", "Low"}, 3, false},
    // The PC's in-game frames (its Settings app outside the title).
    {2, nullptr, {}, 3, false},
    {5, nullptr, {}, 2, false},
    {3, "Censorship", {"Uncensored", "Standard"}, 2, false},
    // The mod found ("Texture Mod" if not a known one): its art on or off
    // (a converted mod must be switchable off in the game). On by default.
    // "Nude Mod": whether her panties can come off at all.
    {3, "Nude Mod", {"On", "Off"}, 2, false},
    // Nude Cheats: one choice of three (NudeCheat), after the Nude Mod, with
    // or without the mod.
    {4, "Nude Cheats", {"Normal", "Sex Start", "Always"}, 3, false},
    {4, "Puzzle Cheats", {"Unlimited Moves", "Max Sentiment", "Instant Passion"}, 3, true},
    // The bonus round's bar: how fast it drains by itself, one choice of
    // three (BonusDrain; the PC's drains a point every 0.035 to 0.065 s by
    // difficulty: Half Drain doubles that, No Drain stops it).
    {4, "Bonus Round Cheats", {"Normal Drain", "Half Drain", "No Drain"}, 3, false},
    {3, "Food & Drink Cheats", {"Always Full", "Always Drunk"}, 2, true},
    // The Add buttons act on a running game (on the title they do nothing).
    // Three options each, munie and hunie: Unlimited (nothing spent),
    // Add 1,000, Add 10,000.
    {4, "Munie Cheats", {"Unlimited Munie", "Add 1,000", "Add 10,000"}, 3, true},
    {4, "Hunie Cheats", {"Unlimited Hunie", "Add 1,000", "Add 10,000"}, 3, true},
    {3, "Hidden Menus", {"Always Show", "Require Code"}, 2, false},
};
static_assert(sizeof kFrameInfo / sizeof kFrameInfo[0] == SettingsApp::kAllFrames, "one entry per SettingsApp::Frame");

constexpr unsigned kToggleBits[][3] = {
    {kCheatUnlimitedMoves, kCheatMaxSentiment, kCheatInstantPassion},
    {kCheatAlwaysFull, kCheatAlwaysDrunk, 0},
    {kCheatUnlimitedMunie, 0, 0},
    {kCheatUnlimitedHunie, 0, 0},
};
// The on/off frames' bits: row (SettingsApp::toggle_row), option k.
unsigned toggle_bit(int row, int k) {
    return row >= 0 && row < static_cast<int>(sizeof kToggleBits / sizeof kToggleBits[0]) && k >= 0 && k < 3 ? kToggleBits[row][k] : 0;
}

} // namespace

bool SettingsApp::bind(Scene* scene, ButtonLooks* looks, Settings* settings, SaveStore* store, Where where,
                       int arrow_left, int arrow_right, int reload_note, char* error, std::size_t error_size) {
    scene_ = scene;
    looks_ = looks;
    settings_ = settings;
    store_ = store;
    where_ = where;
    arrow_left_ = arrow_left;
    arrow_right_ = arrow_right;
    for (int k = 0; k < kAllFrames; ++k) {
        char name[32];
        std::snprintf(name, sizeof name, "SettingsDotOn%d", k);
        dot_on_[k] = scene->find(name);
        std::snprintf(name, sizeof name, "SettingsDotOff%d", k);
        dot_off_[k] = scene->find(name);
    }
    // Any dots the layout has past the frames: hidden.
    for (int k = kAllFrames; k < kAllFrames + 8; ++k) {
        char name[32];
        std::snprintf(name, sizeof name, "SettingsDotOn%d", k);
        scene->set_hidden(scene->find(name), true);
        std::snprintf(name, sizeof name, "SettingsDotOff%d", k);
        scene->set_hidden(scene->find(name), true);
    }
    {
        float x = 0, sc = 1;
        if (!scene->place(dot_on_[0], &x, &dot_y_, &sc)) dot_y_ = 0;
    }
    reload_note_ = reload_note;
    // The app's frames (the page's left), and its copies, each attached
    // inside the one before: the page's right, then the page beside it.
    if (!bind_set(&sets_[0], -1, true, error, error_size)) return false;
    copy_[0] = scene->find("SettingsCellApp");
    for (int k = 1; k < kSets; ++k) {
        copy_[k] = copy_[k - 1] >= 0 ? scene->find_child(copy_[k - 1], "SettingsCellApp") : -1;
        if (copy_[k] >= 0 && !bind_set(&sets_[k], copy_[k], false, error, error_size)) copy_[k] = -1;
    }
    for (int k = 0; k < kSets; ++k) {
        if (copy_[k] >= 0) place_set(sets_[k], k % 2 == 0 ? -1 : 1);
    }
    // The page beside (copies 2 and 3) only while sliding.
    if (copy_[2] >= 0) scene->set_hidden(copy_[2], true);
    beside_ = -1;
    settle_t_ = -1;
    slide_x_ = 0;
    reset_text();
    return true;
}

void SettingsApp::place_set(Set& set, int side) {
    // A frame drawn at scale 1 is 138 px wide (its art 517.5 units at the
    // bottom screen's 0.267 px a unit): two fit side by side. Each node keeps
    // its place relative to the frame's top middle, scaled down to 1, the
    // frame 70 px left or right of where it was laid out and lowered by half
    // the height it lost (the pair centred where the one frame was).
    Scene& s = *scene_;
    float cx = 0, top = 0, sc = 1;
    if (set.frames[0] < 0 || !s.place(set.frames[0], &cx, &top, &sc) || sc <= 0) return;
    const float k = 1.0f / sc;
    constexpr float kFrameHeight = 389.0f * 0.266667f; // px at scale 1
    const float down = (sc - 1.0f) * kFrameHeight * 0.5f;
    auto move = [&](int node) {
        float x = 0, y = 0, ns = 1;
        if (node < 0 || !s.place(node, &x, &y, &ns)) return;
        s.set_place(node, cx + side * kHalfGap + (x - cx) * k, top + down + (y - top) * k, ns * k);
    };
    for (int f = 0; f < kFrames; ++f) move(set.frames[f]);
    for (int m = 0; m < 3; ++m) move(set.meters[m]);
}

void SettingsApp::reset_text() {
    for (Set& set : sets_) {
        for (int& t : set.frame_text) t = -1;
    }
    beside_ = -1;
}

bool SettingsApp::bind_set(Set* set, int root, bool required, char* error, std::size_t error_size) {
    // By name: the scene's first (the app's own), or under the copy's root.
    Scene& s = *scene_;
    auto at = [&](const char* name) { return root < 0 ? s.find(name) : s.find_child(root, name); };
    bool ok = true;
    auto need = [&](int node, const char* name) {
        if (node < 0 && ok) {
            if (required) std::snprintf(error, error_size, "settings: no %s in the scene (convert again)", name);
            ok = false;
        }
        return node;
    };
    char buf[48];
    static const char* const kFrameNames[kFrames] = {"SettingsPanelVolume", "SettingsPanelVoice",
                                                     "SettingsPanelDifficulty", "SettingsPanelScreen",
                                                     "SettingsPanelLimit", "SettingsPanelGender"};
    set->panels = at("SettingsPanelsContainer");
    for (int f = 0; f < kFrames; ++f) {
        set->frames[f] = need(at(kFrameNames[f]), kFrameNames[f]);
        set->switch_count[f] = 0;
        set->frame_title[f] = set->frames[f] >= 0 ? s.find_child(set->frames[f], "SettingsPanelTitle") : -1;
        for (int k = 0; k < kMaxSwitches; ++k) {
            std::snprintf(buf, sizeof buf, "SettingsPanelSwitch%d", k);
            set->switches[f][k] = set->frames[f] >= 0 ? s.find_child(set->frames[f], buf) : -1;
            set->switch_label[f][k] =
                set->switches[f][k] >= 0 ? s.find_child(set->switches[f][k], "SettingsPanelSwitchLabel") : -1;
            if (set->switches[f][k] >= 0) set->switch_count[f] = k + 1;
        }
        // Their box, and its place as laid out (one-option frames move it).
        set->switch_box[f] = set->frames[f] >= 0 ? s.find_child(set->frames[f], "SettingsPanelSwitches") : -1;
        set->switch_box_y[f] = set->switch_box[f] >= 0 ? s.anim(set->switch_box[f])->y : 0;
    }
    static const char* const kMeterNames[3] = {"SettingsMeterMusic", "SettingsMeterSound", "SettingsMeterVoice"};
    for (int m = 0; m < 3 && ok; ++m) {
        set->meters[m] = need(at(kMeterNames[m]), kMeterNames[m]);
        if (!ok) break;
        set->meter_left[m] = need(s.find_child(set->meters[m], "SettingsMeterLeftArrow"), "SettingsMeterLeftArrow");
        set->meter_right[m] = need(s.find_child(set->meters[m], "SettingsMeterRightArrow"), "SettingsMeterRightArrow");
        for (int t = 0; t < 10; ++t) {
            std::snprintf(buf, sizeof buf, "SettingsMeterTick%d", t);
            set->ticks[m][t] = need(s.find_child(set->meters[m], buf), "SettingsMeterTick");
        }
    }
    return ok;
}

bool SettingsApp::hidden_menus_shown() const {
    // The title's button code (or Hidden Menus: Always Show), in every build
    // (the release's README tells of it).
    return g_hidden_unlocked || settings_->hidden_menus_always;
}

bool SettingsApp::frame_available(int frame) const {
    // The PC's in-game frames only in the game.
    if (frame == kFrameDifficulty || frame == kFrameGender) return where_ == Where::Game && difficulty_ && gender_;
    // Mods: only with the mod and the game's own art (content/mod.txt).
    if (frame == kFrameMods && content_mod().state != ContentMod::State::Both) return false;
    // Censorship always (an adult game); the Nude Mod, the cheats and Hidden
    // Menus need the code.
    if (frame >= kFrameMods) return hidden_menus_shown();
    // 3D Style: a console with the 3D screen (not the 2DS, the New 2DS XL).
    if (frame == kFrameStyle3D) return platform::info().has_3d;
    // Screen View: 800px needs a console that has it (not the original 2DS).
    return frame != kFrameScreen || platform::info().has_wide_top;
}

int SettingsApp::available_frames(int* out) const {
    int n = 0;
    for (int f = 0; f < kAllFrames; ++f) {
        if (frame_available(f)) out[n++] = f;
    }
    return n;
}

int SettingsApp::page_first(int frame) const {
    int list[kAllFrames];
    const int n = available_frames(list);
    if (n == 0) return 0;
    int at = 0;
    for (int i = 0; i < n; ++i) {
        if (list[i] == frame) at = i;
    }
    return list[at - at % 2];
}

int SettingsApp::page_second(int first) const {
    int list[kAllFrames];
    const int n = available_frames(list);
    for (int i = 0; i + 1 < n; i += 2) {
        if (list[i] == first) return list[i + 1];
    }
    return -1;
}

int SettingsApp::set_frame(int set) const {
    if (set == 0) return frame_;
    if (set == 1) return right_;
    if (beside_ < 0) return -1;
    return set == 2 ? beside_ : page_second(beside_);
}

void SettingsApp::open() {
    settings_at_open_ = *settings_;
    if (!frame_available(frame_)) frame_ = 0;
    show_frame(frame_);
    refresh();
}

void SettingsApp::close() {
    const Settings& s = *settings_;
    if (std::memcmp(&s, &settings_at_open_, sizeof s) == 0) return;
    save_settings(s);
    settings_at_open_ = s;
    // The PC's settings live in its save file, shared by the slots.
    if (store_->has_save()) {
        save::SavedSettings saved = store_->game().settings();
        saved.music_volume = s.music_volume;
        saved.sound_volume = s.sound_volume;
        saved.voice_volume = s.voice_volume;
        saved.voice = static_cast<int>(s.voice);
        saved.limit = static_cast<int>(s.particles);
        store_->game().set_settings(saved);
        store_->write_settings(); // (settings only: the slots stay at their last save point)
    }
}

void SettingsApp::set_note_allowed(bool allowed) {
    note_allowed_ = allowed;
    // The frames whose change reloads art: Screen View (all of it) and Nude
    // Mod (her art; on the title too, Nectar's own change from the PC);
    // either on the page.
    auto reloads = [&](int f) { return f == kFrameScreen || f == kFrameMods; };
    const bool any = reloads(frame_) || (right_ >= 0 && reloads(right_));
    if (reload_note_ >= 0) scene_->set_hidden(reload_note_, !allowed || !any || slide_x_ != 0);
}

void SettingsApp::show_frame(int frame) {
    const int first = page_first(frame);
    const FrameInfo& info = kFrameInfo[first];
    if (first != frame_) platform::log("settings: page of frame %d (%s)", first, info.title ? info.title : "the PC's");
    frame_ = first;
    right_ = page_second(first);
    refresh_dots();
    draw_frame(sets_[0], frame_);
    if (copy_[1] >= 0) draw_frame(sets_[1], right_);
    beside_ = -1; // (the copies are drawn again for the page beside it)
    // A page of one (the last page): its frame in the middle, the paired
    // frames' size.
    centre_[0] = right_ < 0 ? kHalfGap : 0.0f;
    apply_slide(slide_x_);
    // The reload note, if the page has Screen View or the Nude Mod.
    set_note_allowed(note_allowed_);
}

void SettingsApp::draw_frame(Set& set, int frame) {
    Scene& s = *scene_;
    if (frame < 0) {
        // No frame (the right of a page of one): the set's nodes hidden.
        for (int f = 0; f < kFrames; ++f) s.set_hidden(set.frames[f], true);
        for (int m = 0; m < 3; ++m) s.set_hidden(set.meters[m], true);
        return;
    }
    const FrameInfo& info = kFrameInfo[frame];
    for (int f = 0; f < kFrames; ++f) s.set_hidden(set.frames[f], f != info.base);
    s.set_hidden(set.meters[0], frame != kFrameVolume);
    s.set_hidden(set.meters[1], frame != kFrameVolume);
    s.set_hidden(set.meters[2], frame != kFrameVoice);
    // The frame's title and labels (set_text allocates: only when another
    // frame's text is on it).
    if (info.title && set.frame_text[info.base] != frame) {
        set.frame_text[info.base] = frame;
        // The Mods frame names the mod ("Texture Mod" if not a known one).
        const char* title = info.title;
        if (frame == kFrameMods && std::strcmp(content_mod().id, "nude_during_sex_ea") != 0) title = "Texture Mod";
        s.set_text(set.frame_title[info.base], title);
        for (int k = 0; k < set.switch_count[info.base]; ++k) {
            if (info.labels[k]) s.set_text(set.switch_label[info.base][k], info.labels[k]);
        }
    }
    if (info.title) {
        for (int k = 0; k < set.switch_count[info.base]; ++k) s.set_hidden(set.switches[info.base][k], k >= info.options);
    }
    // A single option (no frame has one now) centered in the three-row box:
    // half a row (rows are 40 units apart) below where the two-option frames
    // sit.
    if (set.switch_box[info.base] >= 0) {
        s.anim(set.switch_box[info.base])->y =
            set.switch_box_y[info.base] + (info.title && info.options == 1 ? 20.0f : 0.0f);
    }
}

void SettingsApp::refresh_dots() {
    // One a page, the shown one lit, 12 px apart and centred.
    int list[kAllFrames];
    const int n = available_frames(list);
    const int count = (n + 1) / 2;
    int at = 0;
    for (int i = 0; i < n; ++i) {
        if (list[i] == frame_) at = i / 2;
    }
    constexpr float kStep = 12.0f, kHalf = 4.6f; // a dot's half width (px)
    for (int k = 0; k < kAllFrames; ++k) {
        const bool shown = k < count;
        const float x = 160.0f + (static_cast<float>(k) - static_cast<float>(count - 1) * 0.5f) * kStep - kHalf;
        if (dot_on_[k] >= 0) {
            scene_->set_hidden(dot_on_[k], !shown || k != at);
            scene_->set_pos(dot_on_[k], x, dot_y_);
        }
        if (dot_off_[k] >= 0) {
            scene_->set_hidden(dot_off_[k], !shown || k == at);
            scene_->set_pos(dot_off_[k], x, dot_y_);
        }
    }
}

void SettingsApp::apply_slide(float x) {
    // The page (both its frames and their meters) across by x; while it's
    // moved, the page it goes to beside it on the side it comes from, in the
    // copies 2 and 3 (as the Inventory's pages: no fade).
    slide_x_ = x;
    for (int k = 0; k < 2; ++k) {
        const Set& set = sets_[k];
        if (copy_[k] < 0) continue;
        for (int n : {set.panels, set.meters[0], set.meters[1], set.meters[2]}) {
            if (NodeAnim* a = scene_->anim(n)) {
                a->ox = x + centre_[k];
                a->group_alpha = 1;
            }
        }
    }
    if (reload_note_ >= 0) set_note_allowed(note_allowed_);
    if (copy_[2] < 0) return;
    const int beside = x == 0 ? -1 : jump_from_ >= 0 ? jump_from_ : next_frame(frame_, x < 0 ? 1 : -1);
    const bool shown = beside >= 0 && beside != frame_;
    scene_->set_hidden(copy_[2], !shown);
    if (!shown) return;
    if (beside != beside_) {
        beside_ = beside;
        draw_frame(sets_[2], beside);
        refresh_set(sets_[2], beside);
        const int second = page_second(beside);
        if (copy_[3] >= 0) {
            draw_frame(sets_[3], second);
            if (second >= 0) refresh_set(sets_[3], second);
        }
        centre_[2] = second < 0 ? kHalfGap : 0.0f;
    }
    const float bx = x + (x < 0 ? kPageWidth : -kPageWidth);
    for (int k = 2; k < kSets; ++k) {
        if (copy_[k] < 0) continue;
        const Set& set = sets_[k];
        for (int n : {set.panels, set.meters[0], set.meters[1], set.meters[2]}) {
            if (NodeAnim* a = scene_->anim(n)) a->ox = bx + centre_[k];
        }
    }
}

void SettingsApp::stop_slide() {
    settle_t_ = -1;
    jump_from_ = -1;
    apply_slide(0);
}

void SettingsApp::drag(float dx) {
    settle_t_ = -1;
    jump_from_ = -1;
    apply_slide(dx);
}

void SettingsApp::release(int dir) {
    // Turned: the next page was beside the old one, a page's width away;
    // it carries on from there into place (the Inventory's Swipe::end).
    jump_from_ = -1;
    if (dir) step(dir);
    settle_from_ = slide_x_ + (dir > 0 ? kPageWidth : dir < 0 ? -kPageWidth : 0.0f);
    settle_t_ = 0;
    apply_slide(settle_from_);
}

void SettingsApp::update_slide(float dt) {
    if (settle_t_ < 0) return;
    settle_t_ += dt;
    if (settle_t_ >= kSettle) {
        settle_t_ = -1;
        jump_from_ = -1;
        apply_slide(0);
        return;
    }
    apply_slide(settle_from_ * (1 - ease(Ease::OutCubic, settle_t_, kSettle)));
}

int SettingsApp::dot_at(float x, float y, bool scrub) const {
    // The k-th dot is the k-th page (refresh_dots): its first frame.
    int list[kAllFrames];
    const int n = available_frames(list);
    const int k = page_dot_at(*scene_, dot_on_, dot_off_, (n + 1) / 2, x, y, scrub);
    if (k < 0 || 2 * k >= n) return -1;
    return list[2 * k];
}

void SettingsApp::jump(int frame) {
    if (frame < 0 || frame >= kAllFrames) return;
    frame = page_first(frame);
    if (frame == frame_) return;
    const int dir = frame > frame_ ? 1 : -1;
    jump_from_ = frame_;
    show_frame(frame);
    refresh();
    settle_from_ = dir > 0 ? kPageWidth : -kPageWidth;
    settle_t_ = 0;
    apply_slide(settle_from_);
}

int SettingsApp::next_frame(int from, int dir) const {
    // The next page's first frame (round the ends).
    int list[kAllFrames];
    const int n = available_frames(list);
    if (n == 0) return from;
    const int pages = (n + 1) / 2;
    int at = 0;
    for (int i = 0; i < n; ++i) {
        if (list[i] == from) at = i / 2;
    }
    return list[2 * ((at + dir + pages) % pages)];
}

void SettingsApp::step(int dir) {
    show_frame(next_frame(frame_, dir));
    refresh(); // a borrowed PC frame shows this frame's choice
}

int SettingsApp::frame_selected(int frame) const {
    const Settings& s = *settings_;
    switch (frame) {
        case kFrameVoice: return static_cast<int>(s.voice);
        case kFrameScreen: return s.wide_top ? 0 : 1;
        case kFrameGirlScale: return s.girl_full_hair ? 1 : 0;
        case kFrameStyle3D: return s.layers_3d ? 1 : 0;
        case kFrameGiftColumn: return s.gift_column_left ? 0 : 1;
        case kFrameMessageLight: return -1; // (its looks: refresh_set)
        case kFrameMotion: return static_cast<int>(s.motion);
        case kFrameLimit: return static_cast<int>(s.particles);
        case kFrameDifficulty: return alpha_mode() ? 2 : difficulty_ ? *difficulty_ : -1; // (Alpha Mode: Hard, locked)
        case kFrameGender: return gender_ ? *gender_ : -1;
        case kFrameCensorship: return store_->uncensored() ? 0 : 1;
        case kFrameNudeCheats: return static_cast<int>(s.nude);
        case kFrameBonusCheats: return static_cast<int>(s.bonus_drain);
        case kFrameMods: return s.mod == ModChoice::On ? 0 : 1;
        case kFrameHiddenMenus: return s.hidden_menus_always ? 0 : 1;
        default: return -1;
    }
}

int SettingsApp::toggle_row(int frame) {
    return frame == kFramePuzzleCheats ? 0 : frame == kFrameFoodCheats ? 1 : frame == kFrameMunieCheats ? 2
         : frame == kFrameHunieCheats ? 3 : -1;
}

bool SettingsApp::frame_toggle_on(int frame, int k) const {
    const unsigned bit = toggle_bit(toggle_row(frame), k);
    return bit && (settings_->cheats & bit);
}

void SettingsApp::refresh() {
    for (int k = 0; k < kSets; ++k) {
        if (copy_[k] < 0) continue;
        if (k >= 2 && (beside_ < 0 || scene_->hidden(copy_[2]))) continue;
        const int f = set_frame(k);
        if (f >= 0) refresh_set(sets_[k], f);
    }
}

void SettingsApp::refresh_set(Set& set, int frame) {
    Scene& sc = *scene_;
    const Settings& s = *settings_;
    // The carousel frame that is this PC frame.
    static constexpr int kOwnFrame[kFrames] = {kFrameVolume, kFrameVoice, kFrameDifficulty,
                                               kFrameScreen, kFrameLimit, kFrameGender};
    for (int f = 0; f < kFrames; ++f) {
        // A frame on screen that borrows a PC frame shows its own choice on it.
        const int shown = kFrameInfo[frame].base == f ? frame : kOwnFrame[f];
        for (int k = 0; k < set.switch_count[f]; ++k) {
            const int b = set.switches[f][k];
            if (b < 0) continue;
            if (kFrameInfo[shown].toggles) {
                // On looks chosen (the PC's disabled look) but stays pressable.
                looks_->set_disabled_flag(b, false);
                looks_->apply(b, frame_toggle_on(shown, k) ? ButtonState::Disabled : ButtonState::Normal);
            } else {
                // The PC marks the chosen option by disabling its button.
                looks_->set_enabled(b, k != frame_selected(shown));
            }
        }
    }
    // Message Light: the colour's name in it (60%, to read on the switch)
    // and LED On / LED Off, chosen-looking while on but pressable (the
    // cheats' toggles); the frames sharing that PC frame get theirs back.
    const int led_base = kFrameInfo[kFrameMessageLight].base;
    if (set.switch_count[led_base] > 1 && set.switch_label[led_base][0] >= 0 && set.switch_label[led_base][1] >= 0) {
        const int name = set.switch_label[led_base][0], onoff = set.switch_label[led_base][1];
        if (frame == kFrameMessageLight) {
            const int ci = s.led_color >= 0 && s.led_color < kLedColorCount ? s.led_color : 0;
            const LedColor& c = kLedColors[ci];
            if (set.led_shown != ci) {
                set.led_shown = ci;
                sc.set_text(name, c.name);
            }
            sc.set_color_override(name, {static_cast<std::uint8_t>(c.ui[0] * 6 / 10), static_cast<std::uint8_t>(c.ui[1] * 6 / 10),
                                         static_cast<std::uint8_t>(c.ui[2] * 6 / 10), 255});
            if (set.led_on_shown != (s.message_led ? 1 : 0)) {
                set.led_on_shown = s.message_led ? 1 : 0;
                sc.set_text(onoff, s.message_led ? "LED On" : "LED Off");
            }
            const int row0 = set.switches[led_base][0], row1 = set.switches[led_base][1];
            looks_->set_disabled_flag(row0, false);
            looks_->apply(row0, ButtonState::Normal);
            looks_->set_disabled_flag(row1, false);
            looks_->apply(row1, s.message_led ? ButtonState::Disabled : ButtonState::Normal);
        } else if (set.led_shown >= 0 || set.led_on_shown >= 0) {
            sc.clear_color_override(name);
            set.led_shown = set.led_on_shown = -1;
            set.frame_text[led_base] = -1; // (its own labels again: draw_frame)
        }
    }
    // Alpha Mode: the Difficulty frame locked on Hard at half strength
    // (as the PC's Settings app: not interactive, its children at 0.5).
    if (NodeAnim* a = sc.anim(set.frames[2])) a->group_alpha = alpha_mode() ? 0.5f : 1.0f;
    const int values[3] = {s.music_volume, s.sound_volume, s.voice_volume};
    for (int m = 0; m < 3; ++m) {
        for (int t = 0; t < 10; ++t) {
            if (t < values[m]) sc.set_sprite(set.ticks[m][t], "cell_app_settings_meter_on");
            else sc.set_sprite_id(set.ticks[m][t], -1);
        }
        looks_->set_enabled(set.meter_left[m], values[m] > 0);
        looks_->set_enabled(set.meter_right[m], values[m] < 10);
    }
}

bool SettingsApp::button_active(int b) const {
    if (b < 0 || looks_->disabled(b)) return false;
    // Either frame of the page (sets 0 and 1; not the page beside it).
    for (int k = 0; k < 2; ++k) {
        const int frame = set_frame(k);
        if (copy_[k] < 0 || frame < 0) continue;
        const Set& set = sets_[k];
        for (int m = 0; m < 3; ++m) {
            if (b == set.meter_left[m] || b == set.meter_right[m]) return !scene_->hidden(set.meters[m]);
        }
        if (frame == kFrameDifficulty && alpha_mode()) continue; // (locked on Hard)
        const FrameInfo& info = kFrameInfo[frame];
        for (int s = 0; s < set.switch_count[info.base] && s < info.options; ++s) {
            if (b == set.switches[info.base][s]) return true;
        }
    }
    return false;
}

SettingsApp::Action SettingsApp::press(int b) {
    Settings& s = *settings_;
    Action action = Action::None;
    int* volumes[3] = {&s.music_volume, &s.sound_volume, &s.voice_volume};
    for (int side = 0; side < 2; ++side) {
        const int frame = set_frame(side);
        if (copy_[side] < 0 || frame < 0) continue;
        const Set& set = sets_[side];
        for (int m = 0; m < 3; ++m) {
            if (b == set.meter_left[m] && *volumes[m] > 0) --*volumes[m];
            if (b == set.meter_right[m] && *volumes[m] < 10) ++*volumes[m];
        }
        const FrameInfo& info = kFrameInfo[frame];
        for (int k = 0; k < set.switch_count[info.base] && k < info.options; ++k) {
            if (b != set.switches[info.base][k]) continue;
            switch (frame) {
                case kFrameVoice: s.voice = static_cast<VoiceMode>(k); break;
                case kFrameScreen:
                    // New art: applied now (the owner reloads). Saved first.
                    if (s.wide_top == (k == 0)) break;
                    s.wide_top = k == 0;
                    save_settings(s);
                    settings_at_open_.wide_top = s.wide_top;
                    action = Action::ScreenMode;
                    break;
                case kFrameGirlScale:
                    s.girl_full_hair = k == 1;
                    action = Action::GirlLook;
                    break;
                case kFrameStyle3D:
                    s.layers_3d = k == 1;
                    action = Action::Style3D;
                    break;
                case kFrameGiftColumn:
                    s.gift_column_left = k == 0;
                    action = Action::GiftColumn;
                    break;
                case kFrameMessageLight:
                    // The next colour round, or LED On / Off; the light flashes the
                    // colour it will show (the game applies the setting each frame:
                    // a pulse takes the new colour).
                    if (k == 0) {
                        const int at = s.led_color >= 0 && s.led_color < kLedColorCount ? s.led_color : 0;
                        s.led_color = (at + 1) % kLedColorCount;
                    } else {
                        s.message_led = !s.message_led;
                    }
                    if (s.message_led) platform::set_message_led(1, kLedColors[s.led_color].led);
                    break;
                case kFrameMotion: s.motion = static_cast<Motion>(k); break;
                case kFrameLimit: s.particles = static_cast<ParticleLimit>(k); break;
                case kFrameDifficulty:
                    if (difficulty_ && !alpha_mode()) *difficulty_ = k;
                    break;
                case kFrameGender:
                    if (gender_) *gender_ = k;
                    break;
                case kFrameCensorship:
                    // Written at once (the patch file and the save), like the PC's rule.
                    store_->set_uncensored(k == 0);
                    action = Action::Censorship;
                    break;
                case kFramePuzzleCheats:
                case kFrameFoodCheats:
                case kFrameMunieCheats:
                case kFrameHunieCheats:
                    if ((frame == kFrameMunieCheats || frame == kFrameHunieCheats) && k >= 1) {
                        action = frame == kFrameMunieCheats ? Action::AddMunie : Action::AddHunie;
                        added_ = k == 1 ? 1000 : 10000;
                    }
                    s.cheats ^= toggle_bit(toggle_row(frame), k);
                    break;
                case kFrameBonusCheats: s.bonus_drain = static_cast<BonusDrain>(k); break;
                case kFrameNudeCheats:
                    s.nude = static_cast<NudeCheat>(k);
                    action = Action::GirlLook;
                    break;
                case kFrameMods: {
                    const ModChoice was = s.mod;
                    s.mod = k == 0 ? ModChoice::On : ModChoice::Off;
                    if (s.mod != was) action = Action::ModArt;
                    break;
                }
                case kFrameHiddenMenus: s.hidden_menus_always = k == 0; break;
                default: break;
            }
        }
    }
    refresh();
    return action;
}

int SettingsApp::arrow_at(float x, float y) const {
    for (int side = 0; side < 2; ++side) {
        const int a = side == 0 ? arrow_left_ : arrow_right_;
        if (a < 0 || scene_->hidden(a)) continue; // (hidden arrows: the owners use swipes)
        if (a < 0) continue;
        float ax, ay;
        scene_->screen_position(a, &ax, &ay);
        const float dx = x - ax, dy = y - ay;
        if (dx * dx + dy * dy <= kArrowReach * kArrowReach) return side == 0 ? -1 : 1;
    }
    return 0;
}

bool SettingsApp::code_key(unsigned key, bool shown) {
    const int m = button_code_step(code_matched_, key);
    code_matched_ = m;
    const bool swallow = (key == input::kB && m == kButtonCodeLength - 1) || (key == input::kA && m == kButtonCodeLength);
    if (m == kButtonCodeLength) {
        code_matched_ = 0;
        if (!g_hidden_unlocked) {
            g_hidden_unlocked = true;
            platform::log("settings: hidden menus unlocked");
        }
        // Shown: straight to the first frame the code shows (the Nude Mod
        // with the mod, else the Nude Cheats).
        if (shown) {
            show_frame(frame_available(kFrameMods) ? kFrameMods : kFrameNudeCheats);
            refresh();
        }
    }
    return swallow;
}

} // namespace nectar::core
