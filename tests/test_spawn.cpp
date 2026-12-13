// A3-16f: спавн дрона стоит на поверхности трассы (приёмка A6-15/A9-07a).
//
// Стартовая площадка и коридор трассы по контракту слоя [2] плоские
// (z = 0), поэтому центр дрона на спавне обязан быть на клиренсе над
// землёй, а не на высоте гоночного сплайна (было 2.49 м). Тест не трогает
// test_world.cpp (владелец A6): CMake подхватывает tests/test_*.cpp.
#include "world/world_gen.h"
#include "world/track.h"
#include "world/terrain.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>
#include <cstdio>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    static Track track;
    CHECK(world_generate(DEFAULT_SEED, track));

    // 1) Спавн не висит в воздухе: не выше 0.6 м над землёй.
    const f32 ground = world_height_at(track.spawn.x, track.spawn.y);
    const f32 clearance = track.spawn.z - ground;
    CHECK(track.spawn.z <= 0.6f);

    // 2) Клиренс 0.5 м (±0.05): спавн на поверхности, а не на высоте сплайна.
    CHECK(std::fabs(clearance - 0.5f) <= 0.05f);

    // 3) Корпус не касается земли: нижняя сфера дрона выше поверхности.
    CHECK(clearance >= DRONE_SPHERE_R);

    // 4) Спавн в XY на гоночной линии (t=0), ориентация: +X дрона вдоль
    //    тангенса трассы.
    Vec3 p, tan;
    CHECK(track_layout_at(0.0f, p, tan));
    CHECK(std::fabs(track.spawn.x - p.x) <= 0.01f);
    CHECK(std::fabs(track.spawn.y - p.y) <= 0.01f);
    const Vec3 fwd = q_rotate(track.spawn_q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 d = v3_sub(fwd, tan);
    CHECK(v3_len(d) <= 0.01f);

    std::printf("  spawn (%.2f %.2f %.2f) ground %.2f clearance %.2f "
                "q=(%.2f %.2f %.2f %.2f)\n",
                static_cast<double>(track.spawn.x),
                static_cast<double>(track.spawn.y),
                static_cast<double>(track.spawn.z),
                static_cast<double>(ground), static_cast<double>(clearance),
                static_cast<double>(track.spawn_q.w),
                static_cast<double>(track.spawn_q.x),
                static_cast<double>(track.spawn_q.y),
                static_cast<double>(track.spawn_q.z));

    if (failures) {
        std::printf("test_spawn: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_spawn: PASS\n");
    return 0;
}
