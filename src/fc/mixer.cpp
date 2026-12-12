/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/mixer.h"
#include "core/math.h"

namespace fs {

void fc_mix(const FCConfig& cfg, const f32 pidsum[3], f32 throttle, f32 out[4]) {
    // QUADX, четвёрки с нулевой суммой по строке (collective не меняется).
    // Раскладка (X вперёд, Y влево, Z вверх):
    // M0=(+A,-A) FR, M1=(-A,-A) RR, M2=(-A,+A) RL, M3=(+A,+A) FL.
    // τ_x = A(-T0-T1+T2+T3), τ_y = A(-T0+T1+T2-T3).
    const f32 mix[3][4] = {
        {-1.0f, -1.0f, +1.0f, +1.0f},   // roll  → τ_x
        {-1.0f, +1.0f, +1.0f, -1.0f},   // pitch → τ_y
        {+1.0f, -1.0f, +1.0f, -1.0f}    // yaw   → τ_z (реактивный момент)
    };
    const f32 yaw_sign = cfg.props_out ? -1.0f : 1.0f;
    for (u32 i = 0; i < 4; ++i) {
        const u32 m = cfg.motor_order[i] & 3u;
        f32 v = throttle
              + pidsum[0] * mix[0][m]
              + pidsum[1] * mix[1][m]
              + pidsum[2] * mix[2][m] * yaw_sign;
        out[i] = v;
    }
}

} // namespace fs
