#pragma once
// Unity 4.x SerializedFile (format version 9, no type trees): the
// `mainData`, `sharedassets*.assets` and `resources.assets` of a player
// build. PC converter only.

#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace nectar::converter {

// Unity class IDs used by the converter.
namespace unity_class {
constexpr int kGameObject = 1;
constexpr int kTransform = 4;
constexpr int kMaterial = 21;
constexpr int kTexture2D = 28;
constexpr int kAudioClip = 83;
constexpr int kMonoBehaviour = 114;
constexpr int kMonoScript = 115;
constexpr int kResourceManager = 147;
} // namespace unity_class

struct UnityObject {
    std::int32_t path_id = 0;
    std::uint32_t offset = 0; // from the file's data start
    std::uint32_t size = 0;
    std::int32_t type_id = 0;
    std::int16_t class_id = 0;
};

// Reference to an object: file 0 is the file holding the reference, file
// N >= 1 is that file's external N - 1.
struct PPtr {
    std::int32_t file_id = 0;
    std::int32_t path_id = 0;
    bool null() const { return path_id == 0; }
};

class SerializedFile {
public:
    SerializedFile() = default;
    ~SerializedFile();
    SerializedFile(const SerializedFile&) = delete;
    SerializedFile& operator=(const SerializedFile&) = delete;

    // Reads the header and metadata; object data is read on demand.
    // `as_name`: the file name it stands for, if not its own (the game's
    // resources.assets read from resources.assets.bak).
    bool open(const std::string& path, std::string* error, const std::string& as_name = std::string());

    const std::string& path() const { return path_; }
    const std::string& name() const { return name_; } // file name, e.g. "sharedassets0.assets"
    const std::string& unity_version() const { return unity_version_; }
    std::uint32_t format_version() const { return format_version_; }
    const std::vector<UnityObject>& objects() const { return objects_; }
    const UnityObject* find(std::int32_t path_id) const;
    // External file paths in order (PPtr file_id 1 = externals()[0]).
    const std::vector<std::string>& externals() const { return externals_; }

    bool read(const UnityObject& object, std::vector<std::uint8_t>* out) const;

private:
    std::string path_, name_, unity_version_;
    std::uint32_t format_version_ = 0;
    std::uint64_t data_offset_ = 0;
    std::uint64_t file_size_ = 0;
    std::vector<UnityObject> objects_;
    std::unordered_map<std::int32_t, std::size_t> by_path_id_;
    std::vector<std::string> externals_;
    std::FILE* file_ = nullptr;
};

} // namespace nectar::converter
