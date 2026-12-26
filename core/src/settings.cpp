#include "nectar/core/settings.h"

#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nectar::core {

// LED Color's choices: the light's peak per channel, then the pulse's tint.
// Blue first: the HunieBee's (the light's blue, the word's #6cc4ea).
const LedColor kLedColors[kLedColorCount] = {
    {"Blue", "blue", {0, 0, 148}, {0x6c, 0xc4, 0xea}},
    {"Pink", "pink", {148, 20, 70}, {0xff, 0x80, 0xc8}},
    {"Purple", "purple", {90, 0, 148}, {0xb8, 0x8c, 0xff}},
    {"Red", "red", {148, 0, 0}, {0xff, 0x66, 0x66}},
    {"Orange", "orange", {148, 44, 0}, {0xff, 0xa0, 0x4c}},
    {"Yellow", "yellow", {128, 92, 0}, {0xff, 0xe0, 0x66}},
    {"Green", "green", {0, 148, 0}, {0x78, 0xe0, 0x7c}},
    {"Cyan", "cyan", {0, 110, 148}, {0x66, 0xf0, 0xf0}},
    {"White", "white", {104, 104, 104}, {0xff, 0xff, 0xff}},
};

Settings load_settings() {
    Settings out;
    // Screen View's default: 800px wherever the console has it, the Old 3DS too
    // (400px can still be chosen there). The original 2DS and Azahar / Citra
    // have no 800px (has_wide_top): 400px, the frame hidden.
    out.wide_top = platform::info().has_wide_top;
    char text[1024];
    std::uint32_t size = 0;
    fs::finish_write("settings.txt"); // (a write a power cut stopped)
    if (!fs::read_file("settings.txt", text, sizeof text - 1, &size)) return out;
    text[size] = 0;
    for (char* line = std::strtok(text, "\r\n"); line; line = std::strtok(nullptr, "\r\n")) {
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char* key = line;
        const char* value = eq + 1;
        auto volume = [&](int* v) {
            const int n = std::atoi(value);
            *v = n < 0 ? 0 : (n > 10 ? 10 : n);
        };
        if (std::strcmp(key, "screen") == 0) {
            out.wide_top = std::strcmp(value, "400") != 0;
        } else if (std::strcmp(key, "girl_scale") == 0) {
            out.girl_full_hair = std::strcmp(value, "full_hair") == 0;
        } else if (std::strcmp(key, "style_3d") == 0) {
            out.layers_3d = std::strcmp(value, "layers") == 0;
        } else if (std::strcmp(key, "gift_column") == 0) {
            out.gift_column_left = std::strcmp(value, "left") == 0;
        } else if (std::strcmp(key, "message_light") == 0) {
            out.message_led = std::strcmp(value, "off") != 0;
        } else if (std::strcmp(key, "led_color") == 0) {
            for (int c = 0; c < kLedColorCount; ++c) {
                if (std::strcmp(value, kLedColors[c].key) == 0) out.led_color = c;
            }
        } else if (std::strcmp(key, "motion") == 0) {
            // (Before 2026-12-25: background, both; both are Auto now.)
            out.motion = std::strcmp(value, "off") == 0    ? Motion::Off
                         : std::strcmp(value, "gyro") == 0 ? Motion::Gyro
                                                           : Motion::Auto;
        } else if (std::strcmp(key, "bonus_drain") == 0) {
            out.bonus_drain = std::strcmp(value, "half") == 0   ? BonusDrain::Half
                              : std::strcmp(value, "none") == 0 ? BonusDrain::None
                                                                : BonusDrain::Normal;
        } else if (std::strcmp(key, "music") == 0) {
            volume(&out.music_volume);
        } else if (std::strcmp(key, "sound") == 0) {
            volume(&out.sound_volume);
        } else if (std::strcmp(key, "voice_volume") == 0) {
            volume(&out.voice_volume);
        } else if (std::strcmp(key, "voice") == 0) {
            out.voice = std::strcmp(value, "boops") == 0 ? VoiceMode::Boops : VoiceMode::FullVoice;
        } else if (std::strcmp(key, "hidden_menus") == 0) {
            out.hidden_menus_always = std::strcmp(value, "always") == 0;
        } else if (std::strcmp(key, "cheats") == 0) {
            out.cheats = static_cast<unsigned>(std::strtoul(value, nullptr, 16));
            // The old Instant Topless bit: Sex Start.
            if (out.cheats & (1u << 5)) out.nude = NudeCheat::SexStart;
            out.cheats &= ~(1u << 5);
            // (A test build's No Drain switch, 2026-12-25: No Drain.)
            if (out.cheats & (1u << 8)) out.bonus_drain = BonusDrain::None;
            out.cheats &= ~(1u << 8);
        } else if (std::strcmp(key, "mod") == 0) {
            // on / off (older files: a mod's folder name, on, or "off").
            out.mod = std::strcmp(value, "off") == 0 ? ModChoice::Off : ModChoice::On;
        } else if (std::strcmp(key, "nude") == 0) {
            out.nude = std::strcmp(value, "always") == 0      ? NudeCheat::Always
                       : std::strcmp(value, "sex_start") == 0 ? NudeCheat::SexStart
                                                              : NudeCheat::Normal;
        } else if (std::strcmp(key, "particles") == 0) {
            out.particles = std::strcmp(value, "low") == 0      ? ParticleLimit::Low
                            : std::strcmp(value, "medium") == 0 ? ParticleLimit::Medium
                                                                : ParticleLimit::High;
        }
    }
    // (A players' build keeps its cheats too: the hidden settings are the
    // release's, behind the title's button code.)
    return out;
}

