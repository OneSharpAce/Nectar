#include "nectar/core/unity_random.h"

namespace nectar::core {

void UnityRandom::init_state(std::uint32_t seed) {
    x_ = seed;
    y_ = x_ * 1812433253u + 1u;
    z_ = y_ * 1812433253u + 1u;
    w_ = z_ * 1812433253u + 1u;
}

std::uint32_t UnityRandom::next() {
    const std::uint32_t t = x_ ^ (x_ << 11);
    x_ = y_;
    y_ = z_;
    z_ = w_;
    w_ = w_ ^ (w_ >> 19) ^ t ^ (t >> 8);
    return w_;
}

float UnityRandom::value() { return static_cast<float>(next() & 0x7FFFFFu) / 8388607.0f; }

float UnityRandom::range(float min, float max) {
    const float t = value();
    return min + (max - min) * t;
}

int UnityRandom::range(int min, int max) {
    if (max <= min) return min;
    return min + static_cast<int>(next() % static_cast<std::uint32_t>(max - min));
}

} // namespace nectar::core
