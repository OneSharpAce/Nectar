#include "nectar/converter/image.h"

#include <algorithm>
#include <cmath>

namespace nectar::converter {
namespace {

constexpr double kPi = 3.14159265358979323846;

double sinc(double x) {
    if (x == 0) return 1;
    x *= kPi;
    return std::sin(x) / x;
}

double lanczos3(double x) {
    x = std::fabs(x);
    return x < 3 ? sinc(x) * sinc(x / 3) : 0;
}

// Weights for resampling one axis from `src` samples to `dst`.
struct Contrib {
    int first = 0;
    std::vector<float> weights;
};

std::vector<Contrib> contributions(int src, int dst) {
    std::vector<Contrib> out(static_cast<std::size_t>(dst));
    const double ratio = static_cast<double>(src) / dst;
    const double filter_scale = std::max(1.0, ratio);
    const double support = 3.0 * filter_scale;
    for (int i = 0; i < dst; ++i) {
        const double center = (i + 0.5) * ratio;
        int left = static_cast<int>(std::floor(center - support));
        int right = static_cast<int>(std::ceil(center + support));
        left = std::max(left, 0);
        right = std::min(right, src - 1);
        Contrib& c = out[static_cast<std::size_t>(i)];
        c.first = left;
        double total = 0;
        for (int j = left; j <= right; ++j) {
            double w = lanczos3((j + 0.5 - center) / filter_scale);
            c.weights.push_back(static_cast<float>(w));
            total += w;
        }
        if (total != 0) {
            for (float& w : c.weights) w = static_cast<float>(w / total);
        }
    }
    return out;
}

} // namespace

void premultiply(Image* image) {
    for (std::size_t i = 0; i < image->rgba.size(); i += 4) {
        std::uint8_t* p = image->rgba.data() + i;
        const unsigned a = p[3];
        for (int c = 0; c < 3; ++c) p[c] = static_cast<std::uint8_t>((p[c] * a + 127) / 255);
    }
}

Image resize_lanczos3(const Image& src, int w, int h) {
    if (w == src.width && h == src.height) return src;
    // Horizontal pass into floats, then vertical.
    const std::vector<Contrib> cx = contributions(src.width, w);
    const std::vector<Contrib> cy = contributions(src.height, h);
    std::vector<float> mid(static_cast<std::size_t>(w) * src.height * 4);
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < w; ++x) {
            const Contrib& c = cx[static_cast<std::size_t>(x)];
            float acc[4] = {0, 0, 0, 0};
            for (std::size_t k = 0; k < c.weights.size(); ++k) {
                const std::uint8_t* p = src.at(c.first + static_cast<int>(k), y);
                for (int ch = 0; ch < 4; ++ch) acc[ch] += p[ch] * c.weights[k];
            }
            float* m = mid.data() + (static_cast<std::size_t>(y) * w + x) * 4;
            for (int ch = 0; ch < 4; ++ch) m[ch] = acc[ch];
        }
    }
    Image out(w, h);
    for (int y = 0; y < h; ++y) {
        const Contrib& c = cy[static_cast<std::size_t>(y)];
        for (int x = 0; x < w; ++x) {
            float acc[4] = {0, 0, 0, 0};
            for (std::size_t k = 0; k < c.weights.size(); ++k) {
                const float* m = mid.data() + (static_cast<std::size_t>(c.first + static_cast<int>(k)) * w + x) * 4;
                for (int ch = 0; ch < 4; ++ch) acc[ch] += m[ch] * c.weights[k];
            }
            std::uint8_t* o = out.at(x, y);
            auto clamp8 = [](float v) {
                return static_cast<std::uint8_t>(std::lround(std::min(255.0f, std::max(0.0f, v))));
            };
            o[3] = clamp8(acc[3]);
            // Lanczos overshoot can push color above alpha: keep it premultiplied.
            for (int ch = 0; ch < 3; ++ch) o[ch] = std::min(clamp8(acc[ch]), o[3]);
        }
    }
    return out;
}

