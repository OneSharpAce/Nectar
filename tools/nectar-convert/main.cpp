// nectar-convert: the PC converter, from the PC game's files to the 3DS
// content, and the Unity reader commands for looking at those files:
//
//   nectar-convert unity-info      <data_dir>
//   nectar-convert unity-check     <data_dir>
//   nectar-convert unity-resources <data_dir> [substring]
//   nectar-convert unity-find      <data_dir> <GameObject name>
//   nectar-convert unity-script    <data_dir> <script name>
//   nectar-convert unity-object    <data_dir> <ref>            JSON to stdout
//   nectar-convert unity-tree      <data_dir> <ref>            JSON to stdout
//   nectar-convert unity-texture   <data_dir> <ref> <out.png>
//   nectar-convert unity-fonts     <data_dir>
//   nectar-convert unity-audio     <data_dir> [out_dir [substring]]
//   nectar-convert export-fonts    <data_dir> <out_dir>
//   nectar-convert mod-scan        <data_dir>
//   nectar-convert convert-sounds  <data_dir> <out_dir> [substring]
//   nectar-convert encode-test     <out_dir>   synthetic page + our GPU encodings
//   nectar-convert adpcm-wav       <in.wav> <out.wav>
//   nectar-convert pack-wavs       <out.snd> <name>=<file.wav>...
//   nectar-convert fix-save        <in> <out>
//                                  (a save in HuniePop3DS's format, "HPBF1",
//                                  written to <out> in the PC's; exit 3 when
//                                  <in> isn't in that format)
//   nectar-convert convert-scene   <data_dir> <Resources path> <scene> <content_dir>
//                                  [--layout f] [--classes f] [--dump dir]
//   nectar-convert convert-title   <data_dir> <content_dir> [--dump dir]
//                                  (convert-scene with the title's paths, run from the repo)
//   nectar-convert convert-location <data_dir> <content_dir>
//                                  (location scenes: the game's main scene, mainData's Stage,
//                                  layouts/location.txt)
//   nectar-convert convert-gallery <data_dir> <content_dir> [--dump dir]
//                                  (the photo gallery: prefabs/ui/photogallery, layouts/gallery.txt)
//   (convert-gallery: --bonus-photo <first name>=<picture>[,<picture>...]: a
//   photo from outside the game for that girl, e.g. Audrey's 10th-anniversary
//   pictures; tools/convert-content.ps1 downloads and passes them)
//   (convert-*: --cache <dir|none>: encoded pages kept between runs, by
//   default work/convert-cache when run from the repo; the output is the same)
//   (convert-*, mod-scan: --mod-assets <file>: a texture mod's resources.assets
//   kept outside the game, as in the release's mods folder; the game's own
//   art then comes from the game folder (its resources.assets.bak if the
//   mod is installed there too))
//
// <data_dir> is the game's HuniePop_Data folder. <ref> is
// "<file>:<pathID>" (e.g. sharedassets0.assets:58) or "res:<Resources path>"
// (e.g. res:prefabs/ui/titlescreen).

#include "nectar/converter/dsp_adpcm.h"
#include "nectar/converter/game_text.h"
#include "nectar/converter/image.h"
#include "nectar/converter/png.h"
#include "nectar/converter/scene_convert.h"
#include "nectar/converter/sound_convert.h"
#include "nectar/converter/unity_scene.h"
#include "nectar/converter/texture_encode.h"
#include "nectar/converter/texture_mod.h"
#include "nectar/converter/unity_assets.h"
#include "nectar/converter/unity_script.h"
#include "nectar/save/save_game.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace nectar::converter;
namespace formats = nectar::formats;

namespace {

int usage() {
    std::fprintf(stderr,
                 "usage: nectar-convert <command> <data_dir> [args]\n"
                 "  unity-info <data_dir>\n"
                 "  unity-check <data_dir>\n"
                 "  unity-resources <data_dir> [substring]\n"
                 "  unity-find <data_dir> <GameObject name>\n"
                 "  unity-script <data_dir> <script name>\n"
                 "  unity-object <data_dir> <ref>\n"
                 "  unity-tree <data_dir> <ref>\n"
                 "  unity-texture <data_dir> <ref> <out.png>\n"
                 "  export-fonts <data_dir> <out_dir>   (every tk2d font: its atlas PNG, a BMFont .fnt, fonts.txt)\n"
                 "  unity-audio <data_dir> [out_dir [substring]]   (every AudioClip; their Ogg streams to out_dir)\n"
                 "  convert-sounds <data_dir> <out_dir> [substring]   (sound packs: <out_dir>/sounds)\n"
                 "  mod-scan <data_dir>   (the girls' atlas checksums, as installed and in resources.assets.bak)\n"
                 "  convert-scene <data_dir> <Resources path> <scene> <content_dir> [--layout f] [--classes f] [--dump dir]\n"
                 "  convert-title <data_dir> <content_dir> [--dump dir]\n"
                 "  convert-location <data_dir> <content_dir>\n"
                 "  convert-gallery <data_dir> <content_dir> [--dump dir] [--bonus-photo <name>=<pictures>]\n"
                 "    (convert-*: --cache <dir|none>, --mod-assets <file>)\n"
                 "  encode-test <out_dir>\n"
                 "  adpcm-wav <in.wav> <out.wav>\n"
                 "  pack-wavs <out.snd> <name>=<file.wav>...\n"
                 "  fix-save <in> <out>   (a HuniePop3DS save, HPBF1, to the PC's format; exit 3: not one)\n"
                 "<ref>:<file>:<pathID> or res:<Resources path>\n");
    return 2;
}

bool load_resources(const AssetSet& set, std::vector<ResourceEntry>* out, int* file) {
    int main = set.find_file("mainData");
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kResourceManager) continue;
        std::vector<std::uint8_t> bytes;
        if (!set.read({main, &o}, &bytes)) return false;
        ByteReader r(bytes.data(), bytes.size());
        *file = main;
        return read_resource_manager(r, out);
    }
    return false;
}

UnityRef parse_ref(const AssetSet& set, const std::string& text) {
    if (text.rfind("res:", 0) == 0) {
        std::vector<ResourceEntry> entries;
        int file = -1;
        if (!load_resources(set, &entries, &file)) return {};
        std::string want = text.substr(4);
        for (const ResourceEntry& e : entries) {
            if (e.path == want) return set.resolve(file, e.object);
        }
        return {};
    }
    std::size_t colon = text.rfind(':');
    if (colon == std::string::npos) return {};
    int file = set.find_file(text.substr(0, colon));
    return set.ref(file, static_cast<std::int32_t>(std::strtol(text.c_str() + colon + 1, nullptr, 10)));
}

std::string json_floats(const float* v, int n) {
    std::string s = "[";
    for (int i = 0; i < n; ++i) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%s%.9g", i ? "," : "", v[i]);
        s += buf;
    }
    return s + "]";
}

std::string json_string(const std::string& text) {
    ScriptValue v;
    v.type = ScriptValue::Type::String;
    v.s = text;
    std::string out;
    append_json(v, &out);
    return out;
}

// JSON for one object of any supported class.
bool object_json(const AssetSet& set, const UnityRef& ref, std::string* out) {
    std::vector<std::uint8_t> bytes;
    if (!set.read(ref, &bytes)) return false;
    ByteReader r(bytes.data(), bytes.size());
    const int cls = ref.object->class_id;
    *out = "{\"file\":" + json_string(set.file(ref.file).name()) +
           ",\"pathID\":" + std::to_string(ref.object->path_id) +
           ",\"class\":" + std::to_string(cls);
    if (cls == unity_class::kGameObject) {
        GameObject go;
        if (!read_game_object(r, &go)) return false;
        *out += ",\"name\":" + json_string(go.name) + ",\"active\":" + (go.active ? "true" : "false") +
                ",\"components\":[";
        for (std::size_t i = 0; i < go.components.size(); ++i) {
            *out += (i ? "," : "") + std::string("{\"class\":") + std::to_string(go.components[i].first) +
                    ",\"pathID\":" + std::to_string(go.components[i].second.path_id) + "}";
        }
        *out += "]";
    } else if (cls == unity_class::kTransform) {
        Transform t;
        if (!read_transform(r, &t)) return false;
        *out += ",\"position\":" + json_floats(t.position, 3) + ",\"rotation\":" +
                json_floats(t.rotation, 4) + ",\"scale\":" + json_floats(t.scale, 3) +
                ",\"children\":" + std::to_string(t.children.size());
    } else if (cls == unity_class::kTexture2D) {
        Texture2D t;
        if (!read_texture2d(r, &t)) return false;
        *out += ",\"name\":" + json_string(t.name) + ",\"width\":" + std::to_string(t.width) +
                ",\"height\":" + std::to_string(t.height) + ",\"format\":" + std::to_string(t.format);
    } else if (cls == unity_class::kMonoScript) {
        MonoScript s;
        if (!read_mono_script(r, &s)) return false;
        *out += ",\"class_name\":" + json_string(s.full_name()) + ",\"assembly\":" + json_string(s.assembly_name);
    } else if (cls == unity_class::kMonoBehaviour) {
        ScriptRead s = read_mono_behaviour(set, ref, bytes);
        *out += ",\"name\":" + json_string(s.header.name) + ",\"script\":" + json_string(s.script) +
                ",\"exact\":" + (s.exact ? "true" : "false");
        if (!s.error.empty()) *out += ",\"error\":" + json_string(s.error);
        *out += ",\"fields\":";
        append_json(s.fields, out);
    }
    *out += "}";
    return true;
}

