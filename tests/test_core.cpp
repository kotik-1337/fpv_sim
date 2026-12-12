#include "core/constants.h"
#include "core/math.h"
#include "core/rng.h"
#include "core/ringbuf.h"
#include "core/arena.h"
#include "core/types.h"
#include "vectors.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool near(f32 a, f32 b, f32 eps = 2e-5f) {
    return std::fabs(a - b) <= eps;
}
static bool near3(Vec3 a, Vec3 b, f32 eps = 2e-5f) {
    return near(a.x,b.x,eps) && near(a.y,b.y,eps) && near(a.z,b.z,eps);
}

static void test_math() {
    const Vec3 x{1,0,0}, y{0,1,0}, z{0,0,1};
    CHECK(near3(v3_cross(x, y), z));
    CHECK(near3(v3_add(x, y), Vec3{1,1,0}));
    CHECK(near(v3_dot(x, y), 0.0f));
    CHECK(near(v3_len(x), 1.0f));
    CHECK(near3(v3_norm(Vec3{0,0,0}), Vec3{0,0,0}));

    const Quat q90 = q_axis_angle(z, PI * 0.5f);
    CHECK(near3(q_rotate(q90, x), y));
    CHECK(near3(q_rotate(q90, y), Vec3{-1,0,0}));

    const Quat id{1,0,0,0};
    CHECK(near3(q_rotate(q_mul(id, q90), x), y));

    const Mat3 r = q_to_mat3(q90);
    CHECK(near(r.m[0], 0.0f));
    CHECK(near(r.m[1], -1.0f));
    CHECK(near(r.m[3], 1.0f));
    CHECK(near(r.m[4], 0.0f));

    CHECK(near(lerp(2.0f, 4.0f, 0.5f), 3.0f));
    CHECK(near(clampf(5.0f, 0.0f, 1.0f), 1.0f));
    CHECK(near(clampf(-5.0f, 0.0f, 1.0f), 0.0f));
}

static void test_rng() {
    Rng32 r(1u);
    for (u32 i = 0; i < 5; ++i)
        CHECK(r.next_u32() == fs_test::PCG_SEED1[i]);

    Rng32 r2(DEFAULT_SEED);
    for (u32 i = 0; i < 3; ++i)
        CHECK(r2.next_u32() == fs_test::PCG_SEED_C0FFEE[i]);

    Rng32 a(42), b(42), c(43);
    for (u32 i = 0; i < 100; ++i) {
        const u32 va = a.next_u32(), vb = b.next_u32(), vc = c.next_u32();
        CHECK(va == vb);
        if (i < 5) CHECK(va != vc); // вероятность совпадения 5 раз подряд — пренебрежимо мала
    }

    Rng32 f(7);
    for (u32 i = 0; i < 1000; ++i) {
        const f32 v = f.next_f32();
        CHECK(v >= 0.0f && v < 1.0f);
        CHECK(f.range(-2.0f, 3.0f) >= -2.0f && f.range(-2.0f, 3.0f) < 3.0f);
    }
    Rng32 ii(9);
    for (u32 i = 0; i < 100; ++i) {
        const i32 v = ii.range_i(3, 9);
        CHECK(v >= 3 && v <= 9);
    }
}

static void test_ringbuf() {
    Spsc<u32, 8> q;
    CHECK(q.size() == 0);
    u32 out = 0;
    CHECK(!q.pop(out));
    for (u32 i = 0; i < 8; ++i) CHECK(q.push(i));
    CHECK(!q.push(99));                 // переполнение
    CHECK(q.size() == 8);
    for (u32 i = 0; i < 8; ++i) {
        CHECK(q.pop(out));
        CHECK(out == i);
    }
    CHECK(!q.pop(out));
    CHECK(q.size() == 0);

    for (u32 i = 0; i < 1000; ++i) {
        CHECK(q.push(i));
        CHECK(q.pop(out));
        CHECK(out == i);
    }
}

static void test_arena() {
    alignas(64) u8 mem[1024];
    Arena a(mem, sizeof(mem));
    CHECK(a.capacity() == sizeof(mem));
    void* p1 = a.alloc(10, 4);
    CHECK(p1 != nullptr);
    CHECK(reinterpret_cast<u64>(p1) % 4 == 0);
    void* p2 = a.alloc(3, 16);
    CHECK(p2 != nullptr);
    CHECK(reinterpret_cast<u64>(p2) % 16 == 0);
    CHECK(a.used() >= 13);
    CHECK(a.alloc(4096, 8) == nullptr);  // out of memory
    a.reset();
    CHECK(a.used() == 0);
    CHECK(a.alloc(1024, 8) != nullptr);
}

static void test_constants() {
    // KT из §2.2 согласована с массой 600 г при 40% газа (§8.1)
    const f32 omega = HOVER_THROTTLE_REF * OMEGA_MAX;
    const f32 thrust = 4.0f * KT * omega * omega;
    CHECK(near(thrust, MASS_KG * G, MASS_KG * G * 0.005f));
    CHECK(BATT_OCV[0] == 4.20f && BATT_OCV[9] == 3.30f);
    CHECK(PHYS_DT == 0.001f && FC_RATIO == 1);   // FC синхронизирован с физикой
}

int main() {
    test_math();
    test_rng();
    test_ringbuf();
    test_arena();
    test_constants();
    if (failures) {
        std::printf("test_core: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_core: PASS\n");
    return 0;
}
