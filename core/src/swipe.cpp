#include "nectar/core/swipe.h"

#include "nectar/core/tween.h"

namespace nectar::core {

namespace {
constexpr float kSlop = 8.0f;       // px a press may move and stay a tap or hold
constexpr float kTurn = 48.0f;      // px moved that turn the page when let go
constexpr float kFlick = 300.0f;    // px a second: a quick flick turns it sooner
constexpr float kFlickLeast = 16.0f; // (but at least this far)
constexpr float kSettle = 0.18f;    // the slide into place (out cubic)
} // namespace

void Swipe::begin(float x, float y) {
    tracking_ = true;
    swiping_ = false;
    x0_ = x;
    y0_ = y;
    x_ = x;
    vx_ = 0;
    settle_t_ = -1;
    offset_ = 0;
}

bool Swipe::move(float x, float y, float dt) {
    if (!tracking_) return false;
    const float dx = x - x0_, dy = y - y0_;
    if (!swiping_) {
        const float ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        if (ax > kSlop && ax > ay) swiping_ = true;
        else if (ay > kSlop * 2) tracking_ = false; // up or down: not a swipe
    }
    if (dt > 0) vx_ = vx_ * 0.5f + 0.5f * (x - x_) / dt;
    x_ = x;
    if (swiping_) offset_ = dx;
    return swiping_;
}

int Swipe::end(float width) {
    const bool was = swiping_;
    tracking_ = swiping_ = false;
    if (!was) {
        offset_ = 0;
        return 0;
    }
    const float dx = offset_;
    int dir = 0;
    if (dx <= -kTurn || (dx <= -kFlickLeast && vx_ <= -kFlick)) dir = 1;
    if (dx >= kTurn || (dx >= kFlickLeast && vx_ >= kFlick)) dir = -1;
    // The new page was beside the old one (a page's width away): it carries
    // on from there to its place; or the old one slides back.
    settle_from_ = dir == 1 ? dx + width : dir == -1 ? dx - width : dx;
    offset_ = settle_from_;
    settle_t_ = 0;
    return dir;
}

void Swipe::slide_from(float offset) {
    tracking_ = swiping_ = false;
    settle_from_ = offset;
    offset_ = offset;
    settle_t_ = 0;
}

void Swipe::cancel() {
    tracking_ = swiping_ = false;
    offset_ = 0;
    settle_t_ = -1;
}

void Swipe::settle(float dt) {
    if (settle_t_ < 0) return;
    settle_t_ += dt;
    if (settle_t_ >= kSettle) {
        settle_t_ = -1;
        offset_ = 0;
        return;
    }
    offset_ = settle_from_ * (1 - ease(Ease::OutCubic, settle_t_, kSettle));
}

} // namespace nectar::core
