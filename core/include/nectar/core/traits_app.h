#pragma once
// The phone's Traits app: the PC's traits app and its eight items at the
// PC's size, four a page (two pages, swiped or turned by the owner's buttons,
// mauve dots; Nectar's own), each item's next upgrade, price and meter as
// the PC shows them. Holding an item shows its tooltip; dragged off its
// slot, the buy box comes down (the upgrade and its price), as the Store's.
// The location screen runs the touch, the buttons and the purchase.

#include "nectar/core/button_looks.h"
#include "nectar/core/scene.h"

namespace nectar::core {

class TraitsApp {
public:
    static constexpr int kTraits = 8;  // the player's traits
    static constexpr int kPerPage = 4; // two rows of two: what the window fits
    static constexpr int kPages = 2;
    static constexpr int kMaxLevel = 6;
    static constexpr float kPageWidth = 300; // px between pages side by side

    // The next upgrade's price (the store price of an ACCESSORY: its value
    // v x 1500 - (v - 1) x 200, v the level it gives), or -1 maxed.
    static int price(int level) {
        if (level >= kMaxLevel) return -1;
        const int v = level + 1;
        return v * 1500 - (v - 1) * 200;
    }

    bool bind(Scene* scene, ButtonLooks* looks);
    bool bound() const { return root_ >= 0; }
    void set_hidden(bool hidden);

    // As the PC refreshes each trait: the item it shows (the next level's,
    // the last when maxed: `icons`), its price or MAXED, the meter, and its
    // button enabled when it's affordable.
    void refresh(const int levels[kTraits], const char* const icons[kTraits], int hunie);

    int page() const { return page_; }
    void set_page(int page);
    // The pages moved by a swipe (px; the next comes in from the right for a
    // negative offset).
    void set_offset(float px);

    // The item whose slot is under (x, y) (bottom px, the page at rest), or -1.
    int item_at(float x, float y) const;
    int slot(int trait) const { return slot_[trait]; }
    const int* dots_on() const { return dot_on_; }   // the page dots (core/page_dots.h)
    const int* dots_off() const { return dot_off_; }
    int icon(int trait) const { return icon_[trait]; }
    static constexpr float kSlotHalf = 20.0f; // px: a slot's half size (touch and tooltip)

private:
    Scene* scene_ = nullptr;
    ButtonLooks* looks_ = nullptr;
    int root_ = -1;
    int item_[kTraits] = {}, slot_[kTraits] = {}, icon_[kTraits] = {}, cost_[kTraits] = {}, hunie_[kTraits] = {};
    int meter_[kTraits][kMaxLevel] = {};
    float cost_x_[kTraits] = {}, hunie_x_[kTraits] = {}; // the cost label's and hunie icon's x as laid out, less 8
    float page_dy_ = 0; // px from an item on page 2 up to its place on page 1
    int dot_on_[kPages] = {}, dot_off_[kPages] = {};
    int page_ = 0;
    float offset_ = 0;
    void place();
};

} // namespace nectar::core
