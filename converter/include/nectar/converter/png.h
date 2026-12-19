#pragma once
// Minimal PNG writer (RGBA8, uncompressed deflate blocks): for checking
// converter output against reference images. Not used for content.

#include <cstdint>
#include <string>
#include <vector>

namespace nectar::converter {

bool write_png_rgba8(const std::string& path, int width, int height,
                     const std::vector<std::uint8_t>& rgba);

} // namespace nectar::converter
