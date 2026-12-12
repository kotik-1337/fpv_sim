#include "sim/autotune.h"
#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/rc_curves.h"
#include "physics/physics.h"
#include "core/constants.h"
#include <algorithm>
#include <cmath>

namespace fs {

namespace {

struct Score { f32 value, p, d, over, bounce; };

Score evaluate_axis(u32 axis, const FCConfig& base, f32 Pc, f32 Dc) {
    FCConfig c = base;
    c.p[axis] = Pc * BF_PTERM_SCALE;
    c.i[axis] = Pc * BF_ITERM_SCALE;    // BF AutoTune: rate I = rate P
    c.d[axis] = Dc * BF_DTERM_SCALE;
    c.f[axis] = 0.0f;
    fc_set_pid(&c);

    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCInput in{};
    in.armed = 1;
    in.rc[0] = 0.45f;
    FCOutput out{};
    const f32 target = fc_actual_rate_dps(0.30f, BF_CENTER_RATE_DPS,
                                          BF_MAX_RATE_DPS, 0.0f) * DEG2RAD;
    f32 peak = 0.0f, after = 0.0f;
    for (u32 tick = 0; tick < 1200; ++tick) {
        for (u32 a = 1; a < 4; ++a) in.rc[a] = 0.0f;
        if (tick > 200 && tick < 600) in.rc[axis + 1] = 0.30f;
        const BodyState& s = phys_state();
        for (u32 a = 0; a < 3; ++a)
            in.gyro[a] = (a == 0) ? s.w.x : ((a == 1) ? s.w.y : s.w.z);
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        fc_step(&in, &out);
        phys_step(out, PHYS_DT);
        const f32 w_axis = (axis == 0) ? s.w.x : ((axis == 1) ? s.w.y : -s.w.z);
        if (tick > 200 && tick < 600) peak = std::max(peak, w_axis);
        if (tick >= 600) after = std::min(after, w_axis);   // знак важен: ловим отскок
    }
    const f32 over = peak / std::max(target, 1e-3f);
    const f32 bounce = std::max(0.0f, -after) / std::max(peak, 1e-3f);
    return {std::fabs(over - 1.0f) + 2.0f * bounce, Pc, Dc, over, bounce};
}

} // namespace

AutoTuneResult autotune_run() {
    FCConfig base;
    fc_get_config(&base);
    const BodyState saved = phys_state();

    AutoTuneResult r{};
    r.ok = true;
    for (u32 axis = 0; axis < 3; ++axis) {
        Score best{1e9f, 0, 0, 0, 0};
        for (f32 Pc = 20.0f; Pc <= 45.0f; Pc += 5.0f)
            for (f32 Dc = 10.0f; Dc <= 60.0f; Dc += 10.0f) {
                const Score s = evaluate_axis(axis, base, Pc, Dc);
                if (s.value < best.value) best = s;
            }
        r.p[axis] = best.p;
        r.i[axis] = best.p;
        r.d[axis] = best.d;
        if (best.value > 0.20f) r.ok = false;
    }

    FCConfig tuned = base;
    for (u32 axis = 0; axis < 3; ++axis) {
        tuned.p[axis] = r.p[axis] * BF_PTERM_SCALE;
        tuned.i[axis] = r.i[axis] * BF_ITERM_SCALE;
        tuned.d[axis] = r.d[axis] * BF_DTERM_SCALE;
        tuned.f[axis] = base.f[axis];
    }
    fc_set_pid(&tuned);
    phys_reset(saved.p, saved.q);
    return r;
}

} // namespace fs
