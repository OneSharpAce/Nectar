#pragma once
// Sound packs: clips as DSP-ADPCM at their own
// rate, for the 3DS DSP to decode. Shared by the converter (writes) and the
// runtime (reads the index in place, the audio by offset).

#include "nectar/formats/container.h"

#include <cstdint>

namespace nectar::formats {

constexpr std::uint32_t kKindSound = fourcc("SND ");
constexpr std::uint16_t kSoundVersion = 1;
constexpr std::uint32_t kSectionClips = fourcc("CLIP");
// The clips' names, each ending in a 0 (the container's STR goes after DATA,
// and only what comes before DATA is read).
constexpr std::uint32_t kSectionClipNames = fourcc("NAME");
constexpr std::uint32_t kSectionChannels = fourcc("CHAN");
constexpr std::uint32_t kSectionSoundData = fourcc("DATA"); // always the last section

// A clip's channels are stored in blocks of this many bytes each, taking
// turns (channel 0's first block, channel 1's first, channel 0's second...),
// so one read streams every channel; a block is whole 8-byte frames (14
// samples each). A clip's last blocks are shorter, the same for each channel.
constexpr std::uint32_t kSoundBlockBytes = 0x2000; // 1024 frames, 14,336 samples
constexpr std::uint32_t kAdpcmFrameBytes = 8;
constexpr std::uint32_t kAdpcmFrameSamples = 14;

enum SoundClipFlags : std::uint16_t {
    kSoundLoops = 1, // music: plays again from loop_start at the end
};

struct SoundClip { // 32 bytes, sorted by name_hash
    std::uint32_t name_str;   // the game's AudioClip name: its offset in NAME
    std::uint32_t name_hash;  // name_hash() of it
    std::uint32_t rate;       // Hz (the game's own: 44,100 or 48,000)
    std::uint32_t samples;    // per channel
    std::uint32_t loop_start; // sample (0 for the game's music: it loops whole)
    std::uint16_t channels;   // 1 or 2
    std::uint16_t flags;      // SoundClipFlags
    std::uint32_t first_channel; // its first SoundChannel
    std::uint32_t data_offset;   // from the DATA section's start; 32-byte aligned
};
static_assert(sizeof(SoundClip) == 32, "SoundClip layout");

struct SoundChannel { // 48 bytes: what the DSP needs to start (and loop) it
    std::int16_t coefs[16]; // 8 predictor pairs, x 2048
    std::uint16_t ps;       // the first frame's header byte
    std::int16_t hist1, hist2;
    std::uint16_t loop_ps;  // at loop_start
    std::int16_t loop_hist1, loop_hist2;
    std::uint32_t reserved;
};
static_assert(sizeof(SoundChannel) == 48, "SoundChannel layout");

// Bytes of one channel's ADPCM for a clip of `samples`.
constexpr std::uint32_t adpcm_bytes(std::uint32_t samples) {
    return (samples + kAdpcmFrameSamples - 1) / kAdpcmFrameSamples * kAdpcmFrameBytes;
}

} // namespace nectar::formats
