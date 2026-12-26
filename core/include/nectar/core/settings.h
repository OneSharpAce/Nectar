#pragma once
// Settings, kept in settings.txt on the SD card. Plain "key=value" lines;
// unknown keys are ignored.
//
// Nectar's own (the screen, the girls' look, the light, motion, the hidden
// menus) live only here. The PC's (volumes, voice, particle limit) live in
// the PC's save file and are kept here too.

namespace nectar::core {

enum class VoiceMode { FullVoice, Boops };          // the PC's voice setting
enum class ParticleLimit { High, Medium, Low };     // the PC's particle limit

// The Mods frame (Nude Mod, or Texture Mod; hidden until the code): an
// installed texture mod's art on or off in the game, shown only when the
// converter found the mod and the game's own art (.bak). On by default:
// converting the mod says you want it.
enum class ModChoice { Off, On };

// The texture mod the converter found in the player's game folder
// (content/mod.txt). Nectar ships no mod art.
struct ContentMod {
    enum class State {
        None, // no mod: the Mods frame is hidden
        Both, // the game's art and the mod's: the Mods frame switches them
        Only, // the mod's art is the only art (no backup of the game's): no frame
    };
    State state = State::None;
    char id[40] = "";     // its sheets: <scene>.<collection>+<id>.sht (Both)
    char name[64] = "";   // e.g. "Nude During Sex (Enhanced Art)"
    char author[48] = ""; // credited when found ("" for a mod we don't know)
};
// Reads <content_dir>/mod.txt (e.g. Scene::content_dir()); missing: None.
void load_content_mod(const char* content_dir);
const ContentMod& content_mod();

// The hidden cheat frames' bits (on/off each).
enum Cheat : unsigned {
    kCheatUnlimitedMoves = 1u << 0,
    kCheatMaxSentiment = 1u << 1,
    kCheatInstantPassion = 1u << 2,
    kCheatAlwaysFull = 1u << 3,
    kCheatAlwaysDrunk = 1u << 4,
    // (1u << 5: unused; load_settings reads it as NudeCheat::SexStart.)
    kCheatUnlimitedMunie = 1u << 6,
    kCheatUnlimitedHunie = 1u << 7,
    // (1u << 8: a test build's No Drain switch; load_settings reads it as BonusDrain::None.)
};

// The Nude Cheats frame: one choice. Normal: as the PC (the bonus round's bra
// off past 1/2 of the goal; with a mod the bra past 30%, the panties past 60%). Sex Start: both
// off from the bonus round's start. Always: nude everywhere (topless without
// a mod).
enum class NudeCheat { Normal, SexStart, Always };
// Motion (Nectar's): the pan the PC gives the place and the girls with the
// mouse. Off: none. Auto: a slow swing on its own. Gyro: the console's turn
// in place of the mouse (2026-12-25; was Off / Background / Both).
enum class Motion { Off, Auto, Gyro };
// Bonus Round Cheats (Nectar's, 2026-12-26): how fast the bonus round's bar
// drains by itself. Normal: as the PC (by difficulty). Half: half as fast.
// None: it doesn't.
enum class BonusDrain { Normal, Half, None };

// LED Color (Nectar's): the console's light at a text and the HunieBee
// word's pulse with it. The first is the HunieBee's blue, the default. `led`:
// the light's peak per channel (the pulse's 148 of the blue; the light is
// bright); `ui`: the pulse's tint (the light parts of the tab's word,
// converted grey) and the frame's swatch.
struct LedColor {
    const char* name; // as the frame shows it
    const char* key;  // settings.txt led_color=
    unsigned char led[3];
    unsigned char ui[3];
};
constexpr int kLedColorCount = 9;
extern const LedColor kLedColors[kLedColorCount];

struct Settings {
    bool wide_top = true;                    // Screen View: 800px (false: 400px); load_settings: by model
    // Girl Scale (Nectar's): Default (20% bigger than the PC; the
    // tops of the tallest hair go off screen) or Full Hair (8% bigger; every
    // hairstyle shows whole).
    bool girl_full_hair = false;
    // 3D Style (Nectar's): Curved (the girls each one picture bent by her
    // depth, the gallery photos by theirs) or Layers (her pieces flat at
    // their layers' depths, the photos flat). Only on models with the 3D
    // screen.
    bool layers_3d = false;
    // Gift Column (Nectar's): a date's gift column and phone slot on the
    // board's right (the default) or left.
    bool gift_column_left = false;
    bool message_led = true;                 // Message Light: the console's light at a text (Nectar's)
    int led_color = 0;                       // LED Color: kLedColors (0 the HunieBee's blue)
    Motion motion = Motion::Auto;            // Motion: the pan (off, on its own, by the gyroscope)
    BonusDrain bonus_drain = BonusDrain::Normal; // Bonus Round Cheats: the bar's drain
    // The PC's settings and defaults (as its game system has them).
    int music_volume = 10, sound_volume = 10, voice_volume = 10; // 0..10
    VoiceMode voice = VoiceMode::FullVoice;
    ParticleLimit particles = ParticleLimit::High;
    // Hidden menus: shown always, or after the code.
    bool hidden_menus_always = false;
    unsigned cheats = 0; // Cheat bits
    NudeCheat nude = NudeCheat::Normal;
    ModChoice mod = ModChoice::On;
};

// Missing or unreadable file: the defaults.
Settings load_settings();
bool save_settings(const Settings& settings);


} // namespace nectar::core
