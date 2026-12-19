#pragma once
// Page dots you can touch, the same everywhere they are (Settings, the
// Inventory, her profile, Traits): a tap on a dot goes to
// its page, and a finger kept on the row and moved along it goes to the page
// of the dot it's over. The dots stay their size: each owns half the gap to
// its neighbours across and kReach above and below its centre. Only a press
// nothing else took reaches them (a slot, an item, a button come first).

namespace nectar::core {

class Scene;

// The dot (0..count-1) under (x, y), bottom px; `on` / `off` are each dot's
// lit and dark nodes (whichever is shown is where it is; crop sprites, their
// origin the top-left corner). While `scrub`bing (the finger moving along
// the row), the nearest dot whatever the height. -1: none (or no dots shown).
int page_dot_at(const Scene& scene, const int* on, const int* off, int count, float x, float y, bool scrub);

} // namespace nectar::core
