#include "nectar/converter/container_writer.h"

#include <cstdio>

namespace nectar::converter {
namespace {

std::uint32_t align(std::uint32_t v) {
    return (v + formats::kSectionAlign - 1) / formats::kSectionAlign * formats::kSectionAlign;
}

} // namespace

std::uint32_t ContainerWriter::add_string(const std::string& s) {
    auto it = string_index_.find(s);
    if (it != string_index_.end()) return it->second;
    std::uint32_t offset = static_cast<std::uint32_t>(strings_.size());
    strings_.insert(strings_.end(), s.begin(), s.end());
    strings_.push_back(0);
    string_index_.emplace(s, offset);
    return offset;
}

int ContainerWriter::add_section(std::uint32_t id, std::vector<std::uint8_t> bytes) {
    sections_.push_back({id, std::move(bytes), 0});
    laid_out_ = false;
    return static_cast<int>(sections_.size() - 1);
}

void ContainerWriter::layout() {
    // Strings become the last section.
    bool have_strings = false;
    for (const Section& s : sections_) have_strings = have_strings || s.id == formats::kSectionStrings;
    if (!have_strings) sections_.push_back({formats::kSectionStrings, strings_, 0});
    std::uint32_t offset = align(static_cast<std::uint32_t>(sizeof(formats::FileHeader) +
                                                            sections_.size() * sizeof(formats::SectionEntry)));
    for (Section& s : sections_) {
        if (s.id == formats::kSectionStrings) s.bytes = strings_;
        s.offset = offset;
        offset = align(offset + static_cast<std::uint32_t>(s.bytes.size()));
    }
    file_size_ = offset;
    laid_out_ = true;
}

std::vector<std::uint8_t> ContainerWriter::build(std::uint32_t kind, std::uint16_t version, std::uint32_t source_hash) {
    if (!laid_out_) layout();
    std::vector<std::uint8_t> out(file_size_, 0);
    formats::FileHeader h{};
    h.magic = formats::kMagic;
    h.kind = kind;
    h.version = version;
    h.section_count = static_cast<std::uint16_t>(sections_.size());
    h.file_size = file_size_;
    h.converter_version = formats::kConverterVersion;
    h.source_hash = source_hash;
    std::memcpy(out.data(), &h, sizeof h);
    for (std::size_t i = 0; i < sections_.size(); ++i) {
        const Section& s = sections_[i];
        formats::SectionEntry e{s.id, s.offset, static_cast<std::uint32_t>(s.bytes.size()), 0};
        std::memcpy(out.data() + sizeof h + i * sizeof e, &e, sizeof e);
        if (!s.bytes.empty()) std::memcpy(out.data() + s.offset, s.bytes.data(), s.bytes.size());
    }
    return out;
}

bool ContainerWriter::write(const std::string& path, std::uint32_t kind, std::uint16_t version,
                            std::uint32_t source_hash) {
    std::vector<std::uint8_t> bytes = build(kind, version, source_hash);
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return std::fclose(f) == 0 && ok;
}

} // namespace nectar::converter
