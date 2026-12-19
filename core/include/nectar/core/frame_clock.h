#pragma once
// Frame time for the game update.
//
// HuniePop runs on Unity's variable Time.deltaTime, not a fixed step. On the
// 3DS every frame lasts a whole number of vsyncs, so the clock rounds the
// measured time to whole vsyncs: animations keep real-time speed with no
// jitter, and a slow frame (2 vsyncs) advances by exactly 2 periods.
// Rounding leftovers carry over, so no time is lost or gained over a run.

#include <cstdint>

namespace nectar::core {

constexpr double kVsyncHz = 59.831;            // 3DS LCD refresh
constexpr double kVsyncUs = 1000000.0 / kVsyncHz;

class FrameClock {
public:
    // Unity's default Time.maximumDeltaTime is 1/3 s: 20 vsyncs.
    static constexpr int kMaxVsyncs = 20;

    // Call once per frame. Returns the vsyncs since the last call (1 on the
    // first call, always 1..kMaxVsyncs).
    int tick(std::uint64_t now_us);
    // Seconds this frame advances the game: vsyncs * period.
    float dt() const { return dt_; }

private:
    bool started_ = false;
    std::uint64_t last_us_ = 0;
    double carry_us_ = 0;
    float dt_ = 0;
};

} // namespace nectar::core
