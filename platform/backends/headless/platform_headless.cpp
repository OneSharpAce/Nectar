// Headless backend: no window, frames counted instead of timed. Used by the
// host tests, the smoke test and the PC tools' preview backend.

#include "headless.h"

#include "nectar/platform/fs.h"
#include "nectar/platform/input.h"
#include "nectar/platform/platform.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace nectar::platform {
namespace {
Info g_info{"headless", true, true, 0, false};
Options g_options;
std::uint32_t g_frames = 0;
std::uint64_t g_now_us = 0;
bool g_quit = false;
bool g_fast_cpu = false;
} // namespace

const char* detail_root() { return g_options.root; }

namespace headless {
void frame_done() {
    ++g_frames;
    g_now_us += kFrameUs;
}
} // namespace headless

bool init(const Options& options) {
    g_options = options;
    g_info.is_new_model = options.new_model;
    g_info.has_wide_top = options.wide_top;
    g_info.has_3d = options.wide_top; // (the stand-ins: the 2DS has neither, the others both)
    g_frames = 0;
    g_now_us = 0;
    g_quit = false;
    return true;
}

void shutdown() {}

const Info& info() { return g_info; }

bool keep_running() {
    if (g_quit) return false;
    return g_options.max_frames == 0 || g_frames < g_options.max_frames;
}

void request_quit() { g_quit = true; }

std::uint64_t now_us() { return g_now_us; }

MemoryStats memory_stats() { return {}; }

bool set_fast_cpu(bool on) {
    g_fast_cpu = on;
    return on;
}

bool fast_cpu() { return g_fast_cpu; }

void set_message_led(int, const unsigned char*) {}

void log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stdout, fmt, args);
    va_end(args);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

} // namespace nectar::platform

namespace nectar::input {
namespace {
State g_state;
}
void poll() {}
const State& state() { return g_state; }
void set_gyro(bool) {}
} // namespace nectar::input

namespace nectar::fs {
const char* root() {
    if (platform::detail_root()) return platform::detail_root();
    static const char* env = std::getenv("NECTAR_SDROOT");
    return env ? env : "sdroot/";
}
} // namespace nectar::fs
