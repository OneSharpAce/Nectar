#include "nectar/converter/unity_assets.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace nectar::converter {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string base_name(const std::string& path) {
    std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// Unity's built-in resource files live in the engine, not the Data folder.
bool is_builtin(const std::string& external) {
    std::string n = lower(base_name(external));
    return n == "unity default resources" || n == "unity_builtin_extra";
}

} // namespace

// ---- AssetSet --------------------------------------------------------------

bool AssetSet::open(const std::string& data_dir, std::string* error, const std::map<std::string, std::string>* substitutes) {
    dir_ = data_dir;
    if (!dir_.empty() && dir_.back() != '/' && dir_.back() != '\\') dir_ += '/';

    std::vector<std::string> pending{"mainData"};
    while (!pending.empty()) {
        std::string name = pending.back();
        pending.pop_back();
        if (find_file(name) >= 0) continue;
        auto f = std::make_unique<SerializedFile>();
        std::string stand_in;
        if (substitutes) {
            const auto it = substitutes->find(lower(name));
            if (it != substitutes->end()) stand_in = it->second;
        }
        // A stand-in is a name in the data folder, or a path of its own
        // (the release's mods folder).
        const std::string path = stand_in.empty()                                   ? dir_ + name
                                 : std::filesystem::path(stand_in).is_absolute() ? stand_in
                                                                                 : dir_ + stand_in;
        if (!f->open(path, error, stand_in.empty() ? std::string() : name)) return false;
        for (const std::string& e : f->externals()) {
            if (!is_builtin(e)) pending.push_back(base_name(e));
        }
        files_.push_back(std::move(f));
    }

    external_files_.resize(files_.size());
    for (std::size_t i = 0; i < files_.size(); ++i) {
        for (const std::string& e : files_[i]->externals()) {
            external_files_[i].push_back(is_builtin(e) ? -1 : find_file(base_name(e)));
        }
    }
    return true;
}

int AssetSet::find_file(const std::string& name) const {
    std::string want = lower(name);
    for (std::size_t i = 0; i < files_.size(); ++i) {
        if (lower(files_[i]->name()) == want) return static_cast<int>(i);
    }
    return -1;
}

UnityRef AssetSet::ref(int file, std::int32_t path_id) const {
    if (file < 0 || file >= file_count()) return {};
    return {file, files_[static_cast<std::size_t>(file)]->find(path_id)};
}

UnityRef AssetSet::resolve(int from_file, const PPtr& p) const {
    if (p.null() || from_file < 0 || from_file >= file_count()) return {};
    if (p.file_id == 0) return ref(from_file, p.path_id);
    const std::vector<int>& ext = external_files_[static_cast<std::size_t>(from_file)];
    std::size_t index = static_cast<std::size_t>(p.file_id - 1);
    if (p.file_id < 1 || index >= ext.size() || ext[index] < 0) return {};
    return ref(ext[index], p.path_id);
}

bool AssetSet::read(const UnityRef& r, std::vector<std::uint8_t>* out) const {
    return r.valid() && files_[static_cast<std::size_t>(r.file)]->read(*r.object, out);
}

// ---- Built-in classes --------------------------------------------------------

PPtr read_pptr(ByteReader& r) {
    PPtr p;
    p.file_id = r.i32();
    p.path_id = r.i32();
    return p;
}

bool read_game_object(ByteReader& r, GameObject* out) {
    std::int32_t n = r.i32();
    if (!r.can_hold(n, 12)) return false;
    out->components.resize(static_cast<std::size_t>(n));
    for (auto& c : out->components) {
        c.first = r.i32();
        c.second = read_pptr(r);
    }
    out->layer = r.u32();
    out->name = r.aligned_string();
    out->tag = r.u16();
    out->active = r.boolean();
    r.align4();
    return r.ok();
}

bool read_transform(ByteReader& r, Transform* out) {
    out->game_object = read_pptr(r);
    for (float& v : out->rotation) v = r.f32();
    for (float& v : out->position) v = r.f32();
    for (float& v : out->scale) v = r.f32();
    std::int32_t n = r.i32();
    if (!r.can_hold(n, 8)) return false;
    out->children.resize(static_cast<std::size_t>(n));
    for (PPtr& c : out->children) c = read_pptr(r);
    out->father = read_pptr(r);
    return r.ok();
}

