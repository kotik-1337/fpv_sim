#pragma once
#include "fc/fc_api.h"
#include "fc/filters.h"

namespace fs {

// Betaflight 4.5 PID: вход и ошибка в °/с, выход уже в масштабе BF
// (pidSum LIMITED ±500), КНГИ задаются через BF_*_SCALE.
class PidAxis {
public:
    PidAxis();
    void init(f32 p, f32 i, f32 d, f32 f, f32 d_lpf_hz, f32 sample_rate,
              f32 iterm_relax_hz = 20.0f);
    void reset();
    f32 update(f32 target_dps, f32 gyro_dps, f32 dt);
    f32 iterm() const;
    void suppress_windup(f32 factor);   // анти-windup при насыщении миксера
    f32 last_p() const;
    f32 last_i() const;
    f32 last_d() const;
    f32 last_f() const;
private:
    f32 p_, i_, d_, f_;
    f32 iterm_, prev_target_, prev_gyro_;
    f32 last_p_, last_i_, last_d_, last_f_;
    BiquadLPF d_lpf_;
    BiquadLPF sp_lpf_;   // I-term relax: high-pass setpoint ─► подавление I на резких стиках
    BiquadLPF ff_lpf_;   // FF сглаживание (BF feedforward_smooth_factor)
};

} // namespace fs
