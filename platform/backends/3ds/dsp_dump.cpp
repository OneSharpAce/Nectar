// The DSP firmware, dumped from the console's own Home Menu when the SD card
// doesn't have it: ndsp needs sdmc:/3ds/dspfirm.cdc,
// which players otherwise make with DSP1. The same steps as DSP1 by zoogie
// (MIT; https://github.com/zoogie/DSP1, credited in the game and art/CREDITS.md):
// the Home Menu's .code (each region's title tried), its LZSS undone (the
// ctrtool decompressor DSP1 uses), the firmware found by its "DSP1" magic,
// its sections checked against the SHA-256 hashes it carries, written whole.
// Unlike DSP1, nothing is written when a hash doesn't match.

#include "dsp_dump.h"

#include "nectar/platform/platform.h"

#include <3ds.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <vector>

namespace nectar::platform {
namespace {

constexpr const char* kFirmPath = "sdmc:/3ds/dspfirm.cdc";

std::uint32_t le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

// ctrtool's (and DSP1's) LZSS for a title's .code: read backwards from its footer.
bool lzss_decompress(const std::uint8_t* in, std::uint32_t in_size, std::vector<std::uint8_t>* out) {
    if (in_size < 8) return false;
    const std::uint8_t* footer = in + in_size - 8;
    const std::uint32_t top_bottom = le32(footer), original_bottom = le32(footer + 4);
    const std::uint32_t size = original_bottom + in_size;
    out->assign(size, 0);
    std::memcpy(out->data(), in, in_size);
    std::uint8_t* dec = out->data();
    std::uint32_t outp = size;
    std::uint32_t index = in_size - ((top_bottom >> 24) & 0xFF);
    const std::uint32_t stop = in_size - (top_bottom & 0xFFFFFF);
    while (index > stop) {
        std::uint8_t control = in[--index];
        for (int i = 0; i < 8; ++i) {
            if (index <= stop || index == 0 || outp == 0) break;
            if (control & 0x80) {
                if (index < 2) return false;
                index -= 2;
                std::uint32_t offset = static_cast<std::uint32_t>(in[index]) | static_cast<std::uint32_t>(in[index + 1]) << 8;
                const std::uint32_t length = ((offset >> 12) & 15) + 3;
                offset = (offset & 0x0FFF) + 2;
                if (outp < length) return false;
                for (std::uint32_t j = 0; j < length; ++j) {
                    if (outp + offset >= size) return false;
                    const std::uint8_t b = dec[outp + offset];
                    dec[--outp] = b;
                }
            } else {
                if (outp < 1) return false;
                dec[--outp] = in[--index];
            }
            control = static_cast<std::uint8_t>(control << 1);
        }
    }
    return true;
}

// SHA-256 (FIPS 180-4), for the firmware's own section hashes.
struct Sha256 {
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::uint8_t block[64] = {};
    std::uint64_t length = 0;
    std::uint32_t used = 0;

