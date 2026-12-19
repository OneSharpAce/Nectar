#pragma once
// Nectar's own art made from the game's: pictures the PC doesn't have,
// built by the converter from the player's own game data (so no PC art is
// in the repo).
// Layout sprite effects (formats/layout.h): checker=, fillshade=, phone=.
// Images here are straight (not premultiplied) RGBA, as the effects get them.

#include "nectar/converter/image.h"

#include <cstdint>

namespace nectar::converter {

// checker=w,h,ax,ay,bx,by: a w x h checker in the look of `tile` (the PC's
// 128 x 128 ui_bottombar_background piece), continuous everywhere: its
// squares on the lattice of sides a and b (units), its two tones and its 3 x
// 3 hatch measured from the tile (its soft shading taken out). The tile
// repeats cleanly only side to side (a column of it shows seams), so the
// checker is built, not tiled.
Image checker_from_tile(const Image& tile, int w, int h, float ax, float ay, float bx, float by);

// fillshade=#edge,#middle: the item slot's dark inside recoloured, a smooth
// inner shadow from the edge colour (by the frame) to the middle one, blended
// into the frame through its soft edge (the phone slot's backing).
void fill_shade(Image* image, const std::uint8_t edge[3], const std::uint8_t middle[3]);

// phone=scale,#edge,#middle: the HunieBee icon (the button's phone, cut
// from its see-through box) as a white negative at `scale` of its art size:
// its body white with the icon's own soft outer edge, its screen and six keys
// cut to the middle colour (found in the icon, snapped to whole pixels, the
// keys one size with even gaps; the screen inset, darker at its top toward
// the edge colour). Its pixels are the drawn pixels: drawn 1:1 (a layout
// scale of 1 / the screen's units per pixel). The picture is the phone with
// a 2-pixel margin, the phone in its middle.
Image phone_negative(const Image& icon, float scale, const std::uint8_t edge[3], const std::uint8_t middle[3]);

} // namespace nectar::converter
