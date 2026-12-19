// ease-dump: Nectar's easing values for the rows of a tweencapture CSV
// ("ease,time,overshoot,period,value"), written in the same format, for
// tools/verify-t4.py to compare with HOTween's.
//
//   ease-dump <in.csv> <out.csv>

#include "nectar/core/ease.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: ease-dump <in.csv> <out.csv>\n");
        return 2;
    }
    std::FILE* in = std::fopen(argv[1], "rb");
    std::FILE* out = std::fopen(argv[2], "wb");
    if (!in || !out) {
        std::fprintf(stderr, "can't open files\n");
        return 1;
    }
    char line[256];
    std::fgets(line, sizeof line, in); // header
    std::fputs("ease,time,overshoot,period,value\n", out);
    int rows = 0;
    while (std::fgets(line, sizeof line, in)) {
        int e = 0;
        float t = 0, overshoot = 0, period = 0, value = 0;
        if (std::sscanf(line, "%d,%f,%f,%f,%f", &e, &t, &overshoot, &period, &value) != 5) continue;
        if (e < 0 || e >= static_cast<int>(nectar::core::Ease::Count)) continue;
        const float v = nectar::core::ease(static_cast<nectar::core::Ease>(e), t, 1.0f, overshoot, period);
        std::fprintf(out, "%d,%.9g,%.9g,%.9g,%.9g\n", e, t, overshoot, period, v);
        ++rows;
    }
    std::fclose(in);
    std::fclose(out);
    std::printf("%d rows\n", rows);
    return 0;
}
