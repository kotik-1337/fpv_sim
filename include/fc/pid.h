#pragma once
#include "fc/fc_api.h"
#include "fc/filters.h"

namespace fs {

// Один ось PID с feedforward и защитой from integral windup.
class PidAxis {
public:
    PidAxis();
    void init(f32 p, f32 i, f32 d, f32 f, f32 d_lpf_hz, f32 sample_rate);
    void reset();
    f32 update(f32 target, f32 measured, f32 rc_delta, f32 dt);
private:
    f32 p_, i_, d_, f_;
    f32 iterm_, prev_error_;
    BiquadLPF d_lpf_;
};

} // namespace fs
