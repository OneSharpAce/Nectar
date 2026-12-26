#pragma once
// Platform lifecycle, clock, memory figures and logging. Graphics, input and
// files have their own headers (gfx.h, input.h, fs.h).

#include <cstdint>

namespace nectar::platform {

struct Info {
    const char* name;       // "3ds", "headless"
    bool is_new_model;      // New 3DS / New 2DS XL (faster CPU, more RAM)
    bool has_wide_top;      // 800px top screen available (false on original 2DS, and in an emulator)
    int emulator;           // 0 a console; Citra's id for the emulator it runs in (1 Citra, 2 Azahar)
    bool has_3d;            // the 3D screen and slider (not the 2DS, the New 2DS XL)
};

struct Options {
    // The game's name for its files: on the 3DS its folder, sdmc:/3ds/<app>/,
    // and its log, <app>-log.txt ("nectar" HuniePop, "nectar2" HuniePop 2).
    const char* app = "nectar";
    std::uint32_t max_frames = 0; // headless: stop after this many frames (0 = run until quit)
    // PC backends only (headless, preview): the folder holding content/ and
    // layouts/ (null: $NECTAR_SDROOT or sdroot/), and the console to stand in for.
    const char* root = nullptr;
    bool new_model = true;
    bool wide_top = true;
};

// Starts the platform, including graphics. False: nothing else may be called.
bool init(const Options& options);
void shutdown();
const Info& info();

// True while the app should keep running.
bool keep_running();
void request_quit();

// Monotonic time in microseconds. Headless: simulated, one vsync per frame.
std::uint64_t now_us();

struct MemoryStats {
    std::uint32_t heap_used, heap_size;     // main heap (malloc)
    std::uint32_t linear_free, linear_size; // linear heap (textures, audio, GPU commands)
    std::uint32_t vram_free, vram_size;
};
MemoryStats memory_stats();

// New 3DS: 804 MHz + L2 cache. Returns whether it is on now.
bool set_fast_cpu(bool on);
bool fast_cpu();

// The console's notification LED for a new text: 1 a
// flash, 2 a slow pulse until the text is read, 0 off; in `rgb`, the colour's
// peak per channel (LED Color; the HunieBee's blue 0, 0, 148).
// Nothing on the other platforms.
void set_message_led(int state, const unsigned char rgb[3]);

// printf-style log line: stdout (3dslink when connected), the emulator's
// debug log and, on the 3DS, <app>-log.txt (Options::app).
void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

} // namespace nectar::platform
