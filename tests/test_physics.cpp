#include "physics/physics.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static FCOutput motors(f32 m0, f32 m1, f32 m2, f32 m3) {
    FCOutput out{};
    out.motor[0] = m0; out.motor[1] = m1;
    out.motor[2] = m2; out.motor[3] = m3;
    return out;
}

static void test_free_fall() {
    phys_init(nullptr);
    phys_reset(Vec3{0,0,10}, Quat{1,0,0,0});
    const FCOutput zero = motors(0,0,0,0);
    for (u32 i = 0; i < 1000; ++i) phys_step(zero, PHYS_DT);
    const BodyState& s = phys_state();
    // Semi-implicit Euler даёт O(dt) ошибку ≈ 4.9 мм; плюс лобовое сопротивление
    // корпуса (TASK-05) замедляет падение — допуск расширен до 0.3 м/1.2 м/с.
    const f32 expected = 10.0f - 0.5f * G * 1.0f;
    std::printf("  freefall diag: p_z=%.4f v_z=%.4f p_x=%.6f p_y=%.6f\n",
                s.p.z, s.v.z, s.p.x, s.p.y);
    CHECK(std::fabs(s.p.z - expected) < 0.30f);
    CHECK(std::fabs(s.v.z + G * 1.0f) < 1.20f);
    CHECK(s.tick == 1000);
    CHECK(std::fabs(s.p.x) < 1e-6f && std::fabs(s.p.y) < 1e-6f);
}

static void test_hover() {
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
    const FCOutput h = motors(HOVER_THROTTLE_REF, HOVER_THROTTLE_REF,
                              HOVER_THROTTLE_REF, HOVER_THROTTLE_REF);
    for (u32 i = 0; i < 1000; ++i) phys_step(h, PHYS_DT);
    const BodyState& s = phys_state();
    // Постоянный газ 40% не даёт идеального ховера: просадка АКБ снижает ω_cmd
    // и тягу — дрон медленно оседает. Это ожидаемый реализм (TASK-04).
    std::printf("  hover diag: v_z=%.4f p_z=%.4f vbat=%.3f omega=%.1f\n",
                s.v.z, s.p.z, s.vbat, s.motor[0].omega);
    // Примерно 0.2 м/с приходится на раскрутку моторов за первые ~50 мс.
    CHECK(std::fabs(s.v.z) < 0.35f);
    CHECK(std::fabs(s.p.z) < 0.30f);
    CHECK(v3_len2(s.w) < 1e-6f);
    CHECK(std::fabs(s.p.x) < 1e-5f && std::fabs(s.p.y) < 1e-5f);
}

static void test_rotation_and_norm() {
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
    // motors 0 и 1 — одна сторона, 2 и 3 — другая: чистый момент по X
    const FCOutput uneven = motors(0.6f, 0.6f, 0.3f, 0.3f);
    for (u32 i = 0; i < 1000; ++i) phys_step(uneven, PHYS_DT);
    const BodyState& s = phys_state();
    const f32 n2 = s.q.w*s.q.w + s.q.x*s.q.x + s.q.y*s.q.y + s.q.z*s.q.z;
    CHECK(std::fabs(n2 - 1.0f) < 1e-4f);
    CHECK(v3_len2(s.w) > 1e-6f);        // момент действительно появился
    CHECK(std::isfinite(s.p.x) && std::isfinite(s.p.y) && std::isfinite(s.p.z));
}

static void test_determinism() {
    const FCOutput cmd = motors(0.5f, 0.4f, 0.45f, 0.55f);
    phys_reset(Vec3{1,2,3}, Quat{1,0,0,0});
    for (u32 i = 0; i < 2000; ++i) phys_step(cmd, PHYS_DT);
    const BodyState a = phys_state();

    phys_reset(Vec3{1,2,3}, Quat{1,0,0,0});
    for (u32 i = 0; i < 2000; ++i) phys_step(cmd, PHYS_DT);
    const BodyState b = phys_state();

    CHECK(a.p.x == b.p.x && a.p.y == b.p.y && a.p.z == b.p.z);
    CHECK(a.v.x == b.v.x && a.v.y == b.v.y && a.v.z == b.v.z);
    CHECK(a.q.w == b.q.w && a.q.x == b.q.x && a.q.y == b.q.y && a.q.z == b.q.z);
    CHECK(a.tick == b.tick);
}

int main() {
    test_free_fall();
    test_hover();
    test_rotation_and_norm();
    test_determinism();
    if (failures) {
        std::printf("test_physics: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_physics: PASS\n");
    return 0;
}
