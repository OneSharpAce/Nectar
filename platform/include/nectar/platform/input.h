#pragma once
// Buttons, circle pad and touch, read once per frame by poll().

#include <cstdint>

namespace nectar::input {

enum Button : std::uint32_t {
    kA = 1u << 0,
    kB = 1u << 1,
    kX = 1u << 2,
    kY = 1u << 3,
    kL = 1u << 4,
    kR = 1u << 5,
    kZL = 1u << 6,
    kZR = 1u << 7,
    kStart = 1u << 8,
    kSelect = 1u << 9,
    kUp = 1u << 10,
    kDown = 1u << 11,
    kLeft = 1u << 12,
    kRight = 1u << 13,
};

struct Touch {
    bool down = false;
    float x = 0, y = 0; // bottom screen, logical px
};

struct State {
    std::uint32_t held = 0, pressed = 0, released = 0;
    Touch touch;
    float stick_x = 0, stick_y = 0; // -1..1, y up
};

void poll();
const State& state();

} // namespace nectar::input
