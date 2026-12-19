#include "nectar/converter/packer.h"

#include <algorithm>
#include <climits>
#include <map>
#include <numeric>
#include <utility>

namespace nectar::converter {
namespace {

struct Rect {
    int x, y, w, h;
};

bool contains(const Rect& a, const Rect& b) {
    return b.x >= a.x && b.y >= a.y && b.x + b.w <= a.x + a.w && b.y + b.h <= a.y + a.h;
}

class Page {
public:
    explicit Page(int size) : Page(size, size) {}
    Page(int w, int h) { free_.push_back({0, 0, w, h}); }

    bool place(int w, int h, int* out_x, int* out_y) {
        int best_short = INT_MAX, best_long = INT_MAX, best = -1;
        for (std::size_t i = 0; i < free_.size(); ++i) {
            const Rect& f = free_[i];
            if (w > f.w || h > f.h) continue;
            int short_side = std::min(f.w - w, f.h - h);
            int long_side = std::max(f.w - w, f.h - h);
            if (short_side < best_short || (short_side == best_short && long_side < best_long)) {
                best_short = short_side;
                best_long = long_side;
                best = static_cast<int>(i);
            }
        }
        if (best < 0) return false;
        Rect used{free_[static_cast<std::size_t>(best)].x, free_[static_cast<std::size_t>(best)].y, w, h};
        split(used);
        *out_x = used.x;
        *out_y = used.y;
        extent_w_ = std::max(extent_w_, used.x + w);
        extent_h_ = std::max(extent_h_, used.y + h);
        return true;
    }

    int extent_w() const { return extent_w_; }
    int extent_h() const { return extent_h_; }

private:
    void split(const Rect& used) {
        std::vector<Rect> next;
        for (const Rect& f : free_) {
            bool overlaps = used.x < f.x + f.w && used.x + used.w > f.x && used.y < f.y + f.h && used.y + used.h > f.y;
            if (!overlaps) {
                next.push_back(f);
                continue;
            }
            if (used.x > f.x) next.push_back({f.x, f.y, used.x - f.x, f.h});
            if (used.x + used.w < f.x + f.w) next.push_back({used.x + used.w, f.y, f.x + f.w - used.x - used.w, f.h});
            if (used.y > f.y) next.push_back({f.x, f.y, f.w, used.y - f.y});
            if (used.y + used.h < f.y + f.h) next.push_back({f.x, used.y + used.h, f.w, f.y + f.h - used.y - used.h});
        }
        // Drop free rectangles contained in others.
        free_.clear();
        for (std::size_t i = 0; i < next.size(); ++i) {
            bool inside = false;
            for (std::size_t j = 0; j < next.size() && !inside; ++j) {
                if (i != j && contains(next[j], next[i]) && (!contains(next[i], next[j]) || j < i)) inside = true;
            }
            if (!inside) free_.push_back(next[i]);
        }
    }

