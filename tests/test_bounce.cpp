#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "physics/physics.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    FCInput in{}; in.armed = 1; in.rc[0] = 0.9f;   // высокий газ: проверяем насыщение миксера
    FCOutput out{};
    f32 roll = 0.0f, peak_roll = 0.0f;
    f32 trace[8] = {0};
    u32 ti = 0;

    for (u32 tick = 0; tick < 6000; ++tick) {
        const f32 t = tick * PHYS_DT;
        // как клавиатура: рамп 2.5/с, держим 0.3 с, отпускаем
        f32 target = 0.0f;
        if (t > 0.5f && t < 0.9f) target = 0.5f;
        const f32 d = target - roll;
        const f32 mx = 2.5f * PHYS_DT;
        roll += clampf(d, -mx, mx);
        in.rc[1] = roll;

        const BodyState& s = phys_state();
        for (u32 a = 0; a < 3; ++a)
            in.gyro[a] = (a==0)?s.w.x:((a==1)?s.w.y:s.w.z);
        in.vbat = s.vbat;
        for (u32 m=0;m<4;++m) in.rpm[m] = s.motor[m].rpm();
        fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        const f32 att_roll = q_to_euler_deg(phys_state().q).x;
        if (t > 0.5f && t < 1.5f) peak_roll = std::max(peak_roll, std::fabs(att_roll));
        if (t > 1.5f && ti < 8 && (tick % 500 == 0)) trace[ti++] = att_roll;
    }
    std::printf("peak roll=%.1f deg; after release:", peak_roll);
    for (u32 i=0;i<ti;++i) std::printf(" %+.1f", trace[i]);
    std::printf("\n");
    CHECK(peak_roll > 10.0f);
    // Главная проверка: угол НЕ возвращается назад через ноль
    for (u32 i=0;i<ti;++i) CHECK(trace[i] > 0.25f * peak_roll);

    if (failures) { std::printf("test_bounce: FAILED (%d)\n", failures); return 1; }
    std::printf("test_bounce: PASS\n");
    return 0;
}
