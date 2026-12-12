#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/rc_curves.h"
#include "physics/physics.h"
#include "core/constants.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

using namespace fs;

struct Result { f32 P, D, overshoot, bounce, score; };

static Result evaluate(f32 Pc, f32 Dc) {
    FCConfig c = fc_config_default();
    c.p[0] = Pc * BF_PTERM_SCALE;
    c.i[0] = Pc * BF_ITERM_SCALE;     // BF autotune: rate I = rate P
    c.d[0] = Dc * BF_DTERM_SCALE;
    c.f[0] = 0.0f;
    fc_set_pid(&c);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCInput in{};
    in.armed = 1;
    in.rc[0] = 0.45f;
    FCOutput out{};
    const f32 target = fc_actual_rate_dps(0.30f, BF_CENTER_RATE_DPS,
                                          BF_MAX_RATE_DPS, 0.0f) * DEG2RAD;
    f32 peak = 0.0f, min_after = 0.0f;
    for (u32 tick = 0; tick < 1500; ++tick) {
        in.rc[1] = (tick > 200 && tick < 600) ? 0.30f : 0.0f;
        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        fc_step(&in, &out);
        phys_step(out, PHYS_DT);
        if (tick > 200 && tick < 600) peak = std::max(peak, s.w.x);
        if (tick >= 600) min_after = std::min(min_after, s.w.x);
    }
    const f32 overshoot = peak / target;
    const f32 bounce = std::fabs(min_after) / std::max(peak, 1e-3f);
    return {Pc, Dc, overshoot, bounce, std::fabs(overshoot-1.0f) + bounce*2.0f};
}

int main() {
    Result best{0,0,0,0,1e9f};
    for (f32 Pc = 10.0f; Pc <= 45.0f; Pc += 5.0f)
        for (f32 Dc = 10.0f; Dc <= 70.0f; Dc += 10.0f) {
            const Result r = evaluate(Pc, Dc);
            if (r.score < best.score) best = r;
            if (r.score < 0.35f)
                std::printf("P=%4.0f D=%4.0f over=%.2f bounce=%.2f score=%.3f\n",
                            Pc, Dc, r.overshoot, r.bounce, r.score);
        }
    std::printf("BEST P=%.0f D=%.0f over=%.3f bounce=%.3f score=%.3f\n",
                best.P, best.D, best.overshoot, best.bounce, best.score);
    return 0;
}
