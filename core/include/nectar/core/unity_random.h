#pragma once
// Unity's Random (UnityEngine.Random), reproduced so the same seed gives the
// same numbers as the PC: xorshift128, seeded
// like Unity's InitState. The girls' blinks and extras, the puzzle and the
// particles draw from it.

#include <cmath>
#include <cstdint>

namespace nectar::core {

// Mathf.RoundToInt: to the nearest, halves to even (82.5 -> 82, 83.5 -> 84).
inline int unity_round_to_int(float v) { return static_cast<int>(std::nearbyint(v)); }

class UnityRandom {
public:
    explicit UnityRandom(std::uint32_t seed = 0) { init_state(seed); }
    void init_state(std::uint32_t seed);
    std::uint32_t next(); // the raw 32-bit step
    // Random.value: 0..1, both ends included.
    float value();
    // Random.Range(float, float): min..max, both ends included.
    float range(float min, float max);
    // Random.Range(int, int): min..max-1 (max excluded); min if max <= min.
    int range(int min, int max);

private:
    std::uint32_t x_ = 0, y_ = 0, z_ = 0, w_ = 0;
};

} // namespace nectar::core
