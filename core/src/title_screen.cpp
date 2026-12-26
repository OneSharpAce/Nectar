#include "nectar/core/title_screen.h"
#include "nectar/core/game_text.h"

#include "nectar/core/quit_menu.h"
#include "nectar/core/version.h"

#include "nectar/core/sound.h"
#include "nectar/core/button_code.h"

#include "nectar/formats/container.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace nectar::core {
namespace {

// The particle pool's layout scale (layouts/title.txt FX_*).
constexpr float kParticleBaked = 1.6f;

constexpr float kSlotDrop = 32.0f;    // the PC's 60 units on the picker's card (logical px)
constexpr float kPanelRise = -240.0f; // the settings panel waits above the bottom screen
constexpr float kArrowReach = 22.0f;  // touch distance from an arrow's center (px)
constexpr float kPi = 3.14159265f;
constexpr float kNotesAlpha = 0.75f;  // the PC's notes, faded in to 75%

TweenParams params(float duration, Ease ease) {
    TweenParams p;
    p.duration = duration;
    p.ease = ease;
    return p;
}

} // namespace

// ---- Loading ----------------------------------------------------------------

bool TitleScreen::load(bool at_picker, char* error, std::size_t error_size) {
    unload();
    std::uint32_t size = 0;
    if (!fs::read_file("layouts/title.txt", layout_, sizeof layout_, &size)) {
        std::snprintf(error, error_size, "can't read %slayouts/title.txt", fs::root());
        return false;
    }
    if (!scene_.load("title", layout_, size, error, error_size)) return false;
    if (!find_nodes(error, error_size)) {
        scene_.unload();
        return false;
    }
    if (!looks_.init(&scene_, &tweens_)) {
        std::snprintf(error, error_size, "out of memory loading the title");
        unload();
        return false;
    }
    if (!bind_settings(error, error_size)) {
        unload();
        return false;
    }
    for (int i = 0; i < 10; ++i) {
        girl_home_[i][0] = anim(n_.girls[i])->x;
        girl_home_[i][1] = anim(n_.girls[i])->y;
    }
    // Waiting off screen until asked for.
    scene_.set_hidden(n_.panel, true);
    scene_.set_hidden(n_.settings_arrow_left, true);
    scene_.set_hidden(n_.settings_arrow_right, true);
    scene_.set_hidden(n_.reload_note, true);
    // With no game started the PC moves its button row (Credits, Gallery,
    // Settings without Erase) so it's centered: Gallery to the middle.
    scene_.update();
    float gx = 0, gy = 0;
    scene_.screen_position(n_.gallery, &gx, &gy);
    buttons_center_shift_ = gfx::screen_width(gfx::Screen::Bottom) / 2 - gx;
    erase_mode_ = false;
    pressed_ = -1;
    fade_ = 0;
    placeholder_ = nullptr;
    reload_request_ = false;
    set_notes();
    refresh_slot();
    app_.set_note_allowed(false);
    app_.open(); // the frame and its choices, ready under the hidden panel
    loaded_ = true;
    if (effects_) particles_.attach(&scene_, effects_, kParticleBaked);
    if (at_picker) {
        state_ = State::Hold;
        skip_to_picker();
        if (reopen_settings_) settings_shown();
        reopen_settings_ = false;
    } else {
        start_hold();
    }
    // The prompt's art and outline as that state has them before the first
    // frame (update sets them each frame; without this a reload would draw
    // the layout's prompt for a frame).
    apply_prompt_art();
    for (int node : n_.prompt_outline) set_alpha(node, anim(n_.prompt)->alpha);
    return true;
}

void TitleScreen::unload() {
    particles_.detach();
    tweens_.kill_all();
    scene_.unload();
    looks_.release();
    loaded_ = false;
    prompt_pulse_ = 0;
}

bool TitleScreen::find_nodes(char* error, std::size_t error_size) {
    const char* missing = nullptr;
    char name[64];
    auto need = [&](int value, const char* what) {
        if (value < 0 && !missing) {
            std::snprintf(name, sizeof name, "%s", what);
            missing = name;
        }
        return value;
    };
    Scene& s = scene_;
    n_.background = need(s.find("TitleScreenBackground"), "TitleScreenBackground");
    n_.sunrise = need(s.find("TitleScreenSunrise"), "TitleScreenSunrise");
    n_.logo = need(s.find("TitleScreenLogo"), "TitleScreenLogo");
    n_.flash = need(s.find("TitleScreenFlash"), "TitleScreenFlash");
    char buf[48];
    for (int i = 0; i < 2; ++i) {
        std::snprintf(buf, sizeof buf, "TitleScreenCloud%d", i);
        n_.clouds[i] = need(s.find(buf), "TitleScreenCloud");
    }
    for (int i = 0; i < 10; ++i) {
        std::snprintf(buf, sizeof buf, "TitleScreenGirl%d", i);
        n_.girls[i] = need(s.find(buf), "TitleScreenGirl");
    }
    for (int i = 0; i < 8; ++i) {
        std::snprintf(buf, sizeof buf, "TitleScreenToken%d", i);
        n_.tokens[i] = need(s.find(buf), "TitleScreenToken");
    }
    n_.prompt = need(s.find("TouchPrompt"), "TouchPrompt");
    for (int i = 0; i < 8; ++i) {
        std::snprintf(buf, sizeof buf, "TouchOutline%d", i);
        n_.prompt_outline[i] = need(s.find(buf), "TouchOutline");
    }
    QuitMenu::hide_pieces(&s); // START's menu, until START
    n_.prompt_art[0] = need(s.find("PromptBackground"), "PromptBackground");
    n_.prompt_art[1] = need(s.find("PromptRays"), "PromptRays");
    for (int i = 0; i < 8; ++i) {
        std::snprintf(buf, sizeof buf, "PromptIcon%d", i);
        n_.prompt_art[2 + i] = need(s.find(buf), "PromptIcon");
    }
    n_.prompt_blur[0] = need(s.find("PromptBackgroundBlur"), "PromptBackgroundBlur");
    for (int i = 0; i < 8; ++i) {
        std::snprintf(buf, sizeof buf, "PromptIconBlur%d", i);
        n_.prompt_blur[1 + i] = need(s.find(buf), "PromptIconBlur");
    }
    n_.veil = need(s.find("PickerVeil"), "PickerVeil");

    // The picker shows one slot; SaveFile0's nodes show whichever is chosen.
    n_.slot = need(s.find_path("LoadScreen/SaveFileContainer/SaveFile0"), "SaveFile0");
    n_.slot_title = need(s.find_child(n_.slot, "SaveFileTitleLabel"), "SaveFileTitleLabel");
    n_.slot_money = need(s.find_child(n_.slot, "SaveFileMoneyLabel"), "SaveFileMoneyLabel");
    n_.slot_hunie = need(s.find_child(n_.slot, "SaveFileHunieLabel"), "SaveFileHunieLabel");
    n_.slot_percent = need(s.find_child(n_.slot, "SaveFilePercentLabel"), "SaveFilePercentLabel");
    n_.slot_date = need(s.find_child(n_.slot, "SaveFileDataDateLabel"), "SaveFileDataDateLabel");
    n_.slot_time = need(s.find_child(n_.slot, "SaveFileDataTimeLabel"), "SaveFileDataTimeLabel");
    n_.slot_location = need(s.find_child(n_.slot, "SaveFileDataLocationLabel"), "SaveFileDataLocationLabel");
    n_.slot_girl = need(s.find_child(n_.slot, "SaveFileDataGirlLabel"), "SaveFileDataGirlLabel");
    n_.slot_data = need(s.find_child(n_.slot, "SaveFileData"), "SaveFileData");
    n_.slot_none = need(s.find_child(n_.slot, "SaveFileDataNone"), "SaveFileDataNone");
    n_.slot_data_buttons = need(s.find_child(n_.slot, "SaveFileDataButtons"), "SaveFileDataButtons");
    n_.slot_none_buttons = need(s.find_child(n_.slot, "SaveFileDataNoneButtons"), "SaveFileDataNoneButtons");
    n_.start_male = need(s.find_child(n_.slot, "SaveFileStartMaleButton"), "SaveFileStartMaleButton");
    n_.start_female = need(s.find_child(n_.slot, "SaveFileStartFemaleButton"), "SaveFileStartFemaleButton");
    n_.continue_button = need(s.find_child(n_.slot, "SaveFileContinueButton"), "SaveFileContinueButton");
    n_.erase_game = need(s.find_child(n_.slot, "SaveFileEraseButton"), "SaveFileEraseButton");
    n_.slot_arrow_left = need(s.find("SlotArrowLeft"), "SlotArrowLeft");
    n_.slot_arrow_right = need(s.find("SlotArrowRight"), "SlotArrowRight");

    n_.buttons = need(s.find("LoadScreenButtonContainer"), "LoadScreenButtonContainer");
    n_.credits = need(s.find("LoadScreenCreditsButton"), "LoadScreenCreditsButton");
    n_.gallery = need(s.find("LoadScreenGalleryButton"), "LoadScreenGalleryButton");
    n_.settings = need(s.find("LoadScreenSettingsButton"), "LoadScreenSettingsButton");
    n_.erase = need(s.find("LoadScreenEraseButton"), "LoadScreenEraseButton");
    n_.cancel = need(s.find("LoadScreenCancelButton"), "LoadScreenCancelButton");
    n_.notes = need(s.find("LoadScreenNotes"), "LoadScreenNotes");
    n_.note_version = need(s.find("LoadScreenNoteVersion"), "LoadScreenNoteVersion");
    n_.note_censor = need(s.find("LoadScreenNoteCensor"), "LoadScreenNoteCensor");

    n_.panel = need(s.find("LoadScreenSettings"), "LoadScreenSettings");
    n_.close = need(s.find("LoadScreenSettingsClose"), "LoadScreenSettingsClose");
    n_.settings_arrow_left = need(s.find("SettingsArrowLeft"), "SettingsArrowLeft");
    n_.settings_arrow_right = need(s.find("SettingsArrowRight"), "SettingsArrowRight");
    n_.reload_note = need(s.find("SettingsReloadNote"), "SettingsReloadNote");
    if (missing) {
        std::snprintf(error, error_size, "title: no node %s (layouts/title.txt or the conversion is older)", missing);
        return false;
    }
    setup_credits();
    return true;
}