void unsharp_mask(Image* img, float sigma, float amount) {
    if (sigma <= 0 || amount <= 0 || img->width == 0 || img->height == 0) return;
    // Separable Gaussian kernel out to 3 sigma.
    const int r = std::max(1, static_cast<int>(std::ceil(sigma * 3)));
    std::vector<float> k(static_cast<std::size_t>(2 * r + 1));
    float total = 0;
    for (int i = -r; i <= r; ++i) {
        k[static_cast<std::size_t>(i + r)] = std::exp(-0.5f * i * i / (sigma * sigma));
        total += k[static_cast<std::size_t>(i + r)];
    }
    for (float& v : k) v /= total;
    const int w = img->width, h = img->height;
    std::vector<float> tmp(static_cast<std::size_t>(w) * h * 4), blur(tmp.size());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float acc[4] = {0, 0, 0, 0};
            for (int i = -r; i <= r; ++i) {
                const std::uint8_t* p = img->at(std::clamp(x + i, 0, w - 1), y);
                for (int c = 0; c < 4; ++c) acc[c] += p[c] * k[static_cast<std::size_t>(i + r)];
            }
            for (int c = 0; c < 4; ++c) tmp[(static_cast<std::size_t>(y) * w + x) * 4 + c] = acc[c];
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float acc[4] = {0, 0, 0, 0};
            for (int i = -r; i <= r; ++i) {
                const float* p = &tmp[(static_cast<std::size_t>(std::clamp(y + i, 0, h - 1)) * w + x) * 4];
                for (int c = 0; c < 4; ++c) acc[c] += p[c] * k[static_cast<std::size_t>(i + r)];
            }
            for (int c = 0; c < 4; ++c) blur[(static_cast<std::size_t>(y) * w + x) * 4 + c] = acc[c];
        }
    }
    auto clamp8 = [](float v) { return static_cast<std::uint8_t>(std::lround(std::min(255.0f, std::max(0.0f, v)))); };
    for (std::size_t i = 0; i < img->rgba.size(); i += 4) {
        std::uint8_t* p = img->rgba.data() + i;
        float out[4];
        for (int c = 0; c < 4; ++c) out[c] = p[c] + amount * (p[c] - blur[i + c]);
        p[3] = clamp8(out[3]);
        for (int c = 0; c < 3; ++c) p[c] = std::min(clamp8(out[c]), p[3]);
    }
}

bool single_color(const Image& image, std::uint32_t* rgba) {
    if (image.rgba.empty()) return false;
    const std::uint8_t* first = image.rgba.data();
    for (std::size_t i = 4; i < image.rgba.size(); i += 4) {
        if (std::equal(first, first + 4, image.rgba.data() + i) == false) return false;
    }
    *rgba = static_cast<std::uint32_t>(first[0]) | static_cast<std::uint32_t>(first[1]) << 8 |
            static_cast<std::uint32_t>(first[2]) << 16 | static_cast<std::uint32_t>(first[3]) << 24;
    return true;
}

Image crop_with_border(const Image& image, int x, int y, int w, int h, int border) {
    Image out(w + 2 * border, h + 2 * border);
    for (int oy = 0; oy < out.height; ++oy) {
        int sy = std::clamp(y + oy - border, 0, image.height - 1);
        for (int ox = 0; ox < out.width; ++ox) {
            int sx = std::clamp(x + ox - border, 0, image.width - 1);
            std::copy(image.at(sx, sy), image.at(sx, sy) + 4, out.at(ox, oy));
        }
    }
    return out;
}

void blit(const Image& src, Image* dst, int x, int y) {
    for (int row = 0; row < src.height; ++row) {
        std::copy(src.at(0, row), src.at(0, row) + static_cast<std::size_t>(src.width) * 4, dst->at(x, y + row));
    }
}

} // namespace nectar::converter
