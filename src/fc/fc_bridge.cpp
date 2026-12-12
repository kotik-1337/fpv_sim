/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/pid.h"
#include "fc/filters.h"
#include "fc/rc_curves.h"
#include "fc/mixer.h"
#include "fc/dshot.h"
#include "core/constants.h"
#include "core/math.h"
#include <algorithm>

namespace fs {

namespace {
FCConfig g_cfg = fc_config_default();
PidAxis g_pid[3];
BiquadLPF g_gyro_lpf[3];
RpmNotchBank g_notch;
f32 g_idle_i = 0.0f;
bool g_was_armed = false;

void apply_config() {
    const f32 fs = 1.0f / FC_DT;
    for (u32 axis = 0; axis < 3; ++axis) {
        g_pid[axis].init(g_cfg.p[axis], g_cfg.i[axis], g_cfg.d[axis],
                         g_cfg.f[axis], g_cfg.dterm_lpf_hz, fs);
        g_gyro_lpf[axis].init(fs, g_cfg.gyro_lpf_hz);
    }
    g_notch.init(fs);
}

void clear_state() {
    for (u32 i = 0; i < 3; ++i) {
        g_pid[i].reset();
        g_gyro_lpf[i].init(1.0f / FC_DT, g_cfg.gyro_lpf_hz);
    }
    g_notch.reset();
    g_idle_i = 0.0f;
}
}

void fc_init(const FCConfig* cfg) {
    g_cfg = cfg ? *cfg : fc_config_default();
    apply_config();
    g_was_armed = false;
    clear_state();
}

void fc_reset() {
    clear_state();
    g_was_armed = false;
}

void fc_set_pid(const FCConfig* cfg) {
    if (!cfg) return;
    g_cfg = *cfg;
    apply_config();
}

void fc_step(const FCInput* in, FCOutput* out) {
    for (u32 i = 0; i < 4; ++i) out->motor[i] = 0.0f;
    for (u32 i = 0; i < 3; ++i) out->pidsum[i] = 0.0f;
    out->flags = 0;

    if (g_was_armed && !in->armed) clear_state();   // сброс I и фильтров при дизарме
    g_was_armed = in->armed != 0;

    const f32 throttle = clampf(in->rc[0], 0.0f, 1.0f);
    f32 rc[3];
    for (u32 a = 0; a < 3; ++a) rc[a] = clampf(in->rc[a + 1], -1.0f, 1.0f);

    // Gyro LPF (рад/с) → RPM dynamic notch (°/с), как в Betaflight.
    f32 gyro_dps[3];
    for (u32 axis = 0; axis < 3; ++axis) {
        const f32 g = g_gyro_lpf[axis].apply(in->gyro[axis]) * RAD2DEG;
        gyro_dps[axis] = g_notch.apply(axis, g, in->rpm);
    }

    for (u32 axis = 0; axis < 3; ++axis) {
        const f32 sign = (axis == 2) ? -1.0f : 1.0f;  // +Z — рыскание влево
        const f32 target = sign * fc_actual_rate_dps(rc[axis],
                                g_cfg.rc_center[axis], g_cfg.rates[axis],
                                g_cfg.rc_expo[axis]);
        const f32 raw = g_pid[axis].update(target, gyro_dps[axis], FC_DT);
        out->pidsum[axis] = raw / BF_MIXER_SCALING;   // ±0.5, как в BF mixer
    }

    fc_mix(g_cfg, out->pidsum, throttle, out->motor);

    if (!in->armed) {
        for (u32 i = 0; i < 4; ++i) out->motor[i] = 0.0f;  // DISARMED: моторы стоят
        return;
    }

    // Dynamic idle: удерживаем минимальные обороты ~1500 RPM.
    f32 min_rpm = in->rpm[0];
    for (u32 i = 1; i < 4; ++i) min_rpm = std::min(min_rpm, in->rpm[i]);
    const f32 err = IDLE_TARGET_RPM - min_rpm;
    g_idle_i = clampf(g_idle_i + err * 2.0e-6f, 0.0f, 0.08f);
    const f32 idle = clampf(0.05f + err * 8.0e-5f + g_idle_i, 0.02f, 0.15f);
    for (u32 i = 0; i < 4; ++i)
        out->motor[i] = fc_dshot_clamp(std::max(out->motor[i], idle));

    out->flags |= 1;   // ARMED
}

float fc_get_rpm_estimate(uint8_t motor) {
    if (motor >= 4) return 0.0f;
    // Пока без telemetry из ESC — оценка по последней команде.
    return 0.0f;
}

} // namespace fs

extern "C" void fc_init(const FCConfig* cfg) { fs::fc_init(cfg); }
extern "C" void fc_step(const FCInput* in, FCOutput* out) { fs::fc_step(in, out); }
extern "C" void fc_reset(void) { fs::fc_reset(); }
extern "C" void fc_set_pid(const FCConfig* cfg) { fs::fc_set_pid(cfg); }
extern "C" float fc_get_rpm_estimate(uint8_t motor) { return fs::fc_get_rpm_estimate(motor); }