// ---- Commands ----------------------------------------------------------------

int cmd_info(const AssetSet& set) {
    for (int i = 0; i < set.file_count(); ++i) {
        const SerializedFile& f = set.file(i);
        std::map<int, std::pair<int, std::uint64_t>> classes;
        for (const UnityObject& o : f.objects()) {
            classes[o.class_id].first++;
            classes[o.class_id].second += o.size;
        }
        std::printf("%s: Unity %s, format %u, %zu objects, %zu externals\n", f.name().c_str(),
                    f.unity_version().c_str(), f.format_version(), f.objects().size(), f.externals().size());
        for (const auto& c : classes) {
            std::printf("  class %4d: %6d objects %10.1f MB\n", c.first, c.second.first,
                        c.second.second / 1048576.0);
        }
    }
    return 0;
}

int cmd_check(const AssetSet& set) {
    struct Tally {
        int exact = 0, short_ = 0, failed = 0;
        std::string first_problem;
    };
    std::map<std::string, Tally> tallies;
    std::map<int, int> texture_formats;
    int problems = 0;

    auto note = [&](const std::string& key, bool ok, bool exact, const std::string& problem) {
        Tally& t = tallies[key];
        if (!ok) ++t.failed;
        else if (!exact) ++t.short_;
        else ++t.exact;
        if ((!ok || !exact) && t.first_problem.empty()) t.first_problem = problem;
        if (!ok || !exact) ++problems;
    };

    std::vector<std::uint8_t> bytes;
    for (int fi = 0; fi < set.file_count(); ++fi) {
        const SerializedFile& f = set.file(fi);
        for (const UnityObject& o : f.objects()) {
            UnityRef ref{fi, &o};
            std::string where = f.name() + ":" + std::to_string(o.path_id);
            bool known = true;
            switch (o.class_id) {
                case unity_class::kGameObject:
                case unity_class::kTransform:
                case unity_class::kTexture2D:
                case unity_class::kMaterial:
                case unity_class::kMonoScript:
                case unity_class::kResourceManager:
                case unity_class::kMonoBehaviour: break;
                default: known = false;
            }
            if (!known) continue;
            if (!set.read(ref, &bytes)) {
                note("(read)", false, false, where);
                continue;
            }
            ByteReader r(bytes.data(), bytes.size());
            bool ok = true;
            switch (o.class_id) {
                case unity_class::kGameObject: { GameObject v; ok = read_game_object(r, &v); note("GameObject", ok, r.at_end(), where); break; }
                case unity_class::kTransform: { Transform v; ok = read_transform(r, &v); note("Transform", ok, r.at_end(), where); break; }
                case unity_class::kMonoScript: { MonoScript v; ok = read_mono_script(r, &v); note("MonoScript", ok, r.at_end(), where); break; }
                case unity_class::kMaterial: { Material v; ok = read_material(r, &v); note("Material", ok, r.at_end(), where); break; }
                case unity_class::kResourceManager: { std::vector<ResourceEntry> v; ok = read_resource_manager(r, &v); note("ResourceManager", ok, r.at_end(), where); break; }
                case unity_class::kTexture2D: {
                    Texture2D v;
                    ok = read_texture2d(r, &v);
                    if (ok) texture_formats[v.format]++;
                    note("Texture2D", ok, r.at_end(), where);
                    break;
                }
                case unity_class::kMonoBehaviour: {
                    ScriptRead s = read_mono_behaviour(set, ref, bytes);
                    std::string key = "MonoBehaviour " + (s.script.empty() ? std::string("(unresolved)") : s.script);
                    std::string problem = where + (s.error.empty() ? " " + std::to_string(s.left) + " bytes left" : " " + s.error);
                    note(key, s.error.empty(), s.exact, problem);
                    break;
                }
            }
        }
    }

    int exact_total = 0;
    for (const auto& t : tallies) {
        exact_total += t.second.exact;
        if (t.second.short_ || t.second.failed) {
            std::printf("PROBLEM %-50s exact %5d  short %5d  failed %5d  first: %s\n", t.first.c_str(),
                        t.second.exact, t.second.short_, t.second.failed, t.second.first_problem.c_str());
        }
    }
    std::printf("%zu kinds, %d objects read exactly, %d problems\n", tallies.size(), exact_total, problems);
    std::printf("texture formats:");
    for (const auto& f : texture_formats) std::printf(" %d (x%d)", f.first, f.second);
    std::printf("\n");
    return problems ? 1 : 0;
}

// unity-audio: every AudioClip (class 83) with
// its file, name, Ogg Vorbis rate, channels, length and size; with an output
// folder, the Ogg streams of those whose name has the substring, as
// <name>.ogg (for listening tests on the PC; never shipped).
int cmd_audio(const AssetSet& set, const char* out_dir, const char* filter) {
    int count = 0, no_ogg = 0, written = 0;
    double total_seconds = 0;
    std::uint64_t total_bytes = 0;
    if (out_dir) std::filesystem::create_directories(out_dir);
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != 83) continue;
            ++count;
            std::vector<std::uint8_t> b;
            if (!set.read({f, &o}, &b) || b.size() < 8) continue;
            auto u32 = [&](std::size_t at) -> std::uint32_t {
                return at + 4 <= b.size() ? static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16 |
                                                                      static_cast<std::uint32_t>(b[at + 3]) << 24)
                                          : 0;
            };
            const std::uint32_t len = u32(0);
            std::string name = len <= 256 && 4 + len <= b.size() ? std::string(reinterpret_cast<const char*>(&b[4]), len) : "?";
            const std::uint8_t kOgg[4] = {'O', 'g', 'g', 'S'};
            const auto first = std::search(b.begin(), b.end(), kOgg, kOgg + 4);
            if (first == b.end()) {
                ++no_ogg;
                std::printf("%-22s %-40s no Ogg stream (%u bytes)\n", set.file(f).name().c_str(), name.c_str(), o.size);
                continue;
            }
            // The pages in order: their end is the stream's end; the last's granule its length.
            std::size_t at = static_cast<std::size_t>(first - b.begin()), start = at, end = at;
            std::uint64_t granule = 0;
            while (at + 27 <= b.size() && std::memcmp(&b[at], kOgg, 4) == 0) {
                const int segments = b[at + 26];
                if (at + 27 + static_cast<std::size_t>(segments) > b.size()) break;
                std::size_t body = 0;
                for (int s = 0; s < segments; ++s) body += b[at + 27 + static_cast<std::size_t>(s)];
                const std::size_t next = at + 27 + static_cast<std::size_t>(segments) + body;
                if (next > b.size()) break;
                granule = static_cast<std::uint64_t>(u32(at + 6)) | static_cast<std::uint64_t>(u32(at + 10)) << 32;
                end = at = next;
            }
            const std::uint8_t kVorbis[7] = {1, 'v', 'o', 'r', 'b', 'i', 's'};
            const auto id = std::search(b.begin() + static_cast<std::ptrdiff_t>(start), b.end(), kVorbis, kVorbis + 7);
            const std::size_t idp = static_cast<std::size_t>(id - b.begin());
            const int channels = id != b.end() ? b[idp + 11] : 0;
            const std::uint32_t rate = id != b.end() ? u32(idp + 12) : 0;
            const double seconds = rate ? static_cast<double>(granule) / rate : 0;
            total_seconds += seconds;
            total_bytes += end - start;
            std::printf("%-22s %-40s %5u Hz %d ch %8.2f s %8zu bytes\n", set.file(f).name().c_str(), name.c_str(), rate,
                        channels, seconds, end - start);
            if (out_dir && (!filter || name.find(filter) != std::string::npos)) {
                const std::string path = std::string(out_dir) + "/" + name + ".ogg";
                if (std::FILE* out = std::fopen(path.c_str(), "wb")) {
                    std::fwrite(&b[start], 1, end - start, out);
                    std::fclose(out);
                    ++written;
                }
            }
        }
    }
    std::printf("%d clips, %d without an Ogg stream; %.1f minutes, %.1f MB of Ogg", count, no_ogg, total_seconds / 60,
                static_cast<double>(total_bytes) / 1048576.0);
    if (out_dir) std::printf("; %d written to %s", written, out_dir);
    std::printf("\n");
    return 0;
}

