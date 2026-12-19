#pragma once
// Bounds-checked reads from a byte buffer. A read past the end sets !ok()
// and returns zero/empty; callers check ok() once at the end. No exceptions.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace nectar::converter {

class ByteReader {
public:
    ByteReader() = default;
    ByteReader(const std::uint8_t* data, std::size_t size, bool big_endian = false)
        : data_(data), size_(size), big_(big_endian) {}

    bool ok() const { return ok_; }
    std::size_t pos() const { return pos_; }
    std::size_t size() const { return size_; }
    std::size_t remaining() const { return ok_ ? size_ - pos_ : 0; }
    bool at_end() const { return ok_ && pos_ == size_; }
    void set_big_endian(bool big) { big_ = big; }
    void fail() { ok_ = false; }

    void seek(std::size_t pos) {
        if (pos > size_) fail();
        else pos_ = pos;
    }
    void skip(std::size_t n) {
        if (n > remaining()) fail();
        else pos_ += n;
    }
    // Unity pads to 4 bytes relative to the object's start (objects start
    // 8-aligned, so buffer positions work). An object's last field gets no
    // padding (a GameObject ends on its 1-byte m_IsActive), so padding stops
    // at the end of the data instead of failing.
    void align4() {
        if (!ok_) return;
        std::size_t p = (pos_ + 3) & ~static_cast<std::size_t>(3);
        pos_ = p > size_ ? size_ : p;
    }
    // False (and !ok()) if `count` items of at least `min_item_size` bytes
    // can't fit: guards allocations against corrupt counts.
    bool can_hold(std::int64_t count, std::size_t min_item_size) {
        if (count < 0 || static_cast<std::uint64_t>(count) * min_item_size > remaining()) {
            fail();
            return false;
        }
        return true;
    }

    const std::uint8_t* take(std::size_t n) {
        if (!ok_ || n > size_ - pos_) {
            fail();
            return nullptr;
        }
        const std::uint8_t* p = data_ + pos_;
        pos_ += n;
        return p;
    }

    std::uint8_t u8() {
        const std::uint8_t* p = take(1);
        return p ? p[0] : 0;
    }
    std::int8_t i8() { return static_cast<std::int8_t>(u8()); }
    bool boolean() { return u8() != 0; }
    std::uint16_t u16() { return static_cast<std::uint16_t>(uint_n(2)); }
    std::int16_t i16() { return static_cast<std::int16_t>(u16()); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(uint_n(4)); }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::uint64_t u64() { return uint_n(8); }
    std::int64_t i64() { return static_cast<std::int64_t>(u64()); }
    float f32() {
        std::uint32_t b = u32();
        float f;
        std::memcpy(&f, &b, sizeof f);
        return f;
    }
    double f64() {
        std::uint64_t b = u64();
        double d;
        std::memcpy(&d, &b, sizeof d);
        return d;
    }

    // Zero-terminated.
    std::string cstring() {
        std::size_t start = pos_;
        while (ok_ && pos_ < size_ && data_[pos_] != 0) ++pos_;
        if (!ok_ || pos_ >= size_) {
            fail();
            return {};
        }
        std::string s(reinterpret_cast<const char*>(data_ + start), pos_ - start);
        ++pos_;
        return s;
    }
    // Unity string: int32 byte length, UTF-8 bytes, padding to 4.
    std::string aligned_string() {
        std::int32_t n = i32();
        if (!can_hold(n, 1)) return {};
        const std::uint8_t* p = take(static_cast<std::size_t>(n));
        align4();
        return p ? std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n))
                 : std::string();
    }

private:
    std::uint64_t uint_n(int n) {
        const std::uint8_t* p = take(static_cast<std::size_t>(n));
        if (!p) return 0;
        std::uint64_t v = 0;
        if (big_) {
            for (int i = 0; i < n; ++i) v = (v << 8) | p[i];
        } else {
            for (int i = n - 1; i >= 0; --i) v = (v << 8) | p[i];
        }
        return v;
    }

    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t pos_ = 0;
    bool big_ = false;
    bool ok_ = true;
};

} // namespace nectar::converter
