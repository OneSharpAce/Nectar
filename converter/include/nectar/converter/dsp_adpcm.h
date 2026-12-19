#pragma once
// DSP-ADPCM, the 3DS DSP's own compressed format (the "GC ADPCM" of
// Nintendo's BCSTM / BCWAV): 8-byte frames of 14 samples, each frame a
// header byte (predictor index << 4 | scale) and 14 signed nibbles; 8
// predictor pairs (11-bit fixed point) per channel. The DSP decodes it in
// hardware, so playing it costs no CPU.
//
// The encoder is Nectar's own: the predictor pairs are an 8-entry codebook
// of order-2 linear predictors fitted to the channel (frame by frame
// covariance, split and refined as LBG does, each frame's error normalised
// by its energy), then each frame tries every pair and scale and keeps the
// one with the least error against the decoded history.

#include <cstdint>
#include <vector>

namespace nectar::converter {

struct DspAdpcm {
    std::int16_t coefs[16] = {}; // 8 pairs: a1, a2 (x 2048)
    std::vector<std::uint8_t> data; // ceil(samples / 14) frames of 8 bytes
    std::uint32_t samples = 0;
    // The DSP's initial context: the first frame's header and history.
    std::uint8_t initial_ps = 0;
    std::int16_t hist1 = 0, hist2 = 0;
    // A loop's start context (for looping music): the frame header and
    // history at the loop's start sample, filled by encode for `loop_start`.
    std::uint8_t loop_ps = 0;
    std::int16_t loop_hist1 = 0, loop_hist2 = 0;
};

// One channel of 16-bit PCM.
DspAdpcm dsp_adpcm_encode(const std::int16_t* pcm, std::uint32_t count, std::uint32_t loop_start = 0);
// Back to PCM, as the DSP decodes it (for tests and listening comparisons).
std::vector<std::int16_t> dsp_adpcm_decode(const DspAdpcm& a);

} // namespace nectar::converter
