#pragma once
// RGBA8 images for the converter: premultiplying, resampling, cropping.

#include <cstdint>
#include <vector>

namespace nectar::converter {

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba; // row-major, top row first

    Image() = default;
    Image(int w, int h) : width(w), height(h), rgba(static_cast<std::size_t>(w) * h * 4, 0) {}
    std::uint8_t* at(int x, int y) { return rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4; }
    const std::uint8_t* at(int x, int y) const {
        return rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
    }
};

// Color times alpha, rounded.
void premultiply(Image* image);

// Lanczos-3 resample of a premultiplied image to w x h (any direction).
// Output stays premultiplied (no channel above alpha).
Image resize_lanczos3(const Image& premultiplied, int w, int h);

// Unsharp mask on a premultiplied image: each channel is pushed away from a
// Gaussian-blurred copy (radius `sigma` px) by `amount`, restoring the edge
// contrast downscaling removes. Stays premultiplied (no color above alpha).
void unsharp_mask(Image* premultiplied, float sigma, float amount);

// True if every pixel has the same RGBA; gives that value (r, g, b, a bytes).
bool single_color(const Image& image, std::uint32_t* rgba);

// A w x h piece at (x, y) with `border` extra pixels on each side taken from
// the image, or repeated from its edge where the image ends.
Image crop_with_border(const Image& image, int x, int y, int w, int h, int border);

// Copies `src` into `dst` at (x, y) (must fit).
void blit(const Image& src, Image* dst, int x, int y);

} // namespace nectar::converter
