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

namespace fs {

namespace {
FCConfig g_cfg = fc_config_default();
PidAxis g_pid[3];
BiquadLPF g_gyro_lpf[3];
f32 g_prev_rc[4] = {0,0,0,0};
f32 g_last_motor[4] = {0,0,0,0};

void apply_config() {
    for (u32 axis = 0; axis < 3; ++axis) {
        g_pid[axis].init(g_cfg.p[axis], g_cfg.i[axis], g_cfg.d[axis],
                         g_cfg.f[axis], g_cfg.dterm_lpf_hz,
                         1.0f / FC_DT);
        g_gyro_lpf[axis].init(1.0f / FC_DT, g_cfg.gyro_lpf_hz);
    }
}
}

void fc_init(const FCConfig* cfg) {
    if (cfg) g_cfg = *cfg;
    else g_cfg = fc_config_default();
    apply_config();
    fc_reset();
}

void fc_reset() {
    for (u32 i = 0; i < 3; ++i) {
        g_pid[i].reset();
        g_gyro_lpf[i].init(1.0f / FC_DT, g_cfg.gyro_lpf_hz);
    }
    for (u32 i = 0; i < 4; ++i) g_prev_rc[i] = 0.0f;
    for (u32 i = 0; i < 4; ++i) g_last_motor[i] = 0.0f;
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

    f32 rc[4];
    for (u32 i = 0; i < 4; ++i) {
        const u32 a = (i == 0) ? 0 : i - 1;
        rc[i] = fc_rc_command(in->rc[i], g_cfg.rc_expo[a],
                              g_cfg.rc_center[a], g_cfg.rates[a]);
    }

    f32 gyro_filt[3];
    for (u32 axis = 0; axis < 3; ++axis)
        gyro_filt[axis] = g_gyro_lpf[axis].apply(in->gyro[axis]);

    for (u32 axis = 0; axis < 3; ++axis) {
        // Работаем в нормированных единицах [-1,1]: target — стик, gyro —
        // угловая скорость, делённая на FC_MAX_RATE. Иначе Kp=1 даёт pidsum=8
        // и моторы полностью насыщаются — дрон «дергается».
        // Положительный момент вокруг +Z (вверх) поворачивает дрон ВЛЕВО,
        // поэтому стик «вправо» (rc>0) должен давать отрицательный target по yaw.
        const f32 sign = (axis == 2) ? -1.0f : 1.0f;
        const f32 target = sign * rc[axis + 1];
        const f32 gyro_norm = gyro_filt[axis] / FC_MAX_RATE;
        const f32 rc_delta = sign * (rc[axis + 1] - g_prev_rc[axis + 1]);
        g_prev_rc[axis + 1] = rc[axis + 1];
        out->pidsum[axis] = clampf(g_pid[axis].update(target, gyro_norm,
                                                      rc_delta, FC_DT),
                                   -1.0f, 1.0f);
    }

    const f32 throttle = clampf(in->rc[0], 0.0f, 1.0f);
    fc_mix(g_cfg, out->pidsum, throttle, out->motor);
    for (u32 i = 0; i < 4; ++i) {
        out->motor[i] = fc_dshot_clamp(out->motor[i]);
        g_last_motor[i] = out->motor[i];
    }
    if (throttle > 0.01f) out->flags |= 1;   // ARMED
}

float fc_get_rpm_estimate(uint8_t motor) {
    if (motor >= 4) return 0.0f;
    const f32 rad_s = g_last_motor[motor] * OMEGA_MAX;
    return rad_s * 60.0f / (2.0f * PI);
}

} // namespace fs

// C ABI (extern "C") — определения вне namespace fs
extern "C" void fc_init(const FCConfig* cfg) { fs::fc_init(cfg); }
extern "C" void fc_step(const FCInput* in, FCOutput* out) { fs::fc_step(in, out); }
extern "C" void fc_reset(void) { fs::fc_reset(); }
extern "C" void fc_set_pid(const FCConfig* cfg) { fs::fc_set_pid(cfg); }
extern "C" float fc_get_rpm_estimate(uint8_t motor) { return fs::fc_get_rpm_estimate(motor); }
