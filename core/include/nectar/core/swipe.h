#pragma once
// A sideways swipe for paged screens (swipes and page dots in place of the
// PC's page arrows: Nectar's own): the Inventory, Settings (title and
// phone), the profile's tabs, Traits. A press that moves sideways past a
// small slop (and more sideways than up or down) becomes a swipe; a tap or a
// hold stays a tap or a hold. The content follows the finger (offset), and
// on release either turns a page (a long enough move, or a quick flick) or
// snaps back; either way it settles with a short slide (settle()).

namespace nectar::core {

class Swipe {
public:
    // A press began at (x, y) (bottom px) where a swipe may start.
    void begin(float x, float y);
    // The finger now at (x, y) while held. True once it's a swipe (from then
    // on the owner treats the press as one, not as a tap).
    bool move(float x, float y, float dt);
    // Let go: +1 to the next page (the finger went left), -1 to the one
    // before, 0 neither. `width` is a page's width (px), for the settle.
    int end(float width);
    void cancel();
    // Slide into place from `offset` (a page turned by a button or a dot:
    // the new one comes in from that side).
    void slide_from(float offset);

    bool tracking() const { return tracking_; }
    bool swiping() const { return swiping_; }
    // How far the content is moved now (px): with the finger while swiping,
    // then sliding to 0 after the release (call settle each frame).
    float offset() const { return offset_; }
    bool settling() const { return settle_t_ >= 0; }
    void settle(float dt);

private:
    bool tracking_ = false, swiping_ = false;
    float x0_ = 0, y0_ = 0, x_ = 0, vx_ = 0;
    float offset_ = 0, settle_from_ = 0, settle_t_ = -1;
};

} // namespace nectar::core
