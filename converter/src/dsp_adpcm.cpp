#include "nectar/converter/dsp_adpcm.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nectar::converter {
namespace {

constexpr int kFrameSamples = 14;
constexpr int kPredictors = 8;

std::int16_t clamp16(int v) { return static_cast<std::int16_t>(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

// A frame's order-2 covariance (x[n] against x[n-1], x[n-2] over its 14
// samples), normalised by its energy so quiet frames count as much as loud.
struct FrameStats {
    double r11, r12, r22, r01, r02;
};

// The error of predictor (a1, a2) on a frame: sum (x - a1 x1 - a2 x2)^2,
// less the constant r00 (the same for every predictor).
double frame_error(const FrameStats& f, double a1, double a2) {
    return -2 * (a1 * f.r01 + a2 * f.r02) + a1 * a1 * f.r11 + 2 * a1 * a2 * f.r12 + a2 * a2 * f.r22;
}

// The predictor with the least summed error over a group of frames: the
// normal equations of their summed covariances, kept stable.
void best_predictor(const FrameStats& s, double* a1, double* a2) {
    const double det = s.r11 * s.r22 - s.r12 * s.r12;
    if (std::fabs(det) < 1e-9 * (s.r11 * s.r22 + 1e-12)) {
        *a1 = s.r11 > 1e-12 ? s.r01 / s.r11 : 0;
        *a2 = 0;
    } else {
        *a1 = (s.r01 * s.r22 - s.r02 * s.r12) / det;
        *a2 = (s.r02 * s.r11 - s.r01 * s.r12) / det;
    }
    // Inside the stability triangle (|a2| < 1, |a1| < 1 - a2), a little in.
    if (*a2 > 0.99) *a2 = 0.99;
    if (*a2 < -0.99) *a2 = -0.99;
    const double lim = 0.999 * (1 - *a2);
    if (*a1 > lim) *a1 = lim;
    if (*a1 < -lim) *a1 = -lim;
}

void choose_coefs(const std::int16_t* pcm, std::uint32_t count, std::int16_t coefs[16]) {
    std::vector<FrameStats> frames;
    for (std::uint32_t at = 0; at < count; at += kFrameSamples) {
        FrameStats f{};
        double r00 = 0;
        for (std::uint32_t n = at; n < at + kFrameSamples && n < count; ++n) {
            const double x = pcm[n], x1 = n >= 1 ? pcm[n - 1] : 0, x2 = n >= 2 ? pcm[n - 2] : 0;
            r00 += x * x;
            f.r11 += x1 * x1;
            f.r12 += x1 * x2;
            f.r22 += x2 * x2;
            f.r01 += x * x1;
            f.r02 += x * x2;
        }
        if (r00 < 100.0 * kFrameSamples) continue; // near silence: any predictor does
        const double k = 1.0 / r00;
        f.r11 *= k, f.r12 *= k, f.r22 *= k, f.r01 *= k, f.r02 *= k;
        frames.push_back(f);
    }
    double pa[kPredictors] = {}, pb[kPredictors] = {};
    int have = 1;
    if (!frames.empty()) {
        FrameStats all{};
        for (const FrameStats& f : frames) {
            all.r11 += f.r11, all.r12 += f.r12, all.r22 += f.r22, all.r01 += f.r01, all.r02 += f.r02;
        }
        best_predictor(all, &pa[0], &pb[0]);
        std::vector<int> group(frames.size(), 0);
        // LBG: split every predictor in two, then refine (assign each frame
        // to the predictor that serves it best, refit each), to 8.
        while (have < kPredictors) {
            for (int i = 0; i < have; ++i) {
                pa[have + i] = pa[i] * 1.01 + 0.01;
                pb[have + i] = pb[i] * 1.01 - 0.01;
                pa[i] = pa[i] * 0.99 - 0.01;
                pb[i] = pb[i] * 0.99 + 0.01;
            }
            have *= 2;
            for (int iter = 0; iter < 16; ++iter) {
                std::vector<FrameStats> sum(static_cast<std::size_t>(have));
                std::vector<int> n(static_cast<std::size_t>(have), 0);
                for (std::size_t f = 0; f < frames.size(); ++f) {
                    int best = 0;
                    double best_e = 1e300;
                    for (int i = 0; i < have; ++i) {
                        const double e = frame_error(frames[f], pa[i], pb[i]);
                        if (e < best_e) best_e = e, best = i;
                    }
                    group[f] = best;
                    FrameStats& s = sum[static_cast<std::size_t>(best)];
                    const FrameStats& x = frames[f];
                    s.r11 += x.r11, s.r12 += x.r12, s.r22 += x.r22, s.r01 += x.r01, s.r02 += x.r02;
                    ++n[static_cast<std::size_t>(best)];
                }
                for (int i = 0; i < have; ++i) {
                    if (n[static_cast<std::size_t>(i)] > 0) best_predictor(sum[static_cast<std::size_t>(i)], &pa[i], &pb[i]);
                }
            }
        }
    }
    for (int i = have; i < kPredictors; ++i) pa[i] = pa[0], pb[i] = pb[0];
    for (int i = 0; i < kPredictors; ++i) {
        coefs[i * 2] = clamp16(static_cast<int>(std::lround(pa[i] * 2048)));
        coefs[i * 2 + 1] = clamp16(static_cast<int>(std::lround(pb[i] * 2048)));
    }
}

// One frame with one predictor and scale: its nibbles, decoded samples and
// squared error, from the decoded history (h1, h2).
double encode_try(const std::int16_t* x, int n, int c1, int c2, int scale, int h1, int h2, std::int8_t* nib,
                  std::int16_t* out) {
    double err = 0;
    for (int i = 0; i < n; ++i) {
        const int pred = c1 * h1 + c2 * h2;
        const int step = 1 << scale;
        // The nibble that decodes nearest to x.
        const double want = (static_cast<double>(x[i]) * 2048 - pred) / (2048.0 * step);
        int q = static_cast<int>(std::lround(want));
        q = q < -8 ? -8 : q > 7 ? 7 : q;
        const int dec = clamp16(((q * step) * 2048 + 1024 + pred) >> 11);
        nib[i] = static_cast<std::int8_t>(q);
        out[i] = static_cast<std::int16_t>(dec);
        const double d = static_cast<double>(dec) - x[i];
        err += d * d;
        h2 = h1;
        h1 = dec;
    }
    return err;
}

} // namespace

DspAdpcm dsp_adpcm_encode(const std::int16_t* pcm, std::uint32_t count, std::uint32_t loop_start) {
    DspAdpcm a;
    a.samples = count;
    choose_coefs(pcm, count, a.coefs);
    const std::uint32_t frames = (count + kFrameSamples - 1) / kFrameSamples;
    a.data.assign(static_cast<std::size_t>(frames) * 8, 0);
    int h1 = 0, h2 = 0;
    // (best_*: the first try always wins, its error finite, but GCC can't see
    // that when optimising; zeroed so it doesn't warn.)
    std::int16_t x[kFrameSamples], best_out[kFrameSamples] = {}, out[kFrameSamples];
    std::int8_t best_nib[kFrameSamples] = {}, nib[kFrameSamples];
    for (std::uint32_t f = 0; f < frames; ++f) {
        const std::uint32_t at = f * kFrameSamples;
        const int n = count - at < static_cast<std::uint32_t>(kFrameSamples) ? static_cast<int>(count - at) : kFrameSamples;
        std::memcpy(x, pcm + at, static_cast<std::size_t>(n) * 2);
        for (int i = n; i < kFrameSamples; ++i) x[i] = 0;
        double best_e = 1e300;
        int best_p = 0, best_s = 0;
        for (int p = 0; p < kPredictors; ++p) {
            const int c1 = a.coefs[p * 2], c2 = a.coefs[p * 2 + 1];
            // The scale its residuals need (from the input's own history),
            // then that one and its neighbours tried against the decoded.
            int peak = 0, e1 = h1, e2 = h2;
            for (int i = 0; i < kFrameSamples; ++i) {
                const int r = x[i] - ((c1 * e1 + c2 * e2 + 1024) >> 11);
                peak = std::max(peak, r < 0 ? -r : r);
                e2 = e1;
                e1 = x[i];
            }
            int s0 = 0;
            while (s0 < 12 && (7 << s0) < peak) ++s0;
            for (int s = s0 > 0 ? s0 - 1 : 0; s <= 12 && s <= s0 + 1; ++s) {
                const double e = encode_try(x, kFrameSamples, c1, c2, s, h1, h2, nib, out);
                if (e < best_e) {
                    best_e = e, best_p = p, best_s = s;
                    std::memcpy(best_nib, nib, sizeof nib);
                    std::memcpy(best_out, out, sizeof out);
                }
                if (e == 0) break;
            }
        }
        std::uint8_t* b = &a.data[static_cast<std::size_t>(f) * 8];
        b[0] = static_cast<std::uint8_t>(best_p << 4 | best_s);
        for (int i = 0; i < kFrameSamples; i += 2) {
            b[1 + i / 2] = static_cast<std::uint8_t>((best_nib[i] & 15) << 4 | (best_nib[i + 1] & 15));
        }
        if (f == 0) a.initial_ps = b[0];
        // The loop start's context: the frame header and the history before it.
        if (loop_start >= at && loop_start < at + kFrameSamples) {
            a.loop_ps = b[0];
            const int k = static_cast<int>(loop_start - at);
            a.loop_hist1 = static_cast<std::int16_t>(k >= 1 ? best_out[k - 1] : h1);
            a.loop_hist2 = static_cast<std::int16_t>(k >= 2 ? best_out[k - 2] : k == 1 ? h1 : h2);
        }
        h2 = best_out[kFrameSamples - 2];
        h1 = best_out[kFrameSamples - 1];
    }
    return a;
}

std::vector<std::int16_t> dsp_adpcm_decode(const DspAdpcm& a) {
    std::vector<std::int16_t> out(a.samples);
    int h1 = a.hist1, h2 = a.hist2;
    for (std::uint32_t i = 0; i < a.samples; ++i) {
        const std::uint8_t* b = &a.data[static_cast<std::size_t>(i / kFrameSamples) * 8];
        const int k = static_cast<int>(i % kFrameSamples);
        const int p = b[0] >> 4, s = b[0] & 15;
        int q = (b[1 + k / 2] >> (k % 2 ? 0 : 4)) & 15;
        if (q >= 8) q -= 16;
        const int dec = clamp16(((q << s) * 2048 + 1024 + a.coefs[p * 2] * h1 + a.coefs[p * 2 + 1] * h2) >> 11);
        out[i] = static_cast<std::int16_t>(dec);
        h2 = h1;
        h1 = dec;
    }
    return out;
}

} // namespace nectar::converter