void TitleScreen::setup_credits() {
    // Found, hidden, and the extras' lines kept or closed up once a load.
    Scene& s = scene_;
    Credits& c = credits_;
    c = Credits{};
    c.root = s.find_path("CreditsScreen");
    c.inner = c.root >= 0 ? s.find_child(c.root, "CreditsScreen") : -1;
    c.cont[0] = c.root >= 0 ? s.find_child(c.root, "CreditsContainer") : -1;
    c.cont[1] = c.inner >= 0 ? s.find_child(c.inner, "CreditsContainer") : -1;
    if (c.cont[0] < 0 || c.cont[1] < 0) {
        c.root = -1; // (an older conversion: Credits keeps its placeholder)
        return;
    }
    s.set_hidden(c.root, true);
    for (int k = 0; k < 2; ++k) s.place(c.cont[k], &c.x[k], &c.y0[k], &c.scale[k]);
    // What the setup included: the 10th-anniversary pictures and cover
    // (bonus.txt's bonus / page lines) and the texture mod (mod.txt).
    bool audrey = false, cover = false;
    {
        char path[96], text[2048];
        std::snprintf(path, sizeof path, "%s/bonus.txt", Scene::content_dir());
        std::uint32_t size = 0;
        if (fs::read_file(path, text, sizeof text - 1, &size)) {
            text[size] = 0;
            for (char* line = std::strtok(text, "\r\n"); line; line = std::strtok(nullptr, "\r\n")) {
                audrey = audrey || std::strncmp(line, "bonus ", 6) == 0;
                cover = cover || std::strncmp(line, "page ", 5) == 0;
            }
        }
    }
    const ContentMod& mod = content_mod();
    const bool has_mod = mod.state != ContentMod::State::None;
    for (int k = 0; k < 2; ++k) {
        // Our lines (CreditB.. / CreditT..), by their place down the column.
        struct Line {
            int node;
            float y;
        };
        std::vector<Line> lines;
        for (int i = 0; i < s.node_count(); ++i) {
            if (s.parent(i) != c.cont[k]) continue;
            // Ours: CreditB<n>... / CreditT<n>... (the PC's CreditTitle... are
            // dropped by the layout: not in the scene).
            const char* name = s.node_name(i);
            if (!name || std::strncmp(name, "Credit", 6) != 0 || (name[6] != 'B' && name[6] != 'T') || name[7] < '0' ||
                name[7] > '9') {
                continue;
            }
            // Its place down the column from the layout (the scene isn't walked yet).
            float mx = 0, my = 0;
            s.layout_move(i, &mx, &my);
            const NodeAnim* a = s.anim(i);
            lines.push_back({i, my + (a ? a->y : 0)});
            const bool is_mod = std::strstr(name, "_Mod") != nullptr;
            bool shown = true;
            if (std::strstr(name, "_Audrey")) shown = audrey;
            if (std::strstr(name, "_Cover")) shown = cover;
            if (std::strstr(name, "_Art")) shown = audrey || cover;
            if (is_mod) shown = has_mod;
            if (is_mod && has_mod) { // the mod the converter found, as mod.txt names it
                const bool heading = std::strchr(name, 'H') != nullptr && std::strchr(name, 'N') == nullptr;
                if (heading && mod.name[0]) s.set_text(i, mod.name);
                if (!heading) {
                    if (mod.author[0]) s.set_text(i, mod.author);
                    else shown = false; // (a mod Nectar doesn't know: no author, not the layout's Zoiney)
                }
            }
            s.set_hidden(i, !shown);
        }
        std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.y < b.y; });
        // The lines left out closed up: each takes its gap to the next with it.
        float removed = 0, last = 0;
        for (std::size_t j = 0; j < lines.size(); ++j) {
            const bool hidden = s.hidden(lines[j].node);
            if (hidden && j + 1 < lines.size()) removed += lines[j + 1].y - lines[j].y;
            if (NodeAnim* a = s.anim(lines[j].node)) a->y -= removed * (hidden ? 0 : 1);
            if (!hidden) last = lines[j].y - removed;
        }
        if (k == 0) c.last = last;
    }
}

