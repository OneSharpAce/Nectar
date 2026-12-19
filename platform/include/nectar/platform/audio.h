#pragma once
// Sound output: DSP-ADPCM clips played
// by the 3DS DSP, which decodes them and resamples each from its own rate to
// its 32,728 Hz output, so playing costs no CPU. Up to 24 DSP channels; a
// stereo clip takes two.
//   3DS:      ndsp (needs the DSP firmware, sdmc:/3ds/dspfirm.cdc; without it
//             everything here is silent and says so in the log)
//   headless: nothing is heard; voices last as long as their clips would

#include <cstddef>
#include <cstdint>

namespace nectar::audio {

// What the DSP needs to start a channel (and to start it again at a loop).
struct AdpcmStart {
    std::int16_t coefs[16]; // 8 predictor pairs, x 2048
    std::uint16_t ps;       // the first frame's header byte
    std::int16_t hist1, hist2;
    std::uint16_t loop_ps;  // at the loop start (sample 0 for the game's music)
    std::int16_t loop_hist1, loop_hist2;
};

struct Clip {
    std::uint32_t rate = 0;
    std::uint32_t samples = 0; // per channel
    int channels = 1;          // 1 or 2
    bool loops = false;        // from the start again at the end
    AdpcmStart start[2] = {};
};

bool init();
void shutdown();
bool available(); // false: no DSP firmware; every call does nothing

// Memory the DSP can read (the 3DS's linear heap). Clip data played from
// memory must be here.
void* alloc(std::size_t bytes);
void free(void* p);

// A playing clip: -1 for none (nothing free, or no sound).
using Voice = int;

// A clip held in memory: each channel's ADPCM whole (data[c], in alloc'd
// memory; kept until it stops). Volume 0 .. 1 (the PC's AudioSource.volume).
Voice play(const Clip& clip, const std::uint8_t* const data[2], float volume);

// A clip streamed from a file (music, voice lines): its channels' blocks
// taking turns from `offset` (formats/sound.h), read on a thread of its own
// (from the first block) so the game never waits for the SD card.
Voice play_stream(const Clip& clip, const char* path, std::uint32_t offset, float volume);

void set_volume(Voice v, float volume);
void stop(Voice v);
bool playing(Voice v);
// Held where it is, or on again (as the PC pauses and resumes a sound: a voice
// line waits while the phone is open).
void set_paused(Voice v, bool paused);

} // namespace nectar::audio
