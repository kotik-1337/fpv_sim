#include "physics/physics.h"
#include "fc/mixer.h"
#include "fc/fc_config.h"
#include "fc/fc_api.h"
#include "fc/rc_curves.h"
#include "core/constants.h"
#include "core/constants.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static FCOutput command(f32 roll, f32 pitch, f32 yaw) {
    FCConfig c = fc_config_default();
    const f32 pid[3] = {roll, pitch, yaw};
    FCOutput out{};
    fc_mix(c, pid, HOVER_THROTTLE_REF, out.motor);
    return out;
}

static void spin(const FCOutput& fc, u32 steps) {
    for (u32 i = 0; i < steps; ++i) phys_step(fc, PHYS_DT);
}

static void test_closed_loop() {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    FCInput in{};
    FCOutput out{};
    in.rc[0] = 0.45f;
    in.rc[1] = 0.50f;                 // 50% roll
    in.armed = 1;
    for (u32 tick = 0; tick < 3000; ++tick) {
        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);
    }
    const f32 w_roll = phys_state().w.x;
    const f32 target_rad = fc_actual_rate_dps(0.5f, BF_CENTER_RATE_DPS,
                                              BF_MAX_RATE_DPS, 0.0f) * DEG2RAD;
    std::printf("  closed-loop roll: %.3f rad/s (target %.3f)\n",
                w_roll, target_rad);
    CHECK(std::fabs(w_roll) > 0.6f * target_rad);
    CHECK(std::fabs(w_roll) < 1.5f * target_rad);   // без «раскрутки» до 13+ рад/с

    in.rc[1] = 0.0f;
    for (u32 tick = 0; tick < 3000; ++tick) {
        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);
    }
    std::printf("  after release: w=%.3f\n", phys_state().w.x);
    CHECK(std::fabs(phys_state().w.x) < 1.0f);
}

int main() {
    FCConfig cfg = fc_config_default();

    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    spin(command(0.30f, 0.0f, 0.0f), 200);
    const BodyState& r = phys_state();
    std::printf("  roll:  w=(%.3f %.3f %.3f)\n", r.w.x, r.w.y, r.w.z);
    CHECK(r.w.x > 0.10f);                      // D (roll right) → +X
    CHECK(std::fabs(r.w.y) < 0.5f * r.w.x);
    CHECK(std::fabs(r.w.z) < 0.5f * r.w.x);

    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    spin(command(0.0f, 0.30f, 0.0f), 200);
    const BodyState& p = phys_state();
    std::printf("  pitch: w=(%.3f %.3f %.3f)\n", p.w.x, p.w.y, p.w.z);
    CHECK(p.w.y > 0.10f);                      // +pitch (W, нос вниз) → +Y
    CHECK(std::fabs(p.w.x) < 0.5f * p.w.y);

    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    spin(command(0.0f, 0.0f, 0.30f), 200);
    const BodyState& y = phys_state();
    std::printf("  yaw:   w=(%.3f %.3f %.3f)\n", y.w.x, y.w.y, y.w.z);
    CHECK(y.w.z > 0.05f);                      // E (yaw right) → +Z
    CHECK(std::fabs(y.w.x) < 0.5f * y.w.z);
    CHECK(std::fabs(y.w.y) < 0.5f * y.w.z);

    test_closed_loop();
    (void)cfg;
    if (failures) {
        std::printf("test_controls: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_controls: PASS\n");
    return 0;
}