bool read_texture2d(ByteReader& r, Texture2D* out) {
    out->name = r.aligned_string();
    out->width = r.i32();
    out->height = r.i32();
    r.i32(); // complete image size
    out->format = r.i32();
    out->mipmap = r.boolean();
    r.boolean(); // is readable
    r.boolean(); // read allowed
    r.align4();
    out->image_count = r.i32();
    r.i32(); // dimension
    out->filter_mode = r.i32();
    r.i32(); // aniso
    r.f32(); // mip bias
    out->wrap_mode = r.i32();
    r.i32(); // lightmap format
    r.i32(); // color space
    std::int32_t size = r.i32();
    if (!r.can_hold(size, 1)) return false;
    out->data_offset = r.pos();
    out->data_size = static_cast<std::uint32_t>(size);
    r.skip(static_cast<std::size_t>(size));
    r.align4();
    return r.ok();
}

namespace {

// One 4x4 DXT5 (BC3) block -> 16 RGBA8 pixels, row-major.
void decode_bc3_block(const std::uint8_t* b, std::uint8_t out[16][4]) {
    // Alpha: two endpoints and 3-bit indices.
    std::uint8_t a[8];
    a[0] = b[0];
    a[1] = b[1];
    if (a[0] > a[1]) {
        for (int i = 1; i < 7; ++i) a[i + 1] = static_cast<std::uint8_t>(((7 - i) * a[0] + i * a[1]) / 7);
    } else {
        for (int i = 1; i < 5; ++i) a[i + 1] = static_cast<std::uint8_t>(((5 - i) * a[0] + i * a[1]) / 5);
        a[6] = 0;
        a[7] = 255;
    }
    std::uint64_t abits = 0;
    for (int i = 0; i < 6; ++i) abits |= static_cast<std::uint64_t>(b[2 + i]) << (8 * i);

    // Color: two RGB565 endpoints and 2-bit indices (always 4-color in BC3).
    const std::uint8_t* c = b + 8;
    auto expand = [](std::uint16_t v, std::uint8_t* rgb) {
        int r = (v >> 11) & 31, g = (v >> 5) & 63, bl = v & 31;
        rgb[0] = static_cast<std::uint8_t>((r << 3) | (r >> 2));
        rgb[1] = static_cast<std::uint8_t>((g << 2) | (g >> 4));
        rgb[2] = static_cast<std::uint8_t>((bl << 3) | (bl >> 2));
    };
    std::uint8_t col[4][3];
    expand(static_cast<std::uint16_t>(c[0] | (c[1] << 8)), col[0]);
    expand(static_cast<std::uint16_t>(c[2] | (c[3] << 8)), col[1]);
    for (int k = 0; k < 3; ++k) {
        col[2][k] = static_cast<std::uint8_t>((2 * col[0][k] + col[1][k]) / 3);
        col[3][k] = static_cast<std::uint8_t>((col[0][k] + 2 * col[1][k]) / 3);
    }
    std::uint32_t cbits = static_cast<std::uint32_t>(c[4]) | (static_cast<std::uint32_t>(c[5]) << 8) |
                          (static_cast<std::uint32_t>(c[6]) << 16) | (static_cast<std::uint32_t>(c[7]) << 24);
    for (int i = 0; i < 16; ++i) {
        const std::uint8_t* rgb = col[(cbits >> (2 * i)) & 3];
        out[i][0] = rgb[0];
        out[i][1] = rgb[1];
        out[i][2] = rgb[2];
        out[i][3] = a[(abits >> (3 * i)) & 7];
    }
}

bool decode_dxt5(const Texture2D& t, const std::uint8_t* src, std::vector<std::uint8_t>* rgba,
                 std::string* error) {
    const std::size_t w = static_cast<std::size_t>(t.width), h = static_cast<std::size_t>(t.height);
    const std::size_t bw = (w + 3) / 4, bh = (h + 3) / 4;
    if (t.data_size < bw * bh * 16) {
        if (error) *error = t.name + ": DXT5 data shorter than its size";
        return false;
    }
    rgba->assign(w * h * 4, 0);
    std::uint8_t px[16][4];
    for (std::size_t by = 0; by < bh; ++by) {
        for (std::size_t bx = 0; bx < bw; ++bx) {
            decode_bc3_block(src + (by * bw + bx) * 16, px);
            for (std::size_t i = 0; i < 16; ++i) {
                std::size_t x = bx * 4 + i % 4, y_stored = by * 4 + i / 4;
                if (x >= w || y_stored >= h) continue;
                std::size_t y = h - 1 - y_stored; // stored bottom row first
                std::uint8_t* d = rgba->data() + (y * w + x) * 4;
                d[0] = px[i][0];
                d[1] = px[i][1];
                d[2] = px[i][2];
                d[3] = px[i][3];
            }
        }
    }
    return true;
}

} // namespace

