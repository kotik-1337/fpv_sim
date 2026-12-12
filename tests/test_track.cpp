#include "world/track.h"
#include "physics/collision.h"
#include "core/constants.h"
#include "core/timer.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    static Track a;
    const u64 t0 = timer_now_us();
    CHECK(track_generate(DEFAULT_SEED, a));
    const u64 dt = timer_now_us() - t0;
    CHECK(a.gate_count == GATE_COUNT);
    CHECK(a.obs_count == OBSTACLE_COUNT);
    CHECK(a.gate[0].p.x > 0.0f);
    CHECK(a.gate[0].p.z >= GATE_H_MIN && a.gate[0].p.z <= GATE_H_MAX + 2.0f);

    static Track b;
    CHECK(track_generate(DEFAULT_SEED, b));
    CHECK(a.gate[0].p.x == b.gate[0].p.x);
    CHECK(a.obs[0].p.x == b.obs[0].p.x);

    static Track c;
    CHECK(track_generate(DEFAULT_SEED + 1, c));
    CHECK(c.gate[0].p.x != a.gate[0].p.x);

    static CollisionWorld world;
    track_collision(a, world);
    CHECK(world.triangle_count() == OBSTACLE_COUNT * 12 + 2);
    Hit h;
    CHECK(world.sphere_sweep(Vec3{0,0,10}, Vec3{0,0,-1}, 0.03f, h));  // земля
    CHECK(h.hit);

    std::printf("  track: gen=%llu us, gates=%u, obstacles=%u, tris=%u\n",
                static_cast<unsigned long long>(dt), a.gate_count, a.obs_count,
                world.triangle_count());
    CHECK(dt < 15000);

    if (failures) {
        std::printf("test_track: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_track: PASS\n");
    return 0;
}
