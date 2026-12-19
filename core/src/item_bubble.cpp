#include "nectar/core/item_bubble.h"

#include <algorithm>

#include <cmath>
#include <cstring>
#include <initializer_list>

namespace nectar::core {

namespace {

// Units of the PC's tooltip art and content (2.4x: 0.64 px a unit).
constexpr float kU = 0.266667f * 2.4f;
constexpr float kScale = 2.4f;
constexpr float kEdge = 32;     // corners and edges: shadow 11, border 2, shading to 32
constexpr float kPiece = 8;     // an edge / middle piece's own length (stretched)
constexpr float kTailW = 36;    // the tail piece across its side
constexpr float kTailTip = 34.5f; // its tip past the edge's start (2.5 out of the bubble)
// Its margins: the text this far in from the bubble's outside (the shadow's
// 11 and the border's 2 included): tighter than the PC's 26 / 24 (Nectar's
// own).
constexpr float kMarginX = 22, kMarginTop = 20, kMarginBottom = 15; // (the last line's height holds room under it)
// The PC's item tooltip labels (its prefab): name at 0, type 24 down,
// description 57 (wrapping at 240), value 84, 23 lower a description line
// more (the PC's padding for its height).
constexpr float kTypeY = 24, kDescY = 57, kValueY = 84, kDescLine = 23, kWrap = 240;
// A side bubble may wrap its description narrower to fit beside an item.
constexpr float kMinWrap = 150;
// The bottom screen, and how close to its edges a bubble may come.
constexpr float kScreenW = 320, kScreenH = 240, kInset = 2;
constexpr float kPi = 3.14159265f;

const char* const kEdgeSprites[4] = {"tooltip_background@32,0,8,32", "tooltip_background@32,161,8,32",
                                     "tooltip_background@0,32,32,8", "tooltip_background@264,32,32,8"};

} // namespace

bool ItemBubble::bind(Scene* scene) {
    scene_ = scene;
    static const char* const kCorners[4] = {"TipTL", "TipTR", "TipBL", "TipBR"};
    static const char* const kEdges[4] = {"TipT", "TipB", "TipL", "TipR"};
    for (int k = 0; k < 4; ++k) {
        corner_[k] = scene->find(kCorners[k]);
        edge_[k] = scene->find(kEdges[k]);
    }
    split_ = scene->find("TipSplit");
    middle_ = scene->find("TipC");
    tail_ = scene->find("TipTail");
    content_ = scene->find_path("GirlUI/GirlUIGiftZone/ItemTooltipContent");
    name_ = scene->find_path("GirlUI/GirlUIGiftZone/ItemTooltipContent/TooltipItemName");
    type_ = scene->find_path("GirlUI/GirlUIGiftZone/ItemTooltipContent/TooltipItemType");
    desc_ = scene->find_path("GirlUI/GirlUIGiftZone/ItemTooltipContent/TooltipItemDescription");
    value_ = scene->find_path("GirlUI/GirlUIGiftZone/ItemTooltipContent/TooltipItemValue");
    if (middle_ < 0 || tail_ < 0 || split_ < 0 || content_ < 0 || desc_ < 0) {
        content_ = -1;
        return false;
    }
    set_hidden(true);
    return true;
}

void ItemBubble::set_hidden(bool hidden) {
    if (!scene_) return;
    for (int n : corner_) scene_->set_hidden(n, hidden);
    for (int n : edge_) scene_->set_hidden(n, hidden);
    for (int n : {split_, middle_, tail_, content_}) scene_->set_hidden(n, hidden);
}

void ItemBubble::set_simple(bool simple) {
    simple_ = simple;
    scene_->set_hidden(type_, simple);
    scene_->set_hidden(desc_, simple);
    if (simple) scene_->set_hidden(value_, true);
}

void ItemBubble::measure(float wrap, float* left, float* right, float* h) {
    Scene& s = *scene_;
    s.set_wrap(desc_, wrap);
    const bool value = value_ >= 0 && !s.hidden(value_);
    float lo = 1e9f, hi = -1e9f, dh = 0, vh = 0, nh = 0;
    // Each label's ink, from the content's origin (the labels' own x: the
    // type and value 1 in, as the prefab has them).
    for (int node : {name_, type_, desc_, value_}) {
        if (node < 0 || (node == value_ && !value) || (simple_ && node != name_)) continue;
        float l = 0, r = 0, lh = 0;
        if (!s.text_extent(node, &l, &r, &lh)) continue;
        const NodeAnim* a = s.anim(node);
        const float x = a ? a->x : 0;
        lo = x + l < lo ? x + l : lo;
        hi = x + r > hi ? x + r : hi;
        if (node == desc_) dh = lh;
        if (node == name_) nh = lh;
        if (node == value_) vh = lh;
    }
    if (hi < lo) lo = hi = 0;
    const int lines = s.text_lines(desc_);
    value_y_ = kValueY + kDescLine * static_cast<float>(lines > 1 ? lines - 1 : 0);
    *left = lo;
    *right = hi;
    *h = simple_ ? nh : value ? value_y_ + vh : kDescY + dh;
}

ItemBubble::Fit ItemBubble::fit(Side side, float x0, float y0, float x1, float y1, float ax, float ay, float cw,
                                float ch) const {
    Fit f{};
    f.side = side;
    f.w = (cw + 2 * kMarginX) * kU;
    f.h = (ch + kMarginTop + kMarginBottom) * kU;
    const bool vertical = side == Side::Above || side == Side::Below; // the tail on the top or bottom edge
    // Room for the tail between the corners.
    const float least = (2 * kEdge + kTailW) * kU;
    if (vertical && f.w < least) f.w = least;
    if (!vertical && f.h < least) f.h = least;
    const float out = (kTailTip - kEdge) * kU; // the tip past the bubble
    auto clamp = [](float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; };
    if (vertical) {
        f.tip_x = clamp(ax, x0, x1);
        f.tip_y = side == Side::Above ? y0 - 1 : y1 + 1;
        f.by = side == Side::Above ? f.tip_y - out - f.h : f.tip_y + out;
        f.bx = clamp(f.tip_x - f.w / 2, kInset, kScreenW - kInset - f.w);
        // The tail along the edge, between the corners.
        f.tail = clamp(f.tip_x - kTailW / 2 * kU, f.bx + kEdge * kU, f.bx + f.w - (kEdge + kTailW) * kU);
        f.tip_x = f.tail + kTailW / 2 * kU;
    } else {
        f.tip_y = clamp(ay, y0, y1);
        f.tip_x = side == Side::Right ? x1 + 1 : x0 - 1;
        f.bx = side == Side::Right ? f.tip_x + out : f.tip_x - out - f.w;
        f.by = clamp(f.tip_y - f.h / 2, kInset, kScreenH - kInset - f.h);
        f.tail = clamp(f.tip_y - kTailW / 2 * kU, f.by + kEdge * kU, f.by + f.h - (kEdge + kTailW) * kU);
        f.tip_y = f.tail + kTailW / 2 * kU;
    }
    // How far it runs off the screen (or past its inset).
    f.over = 0;
    if (f.bx < kInset) f.over += kInset - f.bx;
    if (f.by < kInset) f.over += kInset - f.by;
    if (f.bx + f.w > kScreenW - kInset) f.over += f.bx + f.w - (kScreenW - kInset);
    if (f.by + f.h > kScreenH - kInset) f.over += f.by + f.h - (kScreenH - kInset);
    return f;
}

void ItemBubble::layout(float x0, float y0, float x1, float y1, float ax, float ay, bool left_only, bool right_only) {
    if (!bound()) return;
    float cl = 0, cr = 0, ch = 0;
    measure(kWrap, &cl, &cr, &ch);
    float cw = cr - cl;
    // Above, below, then beside (the PC's tooltips point up first): the first
    // side it fits on whole. A date's column: one side only (left_only, or
    // right_only with the column on the left), moved up or down to fit, the
    // tail with it (Nectar's own).
    Fit best{};
    best.over = 1e9f;
    float best_wrap = kWrap;
    const Side normal[4] = {Side::Above, Side::Below, Side::Right, Side::Left};
    const Side* sides = left_only ? normal + 3 : right_only ? normal + 2 : normal;
    const Side* end = right_only && !left_only ? normal + 3 : normal + 4;
    for (const Side* at = sides; at != end; ++at) {
        const Side side = *at;
        float wrap = kWrap, w = cw, h = ch, l = cl, r = cr;
        Fit f = fit(side, x0, y0, x1, y1, ax, ay, w, h);
        if (f.over > 0 && (side == Side::Right || side == Side::Left)) {
            // Beside: the description wrapped narrower, to the room there is.
            const float room = side == Side::Right ? kScreenW - kInset - (x1 + 1) : (x0 - 1) - kInset;
            const float narrower = room / kU - (kTailTip - kEdge) - 2 * kMarginX;
            if (narrower < kWrap && narrower >= kMinWrap) {
                wrap = narrower;
                measure(wrap, &l, &r, &h);
                w = r - l;
                f = fit(side, x0, y0, x1, y1, ax, ay, w, h);
            }
        }
        if (f.over < best.over) {
            best = f;
            best_wrap = wrap;
        }
        if (f.over <= 0) break;
    }
    // A date's column with the give bubble down (top_limit_): beside the
    // column, moved down under the give bubble if it must, while its tail
    // can still reach the item; else below it, the tail coming down from it.
    // It follows the finger: a drag up or down the column switches it (not
    // kept from the pick-up). (Nectar's own)
    if ((left_only || right_only) && top_limit_ > 0) {
        const float tw = kTailW * kU, e = kEdge * kU;
        const float aim = ay < y0 ? y0 : ay > y1 ? y1 : ay;
        const bool meets = best.by < top_limit_;
        const bool reaches = aim - tw / 2 >= top_limit_ + e && top_limit_ + best.h <= kScreenH - kInset;
        const bool below = meets && !reaches;
        if (!below && meets) {
            best.by = top_limit_;
            const float lo = best.by + e, hi = best.by + best.h - (e + tw);
            best.tail = aim - tw / 2 < lo ? lo : aim - tw / 2 > hi ? hi : aim - tw / 2;
            best.tip_y = best.tail + tw / 2;
        } else if (below) {
            // Below, its tip as far from the item as a side tail's (the
            // rectangle's edge: the item's art and the tail gap).
            const float reach = left_only ? ax - (x0 - 1) : (x1 + 1) - ax;
            const float foot = aim + reach - 1;
            best_wrap = kWrap;
            measure(kWrap, &cl, &cr, &ch);
            best = fit(Side::Below, x0, foot, x1, foot, ax, foot, cr - cl, ch);
            // The tail toward the slot's middle: the bubble's shadow (its art's
            // outer 11 units) may run off the screen, its border just inside.
            const float shadow = 11 * kU;
            const float bx = right_only ? (best.tip_x > ax ? std::max(best.bx - (best.tip_x - ax), -shadow) : best.bx)
                                        : (best.tip_x < ax ? std::min(best.bx + (ax - best.tip_x), kScreenW + shadow - best.w) : best.bx);
            if (bx != best.bx) {
                best.bx = bx;
                const float lo = bx + e, hi = bx + best.w - (e + tw);
                best.tail = ax - tw / 2 < lo ? lo : ax - tw / 2 > hi ? hi : ax - tw / 2;
                best.tip_x = best.tail + tw / 2;
            }
        }
    }
    measure(best_wrap, &cl, &cr, &ch);
    ink_left_ = cl;
    if (best.over > 0) {
        // Nowhere whole: kept on the screen, the tail as near its aim as the
        // edge allows.
        best.bx = best.bx < kInset ? kInset : best.bx;
        best.by = best.by < kInset ? kInset : best.by;
        if (best.bx + best.w > kScreenW - kInset) best.bx = kScreenW - kInset - best.w;
        if (best.by + best.h > kScreenH - kInset) best.by = kScreenH - kInset - best.h;
    }
    fit_ = best;
    side_ = best.side;
    if (NodeAnim* a = scene_->anim(value_)) a->y = value_y_;
}

void ItemBubble::place(float k, float alpha) {
    if (!bound()) return;
    Scene& s = *scene_;
    const Fit& f = fit_;
    const float e = kEdge * kU, piece = kPiece * kU, tw = kTailW * kU;
    // A piece at (x, y) px, stretched (sx, sy), turned `deg`, scaled by k about the tip.
    auto put = [&](int node, float x, float y, float sx, float sy, float deg) {
        s.set_place(node, f.tip_x + (x - f.tip_x) * k, f.tip_y + (y - f.tip_y) * k, kScale * k);
        if (NodeAnim* a = s.anim(node)) {
            a->sx = sx;
            a->sy = sy;
            a->rotation = deg * kPi / 180.0f;
            a->group_alpha = alpha;
        }
    };
    const float x = f.bx, y = f.by, w = f.w, h = f.h;
    put(corner_[0], x, y, 1, 1, 0);
    put(corner_[1], x + w - e, y, 1, 1, 0);
    put(corner_[2], x, y + h - e, 1, 1, 0);
    put(corner_[3], x + w - e, y + h - e, 1, 1, 0);
    const float across = (w - 2 * e) / piece, down = (h - 2 * e) / piece;
    put(middle_, x + e, y + e, across, down, 0);
    // The edges; the tail's side in two, either side of the tail.
    const int tail_edge = f.side == Side::Above ? 1 : f.side == Side::Below ? 0 : f.side == Side::Right ? 2 : 3;
    for (int k2 = 0; k2 < 4; ++k2) {
        const bool horizontal = k2 < 2;
        const float ex = k2 == 3 ? x + w - e : horizontal ? x + e : x;
        const float ey = k2 == 1 ? y + h - e : horizontal ? y : y + e;
        if (k2 != tail_edge) {
            put(edge_[k2], ex, ey, horizontal ? across : 1, horizontal ? 1 : down, 0);
            continue;
        }
        // Up to the tail, and on from it.
        const float start = horizontal ? x + e : y + e;
        const float end = horizontal ? x + w - e : y + h - e;
        const float first = (f.tail - start) / piece, second = (end - (f.tail + tw)) / piece;
        if (horizontal) {
            put(edge_[k2], start, ey, first, 1, 0);
            put(split_, f.tail + tw, ey, second, 1, 0);
        } else {
            put(edge_[k2], ex, start, 1, first, 0);
            put(split_, ex, f.tail + tw, 1, second, 0);
        }
        s.set_sprite(split_, kEdgeSprites[k2]);
    }
    // The tail: its piece is the bottom edge (rows 0..32 of it) with the tail
    // below, turned so that band lies on its side. The scene turns
    // counter-clockwise: -90 points it left, 90 right, 180 up.
    switch (f.side) {
        case Side::Above: put(tail_, f.tail, y + h - e, 1, 1, 0); break;
        case Side::Below: put(tail_, f.tail + tw, y + e, 1, 1, 180); break;
        case Side::Right: put(tail_, x + e, f.tail, 1, 1, -90); break;
        case Side::Left: put(tail_, x + w - e, f.tail + tw, 1, 1, 90); break;
    }
    // The text, its top left at the margins.
    // (Its ink, not its origin, the margin in: a letter's ink sits in from its pen.)
    const float cx = x + (kMarginX - ink_left_) * kU;
    s.set_place(content_, f.tip_x + (cx - f.tip_x) * k, f.tip_y + (y + kMarginTop * kU - f.tip_y) * k, kScale * k);
    if (NodeAnim* a = s.anim(content_)) a->group_alpha = alpha;
}

std::string flatten_color_bunches(const std::string& text, const char* default_hex) {
    // The PC's key colours.
    static const char* const kKeys[][2] = {{"talent", "205C9E"}, {"flirtation", "4A7521"}, {"romance", "B05C1E"},
                                            {"sexuality", "991922"}, {"heart", "BA4992"}, {"broken", "5E2782"},
                                            {"joy", "A58537"}, {"sentiment", "337D91"}, {"hunie", "C64B91"},
                                            {"go", "3E89AF"}, {"stop", "BC3939"}};
    const std::string base = std::string("^C") + default_hex + "FF";
    std::string out = base;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t open = text.find("[[", at);
        const std::size_t mid = open == std::string::npos ? open : text.find(']', open + 2);
        const std::size_t close = mid == std::string::npos ? mid : text.find(']', mid + 1);
        if (close == std::string::npos) {
            out += text.substr(at);
            break;
        }
        const std::string key = text.substr(mid + 1, close - mid - 1);
        const char* hex = "FFFFFF"; // as the PC: white for an unknown key
        for (const auto& k : kKeys) {
            if (key == k[0]) hex = k[1];
        }
        out += text.substr(at, open - at);
        out += std::string("^C") + hex + "FF" + text.substr(open + 2, mid - open - 2) + base;
        at = close + 1;
    }
    return out;
}

} // namespace nectar::core
