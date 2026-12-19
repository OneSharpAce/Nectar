#include "nectar/core/ease.h"

#include <cmath>

namespace nectar::core {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = kPi / 2;

float bounce_out(float t, float d) {
    t /= d;
    if (t < 1 / 2.75f) return 7.5625f * t * t;
    if (t < 2 / 2.75f) {
        t -= 1.5f / 2.75f;
        return 7.5625f * t * t + 0.75f;
    }
    if (t < 2.5f / 2.75f) {
        t -= 2.25f / 2.75f;
        return 7.5625f * t * t + 0.9375f;
    }
    t -= 2.625f / 2.75f;
    return 7.5625f * t * t + 0.984375f;
}

float bounce_in(float t, float d) { return 1 - bounce_out(d - t, d); }

// Elastic's phase shift for an amplitude (Penner: a below 1 is raised to 1).
void elastic_shape(float* a, float p, float* s) {
    if (*a == 0 || *a < 1) {
        *a = 1;
        *s = p / 4;
    } else {
        *s = p / (2 * kPi) * std::asin(1 / *a);
    }
}

} // namespace

float ease(Ease e, float t, float d, float overshoot, float period) {
    if (d <= 0) return 1;
    switch (e) {
        case Ease::Linear: return t / d;

        case Ease::InSine: return -std::cos(t / d * kHalfPi) + 1;
        case Ease::OutSine: return std::sin(t / d * kHalfPi);
        case Ease::InOutSine: return -0.5f * (std::cos(kPi * t / d) - 1);

        case Ease::InQuad: t /= d; return t * t;
        case Ease::OutQuad: t /= d; return -t * (t - 2);
        case Ease::InOutQuad:
            t /= d / 2;
            if (t < 1) return 0.5f * t * t;
            t -= 1;
            return -0.5f * (t * (t - 2) - 1);

        case Ease::InCubic: t /= d; return t * t * t;
        case Ease::OutCubic: t = t / d - 1; return t * t * t + 1;
        case Ease::InOutCubic:
            t /= d / 2;
            if (t < 1) return 0.5f * t * t * t;
            t -= 2;
            return 0.5f * (t * t * t + 2);

        case Ease::InQuart: t /= d; return t * t * t * t;
        case Ease::OutQuart: t = t / d - 1; return -(t * t * t * t - 1);
        case Ease::InOutQuart:
            t /= d / 2;
            if (t < 1) return 0.5f * t * t * t * t;
            t -= 2;
            return -0.5f * (t * t * t * t - 2);

        case Ease::InQuint: t /= d; return t * t * t * t * t;
        case Ease::OutQuint: t = t / d - 1; return t * t * t * t * t + 1;
        case Ease::InOutQuint:
            t /= d / 2;
            if (t < 1) return 0.5f * t * t * t * t * t;
            t -= 2;
            return 0.5f * (t * t * t * t * t + 2);

        // The variant HOTween uses: shifted down by 0.001 (so it ends at 0.999).
        case Ease::InExpo: return t == 0 ? 0 : std::pow(2.0f, 10 * (t / d - 1)) - 0.001f;
        case Ease::OutExpo: return t == d ? 1 : -std::pow(2.0f, -10 * t / d) + 1;
        case Ease::InOutExpo:
            if (t == 0) return 0;
            if (t == d) return 1;
            t /= d / 2;
            if (t < 1) return 0.5f * std::pow(2.0f, 10 * (t - 1));
            t -= 1;
            return 0.5f * (-std::pow(2.0f, -10 * t) + 2);

        case Ease::InCirc: t /= d; return -(std::sqrt(1 - t * t) - 1);
        case Ease::OutCirc: t = t / d - 1; return std::sqrt(1 - t * t);
        case Ease::InOutCirc:
            t /= d / 2;
            if (t < 1) return -0.5f * (std::sqrt(1 - t * t) - 1);
            t -= 2;
            return 0.5f * (std::sqrt(1 - t * t) + 1);

        case Ease::InElastic: {
            if (t == 0) return 0;
            t /= d;
            if (t == 1) return 1;
            float p = period != 0 ? period : d * 0.3f, a = overshoot, s;
            elastic_shape(&a, p, &s);
            t -= 1;
            return -(a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p));
        }
        case Ease::OutElastic: {
            if (t == 0) return 0;
            t /= d;
            if (t == 1) return 1;
            float p = period != 0 ? period : d * 0.3f, a = overshoot, s;
            elastic_shape(&a, p, &s);
            return a * std::pow(2.0f, -10 * t) * std::sin((t * d - s) * (2 * kPi) / p) + 1;
        }
        case Ease::InOutElastic: {
            if (t == 0) return 0;
            t /= d / 2;
            if (t == 2) return 1;
            float p = period != 0 ? period : d * (0.3f * 1.5f), a = overshoot, s;
            elastic_shape(&a, p, &s);
            t -= 1;
            if (t < 0) return -0.5f * (a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p));
            return a * std::pow(2.0f, -10 * t) * std::sin((t * d - s) * (2 * kPi) / p) * 0.5f + 1;
        }

        case Ease::InBack: {
            const float s = overshoot;
            t /= d;
            return t * t * ((s + 1) * t - s);
        }
        case Ease::OutBack: {
            const float s = overshoot;
            t = t / d - 1;
            return t * t * ((s + 1) * t + s) + 1;
        }
        case Ease::InOutBack: {
            const float s = overshoot * 1.525f;
            t /= d / 2;
            if (t < 1) return 0.5f * (t * t * ((s + 1) * t - s));
            t -= 2;
            return 0.5f * (t * t * ((s + 1) * t + s) + 2);
        }

        case Ease::InBounce: return bounce_in(t, d);
        case Ease::OutBounce: return bounce_out(t, d);
        case Ease::InOutBounce:
            if (t < d / 2) return bounce_in(t * 2, d) * 0.5f;
            return bounce_out(t * 2 - d, d) * 0.5f + 0.5f;

        case Ease::Count: break;
    }
    return t / d;
}

} // namespace nectar::core
