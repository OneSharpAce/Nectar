#pragma once
// The preview backend (PC only): gfx.h drawn in software into
// framebuffers that a tool can save. Not available on consoles.

#include "nectar/platform/gfx.h"

#include <cstdint>

namespace nectar::preview {

struct Framebuffer {
    int width = 0, height = 0;          // physical: top is 800 wide in 800px mode
    const std::uint8_t* rgba = nullptr; // top row first, opaque
};

// What the screen holds after the last draw.
Framebuffer framebuffer(gfx::Screen screen);

} // namespace nectar::preview
