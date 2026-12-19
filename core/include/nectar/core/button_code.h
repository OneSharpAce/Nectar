#pragma once
// The hidden menus' button code: up up down down left
// right left right B A, on the D-pad and face buttons (input.h bits).

namespace nectar::core {

constexpr int kButtonCodeLength = 10;

// The code's keys, in order.
unsigned button_code_key(int index);

// Matching as keys come in: `matched` keys of the code entered so far, then
// `key` pressed; returns how many keys of the code the presses now end with
// (kButtonCodeLength when it's complete). A wrong key doesn't always start
// over: up up up down... still counts its last two ups.
int button_code_step(int matched, unsigned key);

} // namespace nectar::core
