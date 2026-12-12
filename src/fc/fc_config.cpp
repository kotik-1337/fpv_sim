/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/fc_config.h"
#include "core/constants.h"

namespace fs {

FCConfig fc_config_default() {
    FCConfig c{};
    // Betaflight 4.5 stock PID (pid.h): Roll 45/80/40 F120, Pitch 47/84/46 F125,
    // Yaw 45/80/0 F120. Гains уже переведены во внутренний масштаб BF.
    c.p[0] = 45.0f * BF_PTERM_SCALE;  c.p[1] = 47.0f * BF_PTERM_SCALE;  c.p[2] = 45.0f * BF_PTERM_SCALE;
    c.i[0] = 80.0f * BF_ITERM_SCALE;  c.i[1] = 84.0f * BF_ITERM_SCALE;  c.i[2] = 80.0f * BF_ITERM_SCALE;
    c.d[0] = 15.0f * BF_DTERM_SCALE;  c.d[1] = 17.0f * BF_DTERM_SCALE;  c.d[2] = 0.0f;   // снижено сBF 40/46 — наш плант более резкий
    c.f[0] = 120.0f * BF_FF_SCALE;    c.f[1] = 125.0f * BF_FF_SCALE;    c.f[2] = 120.0f * BF_FF_SCALE;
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
