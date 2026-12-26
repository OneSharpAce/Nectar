// 3DS backend: lifecycle, clock, memory figures, logging, input and the
// content root. Graphics are in gfx_3ds.cpp.
//
// Logging goes to 3dslink's terminal (when started by it), the emulator's
// debug log, and <app>-log.txt in the content root (the previous run's kept
// as <app>-log-old.txt; Options::app: nectar, nectar2). The file is written by a low-priority thread, so
// SD card writes happen while the main thread waits for vsync or the GPU,
// and its space is set aside up front (growing a file during play can
// freeze the game for seconds at a time).

#include "backend_3ds.h"

#include "nectar/platform/fs.h"
#include "nectar/platform/input.h"
#include "nectar/platform/platform.h"

#include <3ds.h>

#include <malloc.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <unistd.h>

extern "C" {
// The heap split. libctru's default gives the
// linear heap (textures, audio) half the app memory capped at 32 MB on every
// model, and the normal heap the rest: 90 MB on a New 3DS, of which the game
// uses 3. A fixed 24 MB normal heap leaves linear the remainder: about 98 MB
// on a New 3DS, 36 on an Old. (At the default's 32 MB, a girl's 5 MB sheet
// can fail to load at a travel.) libctru panics if a size can't be had, so
// the heap stays conservative; the log's memory line shows the split.
u32 __ctru_heap_size = 24u << 20;
extern u32 __ctru_linear_heap_size;
}

