// A2-09: регрессия «доедания»/отскока roll и pitch после возврата стика в центр.
// Сценарий на каждую ось: газ 0.5, стик 0 -> 0.5 -> 0 с рампой 2.5/с (как клавиатурный
// эмулятор), замер w.x/w.y и угла через 0.2/0.3/0.5/1.0/2.0 с после возврата стика.
// DoD (ASSIGNMENTS.md, A9-01 п.3): |w| <= 0.1 рад/с через 0.3 с после центра, как для yaw.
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

namespace {

struct Sample {
    f32 w;
    f32 angle;
    bool got;
};

// axis: 0 = roll (w.x), 1 = pitch (w.y).
void run_axis(u32 axis, const char* name) {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0, 0, 1}, Quat{1, 0, 0, 0});

    FCInput in{};
    in.armed = 1;
    in.rc[0] = 0.5f;               // газ 0.5 на весь сценарий
    FCOutput out{};

    // Таймлайн: 0..0.3 с раскрутка моторов, 0.3..0.8 с стик 0.5,
    // 0.8..1.0 с возврат в центр (рампа 2.5/с), далее замер.
    const f32 T_STICK_ON  = 0.3f;
    const f32 T_STICK_OFF = 0.8f;
    const f32 T_CENTER    = 1.0f;
    const f32 RAMP_PER_S  = 2.5f;
    const u32 TOTAL_TICKS = 3200;

    const f32 OFFS[] = {0.2f, 0.3f, 0.5f, 1.0f, 2.0f};
    const u32 N = sizeof(OFFS) / sizeof(OFFS[0]);
    Sample s[N] = {};
    f32 peak_rate = 0.0f;

    f32 stick = 0.0f;
    for (u32 tick = 0; tick < TOTAL_TICKS; ++tick) {
        const f32 t = tick * PHYS_DT;

        const f32 target = (t >= T_STICK_ON && t < T_STICK_OFF) ? 0.5f : 0.0f;
        const f32 mx = RAMP_PER_S * PHYS_DT;
        stick += clampf(target - stick, -mx, mx);
        in.rc[axis + 1] = stick;

        const BodyState& st = phys_state();
        in.gyro[0] = st.w.x; in.gyro[1] = st.w.y; in.gyro[2] = st.w.z;
        in.vbat = st.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = st.motor[m].rpm();
        in.tick = tick;
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        const BodyState& q = phys_state();
        const f32 w = (axis == 0) ? q.w.x : q.w.y;
        if (t >= T_STICK_ON && t < T_CENTER)
            peak_rate = (std::fabs(w) > peak_rate) ? std::fabs(w) : peak_rate;

        const Vec3 att = q_to_euler_deg(q.q);
        for (u32 i = 0; i < N; ++i) {
            if (!s[i].got && t >= T_CENTER + OFFS[i]) {
                s[i].w = w;
                s[i].angle = (axis == 0) ? att.x : att.y;
                s[i].got = true;
            }
        }
    }

    std::printf("[%s] peak |w| during stick hold: %.3f rad/s\n", name, peak_rate);
    for (u32 i = 0; i < N; ++i)
        std::printf("  +%.1f s after center: w=%+.3f rad/s  att=%+.1f deg%s\n",
                    OFFS[i], s[i].w, s[i].angle, s[i].got ? "" : "  [MISSED]");

    // Стимул реально разогнал дрон по оси (иначе тест ничего не проверяет).
    CHECK(peak_rate > 1.0f);

    // DoD: через 0.3 с после центра и позже скорость оси <= 0.1 рад/с.
    for (u32 i = 0; i < N; ++i) {
        CHECK(s[i].got);
        if (OFFS[i] >= 0.3f) {
            std::printf("  check %s +%.1f s: |w|=%.3f <= 0.100\n", name, OFFS[i],
                        std::fabs(s[i].w));
            CHECK(std::fabs(s[i].w) <= 0.1f);
        }
    }
}

} // namespace

int main() {
    run_axis(0, "roll");
    run_axis(1, "pitch");

    if (failures) {
        std::printf("test_rp_inertia: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_rp_inertia: PASS\n");
    return 0;
}
