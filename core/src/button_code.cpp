#include "nectar/core/button_code.h"

#include "nectar/platform/input.h"

namespace nectar::core {
namespace {

constexpr unsigned kCode[kButtonCodeLength] = {input::kUp,   input::kUp,    input::kDown, input::kDown,
                                               input::kLeft, input::kRight, input::kLeft, input::kRight,
                                               input::kB,    input::kA};

} // namespace

unsigned button_code_key(int index) {
    return index >= 0 && index < kButtonCodeLength ? kCode[index] : 0;
}

int button_code_step(int matched, unsigned key) {
    if (matched < 0 || matched >= kButtonCodeLength) matched = 0;
    if (kCode[matched] == key) return matched + 1;
    // The longest start of the code that the presses end with: j keys, the
    // last of them this one, the others the last j-1 already matched.
    for (int j = matched; j >= 1; --j) {
        if (kCode[j - 1] != key) continue;
        bool ok = true;
        for (int t = 0; t < j - 1 && ok; ++t) ok = kCode[t] == kCode[matched - j + 1 + t];
        if (ok) return j;
    }
    return 0;
}

} // namespace nectar::core
