#include "nectar/core/girl_depth.h"

#include "nectar/core/scene.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace nectar::core {
namespace {

// Whitespace-separated words; '#' to the end of a line is a comment.
struct Words {
    const char* p;
    const char* end;
    void skip() {
        for (;;) {
            while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
            if (p < end && *p == '#') {
                while (p < end && *p != '\n') ++p;
                continue;
            }
            return;
        }
    }
    bool word(std::string* out) {
        skip();
        const char* s = p;
        while (p < end && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') ++p;
        out->assign(s, static_cast<std::size_t>(p - s));
        return !out->empty();
    }
    bool number(float* out) {
        std::string w;
        if (!word(&w) || w.size() > 31) return false;
        char* e = nullptr;
        *out = std::strtof(w.c_str(), &e);
        return e && *e == 0 && std::isfinite(*out);
    }
    bool integer(int lo, int hi, int* out) {
        float f = 0;
        if (!number(&f) || f != std::floor(f) || f < static_cast<float>(lo) || f > static_cast<float>(hi)) return false;
        *out = static_cast<int>(f);
        return true;
    }
};

} // namespace

float GirlDepth::shift(float depth) const {
    // Her nearest eased under `nearest` (a hard clip would flatten her nearest
    // curves): above the knee half a px short of it, a tanh.
    float s = base + span * depth;
    const float knee = nearest - 0.5f;
    if (s > knee) s = knee + 0.5f * std::tanh((s - knee) / 0.5f);
    return s;
}

bool parse_girl_depth(const char* text, std::size_t size, GirlDepth* out) {
    *out = GirlDepth{};
    Words w{text, text + size};
    std::string word;
    GirlDepth d;
    int version = 0;
    if (!w.word(&word) || word != "girl-depth" || !w.integer(1, 1, &version)) return false;
    if (!w.word(&word) || word != "grid" || !w.number(&d.x0) || !w.number(&d.y0) || !w.number(&d.spacing) || d.spacing <= 0 ||
        !w.integer(2, 256, &d.cols) || !w.integer(2, 256, &d.rows)) {
        return false;
    }
    if (!w.word(&word) || word != "shift" || !w.number(&d.base) || !w.number(&d.span) || !w.number(&d.nearest)) return false;
    while (w.word(&word)) {
        if (word != "patch") return false;
        GirlDepth::Patch p;
        if (!w.word(&p.sprite) || !w.integer(0, d.cols - 1, &p.col) || !w.integer(0, d.rows - 1, &p.row) ||
            !w.integer(1, d.cols - p.col, &p.cols) || !w.integer(1, d.rows - p.row, &p.rows)) {
            return false;
        }
        p.depth.resize(static_cast<std::size_t>(p.cols) * p.rows);
        for (int r = 0; r < p.rows; ++r) {
            w.skip();
            for (int c = 0; c < p.cols; ++c) {
                if (w.p >= w.end) return false;
                const char ch = *w.p++;
                if (ch == '.') p.depth[static_cast<std::size_t>(r) * p.cols + c] = GirlDepth::kNone;
                else if (ch >= '0' && ch <= '~') p.depth[static_cast<std::size_t>(r) * p.cols + c] = static_cast<std::uint8_t>(ch - '0');
                else return false;
            }
            if (w.p < w.end && *w.p != '\r' && *w.p != '\n') return false; // (a row too long)
        }
        d.patches.push_back(std::move(p));
    }
    *out = std::move(d);
    return true;
}

bool compose_girl_depth(const GirlDepth& d, const int* patches, int count, std::vector<float>* shift) {
    const int cols = d.cols, rows = d.rows;
    const std::size_t n = static_cast<std::size_t>(cols) * rows;
    std::vector<float> depth(n, -1.0f); // -1: none yet
    bool any = false;
    for (int k = 0; k < count; ++k) {
        if (patches[k] < 0 || patches[k] >= static_cast<int>(d.patches.size())) continue;
        const GirlDepth::Patch& p = d.patches[static_cast<std::size_t>(patches[k])];
        for (int r = 0; r < p.rows; ++r) {
            for (int c = 0; c < p.cols; ++c) {
                const std::uint8_t v = p.depth[static_cast<std::size_t>(r) * p.cols + c];
                if (v == GirlDepth::kNone) continue;
                depth[static_cast<std::size_t>(p.row + r) * cols + p.col + c] = static_cast<float>(v) / GirlDepth::kSteps;
                any = true;
            }
        }
    }
    if (!any) {
        shift->clear();
        return false;
    }
    // The rest from the nearest covered point (rings outward, four ways):
    // outside her the mesh then moves with her edge, her outline unstretched.
    std::vector<int> ring, next;
    for (std::size_t i = 0; i < n; ++i) {
        if (depth[i] >= 0) ring.push_back(static_cast<int>(i));
    }
    while (!ring.empty()) {
        next.clear();
        for (int i : ring) {
            const int r = i / cols, c = i % cols;
            const int nb[4][2] = {{c - 1, r}, {c + 1, r}, {c, r - 1}, {c, r + 1}};
            for (const auto& q : nb) {
                if (q[0] < 0 || q[0] >= cols || q[1] < 0 || q[1] >= rows) continue;
                const int j = q[1] * cols + q[0];
                if (depth[static_cast<std::size_t>(j)] >= 0) continue;
                depth[static_cast<std::size_t>(j)] = depth[static_cast<std::size_t>(i)];
                next.push_back(j);
            }
        }
        std::swap(ring, next);
    }
    shift->resize(n);
    for (std::size_t i = 0; i < n; ++i) (*shift)[i] = d.shift(depth[i]);
    return true;
}

void set_hud_depth_ceiling(Scene& scene) {
    // Under the HUD her picture comes no nearer than the HUD's depth less
    // 0.1 px (layouts/location.txt), and 1 px nearer each 14 px beyond it.
    static const char* const kHud[] = {
        "TopUI/DayBoxL", "TopUI/DayBoxR", "TopUI/TimeBox", "TopUI/MunieBox", "TopUI/HunieBoxL", "TopUI/HunieBoxR",
        "PuzzleUI/PuzzleStatus/PuzzleStatusAffectionMeter", "PuzzleUI/PuzzleStatus/PuzzleStatusResources",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect0",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect1",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect2",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect3",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect4",
        "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect5",
    };
    int nodes[sizeof kHud / sizeof kHud[0]];
    int count = 0;
    for (const char* path : kHud) {
        const int n = scene.find_path(path);
        if (n >= 0) nodes[count++] = n;
    }
    scene.set_depth_ceiling(nodes, count, 0.1f, 14.0f);
}

} // namespace nectar::core