namespace nectar::platform {
namespace {
Info g_info{"3ds", false, true, 0, false};
bool g_quit = false;
bool g_fast_cpu = false;
bool g_linked = false; // stdout goes to 3dslink

constexpr u32 kSocBufferSize = 0x100000;

void start_3dslink() {
    if (__3dslink_host.s_addr == 0) return; // not started by 3dslink
    void* buffer = memalign(0x1000, kSocBufferSize);
    if (!buffer) return;
    if (R_FAILED(socInit(static_cast<u32*>(buffer), kSocBufferSize))) {
        std::free(buffer);
        return;
    }
    g_linked = link3dsStdio() >= 0;
}

// ---- nectar-log.txt -----------------------------------------------------------
constexpr long kLogReserve = 1024 * 1024; // set aside at start; lines past it are dropped
constexpr int kLogPending = 16 * 1024;    // lines waiting for the writer thread
std::FILE* g_log = nullptr;
long g_log_written = 0;
bool g_log_full = false;
char g_log_pending[kLogPending];
int g_log_pending_len = 0;
int g_log_dropped = 0;
LightLock g_log_lock;
LightLock g_log_write_lock; // one writer at a time (the thread, or startup's main thread)
// Until the first frame is shown, lines are written as they come: a hang at
// startup starves the writer thread (below the main thread), and the card
// would get nothing. Startup waits on the card for its loading anyway.
bool g_log_sync = true;
Thread g_log_thread = nullptr;
volatile bool g_log_stop = false;
std::uint64_t g_start_us = 0;

// The two log files keep their 1 MB: setting space aside on the
// SD card can take seconds, so each launch
// takes the run-before-last's file back instead of making a new one. Its
// last 16 bytes say how much of it holds text ("NLG2", the length), so the
// next launch clears just that much.
constexpr long kTrailerAt = kLogReserve - 16;

void write_trailer() {
    struct {
        char magic[4];
        std::uint32_t used;
        std::uint32_t reserved[2];
    } t = {{'N', 'L', 'G', '2'}, static_cast<std::uint32_t>(g_log_written), {0, 0}};
    std::fseek(g_log, kTrailerAt, SEEK_SET);
    std::fwrite(&t, sizeof t, 1, g_log);
    std::fseek(g_log, g_log_written, SEEK_SET);
}

void write_pending() {
    static char local[kLogPending]; // under g_log_write_lock
    LightLock_Lock(&g_log_write_lock);
    LightLock_Lock(&g_log_lock);
    const int n = g_log_pending_len;
    std::memcpy(local, g_log_pending, static_cast<std::size_t>(n));
    g_log_pending_len = 0;
    LightLock_Unlock(&g_log_lock);
    if (n == 0 || !g_log || g_log_full) {
        LightLock_Unlock(&g_log_write_lock);
        return;
    }
    if (g_log_written + n > kLogReserve - 64) {
        static const char kFull[] = "[log full: later lines only on the terminal]\n";
        std::fwrite(kFull, 1, sizeof kFull - 1, g_log);
        g_log_written += sizeof kFull - 1;
        g_log_full = true;
    } else {
        std::fwrite(local, 1, static_cast<std::size_t>(n), g_log);
        g_log_written += n;
    }
    write_trailer();
    std::fflush(g_log);
    LightLock_Unlock(&g_log_write_lock);
}

void log_writer(void*) {
    while (!g_log_stop) {
        write_pending();
        svcSleepThread(200 * 1000 * 1000LL); // 0.2 s
    }
}

// Startup's steps before the first line can be logged (ms), logged after it.
int g_open_ms[5] = {};
std::uint64_t ms_since(std::uint64_t* t) {
    const std::uint64_t now = svcGetSystemTick() / CPU_TICKS_PER_USEC;
    const std::uint64_t ms = (now - *t) / 1000;
    *t = now;
    return ms;
}

// The game's name (Options::app) and its folder on the SD card.
char g_app[32] = "nectar";
char g_root[64] = "sdmc:/3ds/nectar/";

void open_log_file() {
    std::uint64_t t = svcGetSystemTick() / CPU_TICKS_PER_USEC;
    char path[256], old[256], spare[256];
    std::snprintf(path, sizeof path, "%s%s-log.txt", fs::root(), g_app);
    std::snprintf(old, sizeof old, "%s%s-log-old.txt", fs::root(), g_app);
    std::snprintf(spare, sizeof spare, "%s%s-log-spare.txt", fs::root(), g_app);
    // The old log becomes this run's (its space kept), the last run's the old.
    std::remove(spare);
    const bool recycled = std::rename(old, spare) == 0;
    g_open_ms[1] = static_cast<int>(ms_since(&t));
    std::rename(path, old);
    g_open_ms[2] = static_cast<int>(ms_since(&t));
    if (recycled && std::rename(spare, path) == 0) g_log = std::fopen(path, "r+b");
    if (!g_log) g_log = std::fopen(path, "w+b");
    g_open_ms[3] = static_cast<int>(ms_since(&t));
    if (!g_log) return;
    std::fseek(g_log, 0, SEEK_END);
    const long size = std::ftell(g_log);
    // What its last run wrote: cleared, so this run's text ends in zeros.
    long used = size;
    if (size >= kLogReserve) {
        char magic[4] = {};
        std::uint32_t n = 0;
        std::fseek(g_log, kTrailerAt, SEEK_SET);
        if (std::fread(magic, 1, 4, g_log) == 4 && std::memcmp(magic, "NLG2", 4) == 0 && std::fread(&n, 4, 1, g_log) == 1) {
            used = static_cast<long>(n);
        } else {
            used = kTrailerAt;
        }
    }
    // Only the first time (or a file shorter than the reserve): the space set
    // aside, and all of it cleared (a file grown on the SD card keeps
    // whatever its new clusters held).
    if (size < kLogReserve) {
        ftruncate(fileno(g_log), kLogReserve);
        used = kTrailerAt;
    }
    static const char zeros[4096] = {};
    std::fseek(g_log, 0, SEEK_SET);
    for (long at = 0; at < used && at < kTrailerAt; at += static_cast<long>(sizeof zeros)) {
        const long len = used - at < static_cast<long>(sizeof zeros) ? used - at : static_cast<long>(sizeof zeros);
        std::fwrite(zeros, 1, static_cast<std::size_t>(len), g_log);
    }
    g_log_written = 0;
    write_trailer();
    std::fflush(g_log);
    g_open_ms[4] = static_cast<int>(ms_since(&t));
    LightLock_Init(&g_log_lock);
    LightLock_Init(&g_log_write_lock);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // Below the main thread, on its core: runs while the main thread waits.
    g_log_thread = threadCreate(log_writer, nullptr, 16 * 1024, prio < 0x3F ? prio + 1 : 0x3F, -2, false);
}

void close_log_file() {
    if (!g_log) return;
    if (g_log_thread) {
        g_log_stop = true;
        threadJoin(g_log_thread, U64_MAX);
        threadFree(g_log_thread);
        g_log_thread = nullptr;
    }
    if (g_log_dropped) {
        char line[64];
        const int n = std::snprintf(line, sizeof line, "[%d log lines dropped: writer behind]\n", g_log_dropped);
        LightLock_Lock(&g_log_lock);
        if (g_log_pending_len + n <= kLogPending) {
            std::memcpy(g_log_pending + g_log_pending_len, line, static_cast<std::size_t>(n));
            g_log_pending_len += n;
        }
        LightLock_Unlock(&g_log_lock);
    }
    write_pending();
    std::fflush(g_log); // its 1 MB kept for the launch after next
    std::fclose(g_log);
    g_log = nullptr;
}

void queue_log_line(const char* line, int n) {
    if (!g_log) return;
    LightLock_Lock(&g_log_lock);
    if (g_log_pending_len + n + 1 <= kLogPending) {
        std::memcpy(g_log_pending + g_log_pending_len, line, static_cast<std::size_t>(n));
        g_log_pending_len += n;
        g_log_pending[g_log_pending_len++] = '\n';
    } else {
        ++g_log_dropped;
    }
    LightLock_Unlock(&g_log_lock);
    if (!g_log_thread || g_log_sync) write_pending(); // no thread, or starting up: written right away
}
} // namespace

void log_startup_done() { g_log_sync = false; }

bool init(const Options& options) {
    if (options.app && options.app[0]) {
        std::snprintf(g_app, sizeof g_app, "%s", options.app);
        std::snprintf(g_root, sizeof g_root, "sdmc:/3ds/%s/", g_app);
    }
    g_start_us = svcGetSystemTick() / CPU_TICKS_PER_USEC;
    start_3dslink();
    g_open_ms[0] = static_cast<int>((svcGetSystemTick() / CPU_TICKS_PER_USEC - g_start_us) / 1000);
    open_log_file();
    log("log: 3dslink %d ms, spare taken %d ms, renamed %d ms, opened %d ms, cleared %d ms", g_open_ms[0],
        g_open_ms[1], g_open_ms[2], g_open_ms[3], g_open_ms[4]);

    bool is_new = false;
    APT_CheckNew3DS(&is_new);
    g_info.is_new_model = is_new;

    // The original 2DS can't show the 800px top screen.
    u8 model = 0;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemModel(&model);
        cfguExit();
    }
    // An emulator: Citra's svcGetSystemInfo type
    // 0x20000, EMULATOR_ID (0): 1 Citra, 2 Azahar. A console's kernel has no
    // such type (an error; the value stays 0). In an emulator the top screen
    // is 400px only, as on the original 2DS: Screen View hidden, 800px never
    // set.
    s64 emulator = 0;
    if (R_FAILED(svcGetSystemInfo(&emulator, 0x20000, 0))) emulator = 0;
    g_info.emulator = static_cast<int>(emulator);
    g_info.has_wide_top = model != CFG_MODEL_2DS && emulator == 0;
    // The 3D slider: every model but the 2DS and the New 2DS XL (and the
    // emulators, whose slider and stereo views stand in for it).
    g_info.has_3d = model != CFG_MODEL_2DS && model != CFG_MODEL_N2DSXL;

