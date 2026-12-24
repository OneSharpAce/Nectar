#pragma once
// A girl's depth for the 3D slider (the girls in 3D as one picture each):
// layouts/girl-depth/<girl>.txt, made by tools/girl-depth from the depth
// model. One grid over her, in her stage units (her art's own space,
// unflipped); a patch of it for each piece of art she can show, its depth
// where the art is. The game paints the patches of the art she shows, back
// to front, and bends her picture by it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nectar::core {

class Scene;

struct GirlDepth {
    float x0 = 0, y0 = 0, spacing = 1; // the grid's first point and step (stage units)
    int cols = 0, rows = 0;
    float base = 0.5f, span = 1.6f, nearest = 2.5f; // shift = base + span * depth, eased under nearest (px)
    struct Patch {
        std::string sprite;
        int col = 0, row = 0, cols = 0, rows = 0; // its place on the grid
        std::vector<std::uint8_t> depth;          // cols * rows: kNone, or depth * kSteps
    };
    static constexpr std::uint8_t kNone = 0xFF;
    static constexpr float kSteps = 60.0f; // a file character is '0' + depth * kSteps
    std::vector<Patch> patches;
    // A depth (0 her furthest .. ~1.3) as px an eye at the full slider.
    float shift(float depth) const;
};

// False (and `out` empty) on anything malformed.
bool parse_girl_depth(const char* text, std::size_t size, GirlDepth* out);

// Her depth for the art she shows: the patches (indexes into d.patches)
// painted in this order, each over the last where it has a depth; points no
// patch covers take the nearest covered point's. Out: each grid point's
// shift (px), row by row. False when no patch covers any point.
bool compose_girl_depth(const GirlDepth& d, const int* patches, int count, std::vector<float>* shift);

// The HUD drawn over the girls (the top bar's boxes, the puzzle's status
// and its effect slots), each a depth ceiling over the girls in 3D as one
// picture (Scene::set_depth_ceiling): her picture just behind it there.
void set_hud_depth_ceiling(Scene& scene);

} // namespace nectar::core
