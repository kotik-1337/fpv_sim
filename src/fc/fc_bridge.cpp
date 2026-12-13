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
#include "config/drone_profile.h"
#include <algorithm>

namespace fs {

namespace {
FCConfig g_cfg = fc_config_default();
PidAxis g_pid[3];
BiquadLPF g_gyro_lpf[3];
BiquadLPF g_rc_lpf[3];   // RC smoothing (BF: setpoint cutoff ~30 Гц)
RpmNotchBank g_notch;
f32 g_idle_i = 0.0f;
f32 g_prev_motor[4] = {0,0,0,0};
f32 g_mix_range = 0.0f;   // BF motorMixRange с прошлого шага (для dynCi); 0 = нет данных
bool g_was_armed = false;

void apply_config() {
    const f32 fs = 1.0f / FC_DT;
    for (u32 axis = 0; axis < 3; ++axis) {
        g_pid[axis].init(g_cfg.p[axis], g_cfg.i[axis], g_cfg.d[axis],
                         g_cfg.f[axis], g_cfg.dterm_lpf_hz, fs,
                         // BF iterm_relax = RP по умолчанию: yaw без relax.
                         (axis == 2) ? 0.0f : 20.0f,
                         axis == 2);
        g_gyro_lpf[axis].init(fs, g_cfg.gyro_lpf_hz);
        g_rc_lpf[axis].init(fs, 30.0f);
    }
    g_notch.init(fs);
}

void clear_state() {
    for (u32 i = 0; i < 3; ++i) {
        g_pid[i].reset();
        g_gyro_lpf[i].init(1.0f / FC_DT, g_cfg.gyro_lpf_hz);
        g_rc_lpf[i].init(1.0f / FC_DT, 30.0f);
    }
    g_notch.reset();
    g_idle_i = 0.0f;
    g_mix_range = 0.0f;
    for (u32 i = 0; i < 4; ++i) g_prev_motor[i] = 0.0f;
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

void fc_get_config(FCConfig* cfg) { if (cfg) *cfg = g_cfg; }

void fc_step(const FCInput* in, FCOutput* out) {
    if (!in || !out) return;   // BUG-10
    for (u32 i = 0; i < 4; ++i) out->motor[i] = 0.0f;
    for (u32 i = 0; i < 3; ++i) out->pidsum[i] = 0.0f;
    out->flags = 0;

    if (g_was_armed && !in->armed) clear_state();   // сброс I и фильтров при дизарме
    g_was_armed = in->armed != 0;

    const f32 throttle = clampf(in->rc[0], 0.0f, 1.0f);
    f32 rc[3];
    for (u32 a = 0; a < 3; ++a)
        rc[a] = g_rc_lpf[a].apply(clampf(in->rc[a + 1], -1.0f, 1.0f));

    // Gyro LPF (рад/с) → RPM dynamic notch (°/с), как в Betaflight.
    f32 gyro_dps[3];
    for (u32 axis = 0; axis < 3; ++axis) {
        const f32 g = g_gyro_lpf[axis].apply(in->gyro[axis]) * RAD2DEG;
        gyro_dps[axis] = clampf(g_notch.apply(axis, g, in->rpm), -2000.0f, 2000.0f);
    }

    // BF dynCi (itermWindupPointPercent = 85): душим накопление I
    // пропорционально дифференциалу миксера с прошлого шага.
    const f32 dyn_ci = clampf((1.0f - g_mix_range) * (100.0f / 85.0f), 0.0f, 1.0f);

    for (u32 axis = 0; axis < 3; ++axis) {
        const f32 sign = (axis == 2) ? -1.0f : 1.0f;  // +Z — рыскание влево
        const f32 target = sign * fc_actual_rate_dps(rc[axis],
                                g_cfg.rc_center[axis], g_cfg.rates[axis],
                                g_cfg.rc_expo[axis]);
        const f32 raw = g_pid[axis].update(target, gyro_dps[axis], FC_DT, dyn_ci);
        out->pidsum[axis] = raw / BF_MIXER_SCALING;   // ±0.5, как в BF mixer
    }

    fc_mix(g_cfg, out->pidsum, throttle, out->motor);

    // motorMixRange для dynCi следующего шага (BF mixer range, моторы 0..1).
    f32 mix_min = 1.0f, mix_max = 0.0f;
    for (u32 i = 0; i < 4; ++i) {
        const f32 m = clampf(out->motor[i], 0.0f, 1.0f);
        mix_min = std::min(mix_min, m);
        mix_max = std::max(mix_max, m);
    }
    g_mix_range = mix_max - mix_min;

    if (!in->armed) {
        for (u32 i = 0; i < 4; ++i) {
            out->motor[i] = 0.0f;   // DISARMED: моторы стоят
            g_prev_motor[i] = 0.0f;
        }
        return;
    }

    // Dynamic idle: удерживаем минимальные обороты ~1500 RPM.
    f32 min_rpm = in->rpm[0];
    for (u32 i = 1; i < 4; ++i) min_rpm = std::min(min_rpm, in->rpm[i]);
    const f32 err = drone_profile_current().idle_rpm - min_rpm;
    g_idle_i = clampf(g_idle_i + err * 2.0e-6f, 0.0f, 0.08f);
    const f32 idle = clampf(0.05f + err * 8.0e-5f + g_idle_i, 0.02f, 0.15f);
    for (u32 i = 0; i < 4; ++i) {
        f32 v = fc_dshot_clamp(std::max(out->motor[i], idle));
        // Ограничение скорости команды: реальный мотор/ESC не меняет тягу мгновенно.
        v = clampf(v, g_prev_motor[i] - MOTOR_SLEW, g_prev_motor[i] + MOTOR_SLEW);
        g_prev_motor[i] = v;
        out->motor[i] = v;
    }

    out->flags |= 1;   // ARMED
}

void fc_debug_terms(f32* p, f32* i, f32* d, f32* f) {
    for (u32 a = 0; a < 3; ++a) {
        p[a] = g_pid[a].last_p();
        i[a] = g_pid[a].last_i();
        d[a] = g_pid[a].last_d();
        f[a] = g_pid[a].last_f();
    }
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
extern "C" void fc_get_config(FCConfig* cfg) { fs::fc_get_config(cfg); }
extern "C" float fc_get_rpm_estimate(uint8_t motor) { return fs::fc_get_rpm_estimate(motor); }
extern "C" void fc_debug_terms(float p[3], float i[3], float d[3], float f[3]) {
    fs::fc_debug_terms(p, i, d, f);
}
