#include "nectar/converter/sound_convert.h"

#include "nectar/converter/container_writer.h"
#include "nectar/converter/dsp_adpcm.h"
#include "nectar/converter/voice_edits.h"
#include "nectar/formats/sound.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <thread>

namespace nectar::converter {
namespace {

namespace fmt = nectar::formats;

// HuniePop's 12 girls (their first names, lower case): their clips
// start with it ("kyanna_question_9").
const char* const kGirls[] = {"tiffany", "aiko", "kyanna", "audrey", "lola", "nikki",
                              "jessie", "beli", "kyu", "momo", "celeste", "venus"};

std::string pack_of(const std::string& name) {
    if (name.rfind("huniepop_ost_", 0) == 0) return "music/" + name;
    const std::size_t us = name.find('_');
    const std::string first = name.substr(0, us);
    for (const char* g : kGirls) {
        if (first == g) return std::string("voices/") + g;
    }
    return "sfx";
}

struct Clip {
    std::string name, pack;
    std::vector<std::uint8_t> ogg;
    // Encoded:
    bool ok = false;
    std::string error;
    std::uint32_t rate = 0, samples = 0;
    int channels = 0;
    bool loops = false;
    std::vector<DspAdpcm> chans;
    // Kyu's lines said for the 3DS (voice_edits.h): this in place of its Ogg.
    std::vector<std::int16_t> edited;
};

void encode_clip(Clip* c) {
    if (!c->edited.empty()) {
        // (Cut together from her clips: 44.1 kHz mono.)
        c->rate = 44100;
        c->samples = static_cast<std::uint32_t>(c->edited.size());
        c->channels = 1;
        c->loops = false;
        c->chans.push_back(dsp_adpcm_encode(c->edited.data(), c->samples, 0));
        c->edited.clear();
        c->edited.shrink_to_fit();
        c->ogg.clear();
        c->ok = true;
        return;
    }
    int channels = 0, rate = 0;
    short* pcm = nullptr;
    const int n = stb_vorbis_decode_memory(c->ogg.data(), static_cast<int>(c->ogg.size()), &channels, &rate, &pcm);
    if (n <= 0 || !pcm || channels < 1 || channels > 2) {
        c->error = "can't decode its Ogg Vorbis";
        std::free(pcm);
        return;
    }
    c->rate = static_cast<std::uint32_t>(rate);
    c->samples = static_cast<std::uint32_t>(n);
    c->channels = channels;
    c->loops = c->pack.rfind("music/", 0) == 0; // the PC plays music with loop: true
    std::vector<std::int16_t> one(static_cast<std::size_t>(n));
    for (int ch = 0; ch < channels; ++ch) {
        for (int i = 0; i < n; ++i) one[static_cast<std::size_t>(i)] = pcm[static_cast<std::size_t>(i) * channels + ch];
        c->chans.push_back(dsp_adpcm_encode(one.data(), c->samples, 0));
    }
    std::free(pcm);
    c->ogg.clear();
    c->ogg.shrink_to_fit();
    c->ok = true;
}

bool write_pack(const std::string& path, std::vector<Clip*> clips, std::string* error) {
    std::sort(clips.begin(), clips.end(), [](const Clip* a, const Clip* b) {
        return fmt::name_hash(a->name.c_str()) < fmt::name_hash(b->name.c_str());
    });
    ContainerWriter w;
    std::vector<fmt::SoundClip> table;
    std::vector<fmt::SoundChannel> chans;
    std::vector<std::uint8_t> data, names;
    for (const Clip* c : clips) {
        while (data.size() % 32) data.push_back(0);
        fmt::SoundClip sc{};
        sc.name_str = static_cast<std::uint32_t>(names.size());
        names.insert(names.end(), c->name.begin(), c->name.end());
        names.push_back(0);
        sc.name_hash = fmt::name_hash(c->name.c_str());
        sc.rate = c->rate;
        sc.samples = c->samples;
        sc.loop_start = 0;
        sc.channels = static_cast<std::uint16_t>(c->channels);
        sc.flags = c->loops ? fmt::kSoundLoops : 0;
        sc.first_channel = static_cast<std::uint32_t>(chans.size());
        sc.data_offset = static_cast<std::uint32_t>(data.size());
        table.push_back(sc);
        for (const DspAdpcm& a : c->chans) {
            fmt::SoundChannel ch{};
            std::memcpy(ch.coefs, a.coefs, sizeof ch.coefs);
            ch.ps = a.initial_ps;
            ch.hist1 = a.hist1;
            ch.hist2 = a.hist2;
            ch.loop_ps = a.loop_ps;
            ch.loop_hist1 = a.loop_hist1;
            ch.loop_hist2 = a.loop_hist2;
            chans.push_back(ch);
        }
        // The channels' blocks taking turns.
        const std::size_t bytes = c->chans[0].data.size();
        for (std::size_t at = 0; at < bytes; at += fmt::kSoundBlockBytes) {
            const std::size_t len = std::min<std::size_t>(fmt::kSoundBlockBytes, bytes - at);
            for (const DspAdpcm& a : c->chans) data.insert(data.end(), a.data.begin() + static_cast<std::ptrdiff_t>(at),
                                                           a.data.begin() + static_cast<std::ptrdiff_t>(at + len));
        }
    }
    w.add_section(fmt::kSectionClipNames, std::move(names));
    w.add_array(fmt::kSectionClips, table);
    w.add_array(fmt::kSectionChannels, chans);
    w.add_section(fmt::kSectionSoundData, std::move(data));
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    if (!w.write(path, fmt::kKindSound, fmt::kSoundVersion, 0)) {
        *error = "can't write " + path;
        return false;
    }
    return true;
}

} // namespace

bool audio_clip_ogg(const AssetSet& set, const UnityRef& ref, std::string* name, std::vector<std::uint8_t>* ogg) {
    std::vector<std::uint8_t> b;
    if (!ref.object || ref.object->class_id != 83 || !set.read(ref, &b) || b.size() < 8) return false;
    auto u32 = [&](std::size_t at) -> std::uint32_t {
        return at + 4 <= b.size() ? static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16 |
                                                              static_cast<std::uint32_t>(b[at + 3]) << 24)
                                  : 0;
    };
    const std::uint32_t len = u32(0);
    if (len > 256 || 4 + len > b.size()) return false;
    name->assign(reinterpret_cast<const char*>(&b[4]), len);
    const std::uint8_t kOgg[4] = {'O', 'g', 'g', 'S'};
    const auto first = std::search(b.begin(), b.end(), kOgg, kOgg + 4);
    if (first == b.end()) return false;
    // The pages in order; the stream ends with the last whole one.
    std::size_t at = static_cast<std::size_t>(first - b.begin()), start = at, end = at;
    while (at + 27 <= b.size() && std::memcmp(&b[at], kOgg, 4) == 0) {
        const int segments = b[at + 26];
        if (at + 27 + static_cast<std::size_t>(segments) > b.size()) break;
        std::size_t body = 0;
        for (int s = 0; s < segments; ++s) body += b[at + 27 + static_cast<std::size_t>(s)];
        const std::size_t next = at + 27 + static_cast<std::size_t>(segments) + body;
        if (next > b.size()) break;
        end = at = next;
    }
    if (end == start) return false;
    ogg->assign(b.begin() + static_cast<std::ptrdiff_t>(start), b.begin() + static_cast<std::ptrdiff_t>(end));
    return true;
}

