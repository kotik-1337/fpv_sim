// A3-42: активный гоночный маршрут Open Space (эпик A9-09, слой [1]).
//
// Проверяем контракт include/world/track.h:
//  - маршрут отдельно от бюджета gate[100]: 24–36 активных ворот, круг 300–450 м;
//  - тематические секторы: старт первым, флаги на старте, dive с высокого сброса;
//  - достижимость: поворот и набор высоты между соседними воротами в лимитах;
//  - ворота не в склоне и выше поверхности (по террейну, уже построенному [2]);
//  - детерминизм: один seed → бит-в-бит одинаковый маршрут (FNV-1a).
#include "world/world_gen.h"
#include "world/track.h"
#include "world/terrain.h"
#include "world/loc_dsl.h"
#include "world/structures.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// FNV-1a по элементам маршрута: независимый отпечаток для сравнения прогонов.
static u32 fnv_u32(u32 h, u32 v) {
    for (u32 i = 0; i < 4; ++i) {
        h = (h ^ ((v >> (i * 8u)) & 0xFFu)) * 16777619u;
    }
    return h;
}
static u32 hash_route(const Track& t) {
    u32 h = 2166136261u;
    h = fnv_u32(h, t.route_count);
    for (u32 i = 0; i < t.route_count; ++i) {
        h = fnv_u32(h, t.route[i]);
        h = fnv_u32(h, t.route_kind[i]);
    }
    return h;
}
static bool same_route(const Track& a, const Track& b) {
    if (a.route_count != b.route_count) return false;
    if (std::memcmp(a.route, b.route, a.route_count * sizeof(a.route[0])) != 0) return false;
    if (std::memcmp(a.route_kind, b.route_kind, a.route_count * sizeof(a.route_kind[0])) != 0)
        return false;
    if (std::memcmp(&a.route_length, &b.route_length, sizeof(a.route_length)) != 0) return false;
    return a.route_hash == b.route_hash;
}

