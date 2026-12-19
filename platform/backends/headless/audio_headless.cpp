// Headless sound output (host tests, the smoke test, the preview tool):
// nothing is heard; a voice plays for as long as its clip would, on the
// headless clock, so game code that waits for a sound behaves the same.

#include "nectar/platform/audio.h"
#include "nectar/platform/platform.h"

#include <cstdlib>

namespace nectar::audio {
namespace {

constexpr int kVoices = 24;

struct Slot {
    bool used = false;
    bool loops = false;
    std::uint64_t end_us = 0;
};
Slot g_slot[kVoices];
bool g_ready = false;

Voice start(const Clip& clip) {
    if (!g_ready || clip.rate == 0) return -1;
    for (int i = 0; i < kVoices; ++i) {
        if (g_slot[i].used && (g_slot[i].loops || platform::now_us() < g_slot[i].end_us)) continue;
        g_slot[i].used = true;
        g_slot[i].loops = clip.loops;
        g_slot[i].end_us = platform::now_us() + static_cast<std::uint64_t>(clip.samples) * 1000000u / clip.rate;
        return i;
    }
    return -1;
}

} // namespace

bool init() {
    g_ready = true;
    return true;
}
void shutdown() { g_ready = false; }
bool available() { return g_ready; }
void* alloc(std::size_t bytes) { return std::malloc(bytes); }
void free(void* p) { std::free(p); }

Voice play(const Clip& clip, const std::uint8_t* const[2], float) { return start(clip); }
Voice play_stream(const Clip& clip, const char*, std::uint32_t, float) { return start(clip); }
void set_volume(Voice, float) {}
void set_paused(Voice, bool) {} // (no sound here; the clock keeps its end)
void stop(Voice v) {
    if (v >= 0 && v < kVoices) g_slot[v].used = false;
}
bool playing(Voice v) {
    return v >= 0 && v < kVoices && g_slot[v].used && (g_slot[v].loops || platform::now_us() < g_slot[v].end_us);
}

} // namespace nectar::audio