    std::vector<Rect> free_;
    int extent_w_ = 0, extent_h_ = 0;
};

int pow2_at_least(int v) {
    int p = 8;
    while (p < v) p *= 2;
    return p;
}

} // namespace

namespace {

// A set of items (indexes, biggest first) on pages: their places and the
// pages' sizes (powers of two), and the pages' total area.
struct Plan {
    std::vector<std::pair<std::size_t, PackPlacement>> placed; // item, place (page counted from 0)
    std::vector<int> page_w, page_h;
    long long area = 0;
    bool ok = false;
};

std::vector<std::pair<int, int>> page_sizes(int max) {
    std::vector<std::pair<int, int>> sizes;
    for (int w = 8; w <= max; w *= 2) {
        for (int h = 8; h <= max; h *= 2) sizes.push_back({w, h});
    }
    std::stable_sort(sizes.begin(), sizes.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) {
        const long long aa = static_cast<long long>(a.first) * a.second, ab = static_cast<long long>(b.first) * b.second;
        if (aa != ab) return aa < ab;
        return a.first > b.first; // wider first at the same area
    });
    return sizes;
}

// As many as fit on one w x h page, in order; the rest left.
Plan fill_page(const std::vector<PackItem>& items, const std::vector<std::size_t>& order, int w, int h,
               std::vector<std::size_t>* rest, bool all_or_none = false) {
    Plan p;
    Page page(w, h);
    for (std::size_t i : order) {
        int x = 0, y = 0;
        if (page.place(items[i].w, items[i].h, &x, &y)) {
            p.placed.push_back({i, {0, x, y}});
        } else {
            rest->push_back(i);
            if (all_or_none) return Plan{}; // (no need to place the rest)
        }
    }
    if (p.placed.empty()) return p;
    p.page_w.push_back(pow2_at_least(page.extent_w()));
    p.page_h.push_back(pow2_at_least(page.extent_h()));
    p.area = static_cast<long long>(p.page_w[0]) * p.page_h[0];
    p.ok = true;
    return p;
}

// The pages with the least area: everything on the smallest page that
// takes it all, or (a sheet a little over half of a page would take all
// of it) a smaller first page and the rest on pages of their own, up to
// `depth` more pages, whichever totals least.
Plan plan(const std::vector<PackItem>& items, const std::vector<std::size_t>& order, int max, int depth,
          const std::vector<std::pair<int, int>>& sizes) {
    Plan best;
    long long need = 0;
    int widest = 0, tallest = 0;
    for (std::size_t i : order) {
        need += static_cast<long long>(items[i].w) * items[i].h;
        widest = items[i].w > widest ? items[i].w : widest;
        tallest = items[i].h > tallest ? items[i].h : tallest;
    }
    for (const auto& [w, h] : sizes) {
        if (static_cast<long long>(w) * h < need || w < widest || h < tallest) continue;
        std::vector<std::size_t> rest;
        Plan p = fill_page(items, order, w, h, &rest, true);
        if (p.ok && rest.empty()) {
            best = p;
            break;
        }
    }
    if (depth <= 0) return best;
    for (const auto& [w, h] : sizes) {
        const long long a = static_cast<long long>(w) * h;
        if (best.ok && a >= best.area) break;
        if (a * 2 < need || w < widest || h < tallest) continue; // the first page holds half at least (bounds the search)
        std::vector<std::size_t> rest;
        Plan first = fill_page(items, order, w, h, &rest);
        if (!first.ok || rest.empty()) continue;
        Plan more = plan(items, rest, max, depth - 1, sizes);
        if (!more.ok || (best.ok && first.area + more.area >= best.area)) continue;
        for (auto& [i, pl] : more.placed) {
            pl.page += 1;
            first.placed.push_back({i, pl});
        }
        first.page_w.insert(first.page_w.end(), more.page_w.begin(), more.page_w.end());
        first.page_h.insert(first.page_h.end(), more.page_h.begin(), more.page_h.end());
        first.area += more.area;
        best = first;
    }
    return best;
}

} // namespace

PackResult pack_rects(const std::vector<PackItem>& items, int max) {
    PackResult result;
    result.placements.resize(items.size());
    // Biggest first (by longer side, then area).
    std::vector<std::size_t> order(items.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        int la = std::max(items[a].w, items[a].h), lb = std::max(items[b].w, items[b].h);
        if (la != lb) return la > lb;
        return items[a].w * items[a].h > items[b].w * items[b].h;
    });
    // The least page area, in up to two pages (Plan above; three make the
    // search run for minutes on some sheets).
    const Plan best = plan(items, order, max, 1, page_sizes(max));
    if (best.ok) {
        for (const auto& [i, pl] : best.placed) result.placements[i] = pl;
        result.page_w = best.page_w;
        result.page_h = best.page_h;
        return result;
    }
    // More than that: pages of max x max as they fill.
    std::vector<Page> pages;
    for (std::size_t i : order) {
        const PackItem& it = items[i];
        int x = 0, y = 0;
        bool placed = false;
        for (std::size_t p = 0; p < pages.size() && !placed; ++p) {
            if (pages[p].place(it.w, it.h, &x, &y)) {
                result.placements[i] = {static_cast<int>(p), x, y};
                placed = true;
            }
        }
        if (!placed) {
            pages.emplace_back(max);
            pages.back().place(it.w, it.h, &x, &y);
            result.placements[i] = {static_cast<int>(pages.size() - 1), x, y};
        }
    }
    for (const Page& p : pages) {
        result.page_w.push_back(pow2_at_least(p.extent_w()));
        result.page_h.push_back(pow2_at_least(p.extent_h()));
    }
    return result;
}

