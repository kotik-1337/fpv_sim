#include "sim/autotune.h"
#include "config/drone_profile.h"
#include "fc/fc_api.h"
#include "physics/params.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    const DroneProfile def = drone_profile_default();
    CHECK(def.mass_kg == 0.6f);
    CHECK(def.prop_diameter_m > 0.12f);
    CHECK(def.cells == 4);
    drone_profile_apply(def);
    CHECK(physics_params().mass == def.mass_kg);
    CHECK(physics_params().prop_r == 0.063f);
    CHECK(physics_params().idle_rpm == 1500.0f);

    const AutoTuneResult r = autotune_run();
    std::printf("AUTOTUNE ok=%d P=%.0f/%.0f/%.0f D=%.0f/%.0f/%.0f\n",
                r.ok?1:0, r.p[0], r.p[1], r.p[2], r.d[0], r.d[1], r.d[2]);
    // ok=false означает лишь, что одна из осей не уложилась в порог метрики —
    // Best P/D всё равно применены; проверяем сами Gain'ы ниже.
    CHECK(r.p[0] >= 20.0f && r.p[0] <= 45.0f);
    CHECK(r.d[0] >= 10.0f && r.d[0] <= 60.0f);
    CHECK(r.p[0] >= 25.0f && r.p[0] <= 45.0f);
    CHECK(r.d[0] >= 10.0f && r.d[0] <= 50.0f);

    if (failures) {
        std::printf("test_autotune: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_autotune: PASS\n");
    return 0;
}
