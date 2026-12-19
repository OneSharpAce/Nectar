#include "nectar/core/debug_overlay.h"

#include <cstdio>

namespace nectar::core {
namespace {

constexpr float kMiB = 1024.0f * 1024.0f;
constexpr float kLineHeight = 11.0f;

float mib(std::uint32_t bytes) { return bytes / kMiB; }

} // namespace

int format_overlay(const OverlayData& d, char (*lines)[kOverlayLineLength]) {
    int n = 0;
    const char* cpu = !d.new_model ? "268MHz" : (d.fast_cpu ? "804MHz" : "268MHz");
    std::snprintf(lines[n++], kOverlayLineLength, "Nectar %s  %s %s %s  top %s", d.version,
                  d.platform, d.new_model ? "New" : "Old", cpu, d.top_wide ? "800px" : "400px");

    const FrameSummary& f = d.frames;
    float fps = f.avg_frame > 0 ? 1000.0f / f.avg_frame : 0;
    std::snprintf(lines[n++], kOverlayLineLength, "frame %.2f avg %.2f worst ms (%.1f fps)",
                  f.avg_frame, f.worst_frame, fps);
    if (f.avg_gpu >= 0) {
        std::snprintf(lines[n++], kOverlayLineLength, "cpu %.2f / %.2f  gpu %.2f / %.2f ms",
                      f.avg_cpu, f.worst_cpu, f.avg_gpu, f.worst_gpu);
    } else {
        std::snprintf(lines[n++], kOverlayLineLength, "cpu %.2f / %.2f  gpu n/a", f.avg_cpu,
                      f.worst_cpu);
    }

    const platform::MemoryStats& m = d.memory;
    if (m.heap_size) {
        std::snprintf(lines[n++], kOverlayLineLength,
                      "heap %.1f/%.1f  linear free %.1f/%.1f  vram free %.1f MB",
                      mib(m.heap_used), mib(m.heap_size), mib(m.linear_free),
                      mib(m.linear_size), mib(m.vram_free));
    } else {
        std::snprintf(lines[n++], kOverlayLineLength, "memory n/a");
    }
    std::snprintf(lines[n++], kOverlayLineLength, "%s", d.status ? d.status : "");
    std::snprintf(lines[n++], kOverlayLineLength, "> %s", d.event ? d.event : "");
    return n;
}

void draw_overlay(gfx::Screen screen, const char (*lines)[kOverlayLineLength], int count) {
    float w = gfx::screen_width(screen);
    gfx::fill_rect(0, 0, w, 4 + count * kLineHeight, {0, 0, 0, 170});
    for (int i = 0; i < count; ++i) {
        gfx::draw_text(3, 2 + i * kLineHeight, 10, {255, 255, 255, 255}, lines[i]);
    }
}

} // namespace nectar::core
