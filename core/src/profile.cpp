#include "nectar/core/profile.h"

#include "nectar/platform/platform.h"

#include <cstdio>

namespace nectar::core::profile {

namespace {

constexpr int kWindow = 120;  // the log's period (run.cpp kLogEveryFrames): no frame missed

std::uint32_t g_frame_us[kPhaseCount] = {};
int g_frame_count[kCounterCount] = {};
std::uint32_t g_window_us[kWindow][kPhaseCount] = {};
int g_window_count[kWindow][kCounterCount] = {};
int g_next = 0, g_filled = 0;

} // namespace

void add(Phase p, std::uint64_t us) { g_frame_us[p] += static_cast<std::uint32_t>(us); }
void set_count(Counter c, int n) { g_frame_count[c] = n; }
void add_count(Counter c, int n) { g_frame_count[c] += n; }

void end_frame() {
    for (int p = 0; p < kPhaseCount; ++p) {
        g_window_us[g_next][p] = g_frame_us[p];
        g_frame_us[p] = 0;
    }
    for (int c = 0; c < kCounterCount; ++c) {
        g_window_count[g_next][c] = g_frame_count[c];
        g_frame_count[c] = 0;
    }
    g_next = (g_next + 1) % kWindow;
    if (g_filled < kWindow) ++g_filled;
}

Summary summary() {
    Summary s;
    if (g_filled == 0) return s;
    for (int p = 0; p < kPhaseCount; ++p) {
        std::uint64_t sum = 0;
        std::uint32_t worst = 0;
        for (int i = 0; i < g_filled; ++i) {
            sum += g_window_us[i][p];
            if (g_window_us[i][p] > worst) worst = g_window_us[i][p];
        }
        s.avg_ms[p] = static_cast<float>(sum) / static_cast<float>(g_filled) / 1000.0f;
        s.worst_ms[p] = static_cast<float>(worst) / 1000.0f;
    }
    for (int c = 0; c < kCounterCount; ++c) {
        long sum = 0;
        int worst = 0;
        for (int i = 0; i < g_filled; ++i) {
            sum += g_window_count[i][c];
            if (g_window_count[i][c] > worst) worst = g_window_count[i][c];
        }
        s.avg_count[c] = static_cast<float>(sum) / static_cast<float>(g_filled);
        s.worst_count[c] = worst;
    }
    return s;
}

void format_overlay(const Summary& s, char* out, std::size_t size) {
    std::snprintf(out, size, "walk %.1fx %.2f spr %.2f txt %.2f fx %.2f pz %.2f is %.2f q %.0f b %.0f v %.0f/%.0f",
                  s.avg_count[kWalks], s.avg_ms[kWalk], s.avg_ms[kSprites], s.avg_ms[kText], s.avg_ms[kParticles],
                  s.avg_ms[kPuzzle], s.avg_ms[kIssue], s.avg_count[kQuads], s.avg_count[kBatches], s.avg_count[kVisibleTop],
                  s.avg_count[kVisibleBottom]);
}

void format_log(const Summary& s, char* avg, std::size_t avg_size, char* worst, std::size_t worst_size) {
    std::snprintf(avg, avg_size,
                  "phases avg: walk %.1fx %.2f  sprites %.2f  text %.2f  particles %.2f  puzzle %.2f  tweens %.2f  "
                  "update %.2f  draw %.2f ms (issue %.2f)  quads %.0f  batches %.0f  visible %.0f / %.0f",
                  s.avg_count[kWalks], s.avg_ms[kWalk], s.avg_ms[kSprites], s.avg_ms[kText], s.avg_ms[kParticles],
                  s.avg_ms[kPuzzle], s.avg_ms[kTweens], s.avg_ms[kUpdate], s.avg_ms[kDraw], s.avg_ms[kIssue], s.avg_count[kQuads],
                  s.avg_count[kBatches], s.avg_count[kVisibleTop], s.avg_count[kVisibleBottom]);
    std::snprintf(worst, worst_size,
                  "phases worst: walk %dx %.2f  sprites %.2f  text %.2f  particles %.2f  puzzle %.2f  tweens %.2f  "
                  "update %.2f  draw %.2f ms (issue %.2f)  quads %d  batches %d  visible %d / %d",
                  s.worst_count[kWalks], s.worst_ms[kWalk], s.worst_ms[kSprites], s.worst_ms[kText],
                  s.worst_ms[kParticles], s.worst_ms[kPuzzle], s.worst_ms[kTweens], s.worst_ms[kUpdate],
                  s.worst_ms[kDraw], s.worst_ms[kIssue], s.worst_count[kQuads], s.worst_count[kBatches],
                  s.worst_count[kVisibleTop], s.worst_count[kVisibleBottom]);
}

Scope::Scope(Phase p) : phase(p), t0(platform::now_us()) {}
Scope::~Scope() { add(phase, platform::now_us() - t0); }

} // namespace nectar::core::profile
