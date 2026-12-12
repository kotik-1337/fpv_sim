#include "audio/synth.h"
#include "audio/wavetable.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    for (u32 m = 0; m < WT_MIPS; ++m) {
        const f32* wt = wavetable(m);
        CHECK(wt != nullptr);
        f32 energy = 0.0f;
        for (u32 i = 0; i < WT_SAMPLES; ++i) {
            CHECK(std::isfinite(wt[i]));
            CHECK(std::fabs(wt[i]) < 2.0f);
            energy += wt[i] * wt[i];
        }
        CHECK(energy > 1.0f);
    }
    const f32 rpm[4] = {1500, 1500, 1500, 1500};
    const f32 thr[4] = {0.4f, 0.4f, 0.4f, 0.4f};
    audio_set_motors(rpm, thr, 5.0f);
    audio_impact(0.3f);
    CHECK(audio_underruns() == 0);
    if (failures) { std::printf("test_audio: FAILED (%d)\n", failures); return 1; }
    std::printf("test_audio: PASS\n");
    return 0;
}
