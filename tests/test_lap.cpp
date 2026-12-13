// A3-06: тест ворот-триггеров lap timer.
#include "world/lap.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static constexpr f32 DT = 0.1f;
static Vec3 g_pos = {0.0f, 0.0f, 0.0f};

static Track* make_track(u32 n) {
    static Track t;
    t = Track{};
    t.gate_count = n;
    for (u32 i = 0; i < n; ++i) {
        t.gate[i].p = Vec3{ static_cast<f32>(i) * 10.0f, 0.0f, 2.0f };
        t.gate[i].q = Quat{1.0f, 0.0f, 0.0f, 0.0f};   // Y = нормаль плоскости
        t.gate[i].type = 0;                            // квадратная рама
    }
    return &t;
}

// Перемещение без времени и без срабатывания детектора телепорта
// (шаги ≤ 5 м; к точке старта ворот подходим всегда с локального +Y).
static void move_to(Vec3 to) {
    for (u32 k = 0; k < 64; ++k) {
        const Vec3 d = v3_sub(to, g_pos);
        const f32 len = v3_len(d);
        if (len <= 5.0f) { lap_update(to, 0.0f); g_pos = to; return; }
        g_pos = v3_add(g_pos, v3_scale(d, 5.0f / len));
        lap_update(g_pos, 0.0f);
    }
}

// Пролёт ворот i в направлении полёта за один кадр dt.
static void cross_gate(const Track& t, u32 i, f32 dt = DT) {
    const Vec3 p = t.gate[i].p;
    move_to(Vec3{p.x, p.y - 1.0f, p.z});
    const Vec3 end = {p.x, p.y + 1.0f, p.z};
    lap_update(end, dt);
    g_pos = end;
}

static void start_at(Vec3 p) { g_pos = p; lap_update(p, 0.0f); }

int main() {
    Track& t = *make_track(4);

    // ── Чистая функция пересечения ──────────────────────────────────
    CHECK(lap_gate_cross(t.gate[0], Vec3{0, -1, 2}, Vec3{0, 1, 2}));    // через проём
    CHECK(!lap_gate_cross(t.gate[0], Vec3{0, 1, 2}, Vec3{0, -1, 2}));   // назад
    CHECK(!lap_gate_cross(t.gate[0], Vec3{4, -1, 2}, Vec3{4, 1, 2}));   // мимо стойки
    CHECK(!lap_gate_cross(t.gate[0], Vec3{0, -1, 10}, Vec3{0, 1, 10})); // над воротами
    {
        Gate ring = t.gate[0];
        ring.type = 2;                       // кольцо: центр в p, радиус 3.0
        CHECK(lap_gate_cross(ring, Vec3{0, -1, -1}, Vec3{0, 1, -1}));   // ниже центра
        CHECK(!lap_gate_cross(ring, Vec3{0, -1, 6}, Vec3{0, 1, 6}));    // выше кольца
    }

    // ── Старт круга на gate[0] ───────────────────────────────────────
    lap_init(t);
    start_at(Vec3{0, -1, 2});
    CHECK(lap_info().lap == 0);
    cross_gate(t, 0);
    {
        const LapInfo li = lap_info();
        CHECK(li.running);
        CHECK(li.lap == 1);
        CHECK(li.next_gate == 1);
        CHECK(li.current_s == 0.0f);       // таймер стартует с нуля
        CHECK(!li.has_best);
    }

    // ── Неправильный порядок и пропуск не дают прогресса ───────────
    cross_gate(t, 2);                     // ожидаются ворота 1
    CHECK(lap_info().next_gate == 1);
    cross_gate(t, 1);                     // правильные ворота
    CHECK(lap_info().next_gate == 2);
    cross_gate(t, 3);                     // пропуск ворот 2
    CHECK(lap_info().next_gate == 2);

    // ── Завершение круга: 2, затем 0 (старт/финиш) ──────────────────
    cross_gate(t, 2);
    CHECK(lap_info().next_gate == 3);
    cross_gate(t, 3);
    CHECK(lap_info().next_gate == 0);
    cross_gate(t, 0);
    {
        const LapInfo li = lap_info();
        CHECK(li.lap == 2);               // новый круг
        CHECK(li.has_best);
        CHECK(li.best_s > 0.0f);
        CHECK(li.current_s == 0.0f);
    }
    // ── Быстрый круг улучшает best, медленный — нет ────────────────
    // A3-35: cooldown 250 мс на ворота, поэтому круг с шагом меньше окна
    // законно игнорируется; берём шаги реалистичнее окна.
    lap_init(t);
    start_at(Vec3{0, -1, 2});
    auto run_lap = [&](f32 dt) {
        cross_gate(t, 0, dt);                 // старт круга
        for (u32 i = 1; i < t.gate_count; ++i) cross_gate(t, i, dt);
        cross_gate(t, 0, dt);                 // финиш
    };
    run_lap(0.4f);
    const f32 fast_best = lap_info().best_s;
    CHECK(lap_info().has_best);
    CHECK(fast_best > 0.0f);
    run_lap(0.8f);                            // медленный круг
    CHECK(lap_info().best_s == fast_best);

    // ── Рестарт (телепорт): прогресс сброшен, best сохранён ────────
    cross_gate(t, 0);                     // старт следующего круга
    cross_gate(t, 1);
    CHECK(lap_info().next_gate == 2);
    g_pos = Vec3{500, 500, 50};
    lap_update(g_pos, DT);                // скачок > 12 м = рестарт
    {
        const LapInfo li = lap_info();
        CHECK(li.lap == 0);
        CHECK(li.next_gate == 0);
        CHECK(!li.running);
        CHECK(li.has_best);
        CHECK(li.best_s == fast_best);
    }

    // ── lap_init сбрасывает всё, включая best ──────────────────────
    lap_init(t);
    CHECK(!lap_info().has_best);
    CHECK(lap_info().lap == 0);

    if (failures) {
        std::printf("test_lap: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_lap: PASS\n");
    return 0;
}
