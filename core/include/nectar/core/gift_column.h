#pragma once
// The date gifts' column beside the board (Nectar's own change from the PC's
// layout, which keeps them on its status bar): where its places
// go, for LocationScreen and nectar-preview's --gift-column alike.
//
// The places' middles run from kTop to kBottom, evenly. With the HunieBee
// unlocked there are 7: the phone slot at the top, the 6 gifts under it.
// Before it is (the tutorial's date with Kyu) the 6 gifts alone, evenly over
// the same span, not in their places under an empty top.

namespace nectar::core::gift_column {

constexpr int kGifts = 6;
constexpr float kTop = 19.0f;     // the first place's middle (the phone slot's, when it shows)
constexpr float kBottom = 221.0f; // the last gift's middle
constexpr float kScale = 1.1f;    // the gift slots

constexpr float x(bool left) { return left ? 24.5f : 295.5f; }

constexpr float gift_y(int k, bool phone) {
    return phone ? kTop + (kBottom - kTop) * static_cast<float>(k + 1) / kGifts
                 : kTop + (kBottom - kTop) * static_cast<float>(k) / (kGifts - 1);
}

} // namespace nectar::core::gift_column
