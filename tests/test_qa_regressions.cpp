// A6-18: независимые QA-регрессии по уже слитым задачам (не заменяют тесты
// владельцев, а фиксируют их инварианты отдельными ассертами).
//
//  1. Golden-хэши мира (A3-20/A3-21). Отчёт 3f фиксирует merged VBO
//     `cd07b4ad2066e64b` и collision soup `78087771` (native == WASM).
//     test_world.cpp проверяет только равенство двух прогонов между собой,
//     поэтому подмена эталона в отчёте не ловится. Здесь значения закреплены
//     числом: любое осознанное изменение мира обязано обновить и отчёт 3f,
//     и этот тест.
//  2. Бюджеты и целостность коллизий: collision_tris <= MAX_TRIS,
//     террейн запечён полной сеткой, счётчики пропусков/закопанных нули.
//  3. Отсутствие «дыр» в пространственной хеш-сетке: вертикальный свип в
//     выборке точек арены обязан во что-то попасть и не оказаться под землёй.
//  4. Пост-центровой пик угловой скорости. A2-13 перенёс окно санити-пика
//     test_yaw_inertia на время отклонения стика (DoD-порог 0.1 рад/с на
//     +0.3 с не менялся), но прежняя проверка ловила и переходный всплеск
//     сразу после возврата стика. Здесь он меряется непрерывно по всем трём
//     осям: старый баг «доедания» давал ~2.3 рад/с, допуск 0.5 (5× DoD).
//  5. NaN-карантин phys_step (BUG-03) и детерминизм прогона.
//  6. Детерминированная математика мира (A3-21) сверяется с эталонной libm:
//     сам мир от libm не зависит, но полиномы обязаны быть верными.
#include "world/world_gen.h"
#include "world/world_bake.h"
#include "world/world_detmath.h"
#include "world/track.h"
#include "world/terrain.h"
#include "physics/collision.h"
#include "physics/physics.h"
#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace fs;

// A3-11: шейдер делает smoothstep(u_blur_start, u_blur_start*1.5, speed);
// при нуле границы это деление на 0 в GLSL. Константа обязана быть > 0.
static_assert(MB_START_SPEED > 0.0f, "MB_START_SPEED must be > 0 for smoothstep");
static_assert(MB_TAPS > 1u, "motion blur with no taps");

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// ── 1-3: мир ────────────────────────────────────────────────────────────
static void test_world_golden() {
    static Track track;
    CHECK(world_generate(DEFAULT_SEED, track));

    const WorldBaked baked = world_bake_result();
    const CollisionWorld& cw = world_bake_collision();
    std::printf("  world: verts=%u merged=%016llx coll=%u hash=%08x terrain=%u "
                "buried=%u skipped=%u/%u\n",
                baked.vert_count,
                static_cast<unsigned long long>(baked.hash), baked.collision_tris,
                baked.collision_hash, baked.terrain_tris, baked.obstacles_buried,
                baked.obstacles_skipped, baked.gates_skipped);

    // Golden-значения отчёта 3f (A3-21): native == WASM, один seed = один мир.
    // A3-32/A3-33 (3b): значения пересчитаны после осознанной смены контента
    // мира — таксономии ворот v2 и rule-engine размещения препятствий.
    // A3-38 (3b): повторный пересчёт после расширения реестра анкеров
    // (floor/ceiling/wall/corner/stand/track/platform) и посадки по поверхности
    // анкера. A3-34 (3e, merge): merged-хэш учитывает LED-полосы ворот, коллизия
    // не изменилась. Структурные проверки ниже не менялись; детерминизм
    // (два вызова world_generate с одним seed) проверяет test_world.
    // A3-54 (3f): collision_hash пересчитан — стойки ворот в коллизии теперь
    // строятся по полному v2-type (gate_archetype_spec(g.type)), а не по
    // легаси-архетипу g.type & 3. Merged VBO не изменился (LED/анкеры уже в main).
    // A3-39 (3b): пересчёт после осознанной смены контента — квоты композиций
    // 1-3-9 на сектор, маска плотности у трассы и вариантные силуэты модулей.
    // A3-41 (3b): кит open_rocks_v1 — hero-лендмарки секторов (скала-палец,
    // меса, арка, дерево-гигант) и декорации старта/обрыва; размещение
    // препятствий не менялось, изменился только merged VBO.
    // A3-56 (3b): merged-хэш пересчитан после выравнивания ladder-ворот с
    // хит-зоной MULTI_RECT: проёмы симметричны Gate.p (центры 0, ±1.770),
    // перекладина занимает ровно промежуток между хит-зонами. Коллизия не
    // изменилась (478fa135): стойки в bake строятся от GateClassSpec, а не от
    // визуальной раскладки ladder.
    // Для A6: значения native-прогона; детерминизм проверяет test_world.
    CHECK(baked.hash == 0x81fb9538ed9a55cfULL);
    CHECK(baked.collision_hash == 0x478fa135u);
    CHECK(baked.collision_tris == 37968u);

    // Бюджеты: 32768 террейн (полная 2-м сетка) + 4800 препятствия + 400 ворота.
    CHECK(baked.collision_tris <= MAX_TRIS);
    CHECK(baked.terrain_tris == TERRAIN_COLLISION_TRIS);
    CHECK(baked.terrain_tris + baked.obstacle_tris + baked.gate_post_tris ==
          baked.collision_tris);
    CHECK(baked.obstacles_skipped == 0);
    CHECK(baked.gates_skipped == 0);
    CHECK(baked.obstacles_buried == 0);
    CHECK(baked.non_finite == 0);
    CHECK(baked.collision_failures == 0);
    CHECK(cw.triangle_count() == baked.collision_tris);
    CHECK(world_gen_last_stats().overflow == 0);
    CHECK(world_gen_last_stats().section_overflow == 0);

    // Нет дыр в хеш-сетке: из точки над ареной вертикальный свип обязан
    // во что-то попасть, и контакт не может быть ниже видимой поверхности.
    u32 misses = 0, below = 0;
    const u32 probes = 81;
    for (i32 gy = -96; gy <= 96; gy += 24) {
        for (i32 gx = -96; gx <= 96; gx += 24) {
            const f32 x = static_cast<f32>(gx);
            const f32 y = static_cast<f32>(gy);
            Hit hit{};
            if (!cw.sphere_sweep(Vec3{x, y, 40.0f}, Vec3{x, y, -5.0f},
                                 DRONE_SPHERE_R, hit) || !hit.hit) {
                ++misses;
                continue;
            }
            if (!std::isfinite(hit.point.z) ||
                hit.point.z < world_height_at(x, y) - 0.5f) ++below;
        }
    }
    std::printf("  terrain probes: %u points, misses=%u below=%u\n", probes, misses, below);
    CHECK(misses == 0);
    CHECK(below == 0);
}

