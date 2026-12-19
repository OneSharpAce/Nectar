#pragma once
// The game's packed Unity files opened together, with references resolved
// across files, and readers for the built-in classes the converter uses.
// Layouts are Unity 4.2 player layouts; every reader is checked by
// `nectar-convert unity-check` to consume each object exactly.

#include "nectar/converter/byte_reader.h"
#include "nectar/converter/unity_file.h"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nectar::converter {

// An object in a specific file of the set.
struct UnityRef {
    int file = -1;
    const UnityObject* object = nullptr;
    bool valid() const { return object != nullptr; }
};

class AssetSet {
public:
    // Opens `mainData` in the game's `<Name>_Data` folder and every file it
    // and the others reference (Unity's built-in resources are skipped).
    // `substitutes`: file name (lower case) -> another file in that folder
    // read in its place (resources.assets -> resources.assets.bak: the
    // game's own when a texture mod is installed over it).
    bool open(const std::string& data_dir, std::string* error,
              const std::map<std::string, std::string>* substitutes = nullptr);

    int file_count() const { return static_cast<int>(files_.size()); }
    const SerializedFile& file(int index) const { return *files_[static_cast<std::size_t>(index)]; }
    int find_file(const std::string& name) const; // case-insensitive file name, -1 if absent

    UnityRef ref(int file, std::int32_t path_id) const;
    // Resolves a reference stored in `from_file`. Invalid for null or
    // unresolvable references (e.g. Unity's built-in resources).
    UnityRef resolve(int from_file, const PPtr& p) const;
    bool read(const UnityRef& r, std::vector<std::uint8_t>* out) const;

private:
    std::string dir_;
    std::vector<std::unique_ptr<SerializedFile>> files_;
    // Per file: index in files_ of each external, or -1.
    std::vector<std::vector<int>> external_files_;
};

// ---- Built-in classes ------------------------------------------------------

PPtr read_pptr(ByteReader& r);

struct GameObject {
    std::vector<std::pair<std::int32_t, PPtr>> components; // (class ID, component)
    std::uint32_t layer = 0;
    std::string name;
    std::uint16_t tag = 0;
    bool active = false;
};
bool read_game_object(ByteReader& r, GameObject* out);

struct Transform {
    PPtr game_object;
    float rotation[4] = {0, 0, 0, 1}; // x, y, z, w
    float position[3] = {};
    float scale[3] = {1, 1, 1};
    std::vector<PPtr> children;
    PPtr father;
};
bool read_transform(ByteReader& r, Transform* out);

// Unity TextureFormat values the converter decodes.
namespace texture_format {
constexpr int kAlpha8 = 1;
constexpr int kRGB24 = 3;
constexpr int kRGBA32 = 4;
constexpr int kARGB32 = 5;
constexpr int kDXT5 = 12;
} // namespace texture_format

struct Texture2D {
    std::string name;
    std::int32_t width = 0, height = 0;
    std::int32_t format = 0;
    bool mipmap = false;
    std::int32_t image_count = 0;
    std::int32_t filter_mode = 0, wrap_mode = 0;
    // Pixel data as stored: bottom row first.
    std::size_t data_offset = 0; // within the object's bytes
    std::uint32_t data_size = 0;
};
bool read_texture2d(ByteReader& r, Texture2D* out);
// Decodes the first image (mip 0) to RGBA8, top row first.
bool decode_texture_rgba8(const Texture2D& texture, const std::uint8_t* object_bytes,
                          std::vector<std::uint8_t>* rgba, std::string* error);

struct MonoScript {
    std::string name;
    std::int32_t execution_order = 0;
    std::uint32_t properties_hash = 0;
    std::string class_name, namespace_name, assembly_name;
    bool editor_script = false;
    // "Namespace.Class" or "Class": the schema's type name.
    std::string full_name() const {
        return namespace_name.empty() ? class_name : namespace_name + "." + class_name;
    }
};
bool read_mono_script(ByteReader& r, MonoScript* out);

// Material (class 21), Unity 4.2: name, shader, keywords, then texture
// slots, floats and colors by property name.
struct Material {
    std::string name;
    PPtr shader;
    struct TexEnv {
        std::string name; // "_MainTex"
        PPtr texture;
        float scale[2] = {1, 1}, offset[2] = {0, 0};
    };
    std::vector<TexEnv> textures;
    std::vector<std::pair<std::string, float>> floats;
    std::vector<std::pair<std::string, std::array<float, 4>>> colors;
    // The texture in the "_MainTex" slot (null if none).
    PPtr main_texture() const;
};
bool read_material(ByteReader& r, Material* out);

// Fields every MonoBehaviour (and ScriptableObject) starts with.
struct MonoBehaviourHeader {
    PPtr game_object;
    bool enabled = false;
    PPtr script;
    std::string name;
};
bool read_mono_behaviour_header(ByteReader& r, MonoBehaviourHeader* out);

// The Resources/ folder index (in mainData): lower-case path -> object.
struct ResourceEntry {
    std::string path;
    PPtr object;
};
bool read_resource_manager(ByteReader& r, std::vector<ResourceEntry>* out);

} // namespace nectar::converter
