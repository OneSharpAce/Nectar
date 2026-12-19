#include "nectar/converter/unity_file.h"

#include "nectar/converter/byte_reader.h"

namespace nectar::converter {
namespace {

constexpr std::uint32_t kHeaderSize = 20;
constexpr std::uint32_t kObjectEntrySize = 20;

std::string base_name(const std::string& path) {
    std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool set_error(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

} // namespace

SerializedFile::~SerializedFile() {
    if (file_) std::fclose(file_);
}

bool SerializedFile::open(const std::string& path, std::string* error, const std::string& as_name) {
    path_ = path;
    name_ = as_name.empty() ? base_name(path) : as_name;
    file_ = std::fopen(path.c_str(), "rb");
    if (!file_) return set_error(error, "can't open " + path);

    std::uint8_t header[kHeaderSize];
    if (std::fread(header, 1, kHeaderSize, file_) != kHeaderSize) {
        return set_error(error, name_ + ": too short for a Unity file");
    }
    ByteReader h(header, kHeaderSize, /*big_endian=*/true);
    std::uint32_t metadata_size = h.u32();
    file_size_ = h.u32();
    format_version_ = h.u32();
    data_offset_ = h.u32();
    std::uint8_t endianness = h.u8();
    if (format_version_ != 9) {
        return set_error(error, name_ + ": format version " + std::to_string(format_version_) +
                                    " (only 9, Unity 4.x, is supported)");
    }
    if (endianness != 0) return set_error(error, name_ + ": big-endian data isn't supported");

    std::vector<std::uint8_t> meta(metadata_size);
    if (std::fread(meta.data(), 1, metadata_size, file_) != metadata_size) {
        return set_error(error, name_ + ": metadata cut short");
    }
    ByteReader r(meta.data(), meta.size());
    unity_version_ = r.cstring();
    r.i32(); // target platform
    std::int32_t type_count = r.i32();
    if (type_count != 0) {
        return set_error(error, name_ + ": has type trees (" + std::to_string(type_count) +
                                    "); only player files without them are supported");
    }
    r.i32(); // always 0 after the (empty) type list in these files

    std::int32_t object_count = r.i32();
    if (!r.can_hold(object_count, kObjectEntrySize)) return set_error(error, name_ + ": bad object count");
    objects_.resize(static_cast<std::size_t>(object_count));
    for (UnityObject& o : objects_) {
        o.path_id = r.i32();
        o.offset = r.u32();
        o.size = r.u32();
        o.type_id = r.i32();
        o.class_id = r.i16();
        r.i16(); // "destroyed"
        if (data_offset_ + o.offset + o.size > file_size_) r.fail();
    }

    std::int32_t external_count = r.i32();
    if (!r.can_hold(external_count, 21)) return set_error(error, name_ + ": bad external count");
    for (std::int32_t i = 0; i < external_count; ++i) {
        r.cstring(); // asset path (empty)
        r.skip(16);  // GUID
        r.i32();     // type
        externals_.push_back(r.cstring());
    }
    if (!r.ok()) return set_error(error, name_ + ": metadata doesn't parse");

    for (std::size_t i = 0; i < objects_.size(); ++i) by_path_id_[objects_[i].path_id] = i;
    return true;
}

const UnityObject* SerializedFile::find(std::int32_t path_id) const {
    auto it = by_path_id_.find(path_id);
    return it == by_path_id_.end() ? nullptr : &objects_[it->second];
}

bool SerializedFile::read(const UnityObject& object, std::vector<std::uint8_t>* out) const {
    if (!file_) return false;
    out->resize(object.size);
    if (std::fseek(file_, static_cast<long>(data_offset_ + object.offset), SEEK_SET) != 0) return false;
    return std::fread(out->data(), 1, object.size, file_) == object.size;
}

} // namespace nectar::converter
