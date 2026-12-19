#include "nectar/core/photo_depth.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace nectar::core {
namespace {

struct Reader {
    const char* p;
    const char* end;
    void skip_space_and_comments() {
        for (;;) {
            while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
            if (p < end && *p == '#') {
                while (p < end && *p != '\n') ++p;
                continue;
            }
            return;
        }
    }
    bool word(const char* w) {
        skip_space_and_comments();
        const std::size_t n = std::strlen(w);
        if (static_cast<std::size_t>(end - p) < n || std::strncmp(p, w, n) != 0) return false;
        p += n;
        return true;
    }
    bool number(double* out) {
        skip_space_and_comments();
        char buf[32];
        std::size_t n = 0;
        while (p < end && n + 1 < sizeof buf && (*p == '-' || *p == '+' || *p == '.' || (*p >= '0' && *p <= '9'))) buf[n++] = *p++;
        buf[n] = 0;
        if (n == 0) return false;
        char* e = nullptr;
        *out = std::strtod(buf, &e);
        return e && *e == 0;
    }
    bool integer(long lo, long hi, long* out) {
        double d = 0;
        if (!number(&d) || d != static_cast<double>(static_cast<long>(d))) return false;
        *out = static_cast<long>(d);
        return *out >= lo && *out <= hi;
    }
};

} // namespace

bool parse_photo_depth(const char* text, std::size_t size, PhotoDepth* out) {
    *out = PhotoDepth{};
    Reader r{text, text + size};
    long cols = 0, rows = 0;
    double steps = 0, base = 0;
    if (!r.word("points") || !r.integer(2, 512, &cols) || !r.integer(2, 512, &rows) || !r.number(&steps) || !r.number(&base) ||
        steps <= 0 || cols * rows > 65535) {
        return false;
    }
    PhotoDepth d;
    d.cols = static_cast<int>(cols);
    d.rows = static_cast<int>(rows);
    d.shift.resize(static_cast<std::size_t>(cols) * rows);
    for (long row = 0; row < rows; ++row) {
        r.skip_space_and_comments();
        for (long c = 0; c < cols; ++c) {
            if (r.p >= r.end || *r.p < '0' || *r.p > '~') return false;
            d.shift[static_cast<std::size_t>(row) * cols + c] = static_cast<float>(base + (*r.p - '0') / steps);
            ++r.p;
        }
        if (r.p < r.end && *r.p != '\r' && *r.p != '\n') return false; // (a row too long)
    }
    long n = 0;
    if (!r.word("cells") || !r.integer(1, 65535, &n)) return false;
    d.cells.resize(static_cast<std::size_t>(n) * 4);
    for (long k = 0; k < n; ++k) {
        long c = 0, row = 0, w = 0, h = 0;
        if (!r.integer(0, cols - 2, &c) || !r.integer(0, rows - 2, &row) || !r.integer(1, cols - 1 - c, &w) ||
            !r.integer(1, rows - 1 - row, &h)) {
            return false;
        }
        std::uint16_t* q = &d.cells[static_cast<std::size_t>(k) * 4];
        q[0] = static_cast<std::uint16_t>(c), q[1] = static_cast<std::uint16_t>(row);
        q[2] = static_cast<std::uint16_t>(w), q[3] = static_cast<std::uint16_t>(h);
    }
    *out = std::move(d);
    return true;
}

void photo_depth_name(const char* sprite, char* out, std::size_t out_size) {
    if (out_size == 0) return;
    std::snprintf(out, out_size, "%s", sprite ? sprite : "");
    const std::size_t n = std::strlen(out);
    if (n > 4 && std::strcmp(out + n - 4, "_cen") == 0) out[n - 4] = 0;
}

} // namespace nectar::core
