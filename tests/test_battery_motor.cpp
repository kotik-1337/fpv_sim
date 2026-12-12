#include "physics/motor.h"
#include "physics/battery.h"
#include "physics/physics.h"
#include "core/constants.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void test_motor_tau() {
    MotorState m{};
    for (u32 i = 0; i < 12; ++i) {
        motor_step(m, 1.0f, OMEGA_MAX, MOTOR_TAU, PHYS_DT);
    }
    const f32 ratio = m.omega / OMEGA_MAX;
    // Непрерывная модель даёт 1-e^-1 = 0.632; дискретная при dt/τ=1/12 — 0.648.
    CHECK(std::fabs(ratio - 0.6321f) < 0.03f);
    CHECK(m.cmd == 1.0f);

    // Полный газ в течение 10τ почти достигает omega_cmd
    for (u32 i = 0; i < 120; ++i)
        motor_step(m, 1.0f, OMEGA_MAX, MOTOR_TAU, PHYS_DT);
    CHECK(m.omega > 0.999f * OMEGA_MAX);
    CHECK(motor_mech_power(m) > 0.0f);
}

static void test_battery_coulomb() {
    BatteryState b;
    battery_init(b);
    CHECK(b.soc == 1.0f);
    CHECK(std::fabs(b.vbat - 4.0f * 4.2f) < 1e-5f);

    // Мгновенная просадка на внутреннем сопротивлении: I*R0 = 0.3 В
    const f32 v0 = battery_step(b, 10.0f, PHYS_DT);
    CHECK(v0 < 16.6f && v0 > 16.4f);

    for (u32 i = 0; i < 60000; ++i) battery_step(b, 10.0f, PHYS_DT);
    // 10 А × 60 с / (3600 × 1.3 А·ч) = 0.128205
    CHECK(std::fabs(b.soc - 0.8718f) < 0.002f);
    CHECK(std::fabs(b.vpol - 0.3f) < 1e-3f);
    // OCV(0.8718) ≈ 4.088 В/яч. → пакет ≈16.35 В − 0.3 В (R0) − 0.3 В (поляризация)
    CHECK(b.vbat > 15.6f && b.vbat < 15.9f);
}

static void test_ocv_monotonic() {
    f32 prev = battery_ocv(1.0f);
    for (u32 i = 1; i <= 100; ++i) {
        const f32 v = battery_ocv(1.0f - i * 0.01f);
        CHECK(v <= prev + 1e-6f);
        prev = v;
    }
    CHECK(std::fabs(battery_ocv(1.0f) - 4.20f) < 1e-6f);
    CHECK(std::fabs(battery_ocv(0.0f) - 3.30f) < 1e-6f);
}

static void test_physics_sag() {
    phys_init(nullptr);
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
    FCOutput fc{};
    for (u32 i = 0; i < 4; ++i) fc.motor[i] = HOVER_THROTTLE_REF;
    for (u32 i = 0; i < 1000; ++i) phys_step(fc, PHYS_DT);
    const BodyState& s = phys_state();
    CHECK(s.vbat < 16.8f);                 // просадка есть
    CHECK(s.soc < 1.0f && s.soc > 0.999f); // но за 1 с расход маленький
    CHECK(s.motor[0].current > 0.0f);
    CHECK(s.motor[0].omega < HOVER_THROTTLE_REF * OMEGA_MAX); // ω ниже из-за sag
}

int main() {
    test_motor_tau();
    test_battery_coulomb();
    test_ocv_monotonic();
    test_physics_sag();
    if (failures) {
        std::printf("test_battery_motor: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_battery_motor: PASS\n");
    return 0;
}