// adpcm-wav: a 16-bit WAV through DSP-ADPCM and back, as the 3DS would
// play it, with its size and the signal-to-noise ratio of the round trip.
bool read_wav16(const std::string& path, std::vector<std::int16_t>* pcm, int* channels, int* rate) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<std::uint8_t> b;
    std::uint8_t buf[65536];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    std::fclose(f);
    auto u32 = [&](std::size_t at) { return static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | b[at + 3] << 24); };
    auto u16 = [&](std::size_t at) { return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8); };
    if (b.size() < 12 || std::memcmp(&b[0], "RIFF", 4) != 0 || std::memcmp(&b[8], "WAVE", 4) != 0) return false;
    bool fmt = false;
    for (std::size_t at = 12; at + 8 <= b.size();) {
        const std::uint32_t size = u32(at + 4);
        if (std::memcmp(&b[at], "fmt ", 4) == 0 && at + 24 <= b.size()) {
            if (u16(at + 8) != 1 || u16(at + 22) != 16) return false; // PCM, 16-bit
            *channels = u16(at + 10);
            *rate = static_cast<int>(u32(at + 12));
            fmt = true;
        } else if (std::memcmp(&b[at], "data", 4) == 0 && fmt) {
            const std::size_t bytes = std::min<std::size_t>(size, b.size() - at - 8);
            pcm->resize(bytes / 2);
            std::memcpy(pcm->data(), &b[at + 8], pcm->size() * 2);
            return true;
        }
        at += 8 + size + (size & 1);
    }
    return false;
}

bool write_wav16(const std::string& path, const std::vector<std::int16_t>& pcm, int channels, int rate) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::uint32_t data = static_cast<std::uint32_t>(pcm.size() * 2);
    auto put32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto put16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    put32(36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f);
    put32(16);
    put16(1);
    put16(static_cast<std::uint16_t>(channels));
    put32(static_cast<std::uint32_t>(rate));
    put32(static_cast<std::uint32_t>(rate * channels * 2));
    put16(static_cast<std::uint16_t>(channels * 2));
    put16(16);
    std::fwrite("data", 1, 4, f);
    put32(data);
    std::fwrite(pcm.data(), 2, pcm.size(), f);
    return std::fclose(f) == 0;
}

int cmd_adpcm_wav(const std::string& in, const std::string& out) {
    std::vector<std::int16_t> pcm;
    int channels = 0, rate = 0;
    if (!read_wav16(in, &pcm, &channels, &rate) || channels < 1) {
        std::fprintf(stderr, "%s: not a 16-bit PCM WAV\n", in.c_str());
        return 1;
    }
    const std::size_t frames = pcm.size() / static_cast<std::size_t>(channels);
    std::vector<std::int16_t> back(frames * static_cast<std::size_t>(channels));
    std::size_t bytes = 0;
    double signal = 0, noise = 0;
    for (int c = 0; c < channels; ++c) {
        std::vector<std::int16_t> one(frames);
        for (std::size_t i = 0; i < frames; ++i) one[i] = pcm[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)];
        const DspAdpcm a = dsp_adpcm_encode(one.data(), static_cast<std::uint32_t>(frames));
        bytes += a.data.size() + 32;
        const std::vector<std::int16_t> dec = dsp_adpcm_decode(a);
        for (std::size_t i = 0; i < frames; ++i) {
            back[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)] = dec[i];
            const double d = static_cast<double>(dec[i]) - one[i];
            signal += static_cast<double>(one[i]) * one[i];
            noise += d * d;
        }
    }
    if (!write_wav16(out, back, channels, rate)) {
        std::fprintf(stderr, "can't write %s\n", out.c_str());
        return 1;
    }
    std::printf("%s: %d Hz, %d ch, %.2f s -> DSP-ADPCM %zu bytes (%.1f KB/s), SNR %.1f dB\n", in.c_str(), rate, channels,
                static_cast<double>(frames) / rate, bytes, static_cast<double>(bytes) / 1024.0 / (static_cast<double>(frames) / rate),
                noise > 0 ? 10 * std::log10(signal / noise) : 999.0);
    return 0;
}

// unity-find: every GameObject with this exact name, as a <ref>
// for unity-tree.
int cmd_find(const AssetSet& set, const char* name) {
    int found = 0;
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != unity_class::kGameObject) continue;
            std::vector<std::uint8_t> b;
            if (!set.read({f, &o}, &b)) continue;
            ByteReader r(b.data(), b.size());
            GameObject go;
            if (!read_game_object(r, &go) || go.name != name) continue;
            std::printf("%s:%d\n", set.file(f).name().c_str(), o.path_id);
            ++found;
        }
    }
    if (!found) std::fprintf(stderr, "no GameObject named %s\n", name);
    return found ? 0 : 1;
}

int cmd_resources(const AssetSet& set, const char* filter) {
    std::vector<ResourceEntry> entries;
    int file = -1;
    if (!load_resources(set, &entries, &file)) {
        std::fprintf(stderr, "no ResourceManager in mainData\n");
        return 1;
    }
    for (const ResourceEntry& e : entries) {
        if (filter && e.path.find(filter) == std::string::npos) continue;
        UnityRef r = set.resolve(file, e.object);
        std::printf("%s -> %s:%d (class %d)\n", e.path.c_str(),
                    r.valid() ? set.file(r.file).name().c_str() : "?", e.object.path_id,
                    r.valid() ? r.object->class_id : -1);
    }
    return 0;
}

// The GameObject hierarchy under `root`: one JSON object per GameObject,
// with its path, transform and components.
void tree_json(const AssetSet& set, const UnityRef& go_ref, const std::string& parent, bool first,
               std::string* out) {
    std::vector<std::uint8_t> bytes;
    GameObject go;
    if (!set.read(go_ref, &bytes)) return;
    ByteReader r(bytes.data(), bytes.size());
    if (!read_game_object(r, &go)) return;

    std::string path = parent.empty() ? go.name : parent + "/" + go.name;
    *out += first ? "\n" : ",\n";
    *out += "{\"path\":" + json_string(path) + ",\"file\":" + json_string(set.file(go_ref.file).name()) +
            ",\"pathID\":" + std::to_string(go_ref.object->path_id) +
            ",\"active\":" + (go.active ? "true" : "false");

    Transform transform;
    bool has_transform = false;
    std::string components;
    for (const auto& c : go.components) {
        UnityRef cref = set.resolve(go_ref.file, c.second);
        if (!cref.valid()) continue;
        if (c.first == unity_class::kTransform) {
            std::vector<std::uint8_t> tb;
            if (set.read(cref, &tb)) {
                ByteReader tr(tb.data(), tb.size());
                has_transform = read_transform(tr, &transform);
            }
            continue;
        }
        std::string json;
        if (c.first == unity_class::kMonoBehaviour && object_json(set, cref, &json)) {
            components += (components.empty() ? "" : ",") + json;
        } else {
            components += (components.empty() ? "" : ",") + std::string("{\"class\":") + std::to_string(c.first) + "}";
        }
    }
    if (has_transform) {
        *out += ",\"position\":" + json_floats(transform.position, 3) + ",\"rotation\":" +
                json_floats(transform.rotation, 4) + ",\"scale\":" + json_floats(transform.scale, 3);
    }
    *out += ",\"components\":[" + components + "]}";

    if (!has_transform) return;
    for (const PPtr& child : transform.children) {
        UnityRef tref = set.resolve(go_ref.file, child);
        std::vector<std::uint8_t> tb;
        Transform ct;
        if (!set.read(tref, &tb)) continue;
        ByteReader tr(tb.data(), tb.size());
        if (!read_transform(tr, &ct)) continue;
        tree_json(set, set.resolve(tref.file, ct.game_object), path, false, out);
    }
}

