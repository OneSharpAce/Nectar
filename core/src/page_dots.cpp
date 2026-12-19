#include "nectar/core/page_dots.h"

#include "nectar/core/scene.h"

namespace nectar::core {

namespace {
constexpr float kHalf = 4.6f;   // a dot's half size (px): the Settings dot's crop at 0.95
constexpr float kReach = 8.0f;  // px above and below a dot's centre that still touch it
constexpr float kAlone = 6.0f;  // px either side for a dot without neighbours
constexpr int kMaxDots = 24; // (more than any row has)
} // namespace

int page_dot_at(const Scene& scene, const int* on, const int* off, int count, float x, float y, bool scrub) {
    if (count <= 0) return -1;
    if (count > kMaxDots) count = kMaxDots;
    float cx[kMaxDots], cy = 0;
    for (int k = 0; k < count; ++k) {
        const int node = on[k] >= 0 && !scene.hidden(on[k]) ? on[k] : off[k];
        if (node < 0) { // a dot the layout hasn't: the row is the dots there are
            count = k;
            break;
        }
        if (scene.hidden(node)) return -1; // the row isn't shown
        float px = 0, py = 0;
        scene.screen_position(node, &px, &py);
        cx[k] = px + kHalf;
        cy = py + kHalf;
    }
    if (count <= 0) return -1;
    if (!scrub && (y < cy - kReach || y > cy + kReach)) return -1;
    int best = -1;
    float best_d = 0;
    for (int k = 0; k < count; ++k) {
        const float d = x > cx[k] ? x - cx[k] : cx[k] - x;
        if (best < 0 || d < best_d) best = k, best_d = d;
    }
    if (scrub) return best;
    // Half the gap to the neighbour on that side (or kAlone at the row's ends).
    const float left = best > 0 ? (cx[best] - cx[best - 1]) * 0.5f : kAlone;
    const float right = best + 1 < count ? (cx[best + 1] - cx[best]) * 0.5f : kAlone;
    return x >= cx[best] - left && x <= cx[best] + right ? best : -1;
}

} // namespace nectar::core
