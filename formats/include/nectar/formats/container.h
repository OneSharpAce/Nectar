#pragma once
// The container every Nectar file uses.
// Shared by the converter (writes) and the runtime (reads in place).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nectar::formats {

constexpr std::uint32_t kSectionAlign = 128; // GPU texture alignment
// The content's version (manifest.bin's MANI). The game refuses content of
// another version with a notice (core/src/run.cpp check_content):
// raise it whenever the converter's output changes in a way the game relies on.
// 2: content/strings.txt and tables.txt, the game's interface lines and the
// puzzle's number tables.
constexpr std::uint32_t kConverterVersion = 2;

// Four-character codes, compared as little-endian uint32.
constexpr std::uint32_t fourcc(const char (&s)[5]) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 8 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[3])) << 24;
}

constexpr std::uint32_t kMagic = fourcc("NCTR");
constexpr std::uint32_t kKindSheet = fourcc("SHT ");
constexpr std::uint32_t kKindScene = fourcc("SCN ");
constexpr std::uint32_t kKindManifest = fourcc("MAN ");
constexpr std::uint32_t kSectionStrings = fourcc("STR ");

struct FileHeader { // 32 bytes
    std::uint32_t magic;
    std::uint32_t kind;
    std::uint16_t version;
    std::uint16_t section_count;
    std::uint32_t file_size;
    std::uint32_t converter_version;
    std::uint32_t source_hash;
    std::uint32_t reserved[2];
};
static_assert(sizeof(FileHeader) == 32, "FileHeader layout");

struct SectionEntry { // 16 bytes
    std::uint32_t id;
    std::uint32_t offset;
    std::uint32_t size;
    std::uint32_t reserved;
};
static_assert(sizeof(SectionEntry) == 16, "SectionEntry layout");

// 32-bit FNV-1a of the exact bytes (names are case-sensitive).
constexpr std::uint32_t name_hash(const char* s, std::size_t n) {
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < n; ++i) {
        h ^= static_cast<unsigned char>(s[i]);
        h *= 16777619u;
    }
    return h;
}
inline std::uint32_t name_hash(const char* s) { return name_hash(s, std::strlen(s)); }

// A file loaded into memory, viewed in place.
struct FileView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    const FileHeader* header() const {
        return size >= sizeof(FileHeader) ? reinterpret_cast<const FileHeader*>(data) : nullptr;
    }
    // Checks magic, kind, version and that every section lies in the file.
    bool valid(std::uint32_t kind, std::uint16_t version) const {
        const FileHeader* h = header();
        if (!h || h->magic != kMagic || h->kind != kind || h->version != version) return false;
        if (h->file_size != size) return false;
        std::size_t table_end = sizeof(FileHeader) + std::size_t(h->section_count) * sizeof(SectionEntry);
        if (table_end > size) return false;
        for (std::uint16_t i = 0; i < h->section_count; ++i) {
            const SectionEntry& s = entries()[i];
            if (s.offset % kSectionAlign || s.offset > size || s.size > size - s.offset) return false;
        }
        return true;
    }
    const SectionEntry* entries() const {
        return reinterpret_cast<const SectionEntry*>(data + sizeof(FileHeader));
    }
    // Section bytes, or nullptr if absent. `count` gets size / item_size.
    const void* section(std::uint32_t id, std::size_t item_size = 1, std::size_t* count = nullptr) const {
        const FileHeader* h = header();
        for (std::uint16_t i = 0; h && i < h->section_count; ++i) {
            const SectionEntry& s = entries()[i];
            if (s.id != id) continue;
            if (count) *count = s.size / item_size;
            return data + s.offset;
        }
        if (count) *count = 0;
        return nullptr;
    }
    const char* string(std::uint32_t offset) const {
        std::size_t n = 0;
        const char* strings = static_cast<const char*>(section(kSectionStrings, 1, &n));
        return strings && offset < n ? strings + offset : "";
    }
};

} // namespace nectar::formats
