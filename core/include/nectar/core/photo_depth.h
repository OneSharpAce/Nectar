#pragma once
// A gallery photo's depth (the photos in 3D): layouts/depth/<photo>.txt,
// made by tools/photo-depth/build_depth.py from a depth model's map of the
// photo, rounded, and touched up by hand.
//
//   points <cols> <rows> <steps a px> <px at '0'>
//   <rows lines of cols characters: '0' + the point's shift in steps>
//   cells <n>
//   <column> <row> <width> <height>      (n of them, any spacing)
//
// Each point's shift is how far it moves sideways for an eye at the full 3D
// slider (px; nearer is positive). The cells are the grid's quads, merged
// where the depth is flat or evenly sloped.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace nectar::core {

struct PhotoDepth {
    int cols = 0, rows = 0;
    std::vector<float> shift;          // cols * rows, row by row (px)
    std::vector<std::uint16_t> cells;  // 4 a cell: column, row, width, height
};

// False (and `out` left empty) when the text isn't a whole, consistent file.
bool parse_photo_depth(const char* text, std::size_t size, PhotoDepth* out);

// The depth file's name for a photo sprite: its censored copy ("_cen") shares
// the uncensored one's ("cg_photo_aiko_4_dry_cen" -> "cg_photo_aiko_4_dry").
void photo_depth_name(const char* sprite, char* out, std::size_t out_size);

} // namespace nectar::core
