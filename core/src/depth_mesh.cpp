#include "nectar/core/depth_mesh.h"

#include <cmath>

namespace nectar::core {

void merge_depth_cells(int cols, int rows, const float* shift, float tol, std::vector<std::uint16_t>* cells) {
    cells->clear();
    if (cols < 2 || rows < 2 || !shift) return;
    const int cw = cols - 1, ch = rows - 1;
    std::vector<std::uint8_t> used(static_cast<std::size_t>(cw) * ch, 0);
    auto at = [&](int c, int r) { return shift[r * cols + c]; };
    auto fits = [&](int c, int r, int w, int h) {
        for (int y = r; y < r + h; ++y) {
            for (int x = c; x < c + w; ++x) {
                if (used[static_cast<std::size_t>(y) * cw + x]) return false;
            }
        }
        const float tl = at(c, r), tr = at(c + w, r), bl = at(c, r + h), br = at(c + w, r + h);
        for (int y = 0; y <= h; ++y) {
            const float t = static_cast<float>(y) / static_cast<float>(h);
            const float left = tl + (bl - tl) * t, right = tr + (br - tr) * t;
            for (int x = 0; x <= w; ++x) {
                const float s = static_cast<float>(x) / static_cast<float>(w);
                if (std::fabs(at(c + x, r + y) - (left + (right - left) * s)) > tol + 1e-6f) return false;
            }
        }
        return true;
    };
    for (int r = 0; r < ch; ++r) {
        for (int c = 0; c < cw; ++c) {
            if (used[static_cast<std::size_t>(r) * cw + c]) continue;
            int w = 1, h = 1;
            while (c + w < cw && fits(c, r, w + 1, 1)) ++w;
            while (r + h < ch && fits(c, r, w, h + 1)) ++h;
            for (int y = r; y < r + h; ++y) {
                for (int x = c; x < c + w; ++x) used[static_cast<std::size_t>(y) * cw + x] = 1;
            }
            cells->push_back(static_cast<std::uint16_t>(c));
            cells->push_back(static_cast<std::uint16_t>(r));
            cells->push_back(static_cast<std::uint16_t>(w));
            cells->push_back(static_cast<std::uint16_t>(h));
        }
    }
}

bool build_depth_mesh(int cols, int rows, const float* shift, const std::uint16_t* cells, int cell_count, DepthMeshBuild* out) {
    out->points.clear();
    out->indices.clear();
    if (cols < 2 || rows < 2 || !shift || !cells || cell_count <= 0) return false;
    const std::size_t n = static_cast<std::size_t>(cols) * rows;
    constexpr std::uint32_t kUnused = 0xFFFFFFFFu;
    std::vector<std::uint32_t> index(n, kUnused);
    for (int k = 0; k < cell_count; ++k) {
        const int c0 = cells[k * 4], r0 = cells[k * 4 + 1], c1 = c0 + cells[k * 4 + 2], r1 = r0 + cells[k * 4 + 3];
        if (c1 >= cols || r1 >= rows || c1 <= c0 || r1 <= r0) return false;
        index[r0 * cols + c0] = index[r0 * cols + c1] = index[r1 * cols + c0] = index[r1 * cols + c1] = 0;
    }
    const float sx = 1.0f / static_cast<float>(cols - 1), sy = 1.0f / static_cast<float>(rows - 1);
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            std::uint32_t& i = index[r * cols + c];
            if (i == kUnused) continue;
            i = static_cast<std::uint32_t>(out->points.size());
            out->points.push_back({static_cast<float>(c) * sx, static_cast<float>(r) * sy, shift[r * cols + c]});
        }
    }
    std::vector<std::uint16_t> loop;
    for (int k = 0; k < cell_count; ++k) {
        const int c0 = cells[k * 4], r0 = cells[k * 4 + 1], c1 = c0 + cells[k * 4 + 2], r1 = r0 + cells[k * 4 + 3];
        // Around its edge, clockwise from the top-left: every point in use.
        loop.clear();
        auto add = [&](int c, int r) {
            if (index[r * cols + c] != kUnused) loop.push_back(static_cast<std::uint16_t>(index[r * cols + c]));
        };
        for (int c = c0; c < c1; ++c) add(c, r0);
        for (int r = r0; r < r1; ++r) add(c1, r);
        for (int c = c1; c > c0; --c) add(c, r1);
        for (int r = r1; r > r0; --r) add(c0, r);
        if (loop.size() == 4) {
            const std::uint16_t tl = loop[0], tr = loop[1], br = loop[2], bl = loop[3];
            const std::uint16_t tri[6] = {tl, tr, bl, tr, br, bl};
            out->indices.insert(out->indices.end(), tri, tri + 6);
            continue;
        }
        // A fan from its centre (the bilinear surface's middle).
        const float centre = 0.25f * (shift[r0 * cols + c0] + shift[r0 * cols + c1] + shift[r1 * cols + c0] + shift[r1 * cols + c1]);
        const std::uint16_t mid = static_cast<std::uint16_t>(out->points.size());
        out->points.push_back({0.5f * static_cast<float>(c0 + c1) * sx, 0.5f * static_cast<float>(r0 + r1) * sy, centre});
        for (std::size_t j = 0; j < loop.size(); ++j) {
            out->indices.push_back(mid);
            out->indices.push_back(loop[j]);
            out->indices.push_back(loop[(j + 1) % loop.size()]);
        }
        if (out->points.size() > 65535) return false;
    }
    return out->points.size() <= 65535;
}

} // namespace nectar::core
