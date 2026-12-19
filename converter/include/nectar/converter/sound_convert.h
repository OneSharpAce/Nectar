#pragma once
// The game's audio as sound packs: every AudioClip
// decoded from its Ogg Vorbis and encoded as DSP-ADPCM at its own rate.

#include "nectar/converter/unity_assets.h"

#include <string>
#include <vector>

namespace nectar::converter {

// An AudioClip's name and its Ogg Vorbis stream (the pages, exactly).
bool audio_clip_ogg(const AssetSet& set, const UnityRef& ref, std::string* name, std::vector<std::uint8_t>* ogg);

// Writes <out_dir>/sounds/{music/*.snd, voices/*.snd, sfx.snd}. `only`: when
// not empty, just the clips whose names contain it (a quick test set).
bool convert_sounds(const AssetSet& set, const std::string& out_dir, const std::string& only, std::string* error);

// A pack of 16-bit PCM clips (name, interleaved samples, channels, rate),
// encoded as DSP-ADPCM (nectar-convert pack-wavs).
struct PcmClip {
    std::string name;
    std::vector<std::int16_t> pcm;
    int channels = 1, rate = 0;
};
bool write_pcm_pack(const std::string& path, const std::vector<PcmClip>& clips, std::string* error);

} // namespace nectar::converter