void TitleScreen::show_credits(bool shown) {
    // The PC's credits shown or hidden.
    Credits& c = credits_;
    if (c.root < 0) return;
    scene_.set_hidden(c.root, !shown);
    c.risen = 0;
    // Its height (px): to the last line's foot (a line's 34 units), at the
    // bottom copy's px a unit (the scene walked by now).
    c.height = (c.last + 34) * scene_.screen_scale(c.cont[0]);
    update_credits(0);
}

void TitleScreen::update_credits(float dt) {
    // The PC's crawl: 2 units up every 0.016 s of the PC's 900, from
    // below the bottom screen up past the top one's, then from the start.
    Credits& c = credits_;
    constexpr float kPerSecond = 2.0f / 0.016f * (240.0f / 900.0f);
    c.risen += dt * kPerSecond;
    scene_.set_place(c.cont[0], c.x[0], c.y0[0] - c.risen, c.scale[0]);
    scene_.set_place(c.cont[1], c.x[1], c.y0[1] - c.risen, c.scale[1]);
}

bool TitleScreen::bind_settings(char* error, std::size_t error_size) {
    return app_.bind(&scene_, &looks_, settings_, store_, SettingsApp::Where::Title, n_.settings_arrow_left,
                     n_.settings_arrow_right, n_.reload_note, error, error_size);
}

// ---- Small helpers ------------------------------------------------------------

void TitleScreen::set_alpha(int node, float a) {
    if (NodeAnim* p = anim(node)) p->alpha = a;
}

void TitleScreen::set_group_alpha(int node, float a) {
    if (NodeAnim* p = anim(node)) p->group_alpha = a;
}

void TitleScreen::on_phase_done(void* self) { static_cast<TitleScreen*>(self)->phase_done_ = true; }

int TitleScreen::take_game_request() {
    // (Only once both screens have shown the full black: the game's load
    // then holds them black, not the title's art faintly under 98%.)
    if (game_request_ < 0 || black_draws_ < 2) return -1;
    const int r = game_request_;
    game_request_ = -1;
    return r;
}

void TitleScreen::return_from_location() {
    particles_.clear();
    // Back on the picker (B in the location), in from black, the title's music again.
    if (sounds_) sounds_->play_title_music();
    picker_shown();
    fade_ = 1;
    const float zero = 0;
    tweens_.to(&fade_, 1, &zero, params(0.5f, Ease::Linear));
}

bool TitleScreen::take_gallery_request() {
    const bool r = gallery_request_;
    gallery_request_ = false;
    return r;
}

void TitleScreen::return_from_gallery() {
    particles_.clear();
    // Back on the picker, in from black (as from the placeholders).
    picker_shown();
    fade_ = 1;
    const float zero = 0;
    tweens_.to(&fade_, 1, &zero, params(0.5f, Ease::Linear));
}

bool TitleScreen::take_reload_request() {
    const bool r = reload_request_;
    reload_request_ = false;
    return r;
}

const char* TitleScreen::state_name() const {
    switch (state_) {
        case State::Hold: case State::Intro: case State::LoopIn: return "intro";
        case State::Prompt: return "prompt";
        case State::PickerIn: case State::Picker: case State::PickerOut: return erase_mode_ ? "picker (erase)" : "picker";
        case State::SettingsIn: case State::Settings: case State::SettingsOut: return "settings";
        case State::Leaving: return "leaving";
        case State::Gallery: return "gallery";
        case State::Placeholder: return "placeholder";
        case State::Credits: return "credits";
    }
    return "?";
}

// ---- The PC's intro and loops ------------------------------------------------

void TitleScreen::start_hold() {
    tweens_.kill_all();
    state_ = State::Hold;
    // Everything starts invisible over the white backdrop.
    for (int node : {n_.background, n_.sunrise, n_.logo, n_.flash, n_.prompt}) set_alpha(node, 0);
    for (int c : n_.clouds) set_alpha(c, 0);
    for (int g : n_.girls) set_alpha(g, 0);
    for (int t : n_.tokens) set_alpha(t, 0);
    art_alpha_ = 0;
    blur_mix_ = 0;
    // The girls start off their places (the PC's y up, ours y down).
    static const float kOffset[10][2] = {{0, 40}, {0, 40}, {-40, 0}, {40, 0}, {-60, 0},
                                         {60, 0}, {-80, 0}, {80, 0}, {-100, 0}, {100, 0}};
    for (int i = 0; i < 10; ++i) {
        NodeAnim* a = anim(n_.girls[i]);
        a->x += kOffset[i][0];
        a->y += kOffset[i][1];
    }
    // The picker waits invisible.
    set_group_alpha(n_.slot, 0);
    set_group_alpha(n_.buttons, 0);
    set_group_alpha(n_.notes, 0);
    set_group_alpha(n_.slot_arrow_left, 0);
    set_group_alpha(n_.slot_arrow_right, 0);
    // The PC's company-logo sequence ends with a 1 s fade of the (already
    // clear) background: a 1 s wait.
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0;
    tweens_.insert(seq, 0, tweens_.to(&hold_, 1, &zero, params(1, Ease::Linear)));
}

void TitleScreen::start_intro() {
    state_ = State::Intro;
    // As the PC's title starts: the title's music (looping, at 0.5) with the intro.
    if (sounds_) sounds_->play_title_music();
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float half = 0.5f, one = 1;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.background)->alpha, 1, &half, params(2, Ease::Linear)));
    // Pairs from the middle out, 0.25 s apart: a quick fade and an
    // overshooting slide back to their places.
    static const float kOffset[10][2] = {{0, 40}, {0, 40}, {-40, 0}, {40, 0}, {-60, 0},
                                         {60, 0}, {-80, 0}, {80, 0}, {-100, 0}, {100, 0}};
    for (int i = 0; i < 10; ++i) {
        const float at = 0.25f * static_cast<float>(i / 2);
        NodeAnim* a = anim(n_.girls[i]);
        tweens_.insert(seq, at, tweens_.to(&a->alpha, 1, &one, params(0.25f, Ease::Linear)));
        if (kOffset[i][1] != 0) {
            const float to = a->y - kOffset[i][1];
            tweens_.insert(seq, at, tweens_.to(&a->y, 1, &to, params(1, Ease::OutBack)));
        } else {
            const float to = a->x - kOffset[i][0];
            tweens_.insert(seq, at, tweens_.to(&a->x, 1, &to, params(1, Ease::OutBack)));
        }
    }
    tweens_.insert(seq, 1.9f, tweens_.to(&anim(n_.flash)->alpha, 1, &one, params(0.2f, Ease::InCubic)));
}

