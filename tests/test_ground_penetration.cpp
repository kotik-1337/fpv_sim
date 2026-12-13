// A2-11: регрессия «мерцание экрана = провал в текстуры».
// Сценарий: дрон сброшен в спавн, моторы 0, свободное падение на землю.
// Каждый тик проверяем:
//   1) CoM не опускается ниже ground + DRONE_SPHERE_R - 1 мм.
//      Центральная сфера (радиус DRONE_SPHERE_R) — самая низкая точка дрона:
//      лучи на z-смещении 0 (радиус ARM_SPHERE_R), камера на +0.015 (0.018).
//   2) eye FPV-камеры (p + 0.015 при нулевом угле) остаётся над землёй.
//   3) нет однокадровых телепортов по z (порог — скорость свободного падения
//      ~4.4 м/с = 4.4 мм/тик; 10 мм уже не физика, а коррекция).
//   4) после 2 с дрон покоится: |v| < 0.05, z стабилен и не мерцает.
#include "physics/physics.h"
#include "physics/collision.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void build_ground(CollisionWorld& w) {
    // Как track_collision(): два треугольника на z=0.
    const f32 R = 75.0f;
    w.clear();
    w.add_triangle({-R,-R,0}, { R,-R,0}, { R, R,0}, 0);
    w.add_triangle({-R,-R,0}, { R, R,0}, {-R, R,0}, 0);
    w.build();
}

struct FallStats {
    f32 min_z;
    f32 max_dz;      // макс. |Δp.z| за тик
    f32 max_dvz;     // макс. |Δv.z| за тик
    f32 min_eye_z;
    f32 min_surface; // минимум (низ сферы - земля) по всем 6 сферам дрона
    u32 ticks_below; // тиков с p.z < ground + margin
};

// Те же сферы, что в rigidbody.cpp (A2-11): проверяем самую низкую точку дрона.
static void sphere(u32 i, Vec3& off, f32& r) {
    const f32 A = ARM_LENGTH * 0.70710678f;
    switch (i) {
        case 0: off = {0,0,0}; r = DRONE_SPHERE_R; return;
        case 5: off = {0.035f, 0.0f, 0.015f}; r = 0.018f; return;
        case 1: off = { A, -A, 0}; break;
        case 2: off = {-A, -A, 0}; break;
        case 3: off = {-A,  A, 0}; break;
        default: off = { A,  A, 0}; break;
    }
    r = ARM_SPHERE_R;
}

// Свободное падение из spawn на землю, моторы 0.
static FallStats fall_test(Vec3 spawn, Quat rot, u32 ticks) {
    static CollisionWorld w;
    build_ground(w);
    phys_init(&w);
    phys_reset(spawn, rot);
    const FCOutput zero{};
    const f32 margin = DRONE_SPHERE_R - 0.001f;

    FallStats st{phys_state().p.z, 0.0f, 0.0f, phys_state().p.z + 0.015f, 1e9f, 0};
    f32 prev_z = phys_state().p.z;
    f32 prev_vz = phys_state().v.z;
    for (u32 i = 0; i < ticks; ++i) {
        phys_step(zero, PHYS_DT);
        const BodyState& s = phys_state();
        if (s.p.z < st.min_z) st.min_z = s.p.z;
        if (s.p.z < margin) ++st.ticks_below;
        for (u32 k = 0; k < SPHERE_COUNT; ++k) {
            Vec3 off; f32 r;
            sphere(k, off, r);
            const f32 bottom = v3_add(s.p, q_rotate(s.q, off)).z - r;
            if (bottom < st.min_surface) st.min_surface = bottom;
        }
        const f32 dz = std::fabs(s.p.z - prev_z);
        const f32 dvz = std::fabs(s.v.z - prev_vz);
        if (dz > st.max_dz) st.max_dz = dz;
        if (dvz > st.max_dvz) st.max_dvz = dvz;
        if (s.p.z + 0.015f < st.min_eye_z) st.min_eye_z = s.p.z + 0.015f;
        prev_z = s.p.z;
        prev_vz = s.v.z;
    }
    return st;
}

static void check_fall(const char* name, Vec3 spawn, Quat rot) {
    const FallStats st = fall_test(spawn, rot, 4000);
    std::printf("  %s: min_z=%.4f min_surface=%.4f max_dz=%.4f max_dvz=%.3f "
                "min_eye_z=%.4f below=%u\n",
                name, st.min_z, st.min_surface, st.max_dz, st.max_dvz,
                st.min_eye_z, st.ticks_below);
    // Ни одна сфера дрона не должна уходить под землю (допуск 1 мм на slop).
    CHECK(st.min_surface >= -0.001f);
    CHECK(st.min_z >= DRONE_SPHERE_R - 0.001f);
    CHECK(st.ticks_below == 0);
    CHECK(st.max_dz <= 0.010f);
    CHECK(st.min_eye_z > 0.010f);

    // После 2 с дрон должен покоиться на земле без мерцания.
    const BodyState& s = phys_state();
    std::printf("  %s rest: z=%.4f vz=%.4f\n", name, s.p.z, s.v.z);
    CHECK(std::fabs(s.v.z) < 0.05f);
    CHECK(s.p.z > DRONE_SPHERE_R - 0.001f && s.p.z < DRONE_SPHERE_R + 0.010f);
}

static void test_spawn_fall() {
    // Спавн как в sim/loop.cpp: phys_reset(Vec3{0,0,1}).
    check_fall("spawn", Vec3{0,0,1}, Quat{1,0,0,0});
}

static void test_offdiagonal_fall() {
    // Та же земля, но вдали от диагонали ground-треугольников:
    // в спавне (0,0) диагональ проходит ровно под дроном и маскирует баг.
    check_fall("offdiag", Vec3{1.0f, 0.5f, 1.0f}, Quat{1,0,0,0});
}

static void test_tilted_fall() {
    // Падение с креном 40°: касаются лучи и камера, а не центральная сфера.
    const Quat roll = q_axis_angle(Vec3{1,0,0}, 40.0f * DEG2RAD);
    check_fall("tilted", Vec3{0.3f, 0.2f, 0.8f}, roll);
}

int main() {
    test_spawn_fall();
    test_offdiagonal_fall();
    test_tilted_fall();
    if (failures) {
        std::printf("test_ground_penetration: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_ground_penetration: PASS\n");
    return 0;
}
