// Nectar's own art made from the game's (derived_art.h). Each step matches
// PIL's operations: a Gaussian blur, Lanczos and box resampling, Python's
// round (halves to even).

#include "nectar/converter/derived_art.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nectar::converter {

namespace {

float lum601(const std::uint8_t* p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }  // PIL's "L"
float lum_mean(const std::uint8_t* p) { return (p[0] + p[1] + p[2]) / 3.0f; }
int py_round(double v) { return static_cast<int>(std::nearbyint(v)); }  // Python's round: halves to even
float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
std::uint8_t to_byte(double v) { return static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, std::nearbyint(v)))); }

// A Gaussian blur of a w x h plane (sigma in pixels), wrapping around its
// edges (a tile) or carrying its edge pixels outward.
std::vector<float> gaussian(const std::vector<float>& in, int w, int h, float sigma, bool wrap) {
    const int r = std::max(1, static_cast<int>(std::ceil(sigma * 3)));
    std::vector<float> k(static_cast<std::size_t>(2 * r + 1));
    float sum = 0;
    for (int i = -r; i <= r; ++i) sum += k[static_cast<std::size_t>(i + r)] = std::exp(-0.5f * i * i / (sigma * sigma));
    for (float& v : k) v /= sum;
    auto index = [&](int v, int n) { return wrap ? ((v % n) + n) % n : std::max(0, std::min(n - 1, v)); };
    std::vector<float> tmp(in.size()), out(in.size());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float acc = 0;
            for (int i = -r; i <= r; ++i) acc += k[static_cast<std::size_t>(i + r)] * in[static_cast<std::size_t>(y * w + index(x + i, w))];
            tmp[static_cast<std::size_t>(y * w + x)] = acc;
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float acc = 0;
            for (int i = -r; i <= r; ++i) acc += k[static_cast<std::size_t>(i + r)] * tmp[static_cast<std::size_t>(index(y + i, h) * w + x)];
            out[static_cast<std::size_t>(y * w + x)] = acc;
        }
    }
    return out;
}

} // namespace

Image checker_from_tile(const Image& tile, int w, int h, float ax, float ay, float bx, float by) {
    const int tw = tile.width, th = tile.height;
    const std::size_t n = static_cast<std::size_t>(tw) * th;
    // Its brightness with its soft shading out (a wide blur, wrapped).
    std::vector<float> lum(n);
    double mr = 0, mg = 0, mb = 0;
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            const std::uint8_t* p = tile.at(x, y);
            lum[static_cast<std::size_t>(y * tw + x)] = std::floor(lum601(p));
            mr += p[0];
            mg += p[1];
            mb += p[2];
        }
    }
    const std::vector<float> shade = gaussian(lum, tw, th, 14, true);
    double mean = 0;
    for (float v : shade) mean += v;
    mean /= static_cast<double>(n);
    std::vector<float> flat(n), flat_q(n);
    for (std::size_t i = 0; i < n; ++i) {
        flat[i] = static_cast<float>(lum[i] - shade[i] + mean);
        flat_q[i] = static_cast<float>(to_byte(flat[i]));
    }
    // Its two tones (the lower and upper halves of it softened) and its hatch
    // (the fine detail averaged into its 3 x 3 cell).
    const std::vector<float> soft = gaussian(flat_q, tw, th, 3, false);
    std::vector<float> sorted = soft;
    for (float& v : sorted) v = std::nearbyint(v);
    std::sort(sorted.begin(), sorted.end());
    const std::size_t half = sorted.size() / 2;
    double dark = 0, light = 0;
    for (std::size_t i = 0; i < half; ++i) dark += sorted[i];
    for (std::size_t i = half; i < sorted.size(); ++i) light += sorted[i];
    dark /= static_cast<double>(half);
    light /= static_cast<double>(sorted.size() - half);
    double cell[3][3] = {};
    int count[3][3] = {};
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * tw + x);
            cell[y % 3][x % 3] += flat[i] - std::nearbyint(soft[i]);
            ++count[y % 3][x % 3];
        }
    }
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) cell[j][i] /= count[j][i];
    }
    // Its tint over its grey.
    const double grey = (mr + mg + mb) / 3.0;
    const double tint[3] = {mr / grey, mg / grey, mb / grey};
    // The squares on the lattice of sides a and b (2 x 2 samples a pixel).
    const double det = static_cast<double>(ax) * by - static_cast<double>(ay) * bx;
    Image out(w, h);
    constexpr int kS = 2;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            double acc = 0;
            for (int sy = 0; sy < kS; ++sy) {
                for (int sx = 0; sx < kS; ++sx) {
                    const double px = x + (sx + 0.5) / kS, pyy = y + (sy + 0.5) / kS;
                    const double u = (px * by - pyy * bx) / det, v = (pyy * ax - px * ay) / det;
                    const long long parity = (static_cast<long long>(std::floor(u)) + static_cast<long long>(std::floor(v))) % 2;
                    acc += parity != 0 ? light : dark;
                }
            }
            const double val = acc / (kS * kS) + cell[y % 3][x % 3];
            std::uint8_t* d = out.at(x, y);
            for (int c = 0; c < 3; ++c) d[c] = to_byte(val * tint[c]);
            d[3] = 255;
        }
    }
    return out;
}

