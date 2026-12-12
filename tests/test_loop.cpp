#include "sim/stepper.h"
#include "core/constants.h"
#include "core/types.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    // 10 секунд по 1/60 с → 10000 тиков ±2 (допуск на fp-ошибку)
    {
        FixedStepper s;
        u32 total = 0;
        for (u32 i = 0; i < 600; ++i) total += s.advance(1.0 / 60.0);
        CHECK(std::abs((int)total - 10000) <= 2);
        CHECK(s.alpha() >= 0.0f && s.alpha() < 1.0f);
    }

    // Большой кадр ограничен MAX_FRAME_DELTA_S (0.1 с → 99…100 шагов)
    {
        FixedStepper s;
        const u32 n = s.advance(1.0);
        CHECK(n == 99 || n == 100);
        CHECK(s.accumulator() >= 0.0 && s.accumulator() < PHYS_DT);
    }

    // Малые дельты копятся без потерь
    {
        FixedStepper s;
        u32 total = 0;
        for (u32 i = 0; i < 100000; ++i) total += s.advance(0.0001);
        CHECK(std::abs((int)total - 10000) <= 2);
    }

    // Отрицательная дельта и reset
    {
        FixedStepper s;
        CHECK(s.advance(-1.0) == 0);
        CHECK(s.advance(PHYS_DT) == 1);
        CHECK(s.alpha() < 1e-6f);
        s.reset();
        CHECK(s.accumulator() == 0.0);
    }

    if (failures) {
        std::printf("test_loop: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_loop: PASS\n");
    return 0;
}
