#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "fc/filters.h"
#include "fc/rc_curves.h"
#include "fc/mixer.h"
#include "fc/dshot.h"
#include "fc/pid.h"
#include "core/math.h"
#include "core/constants.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool near(f32 a, f32 b, f32 eps = 2e-4f) {
    return std::fabs(a - b) <= eps;
}

static void test_rc_curves() {
    CHECK(near(fc_rc_command(0.5f, 0.0f, 0.0f, 1.0f), 0.5f));
    CHECK(near(fc_rc_command(0.5f, 1.0f, 0.0f, 1.0f), 0.125f));
    // Betaflight ACTUAL: 70°/с в центре, 670°/с на полном стике;
    // при expo=0 кривая BF квадратичная: rate = 70x + 600x|x| (A2-13).
    CHECK(near(fc_actual_rate_dps(0.0f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), 0.0f));
    CHECK(near(fc_actual_rate_dps(1.0f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), 670.0f));
    CHECK(near(fc_actual_rate_dps(0.5f, BF_CENTER_RATE_DPS, BF_MAX_RATE_DPS, 0.0f), 185.0f));
}

static void test_mixer() {
    FCConfig c = fc_config_default();
    const f32 pid[3] = {0.5f, 0.0f, 0.0f};
    f32 out[4];
    fc_mix(c, pid, 0.4f, out);
    CHECK(near(out[0], -0.1f));
    CHECK(near(out[1], -0.1f));
    CHECK(near(out[2], 0.9f));
    CHECK(near(out[3], 0.9f));

    const f32 pid_yaw[3] = {0.0f, 0.0f, 0.5f};
    fc_mix(c, pid_yaw, 0.4f, out);
    CHECK(near(out[0], 0.9f) && near(out[3], -0.1f));
    c.props_out = 1;
    fc_mix(c, pid_yaw, 0.4f, out);
    CHECK(near(out[0], -0.1f) && near(out[3], 0.9f));
}

static void test_filter() {
    BiquadLPF f;
    f.init(1000.0f, 100.0f);
    f32 out_amp = 0.0f;
    for (u32 i = 0; i < 500; ++i) {
        const f32 x = sinf(2.0f * PI * 300.0f * i / 1000.0f);
        const f32 y = f.apply(x);
        if (i > 250) out_amp = std::max(out_amp, std::fabs(y));
    }
    CHECK(out_amp < 0.35f);
}

static void test_pid() {
    FCConfig c = fc_config_default();
    PidAxis p;
    p.init(c.p[0], c.i[0], c.d[0], c.f[0], c.dterm_lpf_hz, 1000.0f);
    f32 prev = 0.0f;
    for (u32 i = 0; i < 300; ++i) prev = p.update(100.0f, 0.0f, 0.001f);
    // I-term relax может чуть «отпускать» I после stabilize — требуем только
    // устойчивого положительного выхода и отсутствия насыщения.
    CHECK(prev > 1.0f);
    CHECK(prev <= BF_PIDSUM_LIMIT);
    p.reset();
    CHECK(near(p.update(0.0f, 0.0f, 0.001f), 0.0f));
}

static void test_fc_step() {
    fc_init(nullptr);
    FCInput in{};
    FCOutput out{};
    in.rc[0] = 0.4f;
    in.armed = 1;
    for (u32 i = 0; i < 4; ++i) in.rpm[i] = IDLE_TARGET_RPM;
    fc_step(&in, &out);
    for (u32 i = 0; i < 4; ++i) CHECK(out.motor[i] >= 0.02f);  // холостой ход
    CHECK((out.flags & 1) != 0);

    FCOutput out2{};
    fc_reset();
    fc_step(&in, &out2);
    for (u32 i = 0; i < 4; ++i) CHECK(out.motor[i] == out2.motor[i]);

    // DISARMED → моторы стоят
    in.armed = 0;
    fc_reset();
    fc_step(&in, &out);
    for (u32 i = 0; i < 4; ++i) CHECK(out.motor[i] == 0.0f);
    CHECK((out.flags & 1) == 0);

    // Стик yaw «вправо» → отрицательный pidsum (момент → камера вправо)
    fc_reset();
    in.armed = 1;
    in.rc[3] = 0.5f;
    FCOutput yaw_out{};
    fc_step(&in, &yaw_out);
    CHECK(yaw_out.pidsum[2] < 0.0f);
    CHECK(yaw_out.pidsum[0] > -1e-6f);

    CHECK(fc_dshot_clamp(-1.0f) == 0.0f);
    CHECK(fc_dshot_clamp(2.0f) == 1.0f);
}

int main() {
    test_rc_curves();
    test_mixer();
    test_filter();
    test_pid();
    test_fc_step();
    if (failures) {
        std::printf("test_fc: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_fc: PASS\n");
    return 0;
}
