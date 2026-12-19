#pragma once
// Packs rectangles into texture pages of at most max x max (MaxRects,
// best short side fit), each page a power-of-two size.

#include <vector>

namespace nectar::converter {

struct PackItem {
    int w = 0, h = 0; // including any border
};

struct PackPlacement {
    int page = 0, x = 0, y = 0;
};

struct PackResult {
    std::vector<PackPlacement> placements; // one per item, same order
    std::vector<int> page_w, page_h;       // powers of two, >= 8
};

// Items must each fit in max x max. They are placed biggest first, on the
// least total page area in up to two pages, else on pages of max x max as
// they fill, each shrunk to the power of two around what it holds; the
// order of `items` is kept in `placements`.
PackResult pack_rects(const std::vector<PackItem>& items, int max = 1024);

// Items in groups (`group[i]`, any ints), kept together: a group goes on the
// first page its biggest item fits and then only forward, so it spans a run
// of pages (one, unless a page fills up under it). Groups with the biggest
// items first, biggest first within a group; pages of max x max as they
// fill, each shrunk to the power of two around what it holds, or a smaller
// first page if that totals less. For a scene's
// shared pages: the UI's large art lays the pages out, each
// font's glyphs land together in the gaps. Pages are max wide and max_h
// tall at most (0: max), so they can be kept small enough for VRAM.
PackResult pack_grouped(const std::vector<PackItem>& items, const std::vector<int>& group, int max = 1024, int max_h = 0);

} // namespace nectar::converter
