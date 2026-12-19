#pragma once
// Shared between the 3DS backend's files (not part of the interface).

namespace nectar::gfx3ds {

// `wide_supported`: false on the original 2DS (no 800px mode).
bool init(bool wide_supported, bool has_3d);
void shutdown();

} // namespace nectar::gfx3ds

namespace nectar::platform {
// The first frame is shown: log lines go to the writer thread from now on.
void log_startup_done();
} // namespace nectar::platform
