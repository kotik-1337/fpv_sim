// A3-35: тест детекции прохождения ворот (swept-сегмент, маски, порядок).
#include "world/gate_pass.h"
#include "world/structures.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static Gate make_gate(f32 x, u16 type = 0) {
    Gate g{};
    g.p = Vec3{x, 0.0f, 0.0f};
    g.q = Quat{1.0f, 0.0f, 0.0f, 0.0f};   // локальные оси = мировые, +Y нормаль
    g.type = type;
    return g;
}

static u32 feed(GatePassTracker& t, const Gate* gates, Vec3 pos, f32 dt,
                GatePassEvent* ev = nullptr) {
    GatePassEvent tmp[GATE_PASS_MAX_EVENTS];
    return gate_pass_update(t, gates, pos, dt, ev ? ev : tmp, GATE_PASS_MAX_EVENTS);
}

// Переставляем дрон к воротам i с тыльной стороны (длинный шаг может быть
// телепортом - это нормально: события не нужны).
static void move_behind(GatePassTracker& t, const Gate* gates, u32 i) {
    feed(t, gates, Vec3{gates[i].p.x, -1.0f, 0.0f}, 0.5f);
}

// Пролёт ворот i в направлении трассы; возвращает число событий шага.
static u32 cross_fwd(GatePassTracker& t, const Gate* gates, u32 i, f32 dt = 0.1f,
                     GatePassEvent* ev = nullptr) {
    move_behind(t, gates, i);
    return feed(t, gates, Vec3{gates[i].p.x, 1.0f, 0.0f}, dt, ev);
}

static u32 cross_back(GatePassTracker& t, const Gate* gates, u32 i, f32 dt = 0.1f) {
    feed(t, gates, Vec3{gates[i].p.x, 1.0f, 0.0f}, 0.5f);
    return feed(t, gates, Vec3{gates[i].p.x, -1.0f, 0.0f}, dt);
}

// ── Чистое пересечение ────────────────────────────────────────────────
static void test_segment() {
    Gate g = make_gate(0.0f);
    GatePassEvent ev;

    // forward через центр: t интерполируется.
    CHECK(gate_pass_segment(g, Vec3{0, -1, 0}, Vec3{0, 3, 0}, ev) == GATE_PASS_FORWARD);
    CHECK(std::fabs(ev.t - 0.25f) < 1e-5f);
    CHECK(std::fabs(ev.hit.y) < 1e-5f);
    CHECK(std::fabs(ev.u) < 1e-5f && std::fabs(ev.w) < 1e-5f);

    // backward.
    CHECK(gate_pass_segment(g, Vec3{0, 1, 0}, Vec3{0, -1, 0}, ev) == GATE_PASS_BACKWARD);

    // outside: мимо стойки и выше проёма.
    CHECK(gate_pass_segment(g, Vec3{10, -1, 0}, Vec3{10, 1, 0}, ev) == GATE_PASS_OUTSIDE);
    CHECK(gate_pass_segment(g, Vec3{0, -1, 50}, Vec3{0, 1, 50}, ev) == GATE_PASS_OUTSIDE);

    // нет пересечения: обе точки с одной стороны.
    CHECK(gate_pass_segment(g, Vec3{0, 1, 0}, Vec3{0, 2, 0}, ev) == GATE_PASS_NONE);
    CHECK(gate_pass_segment(g, Vec3{0, -2, 0}, Vec3{0, -1, 0}, ev) == GATE_PASS_NONE);

    // high-speed: весь пролёт одним длинным сегментом.
    CHECK(gate_pass_segment(g, Vec3{0, -30, 0}, Vec3{0, 30, 0}, ev) == GATE_PASS_FORWARD);
    CHECK(std::fabs(ev.t - 0.5f) < 1e-5f);
}

// ── Маски проёма ─────────────────────────────────────────────────────
static void test_masks() {
    // RECT.
    CHECK(gate_aperture(GATE_MASK_RECT, 0.5f, 0.5f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_RECT, 1.5f, 0.0f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_RECT, 0.0f, -1.5f, 1.0f, 1.0f));
    // ELLIPSE: угол рамки отсекается.
    CHECK(gate_aperture(GATE_MASK_ELLIPSE, 0.0f, 1.0f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_ELLIPSE, 0.8f, 0.8f, 1.0f, 1.0f));
    // HEX: плоский верх в середине, сужение к краям.
    CHECK(gate_aperture(GATE_MASK_HEX, 0.0f, 1.0f, 1.0f, 1.0f));
    CHECK(gate_aperture(GATE_MASK_HEX, 0.4f, 0.95f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_HEX, 0.9f, 0.9f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_HEX, 1.1f, 0.0f, 1.0f, 1.0f));
    // PLANE: без ограничений.
    CHECK(gate_aperture(GATE_MASK_PLANE, 100.0f, -50.0f, 1.0f, 1.0f));
    // MULTI_RECT (ladder): три проёма столбиком.
    CHECK(gate_aperture(GATE_MASK_MULTI_RECT, 0.0f, 0.0f, 1.0f, 1.0f));
    CHECK(gate_aperture(GATE_MASK_MULTI_RECT, 0.0f, 2.25f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_MULTI_RECT, 0.0f, 1.12f, 1.0f, 1.0f));
    CHECK(!gate_aperture(GATE_MASK_MULTI_RECT, 1.5f, 0.0f, 1.0f, 1.0f));
}