    if (is_new) set_fast_cpu(true);
    return gfx3ds::init(g_info.has_wide_top, g_info.has_3d);
}

namespace {
bool g_mcu_tried = false, g_mcu_ready = false, g_led_failed = false;
bool mcu_open() {
    if (!g_mcu_tried) {
        g_mcu_tried = true;
        const Result r = mcuHwcInit();
        g_mcu_ready = R_SUCCEEDED(r);
        if (!g_mcu_ready) log("led: no mcu::HWC (%08lx): no notification light", static_cast<unsigned long>(r));
    }
    return g_mcu_ready;
}
} // namespace

void set_message_led(int state, const unsigned char rgb[3]) {
    // MCUHWC_SetInfoLedPattern: 32 frames a colour, each ticksPerFrame ticks
    // (512 a second). The flash: bright for 0.3 s, then out and done. The
    // pulse: a cosine over 3.2 s, interpolated, over and over. Each channel
    // by its share of the colour (the HunieBee's blue, 148, runs 8 to 148).
    if (!mcu_open()) return;
    MCU_InfoLedPattern p{};
    u8* const channel[3] = {p.redPattern, p.greenPattern, p.bluePattern};
    if (state == 1) {
        p.animation.ticksPerFrame = mcuTicksFromMs(100);
        // Once, then out: 0 here loops the pattern for good (LED Color's
        // preview flash would never stop).
        p.animation.numLastFrameRepeats = 0xFF;
        for (int c = 0; c < 3; ++c) {
            const int full = rgb[c] * 255 / 148;
            for (int i = 0; i < 3; ++i) channel[c][i] = static_cast<u8>(full > 255 ? 255 : full);
        }
    } else if (state == 2) {
        p.animation.ticksPerFrame = mcuTicksFromMs(100);
        p.animation.frameTransitionDelay = mcuTicksFromMs(100);
        p.animation.numLastFrameRepeats = 0xFF;
        for (int i = 0; i < 32; ++i) {
            const double k = 0.5 - 0.5 * std::cos(2 * 3.14159265 * i / 32);
            for (int c = 0; c < 3; ++c) channel[c][i] = static_cast<u8>(rgb[c] * (8 + 140 * k) / 148);
        }
    } else {
        p.animation.ticksPerFrame = 1;
    }
    const Result r = MCUHWC_SetInfoLedPattern(&p);
    if (R_FAILED(r) && !g_led_failed) {
        g_led_failed = true;
        log("led: SetInfoLedPattern %08lx", static_cast<unsigned long>(r));
    }
}

