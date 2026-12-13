// A3-03: тест контроллера динамического разрешения (гистерезис, без дребезга).
#include "render/dynres.h"
#include "core/constants.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static constexpr f32 FR = 1.0f / 60.0f;

int main() {
    // ── Уровни FBO ─────────────────────────────────────────────────
    CHECK(dynres_level(1.0f) == DYN_LEVELS - 1);
    CHECK(dynres_level(0.70f) == 0);
    CHECK(dynres_level(0.95f) == 5);
    CHECK(dynres_level(0.10f) == 0);                 // clamp снизу
    CHECK(dynres_level(5.0f) == DYN_LEVELS - 1);     // clamp сверху
    CHECK(dynres_level(NAN) == 0);                   // NaN → минимум
    for (u32 l = 0; l < DYN_LEVELS; ++l)
        CHECK(dynres_level(dynres_level_scale(l)) == l);

    // ── Перегрузка: масштаб опускается до пола и не ниже ──────────
    DynResState s;
    dynres_init(s);
    CHECK(s.scale == 1.0f);
    for (u32 i = 0; i < 300; ++i) dynres_update(s, 40.0f, FR);
    CHECK(s.scale == RENDER_SCALE_MIN);
    const u32 changes_at_floor = s.changes;
    for (u32 i = 0; i < 300; ++i) dynres_update(s, 40.0f, FR);
    CHECK(s.scale == RENDER_SCALE_MIN);              // держится на полу
    CHECK(s.changes == changes_at_floor);            // без лишних изменений

    // ── Мёртвая зона: у порога масштаб не дёргается ────────────────
    dynres_init(s);
    for (u32 i = 0; i < 600; ++i) dynres_update(s, DYN_TARGET_MS, FR);   // 10 с
    CHECK(s.scale == 1.0f);
    CHECK(s.changes == 0);
    // Чередование чуть выше/ниже порога (в среднем ~порог) тоже не дёргает.
    for (u32 i = 0; i < 600; ++i)
        dynres_update(s, (i & 1u) ? DYN_TARGET_MS + 3.0f : DYN_TARGET_MS - 3.0f, FR);
    CHECK(s.changes == 0);

    // ── Лёгкие кадры: подъём не раньше 2 с ────────────────────────
    dynres_init(s);
    for (u32 i = 0; i < 300; ++i) dynres_update(s, 40.0f, FR);          // до 0.70
    CHECK(s.scale == RENDER_SCALE_MIN);
    const u32 before = s.changes;
    f32 t = 0.0f;
    for (u32 i = 0; i < 600 && s.changes == before; ++i) {
        dynres_update(s, 8.0f, FR);
        t += FR;
    }
    CHECK(t >= DYN_UP_DWELL_S);                      // 2 с подряд (§6.10)
    CHECK(t < 4.0f);                                // EMA + dwell, не дольше
    CHECK(s.scale > RENDER_SCALE_MIN);

    // ── Долго лёгкие кадры: до 1.0 и без превышения ───────────────
    for (u32 i = 0; i < 1800; ++i) dynres_update(s, 8.0f, FR);          // 30 с
    CHECK(s.scale == 1.0f);

    // ── clamp входов ─────────────────────────────────────────────
    f32 sc = dynres_update(s, -5.0f, FR);            // мусорное время кадра
    CHECK(sc == 1.0f);

    // ── Проба подъёма в мёртвой зоне (vsync 60 Гц) ───────────────
    dynres_init(s);
    for (u32 i = 0; i < 300; ++i) dynres_update(s, 40.0f, FR);          // до 0.70
    CHECK(s.scale == RENDER_SCALE_MIN);
    {
        u32 i = 0;
        while (s.probe_guard_s <= 0.0f && i < 60 * 40) {
            dynres_update(s, DYN_TARGET_MS, FR);                        // ровно 60 Гц
            ++i;
        }
        CHECK(s.probe_guard_s > 0.0f);              // проба началась
        CHECK(s.scale > RENDER_SCALE_MIN);          // и подняла масштаб
    }
    for (u32 i = 0; i < 180; ++i) dynres_update(s, DYN_TARGET_MS, FR);  // 3 с
    {
        CHECK(s.scale == dynres_level_scale(dynres_level(s.scale)));  // квантован
        CHECK(dynres_level(s.scale) == 1);         // удачная проба осталась
    }

    // ── Неудачная проба откатывается, пауза удваивается ──────────
    for (u32 i = 0; i < 360; ++i) dynres_update(s, 25.0f, FR);          // нагрузка
    CHECK(s.scale == RENDER_SCALE_MIN);
    {
        u32 i = 0;
        while (s.probe_guard_s <= 0.0f && i < 60 * 40) {
            dynres_update(s, DYN_TARGET_MS, FR);
            ++i;
        }
        CHECK(s.probe_guard_s > 0.0f);
    }
    const f32 wait_before = s.probe_wait_s;
    for (u32 i = 0; i < 150; ++i) dynres_update(s, 25.0f, FR);          // кадр хуже
    CHECK(s.scale == RENDER_SCALE_MIN);             // откат
    CHECK(s.probe_wait_s == wait_before * 2.0f);    // пауза удвоилась
    for (u32 i = 0; i < 60 * 40; ++i) dynres_update(s, DYN_TARGET_MS, FR);  // 40 с
    CHECK(s.scale == RENDER_SCALE_MIN);             // пауза: пробы ещё нет
    for (u32 i = 0; i < 60 * 30; ++i) dynres_update(s, DYN_TARGET_MS, FR);  // ещё 30 с
    CHECK(s.scale > RENDER_SCALE_MIN);              // проба после паузы

    std::printf("test_dynres: levels=%u target=%.2f ms min=%.2f\n",
                static_cast<unsigned>(DYN_LEVELS),
                static_cast<double>(DYN_TARGET_MS),
                static_cast<double>(RENDER_SCALE_MIN));
    if (failures) {
        std::printf("test_dynres: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_dynres: PASS\n");
    return 0;
}
