#include "nectar/converter/texture_encode.h"

#include "rg_etc1.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace nectar::converter {
namespace {

using formats::PageFormat;

// Position of pixel (x, y) inside an 8x8 tile: x and y bits interleaved.
int morton8(int x, int y) {
    return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
}

// tex3ds keeps the image's top row first (checked byte for byte); the GPU's t
// axis runs upward, so the renderer samples with t = 1 - v.
const std::uint8_t* pixel(const Image& page, int x, int gy) {
    return page.at(x, gy);
}

void encode_rgba8(const Image& page, std::vector<std::uint8_t>* out) {
    const int tiles_w = page.width / 8;
    for (int gy = 0; gy < page.height; ++gy) {
        for (int x = 0; x < page.width; ++x) {
            const std::size_t tile = static_cast<std::size_t>(gy / 8) * tiles_w + x / 8;
            const std::size_t index = tile * 64 + static_cast<std::size_t>(morton8(x % 8, gy % 8));
            const std::uint8_t* p = pixel(page, x, gy);
            std::uint8_t* d = out->data() + index * 4;
            d[0] = p[3]; // A, B, G, R
            d[1] = p[2];
            d[2] = p[1];
            d[3] = p[0];
        }
    }
}

// One 4x4 block at GPU coordinates (bx, by) (pixels), 8 bytes stored as a
// little-endian word (the standard block is big-endian).
void etc1_block(const Image& page, int bx, int by, std::uint8_t* dst) {
    unsigned int px[16];
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const std::uint8_t* p = pixel(page, bx + x, by + y);
            px[y * 4 + x] = static_cast<unsigned int>(p[0]) | static_cast<unsigned int>(p[1]) << 8 |
                            static_cast<unsigned int>(p[2]) << 16 | 0xFF000000u;
        }
    }
    // The same 16 pixels always pack to the same block (empty padding and
    // flat areas repeat a lot): each thread remembers what it packed. The
    // bytes are exactly what packing again would give.
    struct Key {
        std::array<unsigned int, 16> px;
        bool operator==(const Key& o) const { return px == o.px; }
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const {
            std::uint64_t h = 1469598103934665603ull;
            for (unsigned int v : k.px) h = (h ^ v) * 1099511628211ull;
            return static_cast<std::size_t>(h);
        }
    };
    thread_local std::unordered_map<Key, std::array<std::uint8_t, 8>, KeyHash> memo;
    Key key;
    std::memcpy(key.px.data(), px, sizeof px);
    auto found = memo.find(key);
    if (found != memo.end()) {
        std::memcpy(dst, found->second.data(), 8);
        return;
    }
    rg_etc1::etc1_pack_params params;
    params.m_quality = rg_etc1::cHighQuality;
    params.m_dithering = false;
    std::uint8_t block[8];
    rg_etc1::pack_etc1_block(block, px, params);
    std::array<std::uint8_t, 8> out;
    for (int i = 0; i < 8; ++i) out[static_cast<std::size_t>(i)] = dst[i] = block[7 - i];
    if (memo.size() > (1u << 17)) memo.clear(); // a bound on memory (about 16 MB per thread)
    memo.emplace(key, out);
}

// 4 bits of alpha per pixel, column by column, low nibble first.
void alpha4_block(const Image& page, int bx, int by, Alpha4 mode, std::uint8_t* dst) {
    std::uint64_t bits = 0;
    for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
            const unsigned a = pixel(page, bx + x, by + y)[3];
            const std::uint64_t a4 = mode == Alpha4::Round ? (a * 15 + 127) / 255 : a >> 4;
            bits |= a4 << (4 * (x * 4 + y));
        }
    }
    for (int i = 0; i < 8; ++i) dst[i] = static_cast<std::uint8_t>(bits >> (8 * i));
}

void encode_etc(const Image& page, bool alpha, Alpha4 mode, std::vector<std::uint8_t>* out) {
    // rg_etc1's tables are built once, before any thread packs blocks
    // (pack_etc1_block is safe to call in parallel after that).
    static std::once_flag init_once;
    std::call_once(init_once, [] { rg_etc1::pack_etc1_block_init(); });

    const int block_bytes = alpha ? 16 : 8;
    const int tiles_w = page.width / 8, tiles_h = page.height / 8;
    // Every tile has a fixed place in the output, so tile rows are shared out
    // across threads and the result is the same bytes as one thread.
    auto encode_row = [&](int row) {
        const int ty = row * 8;
        std::uint8_t* d = out->data() + static_cast<std::size_t>(row) * tiles_w * 4 * block_bytes;
        for (int tx = 0; tx < page.width; tx += 8) {
            // 2x2 blocks per tile, in Z order.
            static const int kOrder[4][2] = {{0, 0}, {4, 0}, {0, 4}, {4, 4}};
            for (const auto& o : kOrder) {
                if (alpha) alpha4_block(page, tx + o[0], ty + o[1], mode, d);
                etc1_block(page, tx + o[0], ty + o[1], d + (alpha ? 8 : 0));
                d += block_bytes;
            }
        }
    };
    std::atomic<int> next{0};
    auto worker = [&] {
        for (int row = next++; row < tiles_h; row = next++) encode_row(row);
    };
    const unsigned hw = std::thread::hardware_concurrency();
    const int count = std::max(1, std::min(static_cast<int>(hw ? hw : 1), tiles_h));
    std::vector<std::thread> threads;
    for (int t = 1; t < count; ++t) threads.emplace_back(worker);
    worker();
    for (std::thread& t : threads) t.join();
}

} // namespace

std::size_t encoded_size(PageFormat format, int w, int h) {
    const std::size_t pixels = static_cast<std::size_t>(w) * h;
    switch (format) {
        case PageFormat::RGBA8: return pixels * 4;
        case PageFormat::ETC1: return pixels / 2;
        case PageFormat::ETC1A4: return pixels;
    }
    return 0;
}

void encode_page(const Image& page, PageFormat format, std::vector<std::uint8_t>* out, Alpha4 alpha4) {
    out->assign(encoded_size(format, page.width, page.height), 0);
    switch (format) {
        case PageFormat::RGBA8: encode_rgba8(page, out); break;
        case PageFormat::ETC1: encode_etc(page, false, alpha4, out); break;
        case PageFormat::ETC1A4: encode_etc(page, true, alpha4, out); break;
    }
}

} // namespace nectar::converter
