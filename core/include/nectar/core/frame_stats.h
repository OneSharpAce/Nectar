#pragma once
// Rolling frame timings (last kWindow frames): average and worst.

namespace nectar::core {

struct FrameSample {
    float frame_ms; // time between frame starts
    float cpu_ms;   // CPU work in the frame (update + draw submission)
    float gpu_ms;   // GPU drawing time; negative when not measurable
};

struct FrameSummary {
    int count = 0;
    float avg_frame = 0, worst_frame = 0;
    float avg_cpu = 0, worst_cpu = 0;
    float avg_gpu = -1, worst_gpu = -1; // -1: no GPU figures in the window
};

class FrameStats {
public:
    static constexpr int kWindow = 60;

    void add(const FrameSample& sample);
    FrameSummary summary() const;

private:
    FrameSample samples_[kWindow] = {};
    int next_ = 0;
    int count_ = 0;
};

} // namespace nectar::core