bool save_settings(const Settings& s) {
    char text[768];
    static const char* const kParticles[] = {"high", "medium", "low"};
    static const char* const kNude[] = {"normal", "sex_start", "always"};
    const int n = std::snprintf(
        text, sizeof text,
        "# Nectar settings (the title's Settings)\n"
        "screen=%s\ngirl_scale=%s\nstyle_3d=%s\ngift_column=%s\nmessage_light=%s\nled_color=%s\nmotion=%s\n"
        "# the PC's settings (also kept in its save file)\n"
        "music=%d\nsound=%d\nvoice_volume=%d\nvoice=%s\nparticles=%s\n"
        "# hidden menus: always or code; mod: on or off; cheats: bits, hex\n"
        "hidden_menus=%s\nmod=%s\ncheats=%x\n"
        "# nude cheats: normal, sex_start or always; bonus round drain: normal, half or none\n"
        "nude=%s\nbonus_drain=%s\n",
        s.wide_top ? "800" : "400", s.girl_full_hair ? "full_hair" : "default", s.layers_3d ? "layers" : "curved", s.gift_column_left ? "left" : "right", s.message_led ? "on" : "off",
        kLedColors[s.led_color >= 0 && s.led_color < kLedColorCount ? s.led_color : 0].key, s.motion == Motion::Off ? "off" : s.motion == Motion::Gyro ? "gyro" : "auto", s.music_volume, s.sound_volume, s.voice_volume,
        s.voice == VoiceMode::Boops ? "boops" : "full", kParticles[static_cast<int>(s.particles)],
        s.hidden_menus_always ? "always" : "code", s.mod == ModChoice::On ? "on" : "off", s.cheats,
        kNude[static_cast<int>(s.nude)],
        s.bonus_drain == BonusDrain::Half ? "half" : s.bonus_drain == BonusDrain::None ? "none" : "normal");
    return n > 0 && fs::write_file("settings.txt", text, static_cast<std::uint32_t>(n));
}

namespace {
ContentMod g_content_mod;

// Copies a "quoted" word starting at *p (or a bare one) and moves past it.
void quoted(const char** p, char* out, std::size_t size) {
    const char* s = *p;
    while (*s == ' ') ++s;
    const char end = *s == '"' ? '"' : ' ';
    if (*s == '"') ++s;
    std::size_t n = 0;
    while (*s && *s != end && *s != '\r' && *s != '\n') {
        if (n + 1 < size) out[n++] = *s;
        ++s;
    }
    out[n] = 0;
    if (*s == end) ++s;
    *p = s;
}
} // namespace

void load_content_mod(const char* content_dir) {
    g_content_mod = ContentMod{};
    char path[96];
    std::snprintf(path, sizeof path, "%s/mod.txt", content_dir);
    char text[512];
    std::uint32_t size = 0;
    if (!fs::read_file(path, text, sizeof text - 1, &size)) return;
    text[size] = 0;
    // "mod <id> both|only "<name>" "<author>"" (comment lines start with #).
    for (char* line = std::strtok(text, "\r\n"); line; line = std::strtok(nullptr, "\r\n")) {
        if (std::strncmp(line, "mod ", 4) != 0) continue;
        const char* p = line + 4;
        char state[8];
        quoted(&p, g_content_mod.id, sizeof g_content_mod.id);
        quoted(&p, state, sizeof state);
        quoted(&p, g_content_mod.name, sizeof g_content_mod.name);
        quoted(&p, g_content_mod.author, sizeof g_content_mod.author);
        g_content_mod.state = std::strcmp(state, "both") == 0   ? ContentMod::State::Both
                              : std::strcmp(state, "only") == 0 ? ContentMod::State::Only
                                                                : ContentMod::State::None;
    }
}

const ContentMod& content_mod() { return g_content_mod; }

} // namespace nectar::core
