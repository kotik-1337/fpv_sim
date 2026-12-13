// A6-09 / A9-01: регрессия «доедания» yaw после возврата стика в центр.
// Сценарий: газ 0.5, yaw стик 0 -> 0.5 -> 0 с рампой 2.5/с (как клавиатурный эмулятор).
// Замер w.z и att_yaw через 0.2/0.3/0.5/1.0/2.0 с после возврата стика.
// DoD (ASSIGNMENTS.md, P0): |w.z| <= 0.1 рад/с через 0.3 с после центра.
#include "fc/fc_api.h"
#include "fc/fc_config.h"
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
    phys_reset(Vec3{0, 0, 1}, Quat{1, 0, 0, 0});

    FCInput in{};
    in.armed = 1;
    in.rc[0] = 0.5f;               // газ 0.5 на весь сценарий
    FCOutput out{};

    // Таймлайн: 0..0.3 с раскрутка моторов, 0.3..0.8 с yaw-стик вправо,
    // 0.8..1.0 с возврат в центр (рампа 2.5/с), далее замер.
    const f32 T_STICK_ON  = 0.3f;
    const f32 T_STICK_OFF = 0.8f;   // с этого момента цель стика = 0, центр в ~1.0 с
    const f32 T_CENTER    = 1.0f;   // фактический момент возврата стика в 0
    const f32 RAMP_PER_S  = 2.5f;
    const u32 TOTAL_TICKS = 3200;

    // Точки замера после центра: 0.2/0.3(DoD)/0.5/1.0/2.0 с.
    // 0.3 с добавлен отдельно, потому что именно он зафиксирован в DoD.
    const f32 OFFS[] = {0.2f, 0.3f, 0.5f, 1.0f, 2.0f};
    const u32 N = sizeof(OFFS) / sizeof(OFFS[0]);
    f32 w_sample[N] = {0.0f};
    f32 yaw_sample[N] = {0.0f};
    bool got[N] = {false};

    f32 yaw_stick = 0.0f;
    f32 peak_yaw_rate = 0.0f;

    for (u32 tick = 0; tick < TOTAL_TICKS; ++tick) {
        const f32 t = tick * PHYS_DT;

        // Стик двигается с конечной скоростью (эмулятор клавиатуры).
        const f32 yaw_target = (t >= T_STICK_ON && t < T_STICK_OFF) ? 0.5f : 0.0f;
        const f32 mx = RAMP_PER_S * PHYS_DT;
        yaw_stick += clampf(yaw_target - yaw_stick, -mx, mx);
        in.rc[3] = yaw_stick;

        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        in.tick = tick;
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        const BodyState& q = phys_state();
        // Пик скорости по yaw за время реального отклонения стика (A2-13: после
        // центра мерится остаток, он мал по определению integrated yaw).
        if (t >= T_STICK_ON && t < T_CENTER)
            peak_yaw_rate = (std::fabs(q.w.z) > peak_yaw_rate) ? std::fabs(q.w.z) : peak_yaw_rate;

        for (u32 i = 0; i < N; ++i) {
            if (!got[i] && t >= T_CENTER + OFFS[i]) {
                w_sample[i] = q.w.z;
                yaw_sample[i] = q_to_euler_deg(q.q).z;
                got[i] = true;
            }
        }
    }

    std::printf("peak |w.z| during stick input: %.3f rad/s\n", peak_yaw_rate);
    for (u32 i = 0; i < N; ++i) {
        std::printf("  +%.1f s after center: w.z=%+.3f rad/s  att_yaw=%+.1f deg%s\n",
                    OFFS[i], w_sample[i], yaw_sample[i], got[i] ? "" : "  [MISSED]");
        CHECK(got[i]);
    }

    // Стимул реально разогнал дрон по yaw (иначе тест ничего не проверяет).
    CHECK(peak_yaw_rate > 1.0f);

    // DoD: через 0.3 с после центра и позже yaw-скорость <= 0.1 рад/с.
    for (u32 i = 0; i < N; ++i) {
        if (OFFS[i] >= 0.3f) {
            std::printf("  check +%.1f s: |w.z|=%.3f <= 0.100\n", OFFS[i], std::fabs(w_sample[i]));
            CHECK(std::fabs(w_sample[i]) <= 0.1f);
        }
    }

    if (failures) {
        std::printf("test_yaw_inertia: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_yaw_inertia: PASS\n");
    return 0;
}
