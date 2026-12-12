/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/pid.h"
#include "core/math.h"
#include <algorithm>

namespace fs {

PidAxis::PidAxis()
    : p_(1), i_(0), d_(0), f_(0), iterm_(0), prev_error_(0) {}

void PidAxis::init(f32 p, f32 i, f32 d, f32 f, f32 d_lpf_hz, f32 sample_rate) {
    p_ = p; i_ = i; d_ = d; f_ = f;
    d_lpf_.init(sample_rate, d_lpf_hz);
    reset();
}

void PidAxis::reset() {
    iterm_ = 0.0f;
    prev_error_ = 0.0f;
}

f32 PidAxis::update(f32 target, f32 measured, f32 rc_delta, f32 dt) {
    const f32 error = target - measured;

    iterm_ += i_ * error * dt;
    iterm_ = clampf(iterm_, -1.0f, 1.0f);   // anti-windup

    const f32 derivative = (dt > 0.0f) ? (error - prev_error_) / dt : 0.0f;
    prev_error_ = error;
    const f32 dterm = d_lpf_.apply(d_ * derivative);

    const f32 ff = f_ * rc_delta / std::max(dt, 1e-4f);
    return p_ * error + iterm_ + dterm + ff;
}

} // namespace fs
