// Nectar entry point.
// Headless options: --frames N (stop after N frames; used by the smoke test).

#include "nectar/core/run.h"

#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    nectar::platform::Options options;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0) {
            options.max_frames = static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
        }
    }
    return nectar::core::run(options);
}
