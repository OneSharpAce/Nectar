#include "nectar/core/frame_clock.h"

namespace nectar::core {

int FrameClock::tick(std::uint64_t now_us) {
    int vsyncs = 1;
    if (started_) {
        double total = static_cast<double>(now_us - last_us_) + carry_us_;
        vsyncs = static_cast<int>((total + kVsyncUs / 2) / kVsyncUs);
        if (vsyncs < 1) vsyncs = 1;
        if (vsyncs > kMaxVsyncs) vsyncs = kMaxVsyncs;
        carry_us_ = total - vsyncs * kVsyncUs;
        // A clamped frame drops the extra time instead of paying it back later.
        if (carry_us_ > kVsyncUs / 2) carry_us_ = kVsyncUs / 2;
        if (carry_us_ < -kVsyncUs / 2) carry_us_ = -kVsyncUs / 2;
    }
    started_ = true;
    last_us_ = now_us;
    dt_ = static_cast<float>(vsyncs * kVsyncUs / 1000000.0);
    return vsyncs;
}

} // namespace nectar::core
