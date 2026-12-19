#pragma once
// Kyu's two HunieBee lines in the opening's part 4, said for the 3DS
// (Nectar's own change from the PC): cut
// together from her own recordings in the player's copy of the game, so
// nothing of hers ships with Nectar. The HunieBee line's right-click says
// "press X", and the tab line's top of the screen says "bottom". Each
// recipe is times in her clips (seconds; 44.1 kHz mono, as all of hers are).

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nectar::converter {

// A clip decoded: mono samples (-1..1) at rate.
struct MonoPcm {
    int rate = 0;
    std::vector<float> samples;
};

// The clips the edits read (the lines' own and the words they borrow).
const std::vector<std::string>& voice_edit_sources();

// Whether a clip is one the edits rewrite.
bool is_edited_voice(const std::string& clip);

// The edited line from the decoded sources; false (with why) when a source is
// missing or not 44.1 kHz mono: the PC's take is kept then.
bool edit_voice(const std::string& clip, const std::map<std::string, MonoPcm>& sources, std::vector<std::int16_t>* out,
                std::string* why);

// How much longer the edited line is than the PC's take (seconds): its
// voice length in scenes.txt (the scene converter reads the PC's length).
double voice_edit_length_change(const std::string& clip);

} // namespace nectar::converter
