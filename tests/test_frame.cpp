#include "test.h"

#include "nectar/core/debug_overlay.h"
#include "nectar/core/frame_clock.h"
#include "nectar/core/frame_stats.h"

#include <cmath>
#include <cstring>

using namespace nectar::core;

namespace {
bool near(double a, double b, double eps) { return std::fabs(a - b) <= eps; }
} // namespace

TEST(frame_clock_first_tick_is_one_vsync) {
    FrameClock c;
    CHECK_EQ(c.tick(5000000), 1);
    CHECK(near(c.dt(), 1.0 / kVsyncHz, 1e-6));
}

TEST(frame_clock_steady_vsync_is_one_each) {
    FrameClock c;
    double t = 1000;
    c.tick(static_cast<std::uint64_t>(t));
    for (int i = 0; i < 1000; ++i) {
        t += kVsyncUs;
        CHECK_EQ(c.tick(static_cast<std::uint64_t>(t)), 1);
    }
}

TEST(frame_clock_jitter_rounds_to_whole_vsyncs) {
    FrameClock c;
    std::uint64_t t = 0;
    c.tick(t);
    const std::uint64_t steps[] = {15800, 17600, 16100, 17300, 16714};
    for (std::uint64_t s : steps) {
        t += s;
        CHECK_EQ(c.tick(t), 1);
    }
}

TEST(frame_clock_slow_frame_counts_two) {
    FrameClock c;
    std::uint64_t t = 0;
    c.tick(t);
    t += static_cast<std::uint64_t>(2 * kVsyncUs);
    CHECK_EQ(c.tick(t), 2);
    CHECK(near(c.dt(), 2.0 / kVsyncHz, 1e-6));
}

TEST(frame_clock_no_drift_over_a_minute) {
    // 3600 frames at a period 0.3% off: the vsync total still matches real time.
    FrameClock c;
    double t = 0;
    c.tick(0);
    int vsyncs = 0;
    for (int i = 0; i < 3600; ++i) {
        t += kVsyncUs * 1.003;
        vsyncs += c.tick(static_cast<std::uint64_t>(t));
    }
    CHECK(std::abs(vsyncs - static_cast<int>(t / kVsyncUs + 0.5)) <= 1);
}

TEST(frame_clock_clamps_long_pause) {
    FrameClock c;
    c.tick(0);
    CHECK_EQ(c.tick(10000000), FrameClock::kMaxVsyncs);
    // The pause isn't paid back afterwards.
    CHECK_EQ(c.tick(10000000 + static_cast<std::uint64_t>(kVsyncUs)), 1);
}

TEST(frame_stats_avg_and_worst) {
    FrameStats s;
    s.add({16.0f, 2.0f, 1.0f});
    s.add({18.0f, 4.0f, -1.0f});
    FrameSummary sum = s.summary();
    CHECK_EQ(sum.count, 2);
    CHECK(near(sum.avg_frame, 17.0, 1e-4));
    CHECK(near(sum.worst_frame, 18.0, 1e-4));
    CHECK(near(sum.avg_cpu, 3.0, 1e-4));
    CHECK(near(sum.avg_gpu, 1.0, 1e-4)); // the negative sample is left out
}

TEST(frame_stats_window_rolls) {
    FrameStats s;
    s.add({100.0f, 0, -1});
    for (int i = 0; i < FrameStats::kWindow; ++i) s.add({16.0f, 1.0f, -1});
    FrameSummary sum = s.summary();
    CHECK_EQ(sum.count, FrameStats::kWindow);
    CHECK(near(sum.worst_frame, 16.0, 1e-4)); // the 100 ms frame has left the window
    CHECK(sum.avg_gpu < 0);
}

TEST(overlay_formats_without_memory_figures) {
    OverlayData d{"1.0", "headless", true, true, true, {}, {}, "status", "event"};
    char lines[kOverlayLines][kOverlayLineLength];
    int n = format_overlay(d, lines);
    CHECK_EQ(n, kOverlayLines - 1);  // the last line (the phases') is the frame loop's
    CHECK(std::strstr(lines[0], "804MHz") != nullptr);
    CHECK(std::strstr(lines[0], "800px") != nullptr);
    CHECK(std::strstr(lines[2], "gpu n/a") != nullptr);
    CHECK(std::strcmp(lines[3], "memory n/a") == 0);
    CHECK(std::strcmp(lines[5], "> event") == 0);
}