// ── 4: пост-центровой пик по трём осям ──────────────────────────────────
// axis: 0 = roll, 1 = pitch, 2 = yaw. Возвращает непрерывный максимум |w|
// за 0.5 с ПОСЛЕ возврата стика в центр; stim_peak — пик во время отклонения
// (доказательство, что стимул реально разогнал ось). Сценарий совпадает с
// test_yaw_inertia/test_rp_inertia: газ 0.5, рампа 2.5/с, центр в 1.0 с.
static f32 run_axis_post_peak(u32 axis, f32& stim_peak) {
    fc_init(nullptr);
    phys_init(nullptr);
    phys_reset(Vec3{0, 0, 1}, Quat{1, 0, 0, 0});

    FCInput in{};
    in.armed = 1;
    in.rc[0] = 0.5f;
    FCOutput out{};

    const f32 T_STICK_ON = 0.3f, T_STICK_OFF = 0.8f, T_CENTER = 1.0f;
    const f32 RAMP_PER_S = 2.5f;
    const u32 TOTAL_TICKS = 3200;
    const f32 mx = RAMP_PER_S * PHYS_DT;

    f32 stick = 0.0f;
    f32 during = 0.0f, after = 0.0f;
    for (u32 tick = 0; tick < TOTAL_TICKS; ++tick) {
        const f32 t = tick * PHYS_DT;
        const f32 target = (t >= T_STICK_ON && t < T_STICK_OFF) ? 0.5f : 0.0f;
        stick += clampf(target - stick, -mx, mx);
        in.rc[axis + 1] = stick;

        const BodyState& s = phys_state();
        in.gyro[0] = s.w.x; in.gyro[1] = s.w.y; in.gyro[2] = s.w.z;
        in.vbat = s.vbat;
        for (u32 m = 0; m < 4; ++m) in.rpm[m] = s.motor[m].rpm();
        in.tick = tick;
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        phys_step(out, PHYS_DT);

        const BodyState& q = phys_state();
        const f32 w = (axis == 0) ? q.w.x : ((axis == 1) ? q.w.y : q.w.z);
        const f32 aw = std::fabs(w);
        if (t < T_CENTER) {
            if (aw > during) during = aw;
        } else if (t <= T_CENTER + 0.5f) {
            if (aw > after) after = aw;
        }
    }
    stim_peak = during;
    return after;
}

