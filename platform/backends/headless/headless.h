#pragma once
// Shared between the headless backend's files (not part of the interface).

#include <cstdint>

namespace nectar::platform {
// Options::root, or null (shared by the PC backends' fs).
const char* detail_root();
} // namespace nectar::platform

namespace nectar::platform::headless {

// The headless vsync: the 3DS refresh rate, so timing code sees real periods.
constexpr std::uint64_t kFrameUs = 16714; // 1 / 59.831 Hz

// Called by gfx::end_frame: advances the simulated clock and frame count.
void frame_done();

} // namespace nectar::platform::headless
