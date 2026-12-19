#pragma once
// Writes the Nectar container: header, section
// table, sections on 128-byte boundaries, string table.

#include "nectar/formats/container.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace nectar::converter {

class ContainerWriter {
public:
    // Byte offset of the string in "STR " (deduplicated; "" is offset 0).
    std::uint32_t add_string(const std::string& s);

    // Returns the section's index.
    int add_section(std::uint32_t id, std::vector<std::uint8_t> bytes);
    template <typename T>
    int add_array(std::uint32_t id, const std::vector<T>& items) {
        std::vector<std::uint8_t> bytes(items.size() * sizeof(T));
        if (!items.empty()) std::memcpy(bytes.data(), items.data(), bytes.size());
        return add_section(id, std::move(bytes));
    }
    std::vector<std::uint8_t>& section(int index) { return sections_[static_cast<std::size_t>(index)].bytes; }

    // Fixes every section's offset (strings go last). After this,
    // section_offset() is valid and sections may still be patched in place
    // as long as their sizes don't change.
    void layout();
    std::uint32_t section_offset(int index) const { return sections_[static_cast<std::size_t>(index)].offset; }

    std::vector<std::uint8_t> build(std::uint32_t kind, std::uint16_t version, std::uint32_t source_hash);
    bool write(const std::string& path, std::uint32_t kind, std::uint16_t version, std::uint32_t source_hash);

private:
    struct Section {
        std::uint32_t id;
        std::vector<std::uint8_t> bytes;
        std::uint32_t offset = 0;
    };
    std::vector<Section> sections_;
    std::vector<std::uint8_t> strings_{0};
    std::map<std::string, std::uint32_t> string_index_{{"", 0}};
    bool laid_out_ = false;
    std::uint32_t file_size_ = 0;
};

} // namespace nectar::converter
