// A2-01: ground effect (эффект земли).
// Моментная теория: вблизи поверхности тяга винта растёт, к h/R = 2 затухает до 1.
// Проверяем кривую, порядок тяги по высоте, затухание на 2R, отсутствие раскачки
// и симметрию по крену.
#include "physics/physics.h"
#include "physics/aero.h"
#include "physics/collision.h"
#include "physics/params.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool near(f32 a, f32 b, f32 eps = 1e-5f) {
    return std::fabs(a - b) <= eps;
}

static void build_ground(CollisionWorld& w) {
    // Как track_collision(): два треугольника на z=0.
    const f32 R = 75.0f;
    w.clear();
    w.add_triangle({-R,-R,0}, { R,-R,0}, { R, R,0}, 0);
    w.add_triangle({-R,-R,0}, { R, R,0}, {-R, R,0}, 0);
    w.build();
}

static FCOutput throttle(f32 t) {
    FCOutput fc{};
    for (u32 i = 0; i < 4; ++i) fc.motor[i] = t;
    return fc;
}

// «Стенд тяги»: держим высоту h над землёй, гася вертикальную скорость
// deadbeat-коррекцией (следующая позиция возвращается к h). Возвращаем
// установившееся вертикальное ускорение a_z = Δv_z/dt = (тяга − вес)/m.
static f32 net_accel_at(f32 h, f32 thr, u32 ticks, Quat rot = Quat{1,0,0,0}) {
    static CollisionWorld w;
    build_ground(w);
    phys_init(&w);
    phys_reset(Vec3{0,0,h}, rot);
    const FCOutput fc = throttle(thr);
    const f32 mass = physics_params().mass;
    f32 sum = 0.0f;
    u32 n = 0;
    f32 v_before = 0.0f;
    for (u32 i = 0; i < ticks; ++i) {
        phys_step(fc, PHYS_DT);
        const BodyState& s = phys_state();
        const f32 vz = s.v.z;
        // Чистое вертикальное ускорение за шаг (thrust − weight)/m.
        const f32 az = (vz - v_before) / PHYS_DT;
        const f32 v_corr = (h - s.p.z) / PHYS_DT;   // p_next = h
        phys_apply_impulse(s.p, Vec3{0.0f, 0.0f, (v_corr - vz) * mass});
        v_before = v_corr;
        if (i + 200 >= ticks) { sum += az; ++n; }
    }
    return sum / static_cast<f32>(n);
}

static void test_curve() {
    CHECK(aero_ground_effect(0.5f) > 1.2f);
    CHECK(aero_ground_effect(0.5f) > aero_ground_effect(1.0f));
    CHECK(aero_ground_effect(1.0f) > 1.0f);
    CHECK(near(aero_ground_effect(2.0f), 1.0f, 1e-6f));
    CHECK(near(aero_ground_effect(3.0f), 1.0f, 1e-6f));
    CHECK(std::isfinite(aero_ground_effect(0.0f)));
    CHECK(std::isfinite(aero_ground_effect(-1.0f)));
    CHECK(aero_ground_effect(0.0f) <= 2.0f);   // clamp, не бесконечность
    CHECK(aero_ground_effect(0.0f) >= 1.0f);

    // Монотонно не возрастает и остаётся в разумных пределах на всём диапазоне.
    f32 prev = aero_ground_effect(0.0f);
    for (u32 i = 1; i <= 300; ++i) {
        const f32 ge = aero_ground_effect(static_cast<f32>(i) * 0.01f);
        CHECK(ge <= prev + 1e-6f);
        CHECK(ge >= 0.999f && ge <= 2.0f);
        CHECK(std::isfinite(ge));
        prev = ge;
    }
    // Непрерывность на границах затухания (иначе возможна раскачка).
    CHECK(std::fabs(aero_ground_effect(1.49f) - aero_ground_effect(1.51f)) < 0.01f);
    CHECK(std::fabs(aero_ground_effect(1.99f) - aero_ground_effect(2.01f)) < 0.01f);
}

static void test_thrust_order() {
    const f32 R = physics_params().prop_r;
    const f32 a05 = net_accel_at(0.5f * R, 0.5f, 600);
    const f32 a1  = net_accel_at(1.0f * R, 0.5f, 600);
    const f32 a2  = net_accel_at(2.0f * R, 0.5f, 600);
    const f32 af  = net_accel_at(1.0f, 0.5f, 600);   // земля вне зоны эффекта
    std::printf("  thrust: a(0.5R)=%.4f a(1R)=%.4f a(2R)=%.4f a(far)=%.4f\n",
                a05, a1, a2, af);
    CHECK(a05 > a1);                 // ближе к земле — больше тяга
    CHECK(a1 > a2);
    CHECK(near(a2, af, 1e-3f));       // на h/R >= 2 эффект земли ровно 1
    CHECK(a05 - a1 > 0.05f);          // разница заметная, а не шум
}

static void test_no_oscillation() {
    static CollisionWorld w;
    build_ground(w);
    phys_init(&w);
    const f32 R = physics_params().prop_r;
    phys_reset(Vec3{0,0,0.6f * R}, Quat{1,0,0,0});
    const FCOutput fc = throttle(0.40f);   // около ховера: балансирует в зоне эффекта

    f32 prev_vz = 0.0f;
    f32 prev_dv = 0.0f;
    f32 max_vz = 0.0f;
    u32 reversals = 0;
    bool finite = true;
    for (u32 i = 0; i < 4000; ++i) {   // 4 с
        phys_step(fc, PHYS_DT);
        const BodyState& s = phys_state();
        finite = finite && std::isfinite(s.p.z) && std::isfinite(s.v.z) &&
                 std::isfinite(s.w.x) && std::isfinite(s.q.w);
        if (i % 10 != 0) continue;     // выборка 100 Гц
        const f32 dv = s.v.z - prev_vz;
        if (std::fabs(dv) > 0.01f && std::fabs(prev_dv) > 0.01f &&
            ((dv > 0.0f) != (prev_dv > 0.0f))) ++reversals;
        prev_dv = dv;
        prev_vz = s.v.z;
        if (std::fabs(s.v.z) > max_vz) max_vz = std::fabs(s.v.z);
    }
    const BodyState& s = phys_state();
    std::printf("  free: z=%.3f vz=%.3f max|vz|=%.3f reversals=%u\n",
                s.p.z, s.v.z, max_vz, reversals);
    CHECK(finite);
    CHECK(max_vz < 2.0f);        // не «выстреливает» от эффекта земли
    CHECK(reversals <= 10);      // нет численной раскачки (дрожание дало бы сотни)
    CHECK(s.p.z > 0.3f * R);     // не закопался в землю
    CHECK(s.p.z < 3.0f);         // и не улетел
}

static void test_roll_symmetry() {
    const f32 R = physics_params().prop_r;
    const Quat rp = q_axis_angle(Vec3{1,0,0},  25.0f * DEG2RAD);
    const Quat rn = q_axis_angle(Vec3{1,0,0}, -25.0f * DEG2RAD);
    const f32 ap = net_accel_at(1.5f * R, 0.5f, 200, rp);
    const f32 an = net_accel_at(1.5f * R, 0.5f, 200, rn);
    std::printf("  roll symmetry: a(+25)=%.4f a(-25)=%.4f\n", ap, an);
    CHECK(std::isfinite(ap) && std::isfinite(an));
    CHECK(near(ap, an, 1e-3f));
}

int main() {
    test_curve();
    test_thrust_order();
    test_no_oscillation();
    test_roll_symmetry();
    if (failures) {
        std::printf("test_ground_effect: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_ground_effect: PASS\n");
    return 0;
}