void fill_shade(Image* im, const std::uint8_t edge[3], const std::uint8_t middle[3]) {
    const int w = im->width, h = im->height;
    // How much of each pixel is fill (the rim ~85-91, the fill 34-47).
    std::vector<float> fill(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* p = im->at(x, y);
            if (p[3] > 200) fill[static_cast<std::size_t>(y * w + x)] = static_cast<float>(py_round(255 * clamp01((80 - lum_mean(p)) / 30)));
        }
    }
    // A smooth inner shadow: the fill blurred, darker toward the frame.
    const std::vector<float> shadow = gaussian(fill, w, h, 5, false);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * w + x);
            const float a = fill[i] / 255;
            if (a <= 0) continue;
            const float t = clamp01((shadow[i] / 255 - 0.45f) / 0.5f);
            std::uint8_t* p = im->at(x, y);
            for (int c = 0; c < 3; ++c) {
                const float blue = edge[c] + (middle[c] - edge[c]) * t;
                p[c] = to_byte(p[c] * (1 - a) + blue * a);
            }
        }
    }
}

Image phone_negative(const Image& icon, float scale, const std::uint8_t edge[3], const std::uint8_t middle[3]) {
    static const std::uint8_t kWhite[3] = {246, 250, 252};
    const int iw = icon.width, ih = icon.height;
    // The phone's light parts (its opaque pixels only, not the button's box;
    // its rows to 31: below them a stub of the button's bevel is solid too).
    std::vector<float> full(static_cast<std::size_t>(iw) * ih, 0);
    for (int y = 0; y < ih && y < 32; ++y) {
        for (int x = 0; x < iw; ++x) {
            const std::uint8_t* p = icon.at(x, y);
            if (p[3] >= 200) full[static_cast<std::size_t>(y * iw + x)] = static_cast<float>(py_round(255 * clamp01((lum_mean(p) - 70) / 60)));
        }
    }
    // Down to its drawn size (Lanczos).
    const int pw = py_round(iw * scale), ph = py_round(ih * scale);
    Image big(iw, ih);
    for (int y = 0; y < ih; ++y) {
        for (int x = 0; x < iw; ++x) {
            std::uint8_t* d = big.at(x, y);
            d[0] = d[1] = d[2] = to_byte(full[static_cast<std::size_t>(y * iw + x)]);
            d[3] = 255;
        }
    }
    const Image small = resize_lanczos3(big, pw, ph);
    auto mask = [&](int x, int y) { return static_cast<int>(small.at(x, y)[0]); };
    // Its drawn pixels' box.
    int b0 = pw, b1 = ph, b2 = 0, b3 = 0;
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < pw; ++x) {
            if (mask(x, y) > 60) {
                b0 = std::min(b0, x);
                b1 = std::min(b1, y);
                b2 = std::max(b2, x + 1);
                b3 = std::max(b3, y + 1);
            }
        }
    }
    // The holes in its body (its screen, the keys): dark opaque regions.
    struct Hole {
        int x0, y0, x1, y1, size;
    };
    std::vector<Hole> holes;
    std::vector<char> seen(static_cast<std::size_t>(iw) * ih, 0);
    auto dark = [&](int x, int y) { return icon.at(x, y)[3] >= 200 && full[static_cast<std::size_t>(y * iw + x)] < 128; };
    for (int y0 = 1; y0 < 31 && y0 < ih; ++y0) {
        for (int x0 = 0; x0 < iw; ++x0) {
            if (seen[static_cast<std::size_t>(y0 * iw + x0)] || !dark(x0, y0)) continue;
            Hole hl{x0, y0, x0 + 1, y0 + 1, 0};
            std::vector<std::pair<int, int>> stack = {{x0, y0}};
            seen[static_cast<std::size_t>(y0 * iw + x0)] = 1;
            while (!stack.empty()) {
                const auto [x, y] = stack.back();
                stack.pop_back();
                ++hl.size;
                hl.x0 = std::min(hl.x0, x);
                hl.y0 = std::min(hl.y0, y);
                hl.x1 = std::max(hl.x1, x + 1);
                hl.y1 = std::max(hl.y1, y + 1);
                const int nb[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
                for (const auto& q : nb) {
                    if (q[0] < 0 || q[0] >= iw || q[1] < 1 || q[1] >= 31 || q[1] >= ih) continue;
                    char& s = seen[static_cast<std::size_t>(q[1] * iw + q[0])];
                    if (!s && dark(q[0], q[1])) {
                        s = 1;
                        stack.push_back({q[0], q[1]});
                    }
                }
            }
            holes.push_back(hl);
        }
    }
    std::stable_sort(holes.begin(), holes.end(), [](const Hole& a, const Hole& b) { return a.size > b.size; });
    if (holes.size() < 7) return Image(0, 0);
    const Hole screen = holes[0];
    std::vector<Hole> keys(holes.begin() + 1, holes.begin() + 7);
    std::stable_sort(keys.begin(), keys.end(), [](const Hole& a, const Hole& b) { return a.y0 != b.y0 ? a.y0 < b.y0 : a.x0 < b.x0; });
    auto sc = [&](double v) { return v * scale; };
    // The screen, scaled, centred across the body (its width's parity matched).
    int s0 = py_round(sc(screen.x0)), s1 = py_round(sc(screen.y0)), s2 = py_round(sc(screen.x1)), s3 = py_round(sc(screen.y1));
    int sw = s2 - s0;
    if (((b2 - b0 - sw) % 2 + 2) % 2) ++sw;
    s0 = b0 + (b2 - b0 - sw) / 2;
    s2 = s0 + sw;
    // The keys: one size, even gaps, centred under the screen.
    double kws = 0, khs = 0;
    for (const Hole& k : keys) {
        kws += sc(k.x1 - k.x0);
        khs += sc(k.y1 - k.y0);
    }
    const int kw = std::max(2, py_round(kws / 6)), kh = std::max(2, py_round(khs / 6));
    const int span = s2 - s0;
    const int gap = std::max(1, (span - 3 * kw) / 2);
    const int kx0 = s0 + (span - (3 * kw + 2 * gap)) / 2;
    std::vector<int> rows;
    for (const Hole& k : keys) {
        const int r = py_round(sc(k.y0));
        if (std::find(rows.begin(), rows.end(), r) == rows.end()) rows.push_back(r);
    }
    std::sort(rows.begin(), rows.end());
    if (rows.size() < 2 || rows[1] - rows[0] < kh + 1) rows = {rows[0], rows[0] + kh + 1};
    // The holes drawn 4x, their corners rounded, and averaged down (their
    // edges blend a pixel into the white).
    constexpr int kQ = 4;
    struct Box {
        int x0, y0, x1, y1;
        float r;
    };
    std::vector<Box> boxes = {{s0, s1, s2, s3, 1.2f}};
    for (int k = 0; k < 2; ++k) {
        for (int c = 0; c < 3; ++c) {
            const int x = kx0 + c * (kw + gap);
            boxes.push_back({x, rows[static_cast<std::size_t>(k)], x + kw, rows[static_cast<std::size_t>(k)] + kh, 0.6f});
        }
    }
    std::vector<float> hole(static_cast<std::size_t>(pw) * ph, 0);
    for (const Box& b : boxes) {
        const float X0 = static_cast<float>(b.x0 * kQ), Y0 = static_cast<float>(b.y0 * kQ);
        const float X1 = static_cast<float>(b.x1 * kQ - 1), Y1 = static_cast<float>(b.y1 * kQ - 1), R = b.r * kQ;
        for (int y = b.y0 * kQ; y <= b.y1 * kQ - 1; ++y) {
            for (int x = b.x0 * kQ; x <= b.x1 * kQ - 1; ++x) {
                const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                const float cx = fx < X0 + R ? X0 + R : fx > X1 - R ? X1 - R : fx;
                const float cy = fy < Y0 + R ? Y0 + R : fy > Y1 - R ? Y1 - R : fy;
                if ((fx - cx) * (fx - cx) + (fy - cy) * (fy - cy) > R * R) continue;
                const int px = x / kQ, pyy = y / kQ;
                if (px >= 0 && px < pw && pyy >= 0 && pyy < ph) hole[static_cast<std::size_t>(pyy * pw + px)] += 1.0f / (kQ * kQ);
            }
        }
    }
    // The phone: white, its holes the blue (the screen inset: darker at its top).
    Image out(pw, ph);
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < pw; ++x) {
            float a = mask(x, y) / 255.0f;
            const bool inside = b0 < x && x < b2 - 1 && b1 < y && y < b3 - 1;
            std::uint8_t* d = out.at(x, y);
            if (inside) {
                const float hv = std::min(1.0f, hole[static_cast<std::size_t>(y * pw + x)]);
                if (hv > 0) {
                    float blue[3] = {static_cast<float>(middle[0]), static_cast<float>(middle[1]), static_cast<float>(middle[2])};
                    if (x >= s0 && x < s2 && y >= s1 && y < s3) {
                        const float t = (y - s1 + 0.5f) / static_cast<float>(s3 - s1);
                        const float k2 = std::min(1.0f, 0.45f + t);
                        for (int c = 0; c < 3; ++c) blue[c] = static_cast<float>(py_round(edge[c] + (middle[c] - edge[c]) * k2));
                    }
                    for (int c = 0; c < 3; ++c) d[c] = to_byte(kWhite[c] * (1 - hv) + blue[c] * hv);
                    d[3] = 255;
                    continue;
                }
                a = 1;
            }
            if (a <= 0) continue;
            for (int c = 0; c < 3; ++c) d[c] = kWhite[c];
            d[3] = to_byte(255 * a);
        }
    }
    // The phone with a 2-pixel margin, in its middle.
    constexpr int kMargin = 2;
    Image framed(b2 - b0 + 2 * kMargin, b3 - b1 + 2 * kMargin);
    for (int y = 0; y < framed.height; ++y) {
        for (int x = 0; x < framed.width; ++x) {
            const int sx = x + b0 - kMargin, sy = y + b1 - kMargin;
            if (sx < 0 || sy < 0 || sx >= pw || sy >= ph) continue;
            std::copy(out.at(sx, sy), out.at(sx, sy) + 4, framed.at(x, y));
        }
    }
    return framed;
}

} // namespace nectar::converter
