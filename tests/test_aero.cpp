#include "physics/aero.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool near(f32 a, f32 b, f32 eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

static void test_ct_table() {
    CHECK(near(aero_ct(J_MIN), CT_AT_J0));
    CHECK(near(aero_ct(J_MAX), CT_AT_J08));
    CHECK(near(aero_ct(0.4f), 0.675f));
    f32 prev = aero_ct(0.0f);
    for (u32 i = 1; i <= 100; ++i) {
        const f32 c = aero_ct(i * 0.008f);
        CHECK(c <= prev + 1e-6f);
        prev = c;
    }
    CHECK(near(aero_ct(-1.0f), 1.0f));   // clamp
    CHECK(near(aero_ct(99.0f), 0.35f));
}

static void test_induced() {
    const f32 T = 4.0f * KT * HOVER_THROTTLE_REF * HOVER_THROTTLE_REF *
                  OMEGA_MAX * OMEGA_MAX / 4.0f;   // один мотор в ховере
    const f32 vi = aero_induced_velocity(T);
    CHECK(vi > 6.5f && vi < 7.4f);
    CHECK(aero_induced_velocity(0.0f) == 0.0f);
}

static void test_propwash() {
    const f32 A = ARM_LENGTH * 0.70710678f;
    const Vec3 pos[4] = {{A,-A,0},{-A,-A,0},{-A,A,0},{A,A,0}};
    const Vec3 up = {0,0,1};
    const f32 vi[4] = {6.9f, 6.9f, 6.9f, 6.9f};

    const f32 wash = aero_wash_at(pos[0], pos, up, vi, 0);   // исключаем свой винт
    std::printf("  wash diag: %.6f\n", wash);
    CHECK(wash > 0.0f && wash < 1.0f);
    CHECK(aero_wash_at(Vec3{1000,1000,1000}, pos, up, vi) < 1e-6f);

    const Vec3 fp = aero_panel_force(pos[0], pos, up, vi);
    CHECK(fp.z < 0.0f);   // downwash давит вниз
    CHECK(std::fabs(fp.x) < 1e-6f && std::fabs(fp.y) < 1e-6f);
}

static void test_vrs() {
    const f32 vi = 7.0f;
    CHECK(aero_vrs_factor(0.0f, vi) == 1.0f);
    CHECK(aero_vrs_factor(2.0f, vi) == 1.0f);     // ниже порога 0.4·v_i
    CHECK(near(aero_vrs_factor(vi, vi), 1.0f - VRS_K));
    CHECK(aero_vrs_factor(3.0f * vi, vi) > 0.9f); // далеко за зоной — тяга восстанавливается
}

static void test_drag() {
    const Vec3 f = aero_body_drag(Vec3{10.0f, 0.0f, 0.0f});
    CHECK(f.x < 0.0f);
    CHECK(near(f.x, -0.5f * AIR_RHO * BODY_DRAG_CDA * 100.0f, 1e-3f));
    CHECK(f.y == 0.0f && f.z == 0.0f);
    const Vec3 zero = aero_body_drag(Vec3{0,0,0});
    CHECK(zero.x == 0.0f && zero.y == 0.0f && zero.z == 0.0f);
}

static void test_integration() {
    // При наклоне вперёд и скорости по X тяга должна падать (advance ratio > 0).
    FCOutput fc{};
    for (u32 i = 0; i < 4; ++i) fc.motor[i] = HOVER_THROTTLE_REF;

    phys_init(nullptr);
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
    for (u32 i = 0; i < 200; ++i) phys_step(fc, PHYS_DT);
    const f32 vz_level = phys_state().v.z;

    phys_reset(Vec3{0,0,0}, q_axis_angle(Vec3{0,1,0}, 20.0f * DEG2RAD));
    // задаём скорость вручную через импульс (масса известна)
    phys_apply_impulse(Vec3{0,0,0}, Vec3{MASS_KG * 20.0f, 0.0f, 0.0f});
    for (u32 i = 0; i < 200; ++i) phys_step(fc, PHYS_DT);
    const BodyState& s = phys_state();
    std::printf("  integration diag: vz_level=%.4f vz_tilted=%.4f vx=%.4f\n",
                vz_level, s.v.z, s.v.x);
    CHECK(s.v.z < vz_level - 0.01f);  // наклон + Ct(J) → вертикальная тяга меньше
    CHECK(s.v.x < 20.0f);             // лобовое сопротивление
    CHECK(std::isfinite(s.v.x) && std::isfinite(s.v.z));
}

int main() {
    test_ct_table();
    test_induced();
    test_propwash();
    test_vrs();
    test_drag();
    test_integration();
    if (failures) {
        std::printf("test_aero: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_aero: PASS\n");
    return 0;
}