void shutdown() {
    input::set_gyro(false);
    if (g_mcu_ready) {
        static const unsigned char kOff[3] = {0, 0, 0};
        set_message_led(0, kOff);
        mcuHwcExit();
        g_mcu_ready = false;
    }
    gfx3ds::shutdown();
    close_log_file();
    if (g_linked) socExit();
}

const Info& info() { return g_info; }

bool keep_running() { return !g_quit && aptMainLoop(); }

void request_quit() { g_quit = true; }

std::uint64_t now_us() { return svcGetSystemTick() / CPU_TICKS_PER_USEC; }

MemoryStats memory_stats() {
    struct mallinfo mi = mallinfo();
    MemoryStats s{};
    s.heap_used = static_cast<std::uint32_t>(mi.uordblks);
    s.heap_size = __ctru_heap_size;
    s.linear_free = linearSpaceFree();
    s.linear_size = __ctru_linear_heap_size;
    s.vram_free = vramSpaceFree();
    s.vram_size = 0x600000;
    return s;
}

bool set_fast_cpu(bool on) {
    if (!g_info.is_new_model) return false;
    osSetSpeedupEnable(on);
    g_fast_cpu = on;
    return on;
}

bool fast_cpu() { return g_fast_cpu; }

void log(const char* fmt, ...) {
    char line[512];
    // Seconds since start, then the line.
    const double t = (svcGetSystemTick() / CPU_TICKS_PER_USEC - g_start_us) / 1e6;
    const int head = std::snprintf(line, sizeof line, "[%8.2f] ", t);
    va_list args;
    va_start(args, fmt);
    int n = std::vsnprintf(line + head, sizeof line - head, fmt, args);
    va_end(args);
    if (n < 0) return;
    n += head;
    if (n >= static_cast<int>(sizeof line)) n = sizeof line - 1;
    queue_log_line(line, n);
    svcOutputDebugString(line, n); // Azahar: Debug.Emulated log
    if (g_linked) {
        std::fwrite(line, 1, n, stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
}

} // namespace nectar::platform

namespace nectar::input {
namespace {
State g_state;
bool g_gyro = false;
float g_gyro_per_dps = 14.375f; // raw units a degree a second (HID's own figure, read when it's turned on)
// The turn's sign: + the console turning to the left (seen from above).
constexpr float kTurnSign = 1.0f;
float g_up[3] = {0, 1, 0};      // the accelerometer, smoothed: which way is up, in the console's axes

std::uint32_t map_keys(u32 k) {
    std::uint32_t b = 0;
    if (k & KEY_A) b |= kA;
    if (k & KEY_B) b |= kB;
    if (k & KEY_X) b |= kX;
    if (k & KEY_Y) b |= kY;
    if (k & KEY_L) b |= kL;
    if (k & KEY_R) b |= kR;
    if (k & KEY_ZL) b |= kZL;
    if (k & KEY_ZR) b |= kZR;
    if (k & KEY_START) b |= kStart;
    if (k & KEY_SELECT) b |= kSelect;
    if (k & KEY_DUP) b |= kUp;
    if (k & KEY_DDOWN) b |= kDown;
    if (k & KEY_DLEFT) b |= kLeft;
    if (k & KEY_DRIGHT) b |= kRight;
    return b;
}
} // namespace

void poll() {
    hidScanInput();
    g_state.held = map_keys(hidKeysHeld());
    g_state.pressed = map_keys(hidKeysDown());
    g_state.released = map_keys(hidKeysUp());

    g_state.touch.down = (hidKeysHeld() & KEY_TOUCH) != 0;
    if (g_state.touch.down) {
        touchPosition tp;
        hidTouchRead(&tp);
        g_state.touch.x = tp.px;
        g_state.touch.y = tp.py;
    }

    circlePosition cp;
    hidCircleRead(&cp);
    g_state.stick_x = cp.dx / 156.0f;
    g_state.stick_y = cp.dy / 156.0f;

    g_state.turn_dps = 0;
    if (g_gyro) {
        // The turn about the real vertical, however the console is held:
        // the gyro's rates along the accelerometer's up. The console's axes
        // (HID's): x along the screens' width, y out of the lower screen, z
        // along its height; angularRate keeps them as x, z, y (its names,
        // roll / yaw / pitch, aren't the axes'). Held flat this is the
        // rate about y alone; held up in front of you, mostly about z, so
        // a turn of the wrists pans and a steering-wheel twist barely does.
        angularRate r;
        hidGyroRead(&r);
        accelVector a;
        hidAccelRead(&a);
        const float rate[3] = {static_cast<float>(r.x), static_cast<float>(r.z), static_cast<float>(r.y)};
        const float accel[3] = {static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)};
        for (int i = 0; i < 3; ++i) g_up[i] += (accel[i] - g_up[i]) * 0.1f; // (a hand's shake smoothed out, ~0.15 s)
        const float len = std::sqrt(g_up[0] * g_up[0] + g_up[1] * g_up[1] + g_up[2] * g_up[2]);
        float turn = rate[1];
        if (len > 1.0f) {
            // Up, not down, whichever the accelerometer reports: the lower
            // screen faces up while playing.
            const float s = (g_up[1] < 0 ? -1.0f : 1.0f) / len;
            turn = (rate[0] * g_up[0] + rate[1] * g_up[1] + rate[2] * g_up[2]) * s;
        }
        g_state.turn_dps = kTurnSign * turn / g_gyro_per_dps;
    }
}

const State& state() { return g_state; }

void set_gyro(bool on) {
    if (on == g_gyro) return;
    if (on) {
        if (R_FAILED(HIDUSER_EnableGyroscope())) return;
        HIDUSER_EnableAccelerometer(); // (which way is up)
        g_up[0] = 0, g_up[1] = 1, g_up[2] = 0;
        float per_dps = 0;
        if (R_SUCCEEDED(HIDUSER_GetGyroscopeRawToDpsCoefficient(&per_dps)) && per_dps > 0) g_gyro_per_dps = per_dps;
        platform::log("input: gyroscope on (%.3f raw a degree a second)", g_gyro_per_dps);
    } else {
        HIDUSER_DisableGyroscope();
        HIDUSER_DisableAccelerometer();
        g_state.turn_dps = 0;
        platform::log("input: gyroscope off");
    }
    g_gyro = on;
}

} // namespace nectar::input

namespace nectar::fs {
const char* root() { return platform::g_root; }
} // namespace nectar::fs
