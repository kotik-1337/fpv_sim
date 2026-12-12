#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/rc_curves.h"
#include "physics/physics.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});

    FCInput in{};
    in.armed = 1;
    FCOutput out{};
    f32 prev_motor[4] = {0,0,0,0};
    f32 worst_step = 0.0f;
    u32 worst_tick = 0;
    u32 worst_axis = 0;

    // Скрипт: 0..0.3s газ, 0.3..1.0s полёт вперёд, 1.0..1.6s roll,
    // 1.6..2.2s yaw, 2.2..2.8s разворот (roll+yaw).
    const u32 total = 3000;
    f32 r[4] = {0,0,0,0};
    for (u32 tick = 0; tick < total; ++tick) {
        const f32 t = tick * PHYS_DT;
        // Реальные стики двигаются с конечной скоростью (эмулятор ~2.5/с)
        f32 target[4] = {0.5f,
            (t > 1.0f && t < 1.6f) ? 0.5f : (t > 2.2f ? 0.7f : 0.0f),
            (t > 0.3f && t < 1.0f) ? 0.35f : 0.0f,
            (t > 1.6f) ? 0.5f : 0.0f};
        for (u32 a = 0; a < 4; ++a) {
            const f32 d = target[a] - r[a];
            const f32 mx = 2.5f * PHYS_DT;
            r[a] += clampf(d, -mx, mx);
            in.rc[a] = r[a];
        }

        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        in.tick = tick;
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        if (tick % 300 == 0) {
            f32 P[3], I[3], D[3], F[3];
            fc_debug_terms(P, I, D, F);
            std::printf("  tick %u rcR=%.2f wR=%.2f P=%.0f I=%.0f D=%.0f pid=%.3f\n",
                        tick, in.rc[1], s.w.x, P[0], I[0], D[0], out.pidsum[0]);
        }
        for (u32 m = 0; m < 4; ++m) {
            const f32 d = std::fabs(out.motor[m] - prev_motor[m]);
            if (d > worst_step) { worst_step = d; worst_tick = tick; worst_axis = m; }
            prev_motor[m] = out.motor[m];
        }
        if (tick % 200 == 0) {
            const BodyState& q = phys_state();
            std::printf("t=%.2f rc=(%.2f %.2f %.2f %.2f) w=(%.2f %.2f %.2f) "
                        "motor=(%.3f %.3f %.3f %.3f)\n",
                        t, in.rc[0], in.rc[1], in.rc[2], in.rc[3],
                        q.w.x, q.w.y, q.w.z,
                        out.motor[0], out.motor[1], out.motor[2], out.motor[3]);
        }
    }
    std::printf("WORST motor step: %.4f at tick %u (motor %u)\n",
                worst_step, worst_tick, worst_axis);
    CHECK(worst_step < 0.12f);   // REAL: мотор не может скакнуть на 0.12 за 1 мс
    if (failures) {
        std::printf("test_dynamic: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_dynamic: PASS\n");
    return 0;
}