bool decode_texture_rgba8(const Texture2D& t, const std::uint8_t* bytes,
                          std::vector<std::uint8_t>* rgba, std::string* error) {
    if (t.format == texture_format::kDXT5) return decode_dxt5(t, bytes + t.data_offset, rgba, error);
    int bpp = 0;
    switch (t.format) {
        case texture_format::kAlpha8: bpp = 1; break;
        case texture_format::kRGB24: bpp = 3; break;
        case texture_format::kRGBA32:
        case texture_format::kARGB32: bpp = 4; break;
        default:
            if (error) *error = t.name + ": texture format " + std::to_string(t.format) + " not supported yet";
            return false;
    }
    const std::size_t w = static_cast<std::size_t>(t.width), h = static_cast<std::size_t>(t.height);
    if (t.data_size < w * h * bpp) {
        if (error) *error = t.name + ": pixel data shorter than its size";
        return false;
    }
    rgba->resize(w * h * 4);
    const std::uint8_t* src = bytes + t.data_offset;
    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t* s = src + (h - 1 - y) * w * bpp; // stored bottom row first
        std::uint8_t* d = rgba->data() + y * w * 4;
        for (std::size_t x = 0; x < w; ++x, s += bpp, d += 4) {
            switch (t.format) {
                case texture_format::kAlpha8: d[0] = d[1] = d[2] = 255; d[3] = s[0]; break;
                case texture_format::kRGB24: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; break;
                case texture_format::kRGBA32: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; break;
                case texture_format::kARGB32: d[0] = s[1]; d[1] = s[2]; d[2] = s[3]; d[3] = s[0]; break;
            }
        }
    }
    return true;
}

PPtr Material::main_texture() const {
    for (const TexEnv& t : textures) {
        if (t.name == "_MainTex") return t.texture;
    }
    return {};
}

bool read_material(ByteReader& r, Material* out) {
    out->name = r.aligned_string();
    out->shader = read_pptr(r);
    std::int32_t keywords = r.i32();
    if (!r.can_hold(keywords, 4)) return false;
    for (std::int32_t i = 0; i < keywords; ++i) r.aligned_string();
    std::int32_t n = r.i32();
    if (!r.can_hold(n, 28)) return false;
    out->textures.resize(static_cast<std::size_t>(n));
    for (Material::TexEnv& t : out->textures) {
        t.name = r.aligned_string();
        t.texture = read_pptr(r);
        t.scale[0] = r.f32();
        t.scale[1] = r.f32();
        t.offset[0] = r.f32();
        t.offset[1] = r.f32();
    }
    n = r.i32();
    if (!r.can_hold(n, 8)) return false;
    for (std::int32_t i = 0; i < n; ++i) {
        std::string name = r.aligned_string();
        out->floats.emplace_back(name, r.f32());
    }
    n = r.i32();
    if (!r.can_hold(n, 20)) return false;
    for (std::int32_t i = 0; i < n; ++i) {
        std::string name = r.aligned_string();
        std::array<float, 4> c{r.f32(), r.f32(), r.f32(), r.f32()};
        out->colors.emplace_back(name, c);
    }
    return r.ok();
}

bool read_mono_script(ByteReader& r, MonoScript* out) {
    out->name = r.aligned_string();
    out->execution_order = r.i32();
    out->properties_hash = r.u32();
    out->class_name = r.aligned_string();
    out->namespace_name = r.aligned_string();
    out->assembly_name = r.aligned_string();
    out->editor_script = r.boolean();
    r.align4();
    return r.ok();
}

bool read_mono_behaviour_header(ByteReader& r, MonoBehaviourHeader* out) {
    out->game_object = read_pptr(r);
    out->enabled = r.boolean();
    r.align4();
    out->script = read_pptr(r);
    out->name = r.aligned_string();
    return r.ok();
}

bool read_resource_manager(ByteReader& r, std::vector<ResourceEntry>* out) {
    std::int32_t n = r.i32();
    if (!r.can_hold(n, 12)) return false;
    out->resize(static_cast<std::size_t>(n));
    for (ResourceEntry& e : *out) {
        e.path = r.aligned_string();
        e.object = read_pptr(r);
    }
    // m_DependentAssets: (object, dependencies[])
    std::int32_t deps = r.i32();
    if (!r.can_hold(deps, 12)) return false;
    for (std::int32_t i = 0; i < deps; ++i) {
        read_pptr(r);
        std::int32_t m = r.i32();
        if (!r.can_hold(m, 8)) return false;
        r.skip(static_cast<std::size_t>(m) * 8);
    }
    return r.ok();
}

} // namespace nectar::converter
