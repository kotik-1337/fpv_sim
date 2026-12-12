#include "fc/fc_api.h"
#include "physics/physics.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cstring>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void add_f32(u64& h, f32 v) {
    u32 bits;
    std::memcpy(&bits, &v, 4);
    h ^= bits;
    h *= 1099511628211ull;
}

static u64 run_simulation() {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0,0,1}, Quat{1,0,0,0});
    FCInput in{};
    in.rc[0] = 0.45f;
    in.rc[1] = 0.03f;
    in.rc[2] = -0.02f;
    in.rc[3] = 0.01f;
    in.armed = 1;
    FCOutput out{};

    for (u32 tick = 0; tick < 10000; ++tick) {
        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        in.tick = tick;
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);
    }

    const BodyState& s = phys_state();
    u64 h = 1469598103934665603ull;
    add_f32(h, s.p.x); add_f32(h, s.p.y); add_f32(h, s.p.z);
    add_f32(h, s.q.w); add_f32(h, s.q.x); add_f32(h, s.q.y); add_f32(h, s.q.z);
    add_f32(h, s.v.x); add_f32(h, s.v.y); add_f32(h, s.v.z);
    for (u32 i = 0; i < 4; ++i) add_f32(h, s.motor[i].omega);
    add_f32(h, s.soc); add_f32(h, s.vbat); add_f32(h, s.vpol);
    h ^= s.tick;
    return h;
}

int main() {
    const u64 a = run_simulation();
    const u64 b = run_simulation();
    CHECK(a == b);
    CHECK(std::isfinite(phys_state().p.x) && std::isfinite(phys_state().p.z));
    CHECK(phys_state().tick == 10000);
    CHECK(phys_state().motor[0].rpm() > 500.0f);   // ARMED — холостой ход не нулевой
    std::printf("  integration hash=%016llx\n", static_cast<unsigned long long>(a));
    if (failures) {
        std::printf("test_integration: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_integration: PASS\n");
    return 0;
}