void TitleScreen::start_loops() {
    state_ = State::LoopIn;
    set_alpha(n_.background, 1);
    set_alpha(n_.sunrise, 1);
    set_alpha(n_.logo, 0.25f);
    for (int c : n_.clouds) set_alpha(c, 0.94f);
    for (int t : n_.tokens) set_alpha(t, 1);

    // The logo's squash-and-stretch, then a 3 s rest (the PC tweens its color
    // to itself), endlessly; started 0.6 s in.
    NodeAnim* logo = anim(n_.logo);
    {
        struct Step {
            float sx, sy, duration;
        };
        static const Step kSteps[] = {{0.9f, 1.1f, 0.6f},    {1.1f, 0.9f, 0.35f},   {0.95f, 1.05f, 0.32f},
                                      {1.05f, 0.95f, 0.29f}, {0.975f, 1.025f, 0.26f}, {1.025f, 0.975f, 0.23f},
                                      {1.0f, 1.0f, 0.2f}};
        Tweens::Handle seq = tweens_.sequence(-1);
        bool first = true;
        for (const Step& st : kSteps) {
            const float to[2] = {st.sx, st.sy};
            Tweens::Handle tw = tweens_.to(&logo->sx, 2, to, params(st.duration, Ease::InOutSine));
            if (first) tweens_.insert(seq, 0, tw);
            else tweens_.append(seq, tw);
            first = false;
        }
        const float zero = 0;
        tweens_.append(seq, tweens_.to(&hold_, 1, &zero, params(3, Ease::OutQuad)));
        tweens_.go_to_and_play(seq, 0.6f);
    }
    // Endless: the PC's y up is our y down.
    auto bob = [&](int node, float dy, float duration, float start_at) {
        NodeAnim* a = anim(node);
        TweenParams p = params(duration, Ease::InOutSine);
        p.loops = -1;
        p.loop_type = LoopType::Yoyo;
        const float to = a->y - dy;
        Tweens::Handle h = tweens_.to(&a->y, 1, &to, p);
        if (start_at > 0) tweens_.go_to_and_play(h, start_at);
    };
    {
        // The sunrise: half a turn clockwise every 10 s.
        NodeAnim* a = anim(n_.sunrise);
        TweenParams p = params(10, Ease::Linear);
        p.loops = -1;
        p.loop_type = LoopType::Incremental;
        const float to = a->rotation - kPi;
        tweens_.to(&a->rotation, 1, &to, p);
    }
    bob(n_.clouds[0], -100, 2, 0);
    bob(n_.clouds[1], 100, 2, 0);
    static const struct {
        float dy, start_at;
    } kTokens[8] = {{25, 0}, {25, 3.5f}, {-25, 1}, {25, 0.5f}, {25, 3}, {-25, 0}, {25, 1}, {25, 2.5f}};
    for (int k = 0; k < 8; ++k) bob(n_.tokens[k], kTokens[k].dy, 2.5f, kTokens[k].start_at);
    bob(n_.logo, 16, 1.25f, 0);
    {
        // The bottom's copies: the rays turn like the top's; the icons bob
        // like their tokens, in px (laid out with pos=: 25 units at the
        // top's 1/3 px per unit, the copies being the top's size).
        NodeAnim* r = anim(n_.prompt_art[1]);
        TweenParams p = params(10, Ease::Linear);
        p.loops = -1;
        p.loop_type = LoopType::Incremental;
        const float to = r->rotation - kPi;
        tweens_.to(&r->rotation, 1, &to, p);
        for (int k = 0; k < 8; ++k) {
            NodeAnim* a = anim(n_.prompt_art[2 + k]);
            TweenParams bp = params(2.5f, Ease::InOutSine);
            bp.loops = -1;
            bp.loop_type = LoopType::Yoyo;
            const float to_oy = a->oy - kTokens[k].dy / 3.0f;
            Tweens::Handle h = tweens_.to(&a->oy, 1, &to_oy, bp);
            if (kTokens[k].start_at > 0) tweens_.go_to_and_play(h, kTokens[k].start_at);
        }
    }
    {
        // The prompt's pulse.
        NodeAnim* a = anim(n_.prompt);
        a->alpha = 0;
        TweenParams p = params(1, Ease::InOutCubic);
        p.loops = -1;
        p.loop_type = LoopType::Yoyo;
        const float one = 1;
        prompt_pulse_ = tweens_.to(&a->alpha, 1, &one, p);
    }
    // The flash fades and the logo comes up; then touches count.
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0, one = 1;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.flash)->alpha, 1, &zero, params(1, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&logo->alpha, 1, &one, params(0.5f, Ease::Linear)));
    // The bottom's art comes up as the top's flash clears.
    tweens_.insert(seq, 0, tweens_.to(&art_alpha_, 1, &one, params(1, Ease::Linear)));
}

void TitleScreen::apply_prompt_art() {
    // The sharp art for the prompt; for the picker the background and icons
    // crossfade to their blurred copies (the rays stay) under the veil.
    constexpr float kVeil = 0.25f;
    const float sharp = art_alpha_ * (1 - blur_mix_), soft = art_alpha_ * blur_mix_;
    // The background: through the intro, as the top's fades in (over the
    // white backdrop, as the top's); after it,
    // with the rest (the blurred one covers it for the picker).
    const bool intro = state_ == State::Hold || state_ == State::Intro;
    set_alpha(n_.prompt_art[0], intro ? anim(n_.background)->alpha : art_alpha_);
    set_alpha(n_.prompt_art[1], art_alpha_);
    set_alpha(n_.prompt_blur[0], soft);
    for (int k = 0; k < 8; ++k) {
        set_alpha(n_.prompt_art[2 + k], sharp);
        set_alpha(n_.prompt_blur[1 + k], soft);
        anim(n_.prompt_blur[1 + k])->oy = anim(n_.prompt_art[2 + k])->oy; // bob together
    }
    set_alpha(n_.veil, kVeil * soft);
}

void TitleScreen::skip_to_picker() {
    if (!loaded_) return;
    if (state_ == State::Hold || state_ == State::Intro) {
        // No intro: the girls in their places and the loops running.
        tweens_.kill_all();
        for (int i = 0; i < 10; ++i) {
            NodeAnim* a = anim(n_.girls[i]);
            a->x = girl_home_[i][0];
            a->y = girl_home_[i][1];
            a->alpha = 1;
        }
        start_loops();
        set_alpha(n_.flash, 0);
        set_alpha(n_.logo, 1);
    } else if (state_ != State::Prompt && state_ != State::LoopIn) {
        return; // already past the prompt
    }
    tweens_.kill(prompt_pulse_);
    prompt_pulse_ = 0;
    picker_shown();
}

// ---- Prompt and picker (the PC's prompt tapped, its load screen) ----------------

void TitleScreen::picker_shown() {
    state_ = State::Picker;
    set_alpha(n_.prompt, 0);
    blur_mix_ = 1; // the art stays, blurred (it may still be fading in: a reload)
    set_group_alpha(n_.slot, 1);
    anim(n_.slot)->oy = 0;
    set_group_alpha(n_.slot_arrow_left, 1);
    set_group_alpha(n_.slot_arrow_right, 1);
    set_group_alpha(n_.buttons, 1);
    set_group_alpha(n_.notes, kNotesAlpha);
    fade_ = 0;
    refresh_slot();
}