int cmd_texture(const AssetSet& set, const UnityRef& ref, const char* out_path) {
    std::vector<std::uint8_t> bytes;
    Texture2D t;
    if (!set.read(ref, &bytes)) return 1;
    ByteReader r(bytes.data(), bytes.size());
    if (ref.object->class_id != unity_class::kTexture2D || !read_texture2d(r, &t)) {
        std::fprintf(stderr, "not a Texture2D\n");
        return 1;
    }
    std::vector<std::uint8_t> rgba;
    std::string error;
    if (!decode_texture_rgba8(t, bytes.data(), &rgba, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (!write_png_rgba8(out_path, t.width, t.height, rgba)) {
        std::fprintf(stderr, "can't write %s\n", out_path);
        return 1;
    }
    std::printf("%s %dx%d format %d -> %s\n", t.name.c_str(), t.width, t.height, t.format, out_path);
    return 0;
}

// export-fonts <data_dir> <out_dir>: every tk2d bitmap font in the game as
// its atlas (PNG, straight alpha as Unity holds it) and a BMFont text
// descriptor (.fnt: glyph rectangles, offsets, advances, kerning), with
// fonts.txt listing them. For finding or making replacement typefaces: the
// game has no TrueType files; its fonts are rendered
// from Exo at fixed sizes with their colours and glows baked in.
int cmd_export_fonts(const AssetSet& set, const std::string& out_dir) {
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    std::string index = "# The game's fonts (tk2d bitmap fonts: an atlas and metrics each; no TrueType in the game).\n"
                        "# Typeface: Exo by Natanael Gama (Google Fonts, SIL Open Font License), the weights below.\n"
                        "# Each <name>.png is the atlas, <name>.fnt its BMFont descriptor (glyphs, advances, kerning).\n"
                        "# name | face size | atlas | line height | glyphs | kerning pairs | style\n";
    int count = 0;
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour || o.size < 1024) continue;
            ScriptRead r = read_mono_behaviour(set, {f, &o});
            if (r.script != "tk2dFontData") continue;
            const ScriptValue* mptr = r.fields.field("material");
            UnityRef mref = mptr ? set.resolve(f, mptr->pptr) : UnityRef{};
            std::vector<std::uint8_t> bytes;
            Material mat;
            if (!set.read(mref, &bytes)) continue;
            ByteReader mr(bytes.data(), bytes.size());
            if (!read_material(mr, &mat)) continue;
            UnityRef tref = set.resolve(mref.file, mat.main_texture());
            Texture2D tex;
            if (!set.read(tref, &bytes)) continue;
            ByteReader tr(bytes.data(), bytes.size());
            if (!read_texture2d(tr, &tex)) continue;
            std::vector<std::uint8_t> rgba;
            std::string error;
            if (!decode_texture_rgba8(tex, bytes.data(), &rgba, &error)) {
                std::fprintf(stderr, "%s: %s\n", tex.name.c_str(), error.c_str());
                continue;
            }
            const std::string base = out_dir + "/" + tex.name;
            if (!write_png_rgba8(base + ".png", tex.width, tex.height, rgba)) {
                std::fprintf(stderr, "can't write %s.png\n", base.c_str());
                continue;
            }
            // The face and size from the name: font_exo_extrabold_30px_token_talent.
            std::string face = "Exo", style;
            int size = 0;
            bool italic = false;
            {
                std::vector<std::string> parts;
                std::string name = tex.name;
                if (name.rfind("font_", 0) == 0) name = name.substr(5);
                std::size_t at = 0;
                while (at <= name.size()) {
                    const std::size_t end = name.find('_', at);
                    parts.push_back(name.substr(at, end == std::string::npos ? std::string::npos : end - at));
                    if (end == std::string::npos) break;
                    at = end + 1;
                }
                std::size_t k = 0;
                if (k < parts.size() && parts[k] == "exo") ++k;
                if (k < parts.size() && parts[k].find("px") == std::string::npos) {
                    std::string w = parts[k++];
                    italic = w.find("italic") != std::string::npos;
                    if (italic) w = w.substr(0, w.size() - 6);
                    static const std::pair<const char*, const char*> kWeights[] = {
                        {"extrabold", "ExtraBold"}, {"demibold", "DemiBold"}, {"black", "Black"},
                        {"bold", "Bold"},           {"medium", "Medium"},     {"regular", "Regular"}, {"light", "Light"}};
                    std::string pretty = w;
                    for (const auto& kw : kWeights) {
                        if (w == kw.first) pretty = kw.second;
                    }
                    face += " " + pretty;
                    if (italic) face += " Italic";
                }
                if (k < parts.size() && parts[k].find("px") != std::string::npos) size = std::atoi(parts[k++].c_str());
                for (; k < parts.size(); ++k) style += (style.empty() ? "" : "_") + parts[k];
            }
            const ScriptValue* lh = r.fields.field("lineHeight");
            const float line_height = lh ? static_cast<float>(lh->f) : static_cast<float>(size);
            const ScriptValue* chars = r.fields.field("chars");
            const ScriptValue* kern = r.fields.field("kerning");
            std::string fnt;
            char line[320];
            std::snprintf(line, sizeof line,
                          "info face=\"%s%s%s\" size=%d bold=0 italic=%d charset=\"\" unicode=1 stretchH=100 smooth=1 aa=1 padding=0,0,0,0 spacing=0,0\n",
                          face.c_str(), style.empty() ? "" : " ", style.c_str(), size, italic ? 1 : 0);
            fnt += line;
            std::string char_lines;
            int glyphs = 0, flipped_count = 0;
            float baseline = line_height;  // from the line's top: 'A' stands on it
            const std::size_t n = chars ? chars->items.size() : 0;
            for (std::size_t ch = 0; ch < n; ++ch) {
                const ScriptValue& g = chars->items[ch];
                const ScriptValue* adv = g.field("advance");
                const float advance = adv ? static_cast<float>(adv->f) : 0;
                const ScriptValue *p0 = g.field("p0"), *p1 = g.field("p1"), *uv0 = g.field("uv0"), *uv1 = g.field("uv1");
                const bool flipped = g.field("flipped") && g.field("flipped")->b;
                const bool drawn = p0 && p1 && uv0 && uv1 && p0->floats.size() >= 2 && p1->floats.size() >= 2 &&
                                   uv0->floats.size() >= 2 && uv1->floats.size() >= 2 && p0->floats[0] != p1->floats[0] &&
                                   p0->floats[1] != p1->floats[1];
                if (!drawn && advance <= 0) continue;
                if (drawn && std::getenv("NECTAR_FONT_DEBUG") && (ch == 'A' || ch == 'g' || ch == 'y' || ch == '.')) {
                    std::fprintf(stderr, "%s '%c': p0 %.2f %.2f  p1 %.2f %.2f  uv0 %.4f %.4f  uv1 %.4f %.4f  advance %.2f%s\n",
                                 tex.name.c_str(), static_cast<int>(ch), p0->floats[0], p0->floats[1], p1->floats[0], p1->floats[1],
                                 uv0->floats[0], uv0->floats[1], uv1->floats[0], uv1->floats[1], advance, flipped ? " flipped" : "");
                }
                long x = 0, y = 0, w = 0, h = 0, xoff = 0, yoff = 0;
                if (drawn) {
                    const float u0 = std::min(uv0->floats[0], uv1->floats[0]), u1 = std::max(uv0->floats[0], uv1->floats[0]);
                    const float v0 = std::min(uv0->floats[1], uv1->floats[1]), v1 = std::max(uv0->floats[1], uv1->floats[1]);
                    // Unity's v runs up from the bottom row; the PNG's rows run down.
                    x = std::lround(u0 * tex.width);
                    y = std::lround((1 - v1) * tex.height);
                    w = std::lround((u1 - u0) * tex.width);
                    h = std::lround((v1 - v0) * tex.height);
                    const float left = std::min(p0->floats[0], p1->floats[0]);
                    const float top = std::max(p0->floats[1], p1->floats[1]), bottom = std::min(p0->floats[1], p1->floats[1]);
                    xoff = std::lround(left);
                    // tk2d measures a glyph's y up from the line's bottom (a 24 px
                    // font, line 33: 'A' spans 7 to 32, 'g' 0 to 27); BMFont's
                    // offset runs down from the line's top.
                    yoff = std::lround(line_height - top);
                    if (ch == 'A') baseline = line_height - bottom;
                    if (flipped) ++flipped_count;
                }
                std::snprintf(line, sizeof line, "char id=%zu x=%ld y=%ld width=%ld height=%ld xoffset=%ld yoffset=%ld xadvance=%ld page=0 chnl=15\n",
                              ch, x, y, w, h, xoff, yoff, std::lround(advance));
                char_lines += line;
                ++glyphs;
            }
            std::snprintf(line, sizeof line, "common lineHeight=%ld base=%ld scaleW=%d scaleH=%d pages=1 packed=0\n",
                          std::lround(line_height), std::lround(baseline), tex.width, tex.height);
            fnt += line;
            std::snprintf(line, sizeof line, "page id=0 file=\"%s.png\"\n", tex.name.c_str());
            fnt += line;
            std::snprintf(line, sizeof line, "chars count=%d\n", glyphs);
            fnt += line;
            fnt += char_lines;
            std::string kern_lines;
            int kerns = 0;
            if (kern) {
                for (const ScriptValue& k : kern->items) {
                    const ScriptValue *c0 = k.field("c0"), *c1 = k.field("c1"), *amount = k.field("amount");
                    if (!c0 || !c1 || !amount) continue;
                    std::snprintf(line, sizeof line, "kerning first=%lld second=%lld amount=%ld\n", static_cast<long long>(c0->i),
                                  static_cast<long long>(c1->i), std::lround(amount->f));
                    kern_lines += line;
                    ++kerns;
                }
            }
            std::snprintf(line, sizeof line, "kernings count=%d\n", kerns);
            fnt += line;
            fnt += kern_lines;
            if (FILE* out = std::fopen((base + ".fnt").c_str(), "wb")) {
                std::fwrite(fnt.data(), 1, fnt.size(), out);
                std::fclose(out);
            }
            std::snprintf(line, sizeof line, "%s | %s %dpx | %dx%d | %ld | %d | %d | %s%s\n", tex.name.c_str(), face.c_str(), size,
                          tex.width, tex.height, std::lround(line_height), glyphs, kerns, style.empty() ? "-" : style.c_str(),
                          flipped_count ? " (some glyphs stored turned in the atlas)" : "");
            index += line;
            ++count;
        }
    }
    if (FILE* out = std::fopen((out_dir + "/fonts.txt").c_str(), "wb")) {
        std::fwrite(index.data(), 1, index.size(), out);
        std::fclose(out);
    }
    std::printf("%d fonts -> %s (fonts.txt lists them)\n", count, out_dir.c_str());
    return count > 0 ? 0 : 1;
}