// ── Трекер: порядок, пропуск, телепорт ───────────────────────────────
static void test_order() {
    Gate gates[3] = {make_gate(0.0f), make_gate(10.0f), make_gate(20.0f)};
    GatePassTracker t;
    gate_pass_init(t, 3);
    feed(t, gates, Vec3{-1, -1, 0}, 0.1f);   // инициализация prev

    // miss-order: пролёт ворот 1, когда ожидаются 0.
    CHECK(cross_fwd(t, gates, 1) == 0);
    CHECK(t.next == 0);
    // skip: пролёт ворот 2, когда ожидаются 0.
    CHECK(cross_fwd(t, gates, 2) == 0);
    CHECK(t.next == 0);
    // правильные ворота.
    CHECK(cross_fwd(t, gates, 0) == 1);
    CHECK(t.next == 1);

    // backward по ожидаемым воротам: событие есть, прогресса нет.
    CHECK(cross_back(t, gates, 1) == 1);
    CHECK(t.next == 1);

    // телепорт (неправдоподобно длинный сегмент): событий нет.
    feed(t, gates, Vec3{500, 500, 50}, 0.01f);
    CHECK(t.next == 1);
}

// ── Спавн ровно на плоскости ─────────────────────────────────────────
static void test_spawn_on_plane() {
    Gate gates[1] = {make_gate(0.0f)};
    GatePassTracker t;
    gate_pass_init(t, 1);
    feed(t, gates, Vec3{0, 0, 0}, 0.1f);                  // ровно на плоскости
    CHECK(feed(t, gates, Vec3{0, 0.5f, 0}, 0.1f) == 0);   // ложного PASS нет
    CHECK(feed(t, gates, Vec3{0, 1.5f, 0}, 0.1f) == 0);
    CHECK(t.next == 0);

    // Реальный пролёт после этого по-прежнему засчитывается.
    GatePassTracker t2;
    gate_pass_init(t2, 1);
    feed(t2, gates, Vec3{0, -1.0f, 0}, 0.1f);
    CHECK(feed(t2, gates, Vec3{0, 1.0f, 0}, 0.1f) == 1);
    CHECK(t2.next == 0);   // gate_count = 1: после прохода снова ожидаем 0
}

// ── Двойное срабатывание и cooldown 250 мс ───────────────────────────
static void test_double_tick() {
    Gate gates[1] = {make_gate(0.0f)};
    GatePassTracker t;
    gate_pass_init(t, 1);
    feed(t, gates, Vec3{0, -1, 0}, 0.1f);
    CHECK(feed(t, gates, Vec3{0, 1, 0}, 0.1f) == 1);      // PASS, next снова 0
    // В течение 250 мс повторные пересечения подавлены (любое направление).
    CHECK(feed(t, gates, Vec3{0, -1, 0}, 0.05f) == 0);
    CHECK(feed(t, gates, Vec3{0, 1, 0}, 0.05f) == 0);
    // Ждём истечения cooldown, не пересекая плоскость.
    for (u32 i = 0; i < 3; ++i)
        CHECK(feed(t, gates, Vec3{0, 1.0f + 0.1f * static_cast<f32>(i + 1), 0}, 0.1f) == 0);
    // Backward теперь проходит как WRONG-событие.
    GatePassEvent ev;
    CHECK(feed(t, gates, Vec3{0, -1, 0}, 0.05f, &ev) == 1);
    CHECK(ev.kind == GATE_PASS_BACKWARD);
    // Снова выжидаем cooldown и пролетаем forward.
    for (u32 i = 0; i < 3; ++i)
        CHECK(feed(t, gates, Vec3{0, -1.0f - 0.1f * static_cast<f32>(i + 1), 0}, 0.1f) == 0);
    CHECK(feed(t, gates, Vec3{0, 1, 0}, 0.05f, &ev) == 1);
    CHECK(ev.kind == GATE_PASS_FORWARD);
}

// ── High-speed: один шаг на 60 м ─────────────────────────────────────
static void test_high_speed() {
    Gate gates[1] = {make_gate(0.0f)};
    GatePassTracker t;
    gate_pass_init(t, 1);
    feed(t, gates, Vec3{0, -30, 0}, 0.5f);
    GatePassEvent ev;
    CHECK(feed(t, gates, Vec3{0, 30, 0}, 1.0f, &ev) == 1);
    CHECK(ev.kind == GATE_PASS_FORWARD);
    CHECK(std::fabs(ev.t - 0.5f) < 1e-5f);
}

int main() {
    test_segment();
    test_masks();
    test_order();
    test_spawn_on_plane();
    test_double_tick();
    test_high_speed();

    if (failures) {
        std::printf("test_gate_pass: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_gate_pass: PASS\n");
    return 0;
}