bool write_pcm_pack(const std::string& path, const std::vector<PcmClip>& pcm, std::string* error) {
    std::vector<Clip> clips(pcm.size());
    std::vector<Clip*> list;
    for (std::size_t k = 0; k < pcm.size(); ++k) {
        const PcmClip& p = pcm[k];
        Clip& c = clips[k];
        c.name = p.name;
        c.rate = static_cast<std::uint32_t>(p.rate);
        c.channels = p.channels;
        c.samples = static_cast<std::uint32_t>(p.pcm.size() / static_cast<std::size_t>(p.channels));
        std::vector<std::int16_t> one(c.samples);
        for (int ch = 0; ch < p.channels; ++ch) {
            for (std::uint32_t i = 0; i < c.samples; ++i) one[i] = p.pcm[static_cast<std::size_t>(i) * static_cast<std::size_t>(p.channels) + static_cast<std::size_t>(ch)];
            c.chans.push_back(dsp_adpcm_encode(one.data(), c.samples, 0));
        }
        c.ok = true;
        list.push_back(&c);
    }
    return write_pack(path, list, error);
}

bool convert_sounds(const AssetSet& set, const std::string& out_dir, const std::string& only, std::string* error) {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<Clip> clips;
    std::map<std::string, int> seen;
    std::map<std::string, std::vector<std::uint8_t>> edit_oggs; // the clips Kyu's edited lines read
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != 83) continue;
            Clip c;
            if (!audio_clip_ogg(set, {f, &o}, &c.name, &c.ogg)) {
                std::printf("sounds: %s:%d has no Ogg stream (skipped)\n", set.file(f).name().c_str(), o.path_id);
                continue;
            }
            const std::vector<std::string>& sources = voice_edit_sources();
            if (!edit_oggs.count(c.name) && std::find(sources.begin(), sources.end(), c.name) != sources.end()) edit_oggs[c.name] = c.ogg;
            if (!only.empty() && c.name.find(only) == std::string::npos) continue;
            if (seen.count(c.name)) {
                std::printf("sounds: %s twice (the first kept)\n", c.name.c_str());
                continue;
            }
            seen[c.name] = 1;
            c.pack = pack_of(c.name);
            clips.push_back(std::move(c));
        }
    }
    // Kyu's two HunieBee lines said for the 3DS (voice_edits.h), from her own
    // clips decoded here; when one can't be made, the PC's take is kept.
    {
        std::map<std::string, MonoPcm> sources;
        for (const auto& [name, ogg] : edit_oggs) {
            int channels = 0, rate = 0;
            short* pcm = nullptr;
            const int n = stb_vorbis_decode_memory(ogg.data(), static_cast<int>(ogg.size()), &channels, &rate, &pcm);
            if (n > 0 && pcm && channels == 1) {
                MonoPcm& m = sources[name];
                m.rate = rate;
                m.samples.resize(static_cast<std::size_t>(n));
                for (int i = 0; i < n; ++i) m.samples[static_cast<std::size_t>(i)] = pcm[i] / 32768.0f;
            }
            std::free(pcm);
        }
        for (Clip& c : clips) {
            if (!is_edited_voice(c.name)) continue;
            std::string why;
            if (edit_voice(c.name, sources, &c.edited, &why)) {
                std::printf("sounds: %s said for the 3DS (%.2f s)\n", c.name.c_str(), static_cast<double>(c.edited.size()) / 44100);
            } else {
                c.edited.clear();
                std::printf("sounds: %s kept as the PC's (%s)\n", c.name.c_str(), why.c_str());
            }
        }
    }
    // Decode and encode on every core: each clip on its own.
    std::atomic<std::size_t> next{0};
    unsigned threads = std::thread::hardware_concurrency();
    threads = threads ? threads : 4;
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) {
        pool.emplace_back([&] {
            for (std::size_t i; (i = next++) < clips.size();) encode_clip(&clips[i]);
        });
    }
    for (std::thread& t : pool) t.join();

    std::map<std::string, std::vector<Clip*>> packs;
    int failed = 0;
    double seconds = 0;
    for (Clip& c : clips) {
        if (!c.ok) {
            std::printf("sounds: %s: %s (skipped)\n", c.name.c_str(), c.error.c_str());
            ++failed;
            continue;
        }
        seconds += static_cast<double>(c.samples) / c.rate;
        packs[c.pack].push_back(&c);
    }
    std::uintmax_t bytes = 0;
    for (auto& [pack, list] : packs) {
        const std::string path = out_dir + "/sounds/" + pack + ".snd";
        if (!write_pack(path, list, error)) return false;
        bytes += std::filesystem::file_size(path);
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("sounds: %zu clips (%.1f minutes) in %zu packs, %.1f MB, %d skipped, in %.0f s on %u threads\n",
                clips.size() - static_cast<std::size_t>(failed), seconds / 60, packs.size(),
                static_cast<double>(bytes) / 1048576.0, failed, took, threads);
    return true;
}

} // namespace nectar::converter
