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
    CHECK(near(fc_rc_command(-0.5f, 0.0f, 0.0f, 1.0f), -0.5f));
    // expo=1 → кубическая кривая: 0.5³ = 0.125
    CHECK(near(fc_rc_command(0.5f, 1.0f, 0.0f, 1.0f), 0.125f));
    CHECK(near(fc_rc_command(1.0f, 1.0f, 0.0f, 1.0f), 1.0f));
    CHECK(fc_rc_command(2.0f, 0.0f, 0.0f, 1.0f) == 1.0f);   // clamp
}

static void test_mixer() {
    FCConfig c = fc_config_default();
    const f32 pid[3] = {1.0f, 0.0f, 0.0f};
    f32 out[4];
    fc_mix(c, pid, 0.5f, out);
    // roll → поднимаем левую сторону (M2,M3), опускаем правую (M0,M1)
    CHECK(near(out[0], -0.5f));
    CHECK(near(out[1], -0.5f));
    CHECK(near(out[2], 1.5f));
    CHECK(near(out[3], 1.5f));

    const f32 pid_yaw[3] = {0.0f, 0.0f, 1.0f};
    fc_mix(c, pid_yaw, 0.5f, out);
    CHECK(near(out[0], 1.5f) && near(out[3], -0.5f));

    c.props_out = 1;
    fc_mix(c, pid_yaw, 0.5f, out);
    CHECK(near(out[0], -0.5f) && near(out[3], 1.5f));   // знак йава перевернулся
}

static void test_filter() {
    BiquadLPF f;
    f.init(1000.0f, 20.0f);
    f32 in_amp = 0.0f, out_amp = 0.0f;
    for (u32 i = 0; i < 500; ++i) {
        const f32 x = sinf(2.0f * PI * 100.0f * i / 1000.0f);
        const f32 y = f.apply(x);
        if (i > 250) { in_amp = 1.0f; out_amp = std::max(out_amp, std::fabs(y)); }
    }
    CHECK(out_amp < 0.25f * in_amp);   // 100 Гц подавлен фильтром 20 Гц
}

static void test_pid() {
    PidAxis p;
    p.init(1.0f, 0.1f, 0.0f, 0.0f, 60.0f, 1000.0f);   // без D — проверяем чистый I
    f32 prev = p.update(1.0f, 0.0f, 0.0f, 0.001f);
    for (u32 i = 0; i < 100; ++i) {
        const f32 v = p.update(1.0f, 0.0f, 0.0f, 0.001f);
        CHECK(v >= prev - 1e-6f);   // I-составляющая увеличивает выход
        prev = v;
    }
    CHECK(prev > 1.0f);
    p.reset();
    CHECK(near(p.update(0.0f, 0.0f, 0.0f, 0.001f), 0.0f));
}

static void test_fc_step() {
    fc_init(nullptr);
    FCInput in{};
    FCOutput out{};
    in.rc[0] = 0.4f;
    in.tick = 0;
    fc_step(&in, &out);
    for (u32 i = 0; i < 4; ++i) CHECK(near(out.motor[i], 0.4f, 1e-3f));
    CHECK((out.flags & 1) != 0);
    CHECK(near(fc_get_rpm_estimate(0), 0.4f * OMEGA_MAX * 60.0f/(2.0f*PI), 1.0f));

    // детерминизм
    FCOutput out2{};
    fc_reset();
    fc_step(&in, &out2);
    for (u32 i = 0; i < 4; ++i) CHECK(out.motor[i] == out2.motor[i]);

    // Стик yaw «вправо» (rc[3]>0) даёт отрицательный pidsum → камера вправо
    fc_reset();
    FCInput yaw_in{};
    yaw_in.rc[0] = 0.4f;
    yaw_in.rc[3] = 0.5f;
    FCOutput yaw_out{};
    fc_step(&yaw_in, &yaw_out);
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