    static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void compress() {
        static const std::uint32_t k[64] = {
                0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
                0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
                0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
                0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
                0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
                0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
                0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = static_cast<std::uint32_t>(block[i * 4]) << 24 | static_cast<std::uint32_t>(block[i * 4 + 1]) << 16 |
                   static_cast<std::uint32_t>(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
    }
    void update(const std::uint8_t* data, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            block[used++] = data[i];
            if (used == 64) compress(), used = 0;
        }
        length += n;
    }
    void final(std::uint8_t out[32]) {
        const std::uint64_t bits = length * 8;
        const std::uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (used != 56) update(&zero, 1);
        for (int i = 7; i >= 0; --i) {
            const std::uint8_t b = static_cast<std::uint8_t>(bits >> (i * 8));
            update(&b, 1);
        }
        for (int i = 0; i < 8; ++i) {
            out[i * 4] = static_cast<std::uint8_t>(h[i] >> 24), out[i * 4 + 1] = static_cast<std::uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<std::uint8_t>(h[i] >> 8), out[i * 4 + 3] = static_cast<std::uint8_t>(h[i]);
        }
    }
};

// The firmware's section table (DSP1's checkHashes): up to 10 entries from
// 0x120, each its offset, size and SHA-256.
bool hashes_match(const std::uint8_t* base, std::uint32_t size) {
    int checked = 0;
    for (int i = 0; i < 10; ++i) {
        const std::uint8_t* entry = base + 0x120 + i * 0x30;
        const std::uint32_t offset = le32(entry), length = le32(entry + 8);
        if (length == 0) break;
        if (offset > size || length > size - offset) return false;
        Sha256 sha;
        sha.update(base + offset, length);
        std::uint8_t digest[32];
        sha.final(digest);
        if (std::memcmp(digest, entry + 0x10, 32) != 0) return false;
        ++checked;
    }
    return checked > 0;
}

// The Home Menu's .code (DSP1's openCode: the title's ExeFS through archive 0x2345678a).
bool read_code(std::uint64_t title, std::vector<std::uint8_t>* out) {
    std::uint32_t archive_path[] = {static_cast<std::uint32_t>(title), static_cast<std::uint32_t>(title >> 32), MEDIATYPE_NAND, 0};
    static const std::uint32_t file_path[] = {0x00000000, 0x00000000, 0x00000002, 0x646F632E, 0x00000065}; // ExeFS ".code"
    Handle file = 0;
    Result r = FSUSER_OpenFileDirectly(&file, static_cast<FS_ArchiveID>(0x2345678a), {PATH_BINARY, sizeof archive_path, archive_path},
                                       {PATH_BINARY, sizeof file_path, file_path}, FS_OPEN_READ, 0);
    if (R_FAILED(r)) return false;
    u64 size = 0;
    bool ok = R_SUCCEEDED(FSFILE_GetSize(file, &size)) && size > 8 && size < 32u * 1024 * 1024;
    if (ok) {
        out->resize(static_cast<std::size_t>(size));
        u32 got = 0;
        ok = R_SUCCEEDED(FSFILE_Read(file, &got, 0, out->data(), static_cast<u32>(size))) && got == size;
    }
    FSFILE_Close(file);
    return ok;
}

} // namespace

void dump_dsp_firmware_if_missing() {
    // There already: the real firmware ("DSP1" after its signature) is kept;
    // anything else (Nectar Setup's placeholder for Azahar's HLE audio, copied
    // to a real card) is replaced by a dump, and kept when none can be made
    // (in Azahar: no Home Menu, and its HLE needs only the file).
    bool placeholder = false;
    if (std::FILE* f = std::fopen(kFirmPath, "rb")) {
        std::uint8_t head[0x104] = {};
        const bool real = std::fread(head, 1, sizeof head, f) == sizeof head && std::memcmp(head + 0x100, "DSP1", 4) == 0;
        std::fclose(f);
        if (real) return;
        placeholder = true;
    }
    const std::uint64_t t0 = now_us();
    // The Home Menu of each region (DSP1's list).
    static const std::uint64_t kHomeMenus[] = {0x0004003000008F02ull, 0x0004003000008202ull, 0x0004003000009802ull,
                                               0x000400300000A102ull, 0x000400300000A902ull, 0x000400300000B102ull};
    std::vector<std::uint8_t> code, plain;
    for (std::uint64_t title : kHomeMenus) {
        code.clear();
        if (!read_code(title, &code)) continue;
        if (!lzss_decompress(code.data(), static_cast<std::uint32_t>(code.size()), &plain)) continue;
        std::vector<std::uint8_t>().swap(code);
        const std::uint8_t magic[4] = {'D', 'S', 'P', '1'};
        const std::uint8_t* end = plain.data() + plain.size();
        for (const std::uint8_t* p = plain.data() + 0x100; p + 8 <= end; ++p) {
            if (std::memcmp(p, magic, 4) != 0) continue;
            const std::uint32_t size = le32(p + 4);
            const std::uint8_t* firm = p - 0x100;
            if (size < 0x300 || firm + size > end || !hashes_match(firm, size)) continue;
            mkdir("sdmc:/3ds", 0777);
            // Written beside it first, so a failed write leaves the file that was there.
            static const char kTemp[] = "sdmc:/3ds/dspfirm.cdc.tmp";
            std::FILE* f = std::fopen(kTemp, "wb");
            bool ok = f && std::fwrite(firm, 1, size, f) == size;
            if (f) ok = std::fclose(f) == 0 && ok;
            if (ok) {
                std::remove(kFirmPath);
                ok = std::rename(kTemp, kFirmPath) == 0;
            }
            if (!ok) std::remove(kTemp);
            log("dsp: %s the DSP firmware from the Home Menu (%04llx, %u bytes, its hashes checked) in %.0f ms",
                ok ? (placeholder ? "replaced the placeholder with" : "dumped") : "couldn't write", static_cast<unsigned long long>((title >> 8) & 0xFFFF), static_cast<unsigned>(size),
                (now_us() - t0) / 1000.0);
            return;
        }
    }
    if (placeholder) log("dsp: dspfirm.cdc is a placeholder, and no firmware in the Home Menu (%.0f ms): kept (sound in Azahar's HLE only)", (now_us() - t0) / 1000.0);
    else log("dsp: no dspfirm.cdc and none found in the Home Menu (%.0f ms): no sound", (now_us() - t0) / 1000.0);
}

} // namespace nectar::platform