// A synthetic 64x32 page (gradients, a soft alpha ramp, noise), premultiplied,
// written as PNG with our RGBA8 / ETC1 / ETC1A4 encodings next to it, for
// tools/verify-t2.py to compare with tex3ds.
int cmd_encode_test(const std::string& dir) {
    Image img(64, 32);
    std::uint32_t seed = 12345;
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            seed = seed * 1664525u + 1013904223u;
            std::uint8_t* p = img.at(x, y);
            p[0] = static_cast<std::uint8_t>(x * 4);
            p[1] = static_cast<std::uint8_t>(y * 8);
            p[2] = static_cast<std::uint8_t>((x * 3 + y * 5) ^ (seed >> 24 & 0x1F));
            p[3] = static_cast<std::uint8_t>(x < 8 ? 255 : (x * 7 + y * 3) & 0xFF);
        }
    }
    premultiply(&img);
    if (!write_png_rgba8(dir + "/encode_test.png", img.width, img.height, img.rgba)) return 1;
    const struct { formats::PageFormat f; const char* name; } kFormats[] = {
        {formats::PageFormat::RGBA8, "rgba8"}, {formats::PageFormat::ETC1, "etc1"}, {formats::PageFormat::ETC1A4, "etc1a4"}};
    for (const auto& f : kFormats) {
        std::vector<std::uint8_t> bytes;
        // tex3ds truncates ETC1A4 alpha; match it here to compare the layout.
        encode_page(img, f.f, &bytes, Alpha4::Truncate);
        std::string path = dir + "/encode_test_" + f.name + ".bin";
        std::FILE* out = std::fopen(path.c_str(), "wb");
        if (!out || std::fwrite(bytes.data(), 1, bytes.size(), out) != bytes.size()) return 1;
        std::fclose(out);
    }
    std::printf("wrote %s/encode_test.png and our encodings\n", dir.c_str());
    return 0;
}

bool read_text(const std::string& path, std::string* out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    std::fclose(f);
    return true;
}

