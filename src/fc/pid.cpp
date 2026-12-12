/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/pid.h"
#include "core/constants.h"
#include "core/math.h"
#include <algorithm>

namespace fs {

PidAxis::PidAxis()
    : p_(1), i_(0), d_(0), f_(0), iterm_(0), prev_target_(0), prev_gyro_(0) {}

void PidAxis::init(f32 p, f32 i, f32 d, f32 f, f32 d_lpf_hz, f32 sample_rate) {
    p_ = p; i_ = i; d_ = d; f_ = f;
    d_lpf_.init(sample_rate, d_lpf_hz);
    reset();
}

void PidAxis::reset() {
    iterm_ = 0.0f;
    prev_target_ = 0.0f;
    prev_gyro_ = 0.0f;
}

f32 PidAxis::update(f32 target_dps, f32 gyro_dps, f32 dt) {
    const f32 error = target_dps - gyro_dps;

    // BF: I += Ki * dt * error, itermLimit = 400
    iterm_ = clampf(iterm_ + i_ * error * dt, -400.0f, 400.0f);

    // BF: D работает по ГИРОСКОПУ (не по ошибке!), знак минус.
    const f32 raw_d = (dt > 0.0f) ? -(gyro_dps - prev_gyro_) / dt : 0.0f;
    prev_gyro_ = gyro_dps;
    const f32 dterm = d_ * d_lpf_.apply(raw_d);

    // BF feedforward: Kf * производная setpoint ( °/с² )
    const f32 ff = (dt > 0.0f) ? f_ * (target_dps - prev_target_) / dt : 0.0f;
    prev_target_ = target_dps;

    const f32 sum = p_ * error + iterm_ + dterm + ff;
    return clampf(sum, -BF_PIDSUM_LIMIT, BF_PIDSUM_LIMIT);
}

f32 PidAxis::iterm() const { return iterm_; }

} // namespace fs
