#pragma once
// The item bubble: the PC's item tooltip (in its tooltip_background) at
// 2.4x, sized to its text with even margins and set on the side of what it
// points at where it fits on the bottom screen whole: above, below, to the
// right or to the left (the PC's tooltips point those four ways), its tail
// aimed at the finger along that side.
//
// The art is the same on its four sides, so the bubble is made of its
// corners and edges, a flat middle, and the tail (its own bottom edge with
// the tail, turned to the side it points): layouts/location.txt Tip*. The
// labels' text is the caller's (as the PC's tooltip fills them); the bubble
// measures it and places the labels.

#include "nectar/core/scene.h"

#include <string>

namespace nectar::core {

// The PC's colour marks, "[[text]key]", as inline colour tags
// (^CRRGGBBAA): the key's colour (the PC's for talent, hunie, go,
// stop...) and then `default_hex` again; the whole text starts in
// `default_hex` (RRGGBB). Item descriptions and the tooltips' extra lines.
std::string flatten_color_bunches(const std::string& text, const char* default_hex);

class ItemBubble {
public:
    enum class Side { Above, Below, Right, Left };

    // The Tip* pieces and the content (GirlUI/GirlUIGiftZone/ItemTooltipContent)
    // with its labels. False if the scene hasn't them (an older conversion).
    bool bind(Scene* scene);
    bool bound() const { return content_ >= 0; }
    void set_hidden(bool hidden);
    // Only its name line (a place's tooltip: the Girl Finder), or all of it.
    void set_simple(bool simple);

    int name_label() const { return name_; }
    int type_label() const { return type_; }
    int desc_label() const { return desc_; }
    int value_label() const { return value_; }

    // Sized to the labels as they are, pointing at the rectangle x0..x1,
    // y0..y1 (bottom screen px; a slot), the tail at (ax, ay) along the side
    // it takes (kept within the rectangle). left_only: always on the left (a
    // date's column: over the board, pointing right at the slot, moved up or
    // down to stay on the screen, its tail along its edge). right_only: the
    // same on the right (the column on the left: Gift Column).
    void layout(float x0, float y0, float x1, float y1, float ax, float ay, bool left_only = false, bool right_only = false);
    // A date's column while the give bubble is down over the board's top:
    // the bubble's top kept at or below this y (bottom screen px), beside the
    // slot while its tail can still reach it, else below the slot, the tail
    // up to it. 0: off.
    void set_top_limit(float y) { top_limit_ = y; }
    // How far a tail's tip stops from what it points at (px), everywhere
    // (just clear of the item, beside or below; one number, so both change
    // together). hug(): the half-size to give layout() for art of half-size
    // `half` (its tip lands 1 px outside the rectangle).
    static constexpr float kTailGap = 2;
    static float hug(float half) { return half + kTailGap - 1; }
    // Drawn as the PC's tooltip show / hide tween has it: scaled by k about the
    // tail's tip, at `alpha`.
    void place(float k, float alpha);

    Side side() const { return side_; }

private:
    struct Fit {
        Side side;
        float bx, by, w, h; // the bubble with its shadow (px)
        float tail;         // the tail piece's start along its side (px)
        float tip_x, tip_y;
        float over;         // how far it runs off the screen (px; 0 fits)
    };
    // The content (its units): its ink's left and right edge, its height.
    void measure(float wrap, float* left, float* right, float* h);
    Fit fit(Side side, float x0, float y0, float x1, float y1, float ax, float ay, float cw, float ch) const;

    Scene* scene_ = nullptr;
    int corner_[4] = {-1, -1, -1, -1}; // TL TR BL BR
    int edge_[4] = {-1, -1, -1, -1};   // T B L R
    int split_ = -1, middle_ = -1, tail_ = -1;
    int content_ = -1, name_ = -1, type_ = -1, desc_ = -1, value_ = -1;
    bool simple_ = false;
    float value_y_ = 0; // the value label's place, laid out (its units, y down)
    float ink_left_ = 0;  // where the text's ink starts, right of the content's origin (its units)
    Side side_ = Side::Above;
    float top_limit_ = 0;
    Fit fit_{};
};

} // namespace nectar::core