void TitleScreen::start_picker_in() {
    // The PC also stops the logo's loops and moves it up for its load
    // screen; ours is on the bottom screen, so the logo keeps looping
    // (Nectar's own change from the PC).
    tweens_.kill(prompt_pulse_);
    prompt_pulse_ = 0;
    state_ = State::PickerIn;
    refresh_slot();
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0, one = 1;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.prompt)->alpha, 1, &zero, params(0.5f, Ease::Linear)));
    // The art blurs and the veil comes up, the PC's 0.5 s ease (its load screen's background).
    tweens_.insert(seq, 0, tweens_.to(&blur_mix_, 1, &one, params(0.5f, Ease::OutSine)));
    // The slot: the PC's first file, 0.2 s in: fades up and rises with an overshoot.
    NodeAnim* slot = anim(n_.slot);
    slot->group_alpha = 0;
    slot->oy = kSlotDrop;
    tweens_.insert(seq, 0.2f, tweens_.to(&slot->group_alpha, 1, &one, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0.2f, tweens_.to(&slot->oy, 1, &zero, params(0.5f, Ease::OutBack)));
    tweens_.insert(seq, 0.2f, tweens_.to(&anim(n_.slot_arrow_left)->group_alpha, 1, &one, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0.2f, tweens_.to(&anim(n_.slot_arrow_right)->group_alpha, 1, &one, params(0.25f, Ease::Linear)));
    set_group_alpha(n_.buttons, 0);
    tweens_.insert(seq, 0.75f, tweens_.to(&anim(n_.buttons)->group_alpha, 1, &one, params(0.25f, Ease::Linear)));
    set_group_alpha(n_.notes, 0);
    const float notes = kNotesAlpha;
    tweens_.insert(seq, 0.25f, tweens_.to(&anim(n_.notes)->group_alpha, 1, &notes, params(0.5f, Ease::Linear)));
}

void TitleScreen::start_picker_out() {
    state_ = State::PickerOut;
    erase_mode_ = false;
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_left)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_right)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.buttons)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.notes)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&blur_mix_, 1, &zero, params(0.25f, Ease::Linear)));
}

void TitleScreen::set_notes() {
    // The game's build version (the converter reads it from the game's data)
    // over Nectar's (Nectar's own change from the PC: it shows the game's
    // alone). One space each, the numbers not lined up (the digits' widths
    // differ anyway). The censor note from the save's flag, as the PC. Its
    // censored words are written here, the same for every copy (the store
    // copies' own words differ by where the game came from).
    char version[96];
    // (The January 23 build has no version of its own: Nectar names it.)
    const char* game = store_->january()                ? "January 23"
                       : store_->game_version().empty() ? "? (convert again)"
                                                        : store_->game_version().c_str();
    std::snprintf(version, sizeof version, "HuniePop: %s\nNectar: %s", game, version_string());
    scene_.set_text(n_.note_version, version);
    scene_.set_text(n_.note_censor, store_->uncensored() ? "Uncensored" : "Standard Build");
}

void TitleScreen::refresh_slot() {
    char text[32];
    std::snprintf(text, sizeof text, "%s%d", game_text(GameText::SaveData), slot_ + 1);
    scene_.set_text(n_.slot_title, text);
    // The PC's card (each save file's on its load screen): a started file shows its
    // data and Continue; an unused one "No Data" and Start Male / Female.
    const save::SlotSummary slot = store_->game().slot(slot_);
    const bool has_data = slot.started;
    const bool any_started = store_->game().any_started();
    scene_.set_hidden(n_.slot_data, !has_data);
    scene_.set_hidden(n_.slot_none, has_data);
    scene_.set_hidden(n_.slot_data_buttons, !has_data);
    scene_.set_hidden(n_.slot_none_buttons, has_data);
    // Erase mode: the file's Continue becomes Erase Game.
    scene_.set_hidden(n_.continue_button, erase_mode_);
    scene_.set_hidden(n_.erase_game, !erase_mode_);
    // Money and hunie: the PC's currency format without the sign (99,999).
    auto currency = [](int v, char* out, std::size_t n) {
        char digits[16];
        std::snprintf(digits, sizeof digits, "%d", v);
        const int len = static_cast<int>(std::strlen(digits));
        std::size_t o = 0;
        for (int i = 0; i < len && o + 2 < n; ++i) {
            out[o++] = digits[i];
            const int left = len - 1 - i;
            if (left > 0 && left % 3 == 0 && digits[i] != '-') out[o++] = ',';
        }
        out[o] = 0;
    };
    char money[24], hunie[24], percent[8];
    currency(has_data ? slot.money : 0, money, sizeof money);
    currency(has_data ? slot.hunie : 0, hunie, sizeof hunie);
    std::snprintf(percent, sizeof percent, "%d%%", has_data ? slot.percent : 0);
    scene_.set_text(n_.slot_money, money);
    scene_.set_text(n_.slot_hunie, hunie);
    scene_.set_text(n_.slot_percent, percent);
    if (has_data) {
        scene_.set_text(n_.slot_date, save::date_text(slot.minutes).c_str());
        scene_.set_text(n_.slot_time, save::daytime_text(save::daytime(slot.minutes)));
        scene_.set_text(n_.slot_location, store_->location_name(slot.location));
        scene_.set_text(n_.slot_girl, store_->girl_name(slot.girl));
    }
    // Erase and Cancel trade places; neither shows with no game started,
    // and then the row is centered (as the PC's load screen does).
    scene_.set_hidden(n_.erase, !any_started || erase_mode_);
    scene_.set_hidden(n_.cancel, !any_started || !erase_mode_);
    anim(n_.buttons)->ox = any_started ? 0 : buttons_center_shift_;
}

// ---- Settings (the load screen's Settings button, the phone's Settings app) ----

void TitleScreen::settings_shown() {
    state_ = State::Settings;
    // (The arrows stay hidden: swipes and dots.)
    for (int node : {n_.panel}) {
        scene_.set_hidden(node, false);
        anim(node)->oy = 0;
    }
    anim(n_.reload_note)->oy = 0;
    set_group_alpha(n_.slot, 0);
    set_group_alpha(n_.slot_arrow_left, 0);
    set_group_alpha(n_.slot_arrow_right, 0);
    set_group_alpha(n_.buttons, 0);
    set_group_alpha(n_.notes, 0);
    app_.set_note_allowed(true);
    app_.open();
}

void TitleScreen::start_settings_in() {
    state_ = State::SettingsIn;
    app_.stop_slide();
    for (int node : {n_.panel}) {
        scene_.set_hidden(node, false);
        anim(node)->oy = kPanelRise;
    }
    anim(n_.reload_note)->oy = kPanelRise;
    app_.set_note_allowed(true); // the note, now that the panel shows
    app_.open();
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0;
    // Down from the top of the bottom screen, the PC's 0.5 s and ease.
    for (int node : {n_.panel, n_.settings_arrow_left, n_.settings_arrow_right, n_.reload_note}) {
        tweens_.insert(seq, 0, tweens_.to(&anim(node)->oy, 1, &zero, params(0.5f, Ease::OutSine)));
    }
    // The picker and the buttons fade away meanwhile.
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_left)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_right)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.buttons)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.notes)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
}

void TitleScreen::start_settings_out() {
    state_ = State::SettingsOut;
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float up = kPanelRise, one = 1;
    for (int node : {n_.panel, n_.settings_arrow_left, n_.settings_arrow_right, n_.reload_note}) {
        tweens_.insert(seq, 0, tweens_.to(&anim(node)->oy, 1, &up, params(0.5f, Ease::InSine)));
    }
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot)->group_alpha, 1, &one, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_left)->group_alpha, 1, &one, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_right)->group_alpha, 1, &one, params(0.5f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.buttons)->group_alpha, 1, &one, params(0.5f, Ease::Linear)));
    const float notes = kNotesAlpha;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.notes)->group_alpha, 1, &notes, params(0.5f, Ease::Linear)));
}