static void test_post_center_peak() {
    const char* names[3] = {"roll", "pitch", "yaw"};
    for (u32 axis = 0; axis < 3; ++axis) {
        f32 stim = 0.0f;
        const f32 after = run_axis_post_peak(axis, stim);
        std::printf("  [%s] stim peak=%.3f rad/s, continuous max after center (0..0.5 s)=%.3f\n",
                    names[axis], static_cast<double>(stim), static_cast<double>(after));
        CHECK(stim > 1.0f);        // стимул был, окно не пустое
        CHECK(after <= 0.5f);      // 5× DoD: нет отскока/всплеска после центра
    }
}

// ── 5: NaN-карантин и детерминизм физики ───────────────────────────────
static bool state_finite() {
    const BodyState& s = phys_state();
    return std::isfinite(s.p.x) && std::isfinite(s.p.y) && std::isfinite(s.p.z) &&
           std::isfinite(s.v.x) && std::isfinite(s.v.y) && std::isfinite(s.v.z) &&
           std::isfinite(s.w.x) && std::isfinite(s.w.y) && std::isfinite(s.w.z) &&
           std::isfinite(s.q.w) && std::isfinite(s.q.x) &&
           std::isfinite(s.q.y) && std::isfinite(s.q.z);
}

static void test_nan_quarantine() {
    phys_init(nullptr);
    phys_reset(Vec3{0, 0, 1}, Quat{1, 0, 0, 0});
    const BodyState before = phys_state();

    FCOutput bad{};
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    for (u32 m = 0; m < 4; ++m) bad.motor[m] = nan;
    phys_step(bad, PHYS_DT);
    const BodyState& s = phys_state();
    CHECK(state_finite());
    CHECK(s.p.x == before.p.x && s.p.y == before.p.y && s.p.z == before.p.z);
    CHECK(s.w.x == before.w.x && s.w.y == before.w.y && s.w.z == before.w.z);

    // После карантина симуляция продолжается нормально.
    FCOutput ok{};
    for (u32 i = 0; i < 100; ++i) phys_step(ok, PHYS_DT);
    CHECK(state_finite());
}

static void test_determinism() {
    // Один и тот же сценарий дважды: состояние должно совпасть побитово
    // (нет скрытого статического состояния между прогонами).
    f32 stim1 = 0.0f, stim2 = 0.0f;
    run_axis_post_peak(2, stim1);
    const BodyState a = phys_state();
    run_axis_post_peak(2, stim2);
    const BodyState b = phys_state();
    CHECK(stim1 == stim2);
    CHECK(a.p.x == b.p.x && a.p.y == b.p.y && a.p.z == b.p.z);
    CHECK(a.v.x == b.v.x && a.v.y == b.v.y && a.v.z == b.v.z);
    CHECK(a.w.x == b.w.x && a.w.y == b.w.y && a.w.z == b.w.z);
    CHECK(a.q.w == b.q.w && a.q.x == b.q.x && a.q.y == b.q.y && a.q.z == b.q.z);
}

// ── 6: детерминированная математика мира vs libm ───────────────────────
// Мир считается только на det_*; тест (native) сверяет их с эталоном.
static void test_detmath() {
    f32 max_sin = 0.0f, max_cos = 0.0f, max_atan2 = 0.0f;
    for (i32 i = -64; i <= 64; ++i) {
        const f32 a = static_cast<f32>(i) * 0.5f;   // -32..32 рад
        f32 s = 0.0f, c = 0.0f;
        det_sincos(a, s, c);
        max_sin = std::fmax(max_sin, std::fabs(s - std::sin(a)));
        max_cos = std::fmax(max_cos, std::fabs(c - std::cos(a)));
    }
    for (i32 i = -32; i <= 32; ++i) {
        const f32 y = static_cast<f32>(i) * 0.25f;
        max_atan2 = std::fmax(max_atan2, std::fabs(det_atan2(y, 1.0f) - std::atan2(y, 1.0f)));
        max_atan2 = std::fmax(max_atan2, std::fabs(det_atan2(y, -1.0f) - std::atan2(y, -1.0f)));
        max_atan2 = std::fmax(max_atan2, std::fabs(det_atan2(1.0f, y) - std::atan2(1.0f, y)));
        max_atan2 = std::fmax(max_atan2, std::fabs(det_atan2(-1.0f, y) - std::atan2(-1.0f, y)));
    }
    std::printf("  detmath: max|d sin|=%.2e cos=%.2e atan2=%.2e\n",
                static_cast<double>(max_sin), static_cast<double>(max_cos),
                static_cast<double>(max_atan2));
    CHECK(max_sin < 1e-5f);
    CHECK(max_cos < 1e-5f);
    CHECK(max_atan2 < 1e-3f);   // заявлено ~1e-5 рад, запас на float
}

int main() {
    test_world_golden();
    test_detmath();
    test_post_center_peak();
    test_nan_quarantine();
    test_determinism();

    if (failures) {
        std::printf("test_qa_regressions: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_qa_regressions: PASS\n");
    return 0;
}
