// A2-13: parity рейтов с Betaflight 4.5.1 (реальные исходники).
//
// Эталон BF 4.5.1, src/main/fc/rc.c applyActualRates():
//   float expof = rcExpo / 100;
//   expof = rcCommandfAbs * (power5(rcCommandf) * expof + rcCommandf * (1 - expof));
//   const float centerSensitivity = rcRates * 10;
//   const float stickMovement = MAX(0, rates * 10 - centerSensitivity);
//   const float angleRate = rcCommandf * centerSensitivity + stickMovement * expof;
//
// Дефолты BF 4.5.1 (src/main/fc/controlrate_profile.c, pgResetFn_controlRateProfiles):
//   rates_type = RATES_TYPE_ACTUAL, rcRates = 7, rates = 67, rcExpo = 0
//   => center = 70 °/с, max = 670 °/с.
//
// Golden-числа ниже посчитаны по формуле BF вручную (double), НЕ сняты с нашей
// реализации: при expo=0 rate = 70x + 600x|x|, при expo=0.5:
//   expof = |x| * (x^5 * 0.5 + x * 0.5), rate = 70x + 600 * expof.
#include "fc/fc_config.h"
#include "fc/rc_curves.h"
#include "core/constants.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Сетка стика -1.0 … +1.0, 21 точка.
static const f32 STICKS[21] = {
    -1.0f, -0.9f, -0.8f, -0.7f, -0.6f, -0.5f, -0.4f, -0.3f, -0.2f, -0.1f, 0.0f,
     0.1f,  0.2f,  0.3f,  0.4f,  0.5f,  0.6f,  0.7f,  0.8f,  0.9f, 1.0f,
};

// BF ACTUAL rcRate=7 / rate=67 / expo=0: rate = 70x + 600x|x|.
static const f32 GOLDEN_EXPO0[21] = {
    -670.0f, -549.0f, -440.0f, -343.0f, -258.0f, -185.0f, -124.0f, -75.0f, -38.0f, -13.0f, 0.0f,
      13.0f,   38.0f,  75.0f,  124.0f,  185.0f,  258.0f,  343.0f, 440.0f, 549.0f, 670.0f,
};

// BF ACTUAL expo=0.5 (точечно): {-1, -0.5, 0.25, 0.5, 1}.
static const f32 EXPO_HALF_STICKS[5] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f};
static const f32 EXPO_HALF_GOLDEN[5] = {
    -670.0f, -114.6875f, 36.3232421875f, 114.6875f, 670.0f,
};

// Допуск DoD: < 1% от эталона, в центре (эталон 0) — < 0.5 °/с.
static bool within_tol(f32 got, f32 expected) {
    const f32 d = std::fabs(got - expected);
    return (expected == 0.0f) ? (d < 0.5f) : (d < 0.01f * std::fabs(expected));
}

static void test_actual_grid() {
    const FCConfig c = fc_config_default();
    f32 max_abs = 0.0f, max_pct = 0.0f;
    for (u32 axis = 0; axis < 3; ++axis) {
        for (u32 i = 0; i < 21; ++i) {
            const f32 got = fc_actual_rate_dps(STICKS[i], c.rc_center[axis],
                                              c.rates[axis], c.rc_expo[axis]);
            const f32 exp = GOLDEN_EXPO0[i];
            const f32 d = std::fabs(got - exp);
            max_abs = std::max(max_abs, d);
            if (exp != 0.0f) max_pct = std::max(max_pct, 100.0f * d / std::fabs(exp));
            if (!within_tol(got, exp)) {
                std::printf("FAIL axis=%u x=%+.1f got=%9.3f bf=%9.3f delta=%8.3f (%6.2f%%)\n",
                            axis, (double)STICKS[i], (double)got, (double)exp, (double)d,
                            (double)(exp != 0.0f ? 100.0f * d / std::fabs(exp) : 0.0f));
                ++failures;
            }
        }
    }
    std::printf("actual grid 21x3: max|delta|=%.4f dps, max=%.3f%%\n",
                (double)max_abs, (double)max_pct);
}

static void test_actual_expo() {
    const f32 center = BF_CENTER_RATE_DPS;
    const f32 max = BF_MAX_RATE_DPS;
    for (u32 i = 0; i < 5; ++i) {
        const f32 got = fc_actual_rate_dps(EXPO_HALF_STICKS[i], center, max, 0.5f);
        const f32 exp = EXPO_HALF_GOLDEN[i];
        if (!within_tol(got, exp)) {
            std::printf("FAIL expo=0.5 x=%+.2f got=%.4f bf=%.4f delta=%.4f\n",
                        (double)EXPO_HALF_STICKS[i], (double)got, (double)exp,
                        (double)std::fabs(got - exp));
            ++failures;
        }
    }
    // expo=1: x=0.5 -> 70*0.5 + 600*(0.5*0.5^5) = 35 + 9.375 = 44.375
    CHECK(std::fabs(fc_actual_rate_dps(0.5f, center, max, 1.0f) - 44.375f) < 0.01f * 44.375f);
    // Края не зависят от expo: x=±1 -> ±max.
    CHECK(std::fabs(fc_actual_rate_dps(1.0f, center, max, 1.0f) - max) < 0.01f * max);
    CHECK(std::fabs(fc_actual_rate_dps(-1.0f, center, max, 1.0f) + max) < 0.01f * max);
}

int main() {
    test_actual_grid();
    test_actual_expo();
    if (failures) {
        std::printf("test_rates: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_rates: PASS\n");
    return 0;
}
