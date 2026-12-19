#pragma once
// Where a frame's CPU time goes: per-phase timings
// and counts for the frame, rolled into a 120-frame window (average and
// worst; the log's period, so its worst misses nothing) for the debug
// overlay's last line and the 2-second log. No allocation; a few clock reads
// a frame (the text draw is timed per text node, texts being few).

#include <cstddef>
#include <cstdint>

namespace nectar::core::profile {

enum Phase : int {
    kWalk,       // Scene::update: the node transforms and both draw lists
    kSprites,    // Scene::draw's sprites (its time less its texts')
    kText,       // Scene::draw's text nodes
    kParticles,  // Particles::update
    kPuzzle,     // the puzzle's logic and view
    kTweens,     // Tweens::update
    kIssue,      // the draw calls' issue (inside the draw's sprites and text)
    kUpdate,     // the whole update (run.cpp's measure)
    kDraw,       // the whole draw submission (run.cpp's measure)
    kPhaseCount
};

enum Counter : int {
    kWalks,          // Scene::update runs this frame
    kQuads,          // quads submitted this frame
    kBatches,        // draw calls this frame (texture changes)
    kVisibleTop,     // nodes in the top screen's draw list
    kVisibleBottom,  // nodes in the bottom screen's draw list
    kCounterCount
};

void add(Phase p, std::uint64_t us);
void set_count(Counter c, int n);
void add_count(Counter c, int n);
void end_frame();  // the frame's totals into the window, the frame cleared

struct Summary {
    float avg_ms[kPhaseCount] = {};
    float worst_ms[kPhaseCount] = {};
    float avg_count[kCounterCount] = {};
    int worst_count[kCounterCount] = {};
};
Summary summary();

// The overlay's line (averages; fits kOverlayLineLength) and the log's two
// (averages, then the worsts).
void format_overlay(const Summary& s, char* out, std::size_t size);
void format_log(const Summary& s, char* avg, std::size_t avg_size, char* worst, std::size_t worst_size);

// Times a block into a phase.
struct Scope {
    Phase phase;
    std::uint64_t t0;
    explicit Scope(Phase p);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

} // namespace nectar::core::profile
