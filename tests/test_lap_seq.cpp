// A3-36: последовательность круга, сплиты, лучший круг и дельта.
#include "world/lap.h"
#include "world/gate_pass.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Шаг больше cooldown 250 мс, иначе проход финишных ворот законно игнорируется.
static constexpr f32 DT = 0.4f;
static constexpr u32 N = 8;   // 8 ворот → 4 секторных сплита по 2 ворот
static Vec3 g_pos;
static Track g_track;

static bool near(f32 a, f32 b, f32 eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void make_track() {
    g_track = Track{};
    g_track.gate_count = N;
    for (u32 i = 0; i < N; ++i) {
        g_track.gate[i].p = Vec3{ static_cast<f32>(i) * 10.0f, 0.0f, 2.0f };
        g_track.gate[i].q = Quat{1.0f, 0.0f, 0.0f, 0.0f};   // +Y = нормаль
        g_track.gate[i].type = 0;
    }
}

static void move_to(Vec3 to) {
    for (u32 k = 0; k < 64; ++k) {
        const Vec3 d = v3_sub(to, g_pos);
        const f32 len = v3_len(d);
        if (len <= 5.0f) { lap_update(to, 0.0f); g_pos = to; return; }
        g_pos = v3_add(g_pos, v3_scale(d, 5.0f / len));
        lap_update(g_pos, 0.0f);
    }
}

// Пролёт ворот i в направлении трассы за один шаг dt.
static void cross(u32 i, f32 dt = DT) {
    const Vec3 p = g_track.gate[i].p;
    move_to(Vec3{p.x, p.y - 1.0f, p.z});
    const Vec3 end = {p.x, p.y + 1.0f, p.z};
    lap_update(end, dt);
    g_pos = end;
}

// Полный круг с шагом dt: финиш/старт на gate[0], затем 1..N-1 и снова 0.
static void run_lap(f32 dt) {
    for (u32 i = 1; i < N; ++i) cross(i, dt);
    cross(0, dt);
}

static void start_at(Vec3 p) { g_pos = p; lap_update(p, 0.0f); }

int main() {
    make_track();
    lap_init(g_track);
    start_at(Vec3{0, -1, 2});

    // ── Старт круга ────────────────────────────────────────────────
    cross(0);
    {
        const LapInfo li = lap_info();
        CHECK(li.running);
        CHECK(li.lap == 1);
        CHECK(li.next_gate == 1);
        CHECK(li.current_s == 0.0f);
        CHECK(!li.has_best);
        CHECK(li.split_count == 0);
    }

    // ── Неправильный порядок и пропуск не дают прогресса ───────────
    cross(2);
    CHECK(lap_info().next_gate == 1);
    cross(1);
    CHECK(lap_info().next_gate == 2);
    cross(3);                        // пропуск ворот 2
    CHECK(lap_info().next_gate == 2);

    // ── Завершение круга ──────────────────────────────────────────
    for (u32 i = 2; i < N; ++i) cross(i);
    cross(0);
    {
        const LapInfo li = lap_info();
        CHECK(li.lap == 2);
        CHECK(li.has_best);
        CHECK(li.best_s > 0.0f);
        CHECK(li.has_best_split);
        // После финиша начался новый круг: текущих сплитов ещё нет, а
        // лучшие сплиты записаны и монотонны.
        CHECK(li.split_count == 0);
        for (u32 k = 0; k < LAP_MAX_SPLITS; ++k) {
            CHECK(li.best_split_s[k] > 0.0f);
            if (k > 0) CHECK(li.best_split_s[k] > li.best_split_s[k-1]);
        }
    }
    const f32 first_best = lap_info().best_s;
    const f32 first_split0 = lap_info().best_split_s[0];

    // ── Быстрый круг: best и лучшие сплиты улучшаются, дельта < 0 ──
    run_lap(DT * 0.5f);
    {
        const LapInfo li = lap_info();
        CHECK(li.best_s < first_best);
        CHECK(li.best_split_s[0] < first_split0);
        CHECK(li.has_delta);
        CHECK(li.delta_s < 0.0f);
        CHECK(li.has_last);
    }
    const f32 fast_best = lap_info().best_s;

    // ── Медленный круг не меняет best ─────────────────────────────
    run_lap(DT * 2.0f);
    CHECK(lap_info().best_s == fast_best);

    // ── Интерполяция времени события внутри шага ─────────────────
    // Пересечение из y=-1 в y=+3: t = 1/4 = 0.25, при dt=0.2 вклад 0.05 с.
    {
        lap_init(g_track);
        start_at(Vec3{0, -1, 2});
        cross(0, 0.2f);                       // старт
        const f32 base = lap_info().current_s; // 0
        move_to(Vec3{10, -1, 2});
        lap_update(Vec3{10, 3, 2}, 0.2f);
        g_pos = Vec3{10, 3, 2};
        CHECK(near(lap_info().split_s[0], base + 0.05f, 1e-3f));
    }

    // ── Рестарт (телепорт) сохраняет best ─────────────────────────
    lap_init(g_track);
    start_at(Vec3{0, -1, 2});
    cross(0);
    run_lap(DT);
    run_lap(DT * 0.5f);
    const f32 keep_best = lap_info().best_s;
    CHECK(keep_best > 0.0f);
    cross(1);
    g_pos = Vec3{500, 500, 50};
    lap_update(g_pos, DT);
    {
        const LapInfo li = lap_info();
        CHECK(li.lap == 0);
        CHECK(li.next_gate == 0);
        CHECK(!li.running);
        CHECK(li.has_best);
        CHECK(li.best_s == keep_best);
    }

    // ── lap_restart сохраняет best, lap_init сбрасывает ───────────
    lap_restart();
    CHECK(!lap_info().running);
    CHECK(lap_info().best_s == keep_best);

    // ── A3-37: FSM индикации ──────────────────────────────────────
    // A3-34: LED-материал состояний эмиссивный (цвет состояния - вершина).
    CHECK(material_is_emissive(gate_state_material(GATE_STATE_NEXT)));
    lap_init(g_track);
    start_at(Vec3{0, -1, 2});
    CHECK(lap_gate_indicator(0).state == GATE_STATE_NEXT);
    CHECK(lap_gate_indicator(0).approach);          // дрон перед плоскостью
    CHECK(lap_gate_indicator(1).state == GATE_STATE_LOCKED);
    cross(0);
    CHECK(lap_gate_indicator(0).state == GATE_STATE_PASSED);
    CHECK(lap_gate_indicator(1).state == GATE_STATE_NEXT);
    for (u32 i = 1; i < N; ++i) cross(i);
    CHECK(lap_gate_indicator(0).state == GATE_STATE_FINISH);   // все ворота пройдены
    cross(0);
    CHECK(lap_gate_indicator(0).state == GATE_STATE_PASSED);   // новый круг
    CHECK(lap_gate_indicator(1).state == GATE_STATE_NEXT);

    // Обратный пролёт ожидаемых ворот → WRONG-вспышка, затем затухание.
    {
        const Vec3 p1 = g_track.gate[1].p;
        move_to(Vec3{p1.x, p1.y + 1.0f, p1.z});
        lap_update(Vec3{p1.x, p1.y - 1.0f, p1.z}, DT);
        g_pos = Vec3{p1.x, p1.y - 1.0f, p1.z};
        CHECK(lap_gate_indicator(1).state == GATE_STATE_WRONG);
        CHECK(lap_flash() > 0.0f);
        CHECK(lap_flash_kind() == GATE_PASS_BACKWARD);
        // dt клампится LAP_MAX_DT (0.25 с): двух шагов хватает на 0.3 с вспышки.
        lap_update(g_pos, DT);
        lap_update(g_pos, DT);
        CHECK(lap_flash() == 0.0f);
        CHECK(lap_gate_indicator(1).state == GATE_STATE_NEXT);
    }

    lap_init(g_track);
    CHECK(!lap_info().has_best);

    if (failures) {
        std::printf("test_lap_seq: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_lap_seq: PASS\n");
    return 0;
}
