/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/fc_config.h"
#include "core/constants.h"

namespace fs {

// BF pid_init.c: Kf = FEEDFORWARD_SCALE * (F * 0.01f) — F задаётся в единицах
// конфигуратора BF (0..1000), поэтому нужен множитель 0.01 (A2-09).
constexpr f32 BF_FF_CONFIG_SCALE = 0.01f;

FCConfig fc_config_default() {
    FCConfig c{};
    // Betaflight 4.5 stock PID (pid.h): Roll 45/80/40 F120, Pitch 47/84/46 F125,
    // Yaw 45/80/0 F120. Гains уже переведены во внутренний масштаб BF.
    // Autotune 2026-12-13 (twitch-поиск по нашему планту): P40/I40/D30,
    // перерегулирование 1.00, bounce-back 0.00. BF-сток 45/80/40 давал возврат угла.
    // Yaw (A2-08): ось инерционная, PI «доедает» и отскакивает после центра стика,
    // поэтому включён BF use_integrated_yaw (pid.cpp) и рекомендованный BF тюн
    // P30/I0/D20 F60; D поднят до 25 для дополнительного демпфирования.
    // FF (A2-09): раньше F*BF_FF_SCALE без 0.01 — FF был в 100 раз больше BF,
    // упирался в кламп ±150 и на отпускании стика давал тормозной импульс,
    // который разгонял I-term в обратную сторону («доедание»/отскок R/P).
    c.p[0] = 40.0f * BF_PTERM_SCALE;  c.p[1] = 40.0f * BF_PTERM_SCALE;  c.p[2] = 30.0f * BF_PTERM_SCALE;
    c.i[0] = 40.0f * BF_ITERM_SCALE;  c.i[1] = 40.0f * BF_ITERM_SCALE;  c.i[2] = 0.0f * BF_ITERM_SCALE;
    c.d[0] = 30.0f * BF_DTERM_SCALE;  c.d[1] = 30.0f * BF_DTERM_SCALE;  c.d[2] = 25.0f * BF_DTERM_SCALE;
    c.f[0] = 120.0f * BF_FF_CONFIG_SCALE * BF_FF_SCALE;
    c.f[1] = 125.0f * BF_FF_CONFIG_SCALE * BF_FF_SCALE;
    c.f[2] = 60.0f  * BF_FF_CONFIG_SCALE * BF_FF_SCALE;
    c.gyro_lpf_hz = 100.0f;      // BF default / optimal
    c.dterm_lpf_hz = 110.0f;     // BF default DTERM LPF
    // Betaflight ACTUAL: 70°/с в центре, 670°/с на полном стике.
    c.rates[0] = BF_MAX_RATE_DPS; c.rates[1] = BF_MAX_RATE_DPS; c.rates[2] = BF_MAX_RATE_DPS;
    c.rc_expo[0] = 0.0f; c.rc_expo[1] = 0.0f; c.rc_expo[2] = 0.0f;
    c.rc_center[0] = BF_CENTER_RATE_DPS;
    c.rc_center[1] = BF_CENTER_RATE_DPS;
    c.rc_center[2] = BF_CENTER_RATE_DPS;
    c.motor_order[0] = 0; c.motor_order[1] = 1;
    c.motor_order[2] = 2; c.motor_order[3] = 3;
    c.props_out = 0;
    return c;
}

} // namespace fs
