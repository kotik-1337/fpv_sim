/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/pid.h"
#include "core/constants.h"
#include "core/math.h"
#include "fc/rc_curves.h"
#include <algorithm>

namespace fs {

namespace {
// BF use_integrated_yaw (pid.c) для yaw:
//   Sum += pidSum * dT * 100;
//   Sum -= Sum * integrated_yaw_relax / 100000 * dT / 0.000125;
// 100      — перевод pidSum в моторные единицы за секунду;
// 100000   — нормировка параметра integrated_yaw_relax (0..255);
// 0.000125 — опорный период BF (8 кГц), к которому нормирована утечка.
constexpr f32 IY_SUM_SCALE = 100.0f;
constexpr f32 IY_RELAX_SCALE = 100000.0f;
constexpr f32 IY_REF_DT = 0.000125f;
// Yaw этого симулятора инерционен и почти без аэродинамического демпфирования,
// поэтому быстрая утечка (255) лучше гасит момент после остановки.
constexpr f32 IY_RELAX = 255.0f;
}

PidAxis::PidAxis()
    : p_(1), i_(0), d_(0), f_(0), iterm_(0), prev_target_(0), prev_gyro_(0),
      last_p_(0), last_i_(0), last_d_(0), last_f_(0), yaw_sum_(0.0f), is_yaw_(false) {}

void PidAxis::init(f32 p, f32 i, f32 d, f32 f, f32 d_lpf_hz, f32 sample_rate,
                   f32 iterm_relax_hz, bool is_yaw) {
    p_ = p; i_ = i; d_ = d; f_ = f;
    is_yaw_ = is_yaw;
    d_lpf_.init(sample_rate, d_lpf_hz);
    sp_lpf_.init(sample_rate, iterm_relax_hz);
    ff_lpf_.init(sample_rate, 15.0f);
    reset();
}

void PidAxis::reset() {
    iterm_ = 0.0f;
    prev_target_ = 0.0f;
    prev_gyro_ = 0.0f;
    yaw_sum_ = 0.0f;
}

f32 PidAxis::update(f32 target_dps, f32 gyro_dps, f32 dt, f32 iterm_windup) {
    const f32 error = target_dps - gyro_dps;

    // BF I-term relax: при быстром движении стика (setpoint high-pass > 40 °/с)
    // душим накопление I — иначе после отпускания стик «возвращает» угол.
    const f32 sp_lpf = sp_lpf_.apply(target_dps);
    const f32 sp_hpf = std::fabs(target_dps - sp_lpf);
    const f32 relax = clampf(1.0f - sp_hpf / 40.0f, 0.0f, 1.0f);

    iterm_ = clampf(iterm_ + i_ * error * dt * relax * iterm_windup, -400.0f, 400.0f);

    // BF: D работает по ГИРОСКОПУ (не по ошибке!), знак минус.
    const f32 raw_d = (dt > 0.0f) ? -(gyro_dps - prev_gyro_) / dt : 0.0f;
    prev_gyro_ = gyro_dps;
    const f32 dterm = d_ * d_lpf_.apply(raw_d);

    // BF feedforward: Kf * сглаженная производная setpoint.
    // Без LPF отпускание стика даёт огромный отрицательный импульс → «отскок».
    const f32 speed = (dt > 0.0f) ? (target_dps - prev_target_) / dt : 0.0f;
    prev_target_ = target_dps;
    const f32 ff_raw = f_ * ff_lpf_.apply(speed);
    // feedforward_transition: у центра стика FF душится (как в BF).
    const f32 transition = clampf(std::fabs(target_dps) / (0.15f * FC_MAX_RATE), 0.0f, 1.0f);
    const f32 ff = clampf(ff_raw * transition, -150.0f, 150.0f);

    last_p_ = p_ * error;
    last_i_ = iterm_;
    last_d_ = dterm;
    last_f_ = ff;
    f32 sum = last_p_ + last_i_ + last_d_ + last_f_;
    if (is_yaw_) {
        // BF use_integrated_yaw: выход yaw = leaky-интеграл pidSum. На инерционной
        // оси это убирает «доедание»/отскок (P ведёт себя как D, I как P).
        yaw_sum_ += sum * dt * IY_SUM_SCALE;
        yaw_sum_ -= yaw_sum_ * (IY_RELAX / IY_RELAX_SCALE) * dt / IY_REF_DT;
        sum = yaw_sum_;
    }
    return clampf(sum, -BF_PIDSUM_LIMIT, BF_PIDSUM_LIMIT);
}

f32 PidAxis::iterm() const { return iterm_; }
f32 PidAxis::last_p() const { return last_p_; }
f32 PidAxis::last_i() const { return last_i_; }
f32 PidAxis::last_d() const { return last_d_; }
f32 PidAxis::last_f() const { return last_f_; }

} // namespace fs