// ---- Leaving and placeholders ------------------------------------------------------

void TitleScreen::start_leaving(int slot, int gender) {
    state_ = State::Leaving;
    if (sounds_) sounds_->fade_music(3.5f); // a file chosen, as the PC: the music fades over 3.5 s
    leaving_slot_ = slot;
    leaving_gender_ = gender;
    std::snprintf(placeholder_text_, sizeof placeholder_text_, "Slot %d%s: the game comes in later milestones",
                  slot + 1, gender == 0 ? " (male)" : gender == 1 ? " (female)" : "");
    phase_done_ = false;
    Tweens::Handle seq = tweens_.sequence(1, LoopType::Restart, on_phase_done, this);
    const float zero = 0, one = 1, drop = kSlotDrop;
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.buttons)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_left)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0, tweens_.to(&anim(n_.slot_arrow_right)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0.25f, tweens_.to(&anim(n_.notes)->group_alpha, 1, &zero, params(0.5f, Ease::Linear)));
    // The PC's first file: drops at 0.3 s, fades at 0.55 s.
    tweens_.insert(seq, 0.55f, tweens_.to(&anim(n_.slot)->group_alpha, 1, &zero, params(0.25f, Ease::Linear)));
    tweens_.insert(seq, 0.3f, tweens_.to(&anim(n_.slot)->oy, 1, &drop, params(0.5f, Ease::InBack)));
    // The transition overlay. The PC then holds 1.5 s at black (fading its
    // music); Nectar goes on at once, so the travel card shows sooner
    // (Nectar's own change from the PC).
    tweens_.insert(seq, 1.0f, tweens_.to(&fade_, 1, &one, params(1.5f, Ease::Linear)));
}

void TitleScreen::show_placeholder(const char* what) {
    state_ = State::Placeholder;
    placeholder_ = what;
    if (what) {
        std::snprintf(placeholder_text_, sizeof placeholder_text_, "%s: comes in a later milestone", what);
        const float one = 1;
        tweens_.to(&fade_, 1, &one, params(0.25f, Ease::Linear));
    }
}

// ---- Buttons (the PC's button state transitions) ------------------------------------

bool TitleScreen::button_active(int b) const {
    if (b < 0 || looks_.disabled(b)) return false;
    if (state_ == State::Picker) {
        return b == n_.start_male || b == n_.start_female || b == n_.continue_button || b == n_.erase_game ||
               b == n_.credits || b == n_.gallery || b == n_.settings || b == n_.erase || b == n_.cancel;
    }
    if (state_ == State::Settings) return b == n_.close || app_.button_active(b);
    return false;
}

void TitleScreen::set_button_enabled(int b, bool enabled) { looks_.set_enabled(b, enabled); }

void TitleScreen::apply_button_state(int b, ButtonState state) { looks_.apply(b, state); }

void TitleScreen::press(int b) {
    // The PC's button click: its click sound, burst and ripple.
    if (sounds_) sounds_->play_sound(scene_.node_sound(b, formats::NodeSoundKind::ButtonClick));
    particles_.click(b, tap_, tap_x_, tap_y_);
    tap_ = false;
    if (state_ == State::Picker) {
        if (b == n_.start_male) start_leaving(slot_, 0);
        else if (b == n_.start_female) start_leaving(slot_, 1);
        else if (b == n_.continue_button) start_leaving(slot_, -1);
        else if (b == n_.erase_game) {
            // The PC's erase: the file reset, the save written.
            if (store_->game().erase(slot_)) store_->write();
            else platform::log("erase: slot %d couldn't be reset", slot_ + 1);
            erase_mode_ = false;
            refresh_slot();
        } else if (b == n_.credits) {
            particles_.clear(); // the PC's credits cover the title at once: no burst seen
            if (credits_.root >= 0) {
                state_ = State::Credits;
                show_credits(true);
            } else {
                show_placeholder("Credits");
            }
        } else if (b == n_.gallery) {
            particles_.clear(); // as the gallery does
            state_ = State::Gallery;
            gallery_request_ = true;
        }
        else if (b == n_.settings) start_settings_in();
        else if (b == n_.erase || b == n_.cancel) {
            erase_mode_ = b == n_.erase;
            refresh_slot();
        }
        return;
    }
    if (state_ != State::Settings) return;
    if (b == n_.close) {
        start_settings_out();
        return;
    }
    switch (app_.press(b)) {
        case SettingsApp::Action::ScreenMode:
            // New art: applied now (the app reloads the title, which comes
            // back with Settings open).
            reopen_settings_ = true;
            reload_request_ = true;
            break;
        case SettingsApp::Action::Censorship: set_notes(); break;
        default: break; // Add 10,000 needs a running game; the mod's art shows in the game
    }
    if (sounds_) sounds_->refresh(); // the PC's audio refresh: the volumes, the voice mode
}

