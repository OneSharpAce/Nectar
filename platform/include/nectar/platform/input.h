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
    // The gyroscope, while it's on (set_gyro): how fast the console turns to
    // the left, degrees a second, about the real vertical (the accelerometer
    // tells which way is up), however it's held. 0 while off, and on the PC
    // backends.
    float turn_dps = 0;
};

void poll();
// The gyroscope on or off (it draws power: on only while something uses it).
// Cheap to call every frame.
void set_gyro(bool on);
const State& state();

} // namespace nectar::input