namespace {

// One grouped packing: the items in `order` (groups contiguous, biggest
// first within each), the first page first_w x first_h and the rest max x
// max, a group starting on the first page its item fits and going only
// forward. Each page then shrinks to the smallest power-of-two size that
// takes its items in that order.
struct GroupedRun {
    std::vector<PackPlacement> placements; // per item
    std::vector<int> page_w, page_h;
    long long area = 0;
};

GroupedRun grouped_run(const std::vector<PackItem>& items, const std::vector<std::size_t>& order,
                       const std::vector<int>& group, int max, int max_h, int first_w, int first_h,
                       const std::vector<std::pair<int, int>>& sizes) {
    GroupedRun run;
    run.placements.resize(items.size());
    std::vector<Page> pages;
    std::vector<std::vector<std::size_t>> on_page; // each page's items, in the order placed
    int cur = 0;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::size_t i = order[k];
        if (k == 0 || group[i] != group[order[k - 1]]) cur = 0; // a new group starts at the front
        const PackItem& it = items[i];
        int x = 0, y = 0;
        for (;;) {
            if (cur == static_cast<int>(pages.size())) {
                const int w = pages.empty() ? first_w : max, h = pages.empty() ? first_h : max_h;
                pages.emplace_back(std::max(it.w, w), std::max(it.h, h)); // (over the size never: pieces are cut to max)
                on_page.emplace_back();
            }
            if (pages[static_cast<std::size_t>(cur)].place(it.w, it.h, &x, &y)) break;
            ++cur;
        }
        run.placements[i] = {cur, x, y};
        on_page[static_cast<std::size_t>(cur)].push_back(i);
    }
    // Each page the smallest power-of-two size that takes its items in that
    // order (a page's items spread to its far corners when it was max x max,
    // so its extent alone can leave most of it empty); as made if nothing
    // smaller does. An empty page (nothing fit a small first page)
    // is dropped.
    int out = 0;
    for (std::size_t p = 0; p < pages.size(); ++p) {
        if (on_page[p].empty()) continue;
        int best_w = pow2_at_least(pages[p].extent_w()), best_h = pow2_at_least(pages[p].extent_h());
        for (const auto& [w, h] : sizes) {
            if (static_cast<long long>(w) * h >= static_cast<long long>(best_w) * best_h) break;
            std::vector<std::size_t> rest;
            const Plan fit = fill_page(items, on_page[p], w, h, &rest, true);
            if (!fit.ok || !rest.empty()) continue;
            for (const auto& [i, pl] : fit.placed) run.placements[i] = {0, pl.x, pl.y};
            best_w = w;
            best_h = h;
            break;
        }
        for (std::size_t i : on_page[p]) run.placements[i].page = out;
        run.page_w.push_back(best_w);
        run.page_h.push_back(best_h);
        run.area += static_cast<long long>(best_w) * best_h;
        ++out;
    }
    return run;
}

} // namespace

PackResult pack_grouped(const std::vector<PackItem>& items, const std::vector<int>& group, int max, int max_h) {
    PackResult result;
    result.placements.resize(items.size());
    if (items.empty()) return result;
    if (max_h <= 0) max_h = max;
    auto bigger = [&](std::size_t a, std::size_t b) {
        int la = std::max(items[a].w, items[a].h), lb = std::max(items[b].w, items[b].h);
        if (la != lb) return la > lb;
        return items[a].w * items[a].h > items[b].w * items[b].h;
    };
    // Biggest first; a group's rank is its biggest item's place in that order.
    std::vector<std::size_t> order(items.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), bigger);
    std::map<int, std::size_t> rank;
    for (std::size_t k = 0; k < order.size(); ++k) rank.emplace(group[order[k]], k);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const std::size_t ra = rank.at(group[a]), rb = rank.at(group[b]);
        return ra != rb ? ra < rb : bigger(a, b);
    });
    // Pages of max x max, or a smaller first page with the rest on pages of
    // their own, whichever totals least (in a fixed order, the shrink above
    // can't reach 90% of a half page, but a half page and a quarter can).
    // The first page holds half at least, which bounds the search.
    long long need = 0;
    int widest = 0, tallest = 0;
    for (const PackItem& it : items) {
        need += static_cast<long long>(it.w) * it.h;
        widest = std::max(widest, it.w);
        tallest = std::max(tallest, it.h);
    }
    std::vector<std::pair<int, int>> sizes;
    for (const auto& wh : page_sizes(max)) {
        if (wh.second <= max_h) sizes.push_back(wh);
    }
    GroupedRun best = grouped_run(items, order, group, max, max_h, max, max_h, sizes);
    for (const auto& [w, h] : sizes) {
        const long long a = static_cast<long long>(w) * h;
        if (a >= best.area) break;
        if (a * 2 < need || w < widest || h < tallest || (w == max && h == max_h)) continue;
        GroupedRun run = grouped_run(items, order, group, max, max_h, w, h, sizes);
        if (run.area < best.area) best = std::move(run);
    }
    result.placements = std::move(best.placements);
    result.page_w = std::move(best.page_w);
    result.page_h = std::move(best.page_h);
    return result;
}

} // namespace nectar::converter