void TitleScreen::handle_touch(const input::State& in) {
    static float last_x = 0, last_y = 0;
    const bool down = in.touch.down;
    if (down) {
        last_x = in.touch.x;
        last_y = in.touch.y;
    }
    // Settings: a swipe across the page, the next or previous one; it
    // cancels a button press it began on. (Swipes and dots in place of the
    // PC's arrows: Nectar's own)
    if (state_ == State::Settings) {
        // The page dots (core/page_dots.h): a press on them that isn't on a
        // button goes to that page; the finger kept on the row follows it,
        // page by page. The touch is theirs until let go.
        {
            int to = -1;
            if (down && !was_touching_) {
                const int b = scene_.hit_test(gfx::Screen::Bottom, last_x, last_y);
                to = app_.button_active(b) ? -1 : app_.dot_at(last_x, last_y, false);
                dot_scrub_ = to >= 0;
            } else if (down && dot_scrub_) {
                to = app_.dot_at(last_x, last_y, true);
            }
            if (to >= 0 && to != app_.frame()) {
                if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
                settings_swipe_.cancel();
                app_.jump(to);
            }
            if (dot_scrub_) {
                if (!down) dot_scrub_ = false;
                was_touching_ = down;
                return;
            }
        }
        if (down && was_touching_ && settings_swipe_.tracking() && settings_swipe_.move(last_x, last_y, 1.0f / 60)) {
            if (pressed_ >= 0) {
                apply_button_state(pressed_, looks_.disabled(pressed_) ? ButtonState::Disabled : ButtonState::Normal);
                pressed_ = -1;
            }
            app_.drag(settings_swipe_.offset());
        }
        if (!down && was_touching_ && settings_swipe_.swiping()) {
            const int dir = settings_swipe_.end(300);
            settings_swipe_.cancel();
            if (dir && sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            app_.release(dir); // on out and the next in, or back
            was_touching_ = down;
            return;
        }
        if (down && !was_touching_) settings_swipe_.begin(last_x, last_y);
    }
    if (!down) settings_swipe_.cancel();
    if (down && !was_touching_) {
        if (state_ == State::Prompt) {
            start_picker_in();
        } else if (state_ == State::Placeholder) {
            // (handled with B as well, in update)
        } else if (state_ == State::Picker || state_ == State::Settings) {
            // The arrows: the save picker's, or the Settings frames'.
            const bool picker = state_ == State::Picker;
            const int left = n_.slot_arrow_left, right = n_.slot_arrow_right;
            float ax, ay;
            for (int side = 0; side < 2; ++side) {
                bool hit;
                if (picker) {
                    scene_.screen_position(side == 0 ? left : right, &ax, &ay);
                    const float dx = last_x - ax, dy = last_y - ay;
                    hit = dx * dx + dy * dy <= kArrowReach * kArrowReach;
                } else {
                    hit = app_.arrow_at(last_x, last_y) == (side == 0 ? -1 : 1);
                }
                if (hit) {
                    // The gallery's page-flip sound.
                    if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
                    if (picker) {
                        slot_ = (slot_ + (side == 0 ? kSlots - 1 : 1)) % kSlots;
                        refresh_slot();
                    } else {
                        app_.step(side == 0 ? -1 : 1);
                    }
                    was_touching_ = down;
                    return;
                }
            }
            const int b = scene_.hit_test(gfx::Screen::Bottom, last_x, last_y);
            if (button_active(b)) {
                pressed_ = b;
                apply_button_state(b, ButtonState::Down);
            }
        }
    } else if (!down && was_touching_ && pressed_ >= 0) {
        const int b = pressed_;
        pressed_ = -1;
        apply_button_state(b, looks_.disabled(b) ? ButtonState::Disabled : ButtonState::Normal);
        // Counts when released over the same button (the PC's click).
        if (scene_.hit_test(gfx::Screen::Bottom, last_x, last_y) == b && button_active(b)) {
            tap_ = true;
            tap_x_ = last_x;
            tap_y_ = last_y;
            press(b);
        }
    }
    was_touching_ = down;
}

// ---- Per frame ---------------------------------------------------------------

void TitleScreen::update(float dt, const input::State& raw) {
    if (!loaded_) return;
    // The hidden menus' code; its B and A do nothing else.
    input::State in = raw;
    for (unsigned key : {input::kUp, input::kDown, input::kLeft, input::kRight, input::kB, input::kA}) {
        if ((in.pressed & key) && app_.code_key(key, state_ == State::Settings)) in.pressed &= ~key;
    }
    particles_.update(dt);
    // (The scene is walked once a frame after the logic, run.cpp; the hit
    // tests read the last frame's positions.)
    update_focus(&in); // the D-pad's frame and A
    handle_touch(in);
    switch (state_) {
        case State::Prompt:
            if (in.pressed & input::kA) start_picker_in();
            break;
        case State::Picker:
            if (in.pressed & (input::kLeft | input::kRight)) {
                if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
                slot_ = (slot_ + ((in.pressed & input::kLeft) ? kSlots - 1 : 1)) % kSlots;
                refresh_slot();
            }
            if (in.pressed & input::kB) {
                if (erase_mode_) {
                    erase_mode_ = false;
                    refresh_slot();
                } else {
                    start_picker_out();
                }
            }
            break;
        case State::Settings:
            app_.update_slide(dt);
            if ((in.pressed & (input::kLeft | input::kRight | input::kL | input::kR)) && !app_.sliding()) {
                if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
                app_.release((in.pressed & (input::kLeft | input::kL)) ? -1 : 1);
            }
            if (in.pressed & input::kB) start_settings_out();
            break;
        case State::Credits:
            // As the PC's credits: a tap (or B, or A) closes it.
            update_credits(dt);
            // Gone past the top screen: back to the save menu by itself, or a
            // tap, B or A sooner (Nectar's own: the PC's loops).
            if (credits_.risen > 480 + credits_.height || (in.pressed & (input::kB | input::kA)) ||
                (in.touch.down && !was_touching_)) {
                show_credits(false);
                state_ = State::Picker;
                picker_shown();
            }
            break;
        case State::Placeholder:
            if ((in.pressed & input::kB) || (in.touch.down && !was_touching_)) {
                state_ = State::Picker;
                const float zero = 0;
                tweens_.to(&fade_, 1, &zero, params(0.25f, Ease::Linear));
                picker_shown();
                fade_ = 1; // fades back from black
                tweens_.to(&fade_, 1, &zero, params(0.5f, Ease::Linear));
            }
            break;
        default:
            break;
    }
    tweens_.update(dt);
    apply_prompt_art();
    // The prompt's outline pulses and fades with it.
    for (int node : n_.prompt_outline) set_alpha(node, anim(n_.prompt)->alpha);
    if (phase_done_) {
        phase_done_ = false;
        switch (state_) {
            case State::Hold: start_intro(); break;
            case State::Intro: start_loops(); break;
            case State::LoopIn: state_ = State::Prompt; break;
            case State::PickerIn: state_ = State::Picker; break;
            case State::PickerOut: {
                state_ = State::Prompt;
                NodeAnim* a = anim(n_.prompt);
                TweenParams p = params(1, Ease::InOutCubic);
                p.loops = -1;
                p.loop_type = LoopType::Yoyo;
                a->alpha = 0;
                const float one = 1;
                prompt_pulse_ = tweens_.to(&a->alpha, 1, &one, p);
                break;
            }
            case State::SettingsIn: state_ = State::Settings; break;
            case State::SettingsOut: {
                state_ = State::Picker;
                for (int node : {n_.panel, n_.settings_arrow_left, n_.settings_arrow_right}) {
                    scene_.set_hidden(node, true);
                }
                app_.set_note_allowed(false);
                app_.close(); // saved if changed
                break;
            }
            case State::Leaving:
                // Continue on a started slot: the game. A new game (the PC's
                // Start Male / Female): the empty slot's gender set, then the
                // game starts it. Anything else: the placeholder note.
                if (leaving_gender_ < 0 && store_->game().slot(leaving_slot_).started) {
                    game_request_ = leaving_slot_;
                    fade_ = 1;
                    black_draws_ = 0;
                } else if (leaving_gender_ >= 0 && !store_->game().slot(leaving_slot_).started) {
                    store_->game().set_slot_int(leaving_slot_, "settingsGender", leaving_gender_);
                    game_request_ = leaving_slot_;
                    fade_ = 1;
                    black_draws_ = 0;
                } else {
                    show_placeholder(nullptr);
                }
                break;
            default: break;
        }
    }
}

void TitleScreen::focus_candidates(std::vector<int>* out) const {
    if (state_ == State::Picker) {
        for (int b : {n_.continue_button, n_.start_male, n_.start_female, n_.erase_game, n_.erase, n_.cancel, n_.gallery,
                      n_.settings, n_.credits}) {
            float x0, y0, x1, y1;
            if (button_active(b) && scene_.button_rect(b, &x0, &y0, &x1, &y1)) out->push_back(b);
        }
    } else if (state_ == State::Settings && !app_.sliding()) {
        for (int i = 0; i < scene_.node_count(); ++i) {
            float x0, y0, x1, y1;
            if (scene_.is_button(i) && button_active(i) && scene_.button_rect(i, &x0, &y0, &x1, &y1)) out->push_back(i);
        }
    }
}

bool TitleScreen::focus_art(int b, float* x0, float* y0, float* x1, float* y1) const {
    if (!scene_.button_rect(b, x0, y0, x1, y1)) return false;
    // The art inside its sprite, measured per button (rendered with and
    // without it): px off the box's left, top, right and bottom (the
    // Settings' Close: a share of its size, padding all round; the pills:
    // their soft shadow falls right and below).
    const float w = *x1 - *x0, h = *y1 - *y0;
    float l = 0, t = 0, r = 0, bt = 0;
    if (b == n_.close) {
        l = 0.054f * w, t = 0.148f * h, r = 0.054f * w, bt = 0.148f * h;
    } else if (b == n_.continue_button || b == n_.start_male || b == n_.start_female || b == n_.erase_game) {
        l = 1.0f, t = 2.1f, r = 3.1f, bt = 4.2f; // the save's pills
    } else if (b == n_.credits || b == n_.gallery || b == n_.settings || b == n_.erase || b == n_.cancel) {
        l = 1.3f, t = 2.1f, r = 3.0f, bt = 2.8f; // the row along the bottom
    }
    *x0 += l, *y0 += t, *x1 -= r, *y1 -= bt;
    return true;
}

void TitleScreen::update_focus(input::State* in) {
    if (in->touch.down) focus_shown_ = false; // the stylus takes over
    std::vector<int> cands;
    focus_candidates(&cands);
    // An edge roll's landing: once the slot's or the page's buttons are up,
    // the one in the row it left, at the side it comes in from.
    if (roll_dir_ != 0 && !cands.empty() && ++roll_frames_ >= 2) {
        int best = -1;
        float best_dy = 0, best_x = 0;
        for (int c : cands) {
            float x0, y0, x1, y1;
            if (!focus_art(c, &x0, &y0, &x1, &y1)) continue;
            const float dy = std::fabs((y0 + y1) / 2 - roll_y_), x = (x0 + x1) / 2;
            if (best < 0 || dy < best_dy - 4 || (dy < best_dy + 4 && (roll_dir_ > 0 ? x < best_x : x > best_x))) {
                best = c, best_dy = dy, best_x = x;
            }
        }
        if (best >= 0) focus_ = best;
        roll_dir_ = 0;
    } else if (roll_dir_ != 0 && ++roll_frames_ > 90) {
        roll_dir_ = 0;
    }
    bool has = false;
    for (int c : cands) has = has || c == focus_;
    if (!has && roll_dir_ == 0) focus_ = cands.empty() ? -1 : cands[0];
    if (cands.empty()) return;
    const unsigned dirs = in->pressed & (input::kUp | input::kDown | input::kLeft | input::kRight);
    if (dirs) {
        if (!focus_shown_) {
            focus_shown_ = true;
            in->pressed &= ~(input::kUp | input::kDown); // (the first press only shows the frame)
            if (dirs & (input::kLeft | input::kRight)) in->pressed &= ~(input::kLeft | input::kRight);
            return;
        }
        float cx0, cy0, cx1, cy1;
        int best = -1;
        float cy = 0;
        if (focus_art(focus_, &cx0, &cy0, &cx1, &cy1)) {
            const float cx = (cx0 + cx1) / 2;
            cy = (cy0 + cy1) / 2;
            float best_score = 0;
            for (int c : cands) {
                if (c == focus_) continue;
                float x0, y0, x1, y1;
                if (!focus_art(c, &x0, &y0, &x1, &y1)) continue;
                const float dx = (x0 + x1) / 2 - cx, dy = (y0 + y1) / 2 - cy;
                // Left / right keep to the row.
                const float row = 0.5f * std::max(cy1 - cy0, y1 - y0);
                float score = -1;
                if ((dirs & input::kRight) && dx > 4 && std::fabs(dy) <= row) score = dx + 2 * std::fabs(dy);
                if ((dirs & input::kLeft) && dx < -4 && std::fabs(dy) <= row) score = -dx + 2 * std::fabs(dy);
                if ((dirs & input::kDown) && dy > 4) score = dy + 2 * std::fabs(dx);
                if ((dirs & input::kUp) && dy < -4) score = -dy + 2 * std::fabs(dx);
                if (score >= 0 && (best < 0 || score < best_score)) best = c, best_score = score;
            }
        }
        if (best >= 0) {
            focus_ = best;
            in->pressed &= ~dirs;
        } else {
            in->pressed &= ~(input::kUp | input::kDown); // (left / right at an edge: the slot or page, below)
            if (dirs & (input::kLeft | input::kRight)) {
                roll_dir_ = (dirs & input::kRight) ? 1 : -1;
                roll_y_ = cy;
                roll_frames_ = 0;
            }
        }
    }
    if (focus_shown_ && focus_ >= 0 && (in->pressed & input::kA)) {
        in->pressed &= ~input::kA;
        apply_button_state(focus_, ButtonState::Normal);
        tap_ = false;
        press(focus_);
    }
}

void TitleScreen::draw(gfx::Screen screen) {
    // The intro's white backdrop under the bottom's art (the layout's
    // gradient after it).
    static const gfx::Color kWhite{255, 255, 255, 255};
    const bool intro = state_ == State::Hold || state_ == State::Intro;
    if (screen == gfx::Screen::Bottom) scene_.override_fill(gfx::Screen::Bottom, intro ? &kWhite : nullptr);
    scene_.draw(screen);
    // The bottom screen's backdrop is white through the intro, like the
    // top's, with the background fading in over it as the top's does; the
    // flash then covers both, and as it fades the bottom's own design
    // (gradient, rays, icons, prompt) shows from under it.
    if (screen == gfx::Screen::Bottom) {
        if (state_ == State::Intro || state_ == State::LoopIn) { // the top's flash, on both
            const float white = anim(n_.flash)->alpha;
            if (white > 0.001f) {
                gfx::fill_rect(0, 0, gfx::kBottomWidth, gfx::kScreenHeight,
                               {255, 255, 255, static_cast<std::uint8_t>(white * 255 + 0.5f)});
            }
        }
    }
    if (fade_ > 0.001f) {
        const float w = gfx::screen_width(screen);
        gfx::fill_rect(0, 0, w, gfx::kScreenHeight, {0, 0, 0, static_cast<std::uint8_t>(fade_ * 255 + 0.5f)});
    }
    if (game_request_ >= 0 && fade_ >= 1) ++black_draws_;
    // The focus frame (the gallery's pale frame, 2 px, 3 px out).
    float x0, y0, x1, y1;
    if (screen == gfx::Screen::Bottom && focus_shown_ && focus_ >= 0 && state_ != State::Credits && focus_art(focus_, &x0, &y0, &x1, &y1)) {
        const gfx::Color c{0xff, 0xe6, 0xf7, 255};
        x0 -= 3, y0 -= 3, x1 += 3, y1 += 3;
        gfx::fill_rect(x0, y0, x1 - x0, 2, c);
        gfx::fill_rect(x0, y1 - 2, x1 - x0, 2, c);
        gfx::fill_rect(x0, y0, 2, y1 - y0, c);
        gfx::fill_rect(x1 - 2, y0, 2, y1 - y0, c);
    }
    if (state_ == State::Placeholder && screen == gfx::Screen::Bottom && fade_ > 0.9f) {
        gfx::draw_text(12, 100, 12, {230, 230, 230, 255}, placeholder_text_);
        gfx::draw_text(12, 124, 12, {160, 160, 160, 255}, "B or touch: back to the title");
    }
}

} // namespace nectar::core