int main() {
    // Локация Open Space: дефолты архетипа `open` и seed из locations/open_dune.loc.
    static LocationDesc loc;
    loc_defaults(loc, LOC_ARCH_OPEN);
    loc.seed = 0xC0FFEEu;

    static Track a;
    CHECK(world_generate(loc, a));

    RouteProfile prof;
    route_profile(loc.archetype, prof);

    // ── Контракт маршрута: размер, длина, целостность ────────────────
    CHECK(a.route_count >= prof.gate_min);
    CHECK(a.route_count <= prof.gate_max);
    CHECK(a.route_count <= ROUTE_MAX);
    CHECK(a.route_length >= prof.length_min);
    CHECK(a.route_length <= prof.length_max);
    CHECK(a.route[0] == 0);
    CHECK(a.route_kind[0] == ROUTE_KIND_START);
    CHECK(a.gate[0].flags & GATE_FLAG_START_FINISH);   // старт/финиш помечен

    bool seen[GATE_COUNT] = {};
    u32 unique = 0;
    for (u32 i = 0; i < a.route_count; ++i) {
        const u32 g = a.route[i];
        if (g < a.gate_count && g < GATE_COUNT && !seen[g]) { seen[g] = true; ++unique; }
        CHECK(a.route_kind[i] < ROUTE_KIND_COUNT);
    }
    CHECK(unique == a.route_count);

    // ── Аудит по террейну [2]: склон, земля, достижимость, dive ───────
    RouteAudit au;
    CHECK(track_route_audit(a, au));
    CHECK(au.valid);
    CHECK(au.terrain);            // world_generate уже построил [2]
    CHECK(au.gates == a.route_count);
    CHECK(au.hash == a.route_hash);
    CHECK(au.hash == hash_route(a));
    CHECK(au.flags >= 2);         // стартовые флаги
    CHECK(au.dive >= 1);          // есть dive-ворота
    CHECK(au.dive_drop_m >= 1.0f);   // dive реально сбрасывает высоту
    CHECK(au.dive_from_mesa >= 1);   // меза-обрыв в контексте dive
    CHECK(au.nearest_mesa_m <= ROUTE_MESA_SIGHT_M);
    CHECK(au.in_slope == 0);      // ни одних ворот на склоне круче 15°
    CHECK(au.below_ground == 0);  // все ворота выше земли
    CHECK(au.dive_blocked == 0);  // сегмент dive не упирается в рельеф
    CHECK(au.max_turn_deg <= ROUTE_TURN_MAX_DEG + 1e-3f);
    CHECK(au.max_climb_deg <= ROUTE_CLIMB_MAX_DEG + 1e-3f);

    // ── Детерминизм: один seed → бит-в-бит тот же маршрут ────────────
    static Track b;
    CHECK(world_generate(loc, b));
    CHECK(same_route(a, b));
    CHECK(hash_route(b) == hash_route(a));
    RouteAudit aub;
    CHECK(track_route_audit(b, aub));
    CHECK(aub.hash == au.hash);

    // ── Другой seed → другой маршрут ──────────────────────────────────
    static Track c;
    loc.seed = 0xC0FFEFu;
    CHECK(world_generate(loc, c));
    CHECK(c.route_hash != a.route_hash || c.route_count != a.route_count);

    // ── Робастность по seed: маршрут в целевых диапазонах всегда ─────
    // Только слой [1] (без террейна), быстрый прогон по seed'ам.
    static WorldVertex verts[MAX_VERTS];
    static WorldBuilder wb;
    world_builder_init(wb, verts, MAX_VERTS);
    u32 ranges_ok = 0, reach_ok = 0, tested = 0;
    u32 cnt_min = ROUTE_MAX, cnt_max = 0;
    f32 len_min = 1e30f, len_max = 0.0f;
    for (u32 seed = 0; seed < 64; ++seed) {
        static Track t;
        t = Track{};
        t.seed = seed;
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_LAYOUT);
        wb.begin_layer(WORLD_LAYER_LAYOUT);
        world_gen_layout(wb, rng, t);
        ++tested;
        if (t.route_count < cnt_min) cnt_min = t.route_count;
        if (t.route_count > cnt_max) cnt_max = t.route_count;
        if (t.route_length < len_min) len_min = t.route_length;
        if (t.route_length > len_max) len_max = t.route_length;
        if (t.route_count >= prof.gate_min && t.route_count <= prof.gate_max &&
            t.route_length >= prof.length_min && t.route_length <= prof.length_max)
            ++ranges_ok;
        RouteAudit ta;
        if (track_route_audit(t, ta) && ta.max_turn_deg <= ROUTE_TURN_MAX_DEG + 1e-3f &&
            ta.max_climb_deg <= ROUTE_CLIMB_MAX_DEG + 1e-3f && ta.dive >= 1)
            ++reach_ok;
    }
    CHECK(tested == 64);
    CHECK(ranges_ok == tested);
    CHECK(reach_ok == tested);

    // ── Карта маршрута (для отчёта) ───────────────────────────────────
    std::printf("  route: %u gates, length %.2f m, hash %08x, turn %.1f deg, "
                "climb %.1f deg, dive drop %.2f m, mesa %.1f m\n",
                a.route_count, static_cast<double>(a.route_length), a.route_hash,
                static_cast<double>(au.max_turn_deg),
                static_cast<double>(au.max_climb_deg),
                static_cast<double>(au.dive_drop_m),
                static_cast<double>(au.nearest_mesa_m));
    std::printf("  64 seeds: gates %u..%u, length %.1f..%.1f m\n",
                cnt_min, cnt_max, static_cast<double>(len_min),
                static_cast<double>(len_max));
    std::printf("  map:");
    for (u32 i = 0; i < a.route_count; ++i) {
        const Gate& g = a.gate[a.route[i]];
        std::printf(" %u:%s@%.1f", a.route[i], route_gate_kind_name(a.route_kind[i]),
                    static_cast<double>(g.p.z));
        if (i % 8 == 7 && i + 1 < a.route_count) std::printf("\n      ");
    }
    std::printf("\n");

    if (failures) {
        std::printf("test_open_layout: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_open_layout: PASS\n");
    return 0;
}
