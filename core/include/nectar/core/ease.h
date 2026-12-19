#pragma once
// Easing curves: Robert Penner's equations, numbered like HOTween's EaseType
// (the game's tween library), so converted data and game code can name them
// the same way. Checked against the game's HOTween.dll by tools/verify-t4.py.

#include <cstdint>

namespace nectar::core {

enum class Ease : std::uint8_t {
    Linear,
    InSine, OutSine, InOutSine,
    InQuad, OutQuad, InOutQuad,
    InCubic, OutCubic, InOutCubic,
    InQuart, OutQuart, InOutQuart,
    InQuint, OutQuint, InOutQuint,
    InExpo, OutExpo, InOutExpo,
    InCirc, OutCirc, InOutCirc,
    InElastic, OutElastic, InOutElastic,
    InBack, OutBack, InOutBack,
    InBounce, OutBounce, InOutBounce,
    Count
};

// HOTween's defaults. Like HOTween, the same value is the overshoot for Back
// and the amplitude for Elastic; a period of 0 means Penner's default.
constexpr float kDefaultOvershoot = 1.70158f;
constexpr float kDefaultPeriod = 0.0f;

// Progress from 0 to 1 (it may overshoot) at `time` of `duration`.
float ease(Ease e, float time, float duration, float overshoot = kDefaultOvershoot, float period = kDefaultPeriod);

} // namespace nectar::core
