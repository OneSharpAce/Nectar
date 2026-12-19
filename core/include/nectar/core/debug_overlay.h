#pragma once
// Debug overlay: the build, frame timings, memory and the shown screen's
// state, drawn as a translucent panel. The timing, memory and state lines
// also go to the log every 2 seconds.

#include "nectar/core/frame_stats.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/platform.h"

namespace nectar::core {

struct OverlayData {
    const char* version;
    const char* platform;
    bool new_model;
    bool fast_cpu;
    bool top_wide;
    FrameSummary frames;
    platform::MemoryStats memory;
    const char* status; // the shown screen and its texture figures
    const char* event;  // a message for the last line (the title's load error)
};

constexpr int kOverlayLines = 7;  // format_overlay's 6, then the frame loop's phases line
constexpr int kOverlayLineLength = 80;

// Writes the overlay text; returns the number of lines.
int format_overlay(const OverlayData& data, char (*lines)[kOverlayLineLength]);

void draw_overlay(gfx::Screen screen, const char (*lines)[kOverlayLineLength], int count);

} // namespace nectar::core