// --bonus-photo <first name>=<picture>[,<picture>...] (Audrey's
// 10th-anniversary photos): a photo for that girl after her
// own, its pictures as its alternates, modeled on her last photo with
// alternates (and its thumbnail, made from the first picture). Written to
// <content>/bonus.txt for the gallery.
bool add_bonus_photos(const std::string& out_dir, const std::vector<std::string>& specs,
                      const std::vector<std::string>& pages, SceneConvertOptions* opt, std::string* report,
                      std::string* error) {
    std::string photos;
    if (!read_text(out_dir + "/photos.txt", &photos)) {
        *error = "can't read " + out_dir + "/photos.txt";
        return false;
    }
    std::string bonus_txt = "# Photos added from outside the game.\n";
    // A girl's id, photo collection, and her last photo with alternates and
    // its thumbnail (the model for new photos), from photos.txt.
    auto find_girl = [&](const std::string& who, int* id_out, std::string* collection_out, std::string* full_out,
                         std::string* thumb_out, std::string* small_out = nullptr) {
        int id = -1;
        std::string collection, like_full, like_thumb, like_small;
        bool hers = false;
        std::size_t pos = 0;
        while (pos < photos.size()) {
            std::size_t end = photos.find('\n', pos);
            if (end == std::string::npos) end = photos.size();
            const std::string line = photos.substr(pos, end - pos);
            pos = end + 1;
            char kind[16] = "", col[96] = "", first[64] = "";
            int n = 0;
            if (std::sscanf(line.c_str(), "%15s", kind) != 1) continue;
            if (std::strcmp(kind, "girl") == 0) {
                if (std::sscanf(line.c_str(), "girl %d %95s %63s", &n, col, first) != 3) continue;
                std::string f = first;
                for (char& c : f) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                hers = f == who;
                if (hers) {
                    id = n;
                    collection = col;
                }
            } else if (std::strcmp(kind, "photo") == 0 && hers) {
                int alts = 0, count = 0, message = 0;
                char full[512] = "", thumbs[512] = "", smalls[512] = "";
                const int got = std::sscanf(line.c_str(), "photo %d %d %d %511s %511s %511s", &alts, &count, &message,
                                            full, thumbs, smalls);
                if (got >= 5 && alts) {
                    like_full = std::string(full).substr(0, std::string(full).find(','));
                    like_thumb = std::string(thumbs).substr(0, std::string(thumbs).find(','));
                    like_small = got == 6 && smalls[0] != '-' ? std::string(smalls).substr(0, std::string(smalls).find(','))
                                                               : std::string();
                }
            }
        }
        *id_out = id;
        *collection_out = collection;
        *full_out = like_full;
        *thumb_out = like_thumb;
        if (small_out) *small_out = like_small;
    };
    for (const std::string& spec : specs) {
        const std::size_t eq = spec.find('=');
        if (eq == std::string::npos) {
            *error = "--bonus-photo expects <first name>=<picture>[,<picture>...]";
            return false;
        }
        std::string who = spec.substr(0, eq);
        for (char& c : who) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::vector<std::string> files;
        for (std::size_t start = eq + 1; start <= spec.size();) {
            const std::size_t comma = spec.find(',', start);
            files.push_back(spec.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        int id = -1;
        std::string collection, like_full, like_thumb, like_small;
        find_girl(who, &id, &collection, &like_full, &like_thumb, &like_small);
        if (id < 0 || like_full.empty()) {
            *error = "--bonus-photo: no girl " + who + " with a photo to model it on";
            return false;
        }
        std::string fulls;
        for (std::size_t i = 0; i < files.size(); ++i) {
            const std::string name = "cg_photo_" + who + "_bonus_" + std::to_string(i + 1);
            opt->extra_sprites.push_back({collection, name, like_full, files[i]});
            fulls += (i ? "," : "") + name;
        }
        const std::string thumb = "cg_photo_thumb_" + who + "_bonus";
        opt->extra_sprites.push_back({"AllPhotoIconsSpriteCollection", thumb, like_thumb, files[0]});
        opt->extra_sprites.back().frame = true; // the thumbnails' light border
        // Her profile's small photo (the Photos tab), cut like
        // her last photo with alternates' small one.
        const std::string small = like_small.empty() ? std::string("-") : "cg_photo_small_" + who + "_bonus";
        if (!like_small.empty()) {
            opt->extra_sprites.push_back({"AllPhotoIconsSpriteCollection", small, like_small, files[0]});
            opt->extra_sprites.back().frame = true; // its frame and see-through margin, as her others
        }
        bonus_txt += "bonus " + std::to_string(id) + " " + std::to_string(files.size()) + " " + fulls + " " + thumb + " " +
                     small + "\n";
        *report += "bonus photo: " + who + " (girl " + std::to_string(id) + "), " + std::to_string(files.size()) +
                   " picture(s) modeled on " + like_full + "\n";
    }
    // Pages of their own (the 10th-anniversary cover): the picture whole in a
    // photo's place, kept in the host girl's photo collection (only one
    // photo is ever loaded, so where it lives costs nothing).
    for (const std::string& page : pages) {
        const std::size_t a = page.find('|'), b = a == std::string::npos ? a : page.find('|', a + 1);
        if (b == std::string::npos) {
            *error = "--bonus-page expects <title>|<host first name>|<picture>";
            return false;
        }
        const std::string title = page.substr(0, a), file = page.substr(b + 1);
        std::string host = page.substr(a + 1, b - a - 1);
        for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        int id = -1;
        std::string collection, like_full, like_thumb;
        find_girl(host, &id, &collection, &like_full, &like_thumb);
        if (id < 0 || like_full.empty()) {
            *error = "--bonus-page: no girl " + host + " to keep it with";
            return false;
        }
        const std::string slug = "page_" + std::to_string(&page - pages.data() + 1);
        const std::string name = "cg_photo_" + host + "_" + slug, thumb = "cg_photo_thumb_" + host + "_" + slug;
        SceneConvertOptions::ExtraSprite photo{collection, name, like_full, file};
        photo.fit = true;
        // The whole top screen, not a photo's 4:3: the gallery shows photos
        // 900 units high on the 5:3 screen, so it is 1500 units wide.
        photo.fit_width = 1500;
        opt->extra_sprites.push_back(photo);
        opt->extra_sprites.push_back({"AllPhotoIconsSpriteCollection", thumb, like_thumb, file});
        opt->extra_sprites.back().frame = true;
        bonus_txt += "page " + std::to_string(id) + " " + name + " " + thumb + " " + title + "\n";
        *report += "bonus page: " + title + " (kept with " + host + ")\n";
    }
    const std::string path = out_dir + "/bonus.txt";
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f || std::fwrite(bonus_txt.data(), 1, bonus_txt.size(), f) != bonus_txt.size()) {
        if (f) std::fclose(f);
        *error = "can't write " + path;
        return false;
    }
    std::fclose(f);
    return true;
}

// `found`: the texture mod in the game folder (if any); `installed`: the
// folder as it is (the mod's files), while `set` is the game's own.
int cmd_convert(const AssetSet& set, const std::string& command, int argc, char** argv, const ModFound& found,
                const AssetSet& installed) {
    SceneConvertOptions opt;
    bool cache_set = false;
    std::vector<std::string> bonus; // --bonus-photo <first name>=<picture>[,<picture>...]
    std::vector<std::string> pages; // --bonus-page <title>|<host first name>|<picture>
    std::string layout_path, classes_path = "converter/data/art_classes.txt";
    int next;
    if (command == "convert-title") {
        if (argc < 4) return usage();
        opt.resource_path = "prefabs/ui/titlescreen";
        opt.scene_name = "title";
        opt.out_dir = argv[3];
        layout_path = "layouts/title.txt";
        // The phone's Settings app, which the PC adds to the settings panel.
        opt.attach.push_back({"LoadScreen/LoadScreenSettings/LoadScreenSettingsContainer",
                              "prefabs/ui/uicellapps/settingscellapp"});
        // A copy of it inside it: the frame beside the shown one
        // while they slide, as the Inventory's pages (SettingsApp).
        opt.attach.push_back({"LoadScreen/LoadScreenSettings/LoadScreenSettingsContainer/SettingsCellApp",
                              "prefabs/ui/uicellapps/settingscellapp"});
        // Two more (two frames a page): the page's right frame
        // and the page beside's two, each inside the one before (SettingsApp).
        opt.attach.push_back({"LoadScreen/LoadScreenSettings/LoadScreenSettingsContainer/SettingsCellApp/SettingsCellApp",
                              "prefabs/ui/uicellapps/settingscellapp"});
        opt.attach.push_back({"LoadScreen/LoadScreenSettings/LoadScreenSettingsContainer/SettingsCellApp/SettingsCellApp/SettingsCellApp",
                              "prefabs/ui/uicellapps/settingscellapp"});
        // The PC's credits screen (as the PC shows it): one on the bottom
        // screen and a copy inside it for the top, the crawl rising from one
        // to the other.
        opt.attach.push_back({"", "prefabs/ui/creditsscreen"});
        opt.attach.push_back({"CreditsScreen", "prefabs/ui/creditsscreen"});
        next = 4;
    } else if (command == "convert-location") {
        if (argc < 4) return usage();
        // The game's main scene (mainData's Stage), placed by layouts/location.txt.
        opt.resource_path = "mainData:Stage";
        opt.scene_name = "location";
        opt.out_dir = argv[3];
        layout_path = "layouts/location.txt";
        // The PC's message tooltip (the gift bubble's give line),
        // which the PC's tooltips add to Stage/Tooltip when one shows.
        opt.attach.push_back({"Tooltip/TooltipContent", "prefabs/ui/tooltips/messagetooltipcontent"});
        // The PC's item tooltip (the item bubble), on the gift zone the
        // bottom screen doesn't use.
        opt.attach.push_back({"GirlUI/GirlUIGiftZone", "prefabs/ui/tooltips/itemtooltipcontent"});
        // The action menu: the PC's action menu window, under UIWindows.
        opt.attach.push_back({"UIWindows", "prefabs/ui/uiwindows/actionmenuwindow"});
        // Talk With Her's answers: the PC's talk window, under UIWindows.
        opt.attach.push_back({"UIWindows", "prefabs/ui/uiwindows/talkwindow"});
        // The phone's Settings app, which the phone puts in
        // UICellApps when it's shown.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/settingscellapp"});
        // A copy of it inside it: the frame beside the shown one
        // while they slide (SettingsApp).
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps/SettingsCellApp", "prefabs/ui/uicellapps/settingscellapp"});
        // Two more (two frames a page; SettingsApp).
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps/SettingsCellApp/SettingsCellApp", "prefabs/ui/uicellapps/settingscellapp"});
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps/SettingsCellApp/SettingsCellApp/SettingsCellApp",
                              "prefabs/ui/uicellapps/settingscellapp"});
        // Its Inventory app.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/inventorycellapp"});
        // Its Store app.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/storecellapp"});
        // Its Messages app.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/messagescellapp"});
        // Its Girl Finder.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/girlfindercellapp"});
        // Its Girls list.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/girlprofilescellapp"});
        // Her profile.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/girlprofilecellapp"});
        // Its Traits app.
        opt.attach.push_back({"CellPhone/CellAppWindow/UICellApps", "prefabs/ui/uicellapps/traitscellapp"});
        next = 4;
    } else if (command == "convert-gallery") {
        if (argc < 4) return usage();
        opt.resource_path = "prefabs/ui/photogallery";
        opt.scene_name = "gallery";
        opt.out_dir = argv[3];
        layout_path = "layouts/gallery.txt";
        next = 4;
    } else {
        if (argc < 6) return usage();
        opt.resource_path = argv[3];
        opt.scene_name = argv[4];
        opt.out_dir = argv[5];
        layout_path = "layouts/" + opt.scene_name + ".txt";
        next = 6;
    }
    // --scene-only (convert-location): the scene's own pass alone, without
    // the girls' and locations' collection passes (a minute instead of
    // eight, for a quick look at the UI and fonts).
    bool scene_only = false;
    for (int i = next; i < argc; ++i) {
        std::string k = argv[i];
        if (k == "--scene-only") {
            scene_only = true;
            continue;
        }
        if (i + 1 >= argc) return usage();
        const char* v = argv[++i];
        if (k == "--layout") layout_path = v;
        else if (k == "--classes") classes_path = v;
        else if (k == "--dump") opt.dump_dir = v;
        else if (k == "--cache" && (cache_set = true)) opt.cache_dir = std::strcmp(v, "none") == 0 ? "" : v;
        else if (k == "--bonus-photo") bonus.push_back(v);
        else if (k == "--bonus-page") pages.push_back(v);
        else if (k == "--font-sharpen") opt.font_sharpen = std::stof(v);
        else if (k == "--font-sigma") opt.font_sigma = std::stof(v);
        else if (k == "--font-contrast") opt.font_contrast = std::stof(v);
        else if (k == "--attach") {
            const std::string a = v;
            const std::size_t eq = a.find('=');
            if (eq == std::string::npos) return usage();
            opt.attach.push_back({a.substr(0, eq), a.substr(eq + 1)});
        }
        else return usage();
    }
    // Encoded pages are kept between runs in work/convert-cache when run
    // from the repo (git-ignored; --cache <dir> or --cache none).
    if (!cache_set) {
        std::error_code ec;
        if (std::filesystem::is_directory("work", ec)) opt.cache_dir = "work/convert-cache";
    }
    if (!read_text(layout_path, &opt.layout_text)) {
        std::fprintf(stderr, "can't read layout %s\n", layout_path.c_str());
        return 1;
    }
    if (!read_text(classes_path, &opt.art_classes_text)) {
        std::fprintf(stderr, "can't read art classes %s\n", classes_path.c_str());
        return 1;
    }
    std::string report, error;
    if (!write_manifest(set, opt.out_dir, &report, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    // content/strings.txt and tables.txt: the game's interface lines and the
    // puzzle's number tables from its own code (formats/game_text.h,
    // formats/game_tables.h), with every converting command.
    if (!write_game_text(argv[2], opt.out_dir, &report, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if ((!bonus.empty() || !pages.empty()) && !add_bonus_photos(opt.out_dir, bonus, pages, &opt, &report, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (!convert_scene(set, opt, &report, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    // Location scenes: every girl's and location's art (not with
    // --scene-only), and the texture mod's girl art, a sheet set beside the
    // game's.
    if (command == "convert-location") {
        // The texture mod (installed over the game, or kept outside it with
        // --mod-assets): a mod pass when the game's own art is there too.
        std::vector<std::string> mods;
        if (found.state == ModFound::State::Both) mods.push_back(found.id);
        auto replaced = [](std::string text, const std::string& from, const std::string& to) {
            for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
                text.replace(at, from.size(), to);
            }
            return text;
        };
        auto run = [&](const SceneConvertOptions& o) {
            if (convert_scene(set, o, &report, &error)) return true;
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        };
        // content/mod.txt: what the game offers (the Mods setting shows only
        // with both versions; the credit only when a known mod is found).
        {
            std::string text = "# The texture mod found in the game folder.\n";
            const char* state = found.state == ModFound::State::Both ? "both" : found.state == ModFound::State::Only ? "only" : "none";
            if (found.state == ModFound::State::None) {
                text += "none\n";
            } else {
                text += std::string("mod ") + found.id + " " + state + " \"" + found.name + "\" \"" + found.author + "\"\n";
            }
            std::FILE* f = std::fopen((opt.out_dir + "/mod.txt").c_str(), "wb");
            if (!f || std::fwrite(text.data(), 1, text.size(), f) != text.size()) {
                if (f) std::fclose(f);
                std::fprintf(stderr, "can't write %s/mod.txt\n", opt.out_dir.c_str());
                return 1;
            }
            std::fclose(f);
        }
        // Every girl and every location: the layout names
        // Audrey and the beach; each other girl's collection and location's
        // backgrounds are converted in their place, cut and scaled the same
        // (layout `chosen` and `lazy` sprites; the game loads the one it
        // shows). From girls.txt and locations.txt, written above.
        static const char kLayoutGirl[] = "GirlAudreySpriteCollection";
        static const char kLayoutBackground[] = "BackgroundBeachSpriteCollection:beach_evening";
        std::string girls, locations;
        if (!read_text(opt.out_dir + "/girls.txt", &girls) || !read_text(opt.out_dir + "/locations.txt", &locations)) {
            std::fprintf(stderr, "can't read %s/girls.txt or locations.txt\n", opt.out_dir.c_str());
            return 1;
        }
        // Each girl's bra and panties sprites (her art braPiece / pantiesPiece lines).
        std::map<std::string, std::vector<std::string>> underwear;
        {
            std::istringstream ul(girls);
            std::string current;
            for (std::string line; std::getline(ul, line);) {
                std::istringstream ls(line);
                std::string kind, a, b;
                ls >> kind >> a >> b;
                if (kind == "girl") current = b;
                else if (kind == "art" && (a == "braPiece" || a == "pantiesPiece") && b != "-") underwear[current].push_back(b);
            }
        }
        if (!scene_only) {
        std::istringstream gl(girls);
        for (std::string line; std::getline(gl, line);) {
            std::istringstream ls(line);
            std::string kind, id, collection;
            ls >> kind >> id >> collection;
            if (kind != "girl" || collection == "-") continue;
            SceneConvertOptions girl = opt;
            girl.layout_text = replaced(opt.layout_text, kLayoutGirl, collection);
            girl.only_collection = collection;
            if (collection != kLayoutGirl && !run(girl)) return 1; // Audrey's came with the scene
            for (const std::string& name : mods) {
                SceneConvertOptions mod = collection == kLayoutGirl ? opt : girl;
                mod.mod_name = name;
                mod.mod_set = &installed;
                for (const AtlasTable::SpritePlace& sp : found.places) {
                    mod.mod_sprite_places[sp.collection + "/" + sp.sprite] = {sp.x[0], sp.y[0], sp.x[1], sp.y[1]};
                }
                if (collection == kLayoutGirl) mod.only_collection = collection;
                // The game's own bra and panties too, as <sprite>@game: the
                // bonus round shows them over the mod's art and takes them off
                // one at a time.
                for (const std::string& piece : underwear[collection]) {
                    SceneConvertOptions::ExtraSprite x{collection, piece + "@game", piece, ""};
                    x.original = true;
                    mod.extra_sprites.push_back(x);
                }
                if (!run(mod)) return 1;
            }
        }
        std::istringstream ll(locations);
        std::string collection;
        std::set<std::string> converted;
        for (std::string line; std::getline(ll, line);) {
            std::istringstream ls(line);
            std::string kind, a, b;
            ls >> kind >> a >> b;
            if (kind == "location") {
                // location <id> <type> <background collection|-> ...
                std::string col;
                ls >> col;
                collection = col == "-" ? std::string() : col;
                continue;
            }
            // Its first background names the sprite the layout line starts with.
            if (kind != "background" || collection.empty() || b == "-") continue;
            const std::string start = collection + ":" + b;
            collection.clear();
            if (start.rfind("BackgroundBeachSpriteCollection:", 0) == 0) continue;
            if (!converted.insert(start.substr(0, start.find(':'))).second) continue; // two locations share one (your bedroom)
            SceneConvertOptions loc = opt;
            loc.layout_text = replaced(opt.layout_text, kLayoutBackground, start);
            loc.only_collection = start.substr(0, start.find(':'));
            if (!run(loc)) return 1;
        }
        } // scene only
    }
    std::printf("%s", report.c_str());
    return 0;
}

// fix-save: a save in HuniePop3DS's format (HPBF1) written in the PC's.
// <in> is only read.
int cmd_fix_save(const char* in, const char* out) {
    std::vector<std::uint8_t> bytes;
    if (std::FILE* f = std::fopen(in, "rb")) {
        std::uint8_t buf[65536];
        std::size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + n);
        std::fclose(f);
    } else {
        std::fprintf(stderr, "fix-save: can't read %s\n", in);
        return 1;
    }
    if (!nectar::save::SaveGame::is_hpbf(bytes.data(), bytes.size())) {
        std::printf("fix-save: %s isn't an HPBF1 save (nothing written)\n", in);
        return 3;
    }
    nectar::save::SaveGame game;
    std::string error;
    int dropped = 0;
    if (!game.load_hpbf(bytes.data(), bytes.size(), &error, &dropped)) {
        std::fprintf(stderr, "fix-save: %s\n", error.c_str());
        return 1;
    }
    std::vector<std::uint8_t> pc;
    game.write(&pc);
    std::FILE* f = std::fopen(out, "wb");
    if (!f || std::fwrite(pc.data(), 1, pc.size(), f) != pc.size()) {
        if (f) std::fclose(f);
        std::fprintf(stderr, "fix-save: can't write %s\n", out);
        return 1;
    }
    std::fclose(f);
    int started = 0;
    for (int i = 0; i < game.slot_count(); ++i) started += game.slot(i).started ? 1 : 0;
    std::printf("fix-save: %s -> %s (PC format, %d of %d slots started, %d values with no place)\n", in, out, started,
                game.slot_count(), dropped);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    std::string command = argv[1];
    if (command == "encode-test") return cmd_encode_test(argv[2]);
    if (command == "adpcm-wav") return argc > 3 ? cmd_adpcm_wav(argv[2], argv[3]) : usage();
    if (command == "fix-save") return argc > 3 ? cmd_fix_save(argv[2], argv[3]) : usage();
    if (command == "pack-wavs") {
        // pack-wavs <out.snd> <name>=<file.wav>...: a sound pack of those
        // WAVs (DSP-ADPCM, as convert-sounds writes them).
        std::vector<PcmClip> clips;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            const std::size_t eq = arg.find('=');
            PcmClip c;
            if (eq == std::string::npos || !read_wav16(arg.substr(eq + 1), &c.pcm, &c.channels, &c.rate)) {
                std::fprintf(stderr, "pack-wavs: %s isn't name=file.wav (16-bit PCM)\n", arg.c_str());
                return 1;
            }
            c.name = arg.substr(0, eq);
            clips.push_back(std::move(c));
        }
        std::string err;
        if (!write_pcm_pack(argv[2], clips, &err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        std::printf("%s: %zu clips\n", argv[2], clips.size());
        return 0;
    }
    // --mod-assets <file> (the release's mods folder): taken out of the
    // arguments here, so each command's own arguments keep their places.
    std::string mod_assets;
    std::vector<char*> args(argv, argv + argc);
    for (std::size_t i = 3; i + 1 < args.size();) {
        if (std::strcmp(args[i], "--mod-assets") == 0) {
            mod_assets = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i), args.begin() + static_cast<std::ptrdiff_t>(i) + 2);
        } else {
            ++i;
        }
    }
    argc = static_cast<int>(args.size());
    args.push_back(nullptr);
    argv = args.data();
    AssetSet set;
    std::string error;
    if (!set.open(argv[2], &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    // The game build (its scripts' fields differ): found from its own data.
    set_game_build(detect_game_build(set));
    std::fprintf(stderr, "game build: %s\n", game_build_name(game_build()));

    if (command == "unity-info") return cmd_info(set);
    if (command == "unity-fonts") { // the fonts layouts can name
        for (const std::string& n : font_names(set)) std::printf("%s\n", n.c_str());
        return 0;
    }
    if (command == "export-fonts" && argc >= 4) return cmd_export_fonts(set, argv[3]);
    const bool converting = command == "convert-title" || command == "convert-gallery" ||
                            command == "convert-location" || command == "convert-scene";
    if (converting || command == "mod-scan") {
        // A texture mod installed over resources.assets:
        // told apart by the girls' atlas checksums; the game's own art from
        // resources.assets.bak when it's there.
        AtlasTable table;
        std::string table_text;
        if (!read_text("converter/data/girl_atlases.txt", &table_text) || !parse_atlas_table(table_text, &table, &error)) {
            std::fprintf(stderr, "can't read converter/data/girl_atlases.txt %s\n", error.c_str());
            return 1;
        }
        std::string dir = argv[2];
        if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
        AssetSet backup;
        bool has_backup = std::filesystem::exists(dir + "resources.assets.bak");
        if (has_backup) {
            const std::map<std::string, std::string> bak{{"resources.assets", "resources.assets.bak"}};
            if (!backup.open(argv[2], &error, &bak)) {
                std::fprintf(stderr, "resources.assets.bak: %s (not used)\n", error.c_str());
                has_backup = false;
            }
        }
        // The mod kept outside the game (--mod-assets): it is the installed
        // art; the game's art (its .bak, or else as installed) the original.
        AssetSet outside;
        const AssetSet* installed = &set;
        const AssetSet* original = has_backup ? &backup : nullptr;
        if (!mod_assets.empty()) {
            const std::map<std::string, std::string> sub{
                {"resources.assets", std::filesystem::absolute(mod_assets).generic_string()}};
            if (!outside.open(argv[2], &error, &sub)) {
                std::fprintf(stderr, "%s: %s\n", mod_assets.c_str(), error.c_str());
                return 1;
            }
            installed = &outside;
            if (!has_backup) original = &set;
            std::printf("texture mod: reading %s\n", mod_assets.c_str());
        }
        if (command == "mod-scan") {
            for (const AtlasTable::Atlas& a : table.atlases) {
                const std::uint32_t c = atlas_crc(*installed, a.file, a.path_id);
                std::printf("%-8s installed crc32=%08x", a.girl.c_str(), c);
                if (original) std::printf("  original crc32=%08x", atlas_crc(*original, a.file, a.path_id));
                // (the game's own: the installed one's build's, when it's any build's own)
                std::printf("  game's own crc32=%08x\n", a.own(c) ? c : a.original);
            }
            return 0;
        }
        const ModFound found = find_texture_mod(table, *installed, original);
        if (found.state != ModFound::State::None) {
            std::printf("texture mod: %s%s%s (%zu girls), %s\n", found.name.c_str(), found.author.empty() ? "" : " by ",
                         found.author.c_str(), found.changed.size(),
                         found.state == ModFound::State::Both ? "the game's own art kept too, both converted"
                                                              : "its art is the only art");
        }
        for (const std::string& n : found.notes) std::printf("texture mod: %s\n", n.c_str());
        return cmd_convert(found.state == ModFound::State::Both ? *original : *installed, command, argc, argv, found, *installed);
    }
    if (command == "unity-check") return cmd_check(set);
    if (command == "unity-resources") return cmd_resources(set, argc > 3 ? argv[3] : nullptr);
    if (command == "unity-find") return argc > 3 ? cmd_find(set, argv[3]) : usage();
    if (command == "convert-sounds") {
        // The game's audio as DSP-ADPCM sound packs.
        if (argc < 4) return usage();
        if (!convert_sounds(set, argv[3], argc > 4 ? argv[4] : "", &error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        return 0;
    }
    if (command == "unity-audio") return cmd_audio(set, argc > 3 ? argv[3] : nullptr, argc > 4 ? argv[4] : nullptr);

    if (command == "unity-script" && argc >= 4) {
        // Every MonoBehaviour running the named script, as "<file>:<pathID>"
        // (for studying an object's fields: unity-object on what it prints).
        for (int f = 0; f < set.file_count(); ++f) {
            for (const UnityObject& o : set.file(f).objects()) {
                if (o.class_id != unity_class::kMonoBehaviour) continue;
                ScriptRead s = read_mono_behaviour(set, {f, &o});
                if (s.script == argv[3]) std::printf("%s:%lld\n", set.file(f).name().c_str(), static_cast<long long>(o.path_id));
            }
        }
        return 0;
    }

    if (argc < 4) return usage();
    UnityRef ref = parse_ref(set, argv[3]);
    if (!ref.valid()) {
        std::fprintf(stderr, "no object %s\n", argv[3]);
        return 1;
    }
    if (command == "unity-object") {
        std::string json;
        if (!object_json(set, ref, &json)) {
            std::fprintf(stderr, "can't read %s\n", argv[3]);
            return 1;
        }
        std::printf("%s\n", json.c_str());
        return 0;
    }
    if (command == "unity-tree") {
        if (ref.object->class_id != unity_class::kGameObject) {
            std::fprintf(stderr, "%s isn't a GameObject\n", argv[3]);
            return 1;
        }
        std::string json = "[";
        tree_json(set, ref, "", true, &json);
        json += "\n]";
        std::printf("%s\n", json.c_str());
        return 0;
    }
    if (command == "unity-texture" && argc >= 5) return cmd_texture(set, ref, argv[4]);
    return usage();
}
