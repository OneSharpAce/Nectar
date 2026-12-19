#include "nectar/core/frame_stats.h"

namespace nectar::core {

void FrameStats::add(const FrameSample& sample) {
    samples_[next_] = sample;
    next_ = (next_ + 1) % kWindow;
    if (count_ < kWindow) ++count_;
}

FrameSummary FrameStats::summary() const {
    FrameSummary s;
    s.count = count_;
    if (count_ == 0) return s;
    float frame_sum = 0, cpu_sum = 0, gpu_sum = 0;
    int gpu_count = 0;
    for (int i = 0; i < count_; ++i) {
        const FrameSample& f = samples_[i];
        frame_sum += f.frame_ms;
        cpu_sum += f.cpu_ms;
        if (f.frame_ms > s.worst_frame) s.worst_frame = f.frame_ms;
        if (f.cpu_ms > s.worst_cpu) s.worst_cpu = f.cpu_ms;
        if (f.gpu_ms >= 0) {
            gpu_sum += f.gpu_ms;
            if (f.gpu_ms > s.worst_gpu) s.worst_gpu = f.gpu_ms;
            ++gpu_count;
        }
    }
    s.avg_frame = frame_sum / count_;
    s.avg_cpu = cpu_sum / count_;
    if (gpu_count) s.avg_gpu = gpu_sum / gpu_count;
    return s;
}

} // namespace nectar::core
