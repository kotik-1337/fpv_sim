// A3-06: тест ворот-триггеров lap timer.
#include "world/lap.h"
#include "core/constants.h"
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
// Лимит шагов с запасом: маршрутный тест возвращается к старту через всю трассу.
static void move_to(Vec3 to) {
    for (u32 k = 0; k < 512; ++k) {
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

// A3-58: трасса с полным бюджетом gate[100], но активным маршрутом из route_n
// ворот: route[i] = i*3 (0, 3, 6, …) - порядок облёта не совпадает с gate[].
static Track* make_route_track(u32 route_n) {
    static Track t;
    t = Track{};
    t.gate_count = GATE_COUNT;
    for (u32 i = 0; i < GATE_COUNT; ++i) {
        t.gate[i].p = Vec3{ static_cast<f32>(i) * 10.0f, 0.0f, 2.0f };
        t.gate[i].q = Quat{1.0f, 0.0f, 0.0f, 0.0f};   // Y = нормаль плоскости
        t.gate[i].type = 0;
    }
    t.route_count = route_n;
    for (u32 i = 0; i < route_n; ++i) t.route[i] = static_cast<u16>(i * 3u);
    return &t;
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

    // ── A3-58: активный маршрут (route_count = 30) ─────────────────
    // Бюджет gate[100] полный, но гонка идёт по маршруту из 30 ворот.
    {
        Track& rt = *make_route_track(30);
        lap_init(rt);
        CHECK(lap_gate_count() == 30);                 // N HUD = маршрут
        CHECK(lap_gate(1) != nullptr &&
              lap_gate(1)->p.x == rt.gate[rt.route[1]].p.x);   // порядок облёта
        CHECK(lap_gate(30) == nullptr);
        CHECK(lap_info().next_gate == 0);

        // Полный круг по маршруту = один завершённый круг; сплиты (четверти
        // маршрута) монотонны.
        start_at(Vec3{0, -1, 2});
        cross_gate(rt, rt.route[0], 0.4f);
        CHECK(lap_info().lap == 1);
        CHECK(lap_info().next_gate == 1);
        for (u32 k = 1; k < rt.route_count; ++k) cross_gate(rt, rt.route[k], 0.4f);
        CHECK(lap_info().next_gate == 0);
        cross_gate(rt, rt.route[0], 0.4f);
        {
            const LapInfo li = lap_info();
            CHECK(li.lap == 2);
            CHECK(li.has_best);
            CHECK(li.best_s > 0.0f);
            CHECK(li.has_best_split);
            for (u32 k = 0; k < LAP_MAX_SPLITS; ++k) {
                CHECK(li.best_split_s[k] > 0.0f);
                if (k > 0) CHECK(li.best_split_s[k] > li.best_split_s[k - 1]);
            }
        }

        // Пропуск ворот маршрута не даёт прогресса и не закрывает круг.
        lap_init(rt);
        start_at(Vec3{0, -1, 2});
        cross_gate(rt, rt.route[0], 0.4f);
        CHECK(lap_info().next_gate == 1);
        for (u32 k = 2; k < rt.route_count; ++k) cross_gate(rt, rt.route[k], 0.4f);
        cross_gate(rt, rt.route[0], 0.4f);              // «финиш» при пропуске
        CHECK(lap_info().next_gate == 1);
        CHECK(!lap_info().has_best);                   // круг не засчитан
        cross_gate(rt, rt.route[1], 0.4f);              // правильный порядок
        CHECK(lap_info().next_gate == 2);

        // Невалидный маршрут (дубликат) - прежний режим по всем воротам.
        rt.route[2] = rt.route[1];
        lap_init(rt);
        CHECK(lap_gate_count() == rt.gate_count);
    }

    // Обратная совместимость: route_count == 0 - все ворота трассы.
    lap_init(*make_track(4));
    CHECK(lap_gate_count() == 4);

    if (failures) {
        std::printf("test_lap: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_lap: PASS\n");
    return 0;
}
