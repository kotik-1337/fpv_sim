/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/fc_config.h"

namespace fs {

FCConfig fc_config_default() {
    FCConfig c{};
    c.p[0] = 1.0f;  c.p[1] = 1.0f;  c.p[2] = 0.6f;
    c.i[0] = 0.08f; c.i[1] = 0.08f; c.i[2] = 0.03f;
    c.d[0] = 0.02f; c.d[1] = 0.02f; c.d[2] = 0.0f;
    c.f[0] = 0.15f; c.f[1] = 0.15f; c.f[2] = 0.05f;
    c.gyro_lpf_hz = 80.0f;
    c.dterm_lpf_hz = 60.0f;
    c.rates[0] = 0.8f; c.rates[1] = 0.8f; c.rates[2] = 0.6f;
    c.rc_expo[0] = 0.2f; c.rc_expo[1] = 0.2f; c.rc_expo[2] = 0.2f;
    c.rc_center[0] = 0.0f; c.rc_center[1] = 0.0f; c.rc_center[2] = 0.0f;
    c.motor_order[0] = 0; c.motor_order[1] = 1;
    c.motor_order[2] = 2; c.motor_order[3] = 3;
    c.props_out = 0;
    return c;
}

} // namespace fs
