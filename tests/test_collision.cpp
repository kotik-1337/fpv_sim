#include "physics/collision.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void add_wall(CollisionWorld& w, f32 x) {
    // Квад в плоскости x=const, два треугольника
    Vec3 a{x,-5,-5}, b{x, 5,-5}, c{x, 5,5}, d{x,-5,5};
    w.add_triangle(a,b,c, 1);
    w.add_triangle(a,c,d, 1);
    w.build();
}

static void test_sweep() {
    static CollisionWorld w;   // ~5 МБ — не на стеке
    add_wall(w, 10.0f);
    Hit h;
    CHECK(w.sphere_sweep(Vec3{0,0,0}, Vec3{20,0,0}, 0.03f, h));
    CHECK(h.hit);
    // контакт центра spheres на x = 10 - 0.03
    CHECK(h.t > 0.48f && h.t < 0.51f);
    CHECK(h.user_id == 1);

    CHECK(!w.sphere_sweep(Vec3{0,0,0}, Vec3{5,0,0}, 0.03f, h));
    CHECK(!w.sphere_sweep(Vec3{0,20,0}, Vec3{20,20,0}, 0.03f, h));
}

static void test_no_tunnel() {
    static CollisionWorld w;
    add_wall(w, 0.04f);
    Hit h;
    // 30 м/с при 1 кГц → 3 см за шаг. Тонкая стена не должна «простреливаться».
    CHECK(w.sphere_sweep(Vec3{0,0,0}, Vec3{0.03f,0,0}, 0.03f, h));
    CHECK(h.hit);
}

static void test_closest() {
    static CollisionWorld w;
    add_wall(w, 10.0f);
    Vec3 p, n; u32 id;
    CHECK(w.closest_point(Vec3{9.0f,0,0}, p, n, id));
    CHECK(std::fabs(p.x - 10.0f) < 1e-3f);
    CHECK(id == 1);
}

static void test_response() {
    static CollisionWorld w;
    add_wall(w, 2.0f);
    phys_init(&w);
    FCOutput zero{};
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
    phys_apply_impulse(Vec3{0,0,0}, Vec3{MASS_KG * 30.0f, 0.0f, 0.0f});
    for (u32 i = 0; i < 500; ++i) phys_step(zero, PHYS_DT);
    const BodyState& s = phys_state();
    CHECK(std::isfinite(s.p.x) && std::isfinite(s.v.x));
    std::printf("  response diag: p_x=%.4f v_x=%.4f\n", s.p.x, s.v.x);
    CHECK(s.p.x < 2.05f);       // не прошли сквозь стену
    CHECK(s.v.x < 5.0f);        // скорость погашена ударом (было 30 м/с)
}

int main() {
    test_sweep();
    test_no_tunnel();
    test_closest();
    test_response();
    if (failures) {
        std::printf("test_collision: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_collision: PASS\n");
    return 0;
}
