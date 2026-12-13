// A3-38: тесты реестра анкеров и движка правил размещения (слой [3]).
//
// Проверяет:
//  1. Реестр: у каждого анкера есть имя, поверхность, радиус и clearance.
//  2. Геометрию анкеров на открытых и indoor-границах: floor/ceiling/wall/
//     corner/stand и остальные дают точки только в допустимой области.
//  3. Маски: точки вне поверхности/объёма отвергаются.
//  4. Полный мир: каждый объект имеет правило и анкер, нет пересечений OBB,
//     нет объектов в коридоре трассы, нет висящих пропсов, бюджет вершин.
#include "world/structures.h"
#include "world/world_gen.h"
#include "world/world_detmath.h"
#include "world/track.h"
#include "world/terrain.h"
#include "core/constants.h"
#include "core/math.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool finite3(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
static bool nearf(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

// ── 2D-OBB SAT (та же проверка, что в structures.cpp) ─────────────────
struct Box2 {
    f32 cx, cy;
    f32 ax[2][2];   // единичные оси
    f32 h[2];       // полуразмеры вдоль осей
};

static Box2 box2_of(const Obstacle& o) {
    Box2 r;
    r.cx = o.p.x;
    r.cy = o.p.y;
    const Vec3 x = q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 y = q_rotate(o.q, Vec3{0.0f, 1.0f, 0.0f});
    f32 lx = std::sqrt(x.x * x.x + x.y * x.y);
    f32 ly = std::sqrt(y.x * y.x + y.y * y.y);
    if (lx < 1e-6f) { lx = 1.0f; r.ax[0][0] = 1.0f; r.ax[0][1] = 0.0f; }
    else { r.ax[0][0] = x.x / lx; r.ax[0][1] = x.y / lx; }
    if (ly < 1e-6f) { ly = 1.0f; r.ax[1][0] = 0.0f; r.ax[1][1] = 1.0f; }
    else { r.ax[1][0] = y.x / ly; r.ax[1][1] = y.y / ly; }
    r.h[0] = o.half.x * lx;
    r.h[1] = o.half.y * ly;
    return r;
}

static bool overlap2(const Box2& a, const Box2& b) {
    const f32 dx = b.cx - a.cx, dy = b.cy - a.cy;
    for (u32 k = 0; k < 4; ++k) {
        const f32 lx = (k < 2) ? a.ax[k][0] : b.ax[k - 2][0];
        const f32 ly = (k < 2) ? a.ax[k][1] : b.ax[k - 2][1];
        const f32 dist = std::fabs(dx * lx + dy * ly);
        f32 ra = 0.0f, rb = 0.0f;
        for (u32 i = 0; i < 2; ++i)
            ra += std::fabs(a.ax[i][0] * lx + a.ax[i][1] * ly) * a.h[i];
        for (u32 i = 0; i < 2; ++i)
            rb += std::fabs(b.ax[i][0] * lx + b.ax[i][1] * ly) * b.h[i];
        if (dist > ra + rb) return false;
    }
    return true;
}

// Минимальная высота OBB (8 углов) и максимальная.
static void obb_z_range(const Obstacle& o, f32& z_min, f32& z_max) {
    z_min = 1e30f;
    z_max = -1e30f;
    for (u32 k = 0; k < 8; ++k) {
        const Vec3 lc = {(k & 1u) ? o.half.x : -o.half.x,
                         (k & 2u) ? o.half.y : -o.half.y,
                         (k & 4u) ? o.half.z : -o.half.z};
        const f32 z = v3_add(o.p, q_rotate(o.q, lc)).z;
        if (z < z_min) z_min = z;
        if (z > z_max) z_max = z;
    }
}

// Расстояние от точки до замкнутой полилинии трассы (192 отсчёта, как в [3]).
struct Polyline {
    Vec3 p[192];
    u32 n;
};

static void polyline_init(Polyline& pl) {
    pl.n = 192;
    for (u32 i = 0; i < pl.n; ++i) {
        Vec3 pos, tan;
        if (!track_layout_at(static_cast<f32>(i) / static_cast<f32>(pl.n), pos, tan)) {
            pl.p[i] = Vec3{0.0f, 0.0f, 0.0f};
            continue;
        }
        pl.p[i] = pos;
    }
}

static f32 dist_to_polyline(const Polyline& pl, f32 x, f32 y) {
    f32 best = 1e30f;
    for (u32 i = 0; i < pl.n; ++i) {
        const Vec3& a = pl.p[i];
        const Vec3& b = pl.p[(i + 1) % pl.n];
        const f32 ex = b.x - a.x, ey = b.y - a.y;
        const f32 l2 = ex * ex + ey * ey;
        f32 t = 0.0f;
        if (l2 > 1e-9f) t = clampf(((x - a.x) * ex + (y - a.y) * ey) / l2, 0.0f, 1.0f);
        const f32 dx = x - (a.x + ex * t), dy = y - (a.y + ey * t);
        const f32 d2 = dx * dx + dy * dy;
        if (d2 < best) best = d2;
    }
    return std::sqrt(best);
}

int main() {
    // ── 1. Реестр анкеров ─────────────────────────────────────────────
    CHECK(PROP_ANCHOR_COUNT == 12);
    for (u32 i = 0; i < PROP_ANCHOR_COUNT; ++i) {
        const AnchorSpec& s = anchor_spec(static_cast<u8>(i));
        CHECK(s.name != nullptr && s.name[0] != '\0');
        CHECK(s.surface <= ANCHOR_SURFACE_FREE);
        CHECK(s.radius > 0.0f);
        CHECK(s.clearance >= 0.0f);
        CHECK(prop_anchor_name(static_cast<u8>(i))[0] != '?');
    }
    // Имена из DSL: place-значения покрыты реестром.
    const char* dsl_names[] = {"floor", "ceiling", "wall", "grid", "bay",
                               "stand", "ridge", "corner", "track", "platform"};
    for (u32 i = 0; i < 10; ++i) {
        bool found = false;
        for (u32 k = 0; k < PROP_ANCHOR_COUNT && !found; ++k)
            found = std::strcmp(prop_anchor_name(static_cast<u8>(k)), dsl_names[i]) == 0;
        CHECK(found);
    }

    // ── 2. Геометрия анкеров: open и indoor ───────────────────────────
    SpaceBounds open;
    open.floor_z = 0.0f;
    open.ceiling_z = 30.0f;
    open.wall_radius = 60.0f;
    open.stand_r0 = 40.0f;
    open.stand_r1 = 60.0f;
    open.stand_h = 6.0f;
    open.flags = SPACE_HAS_WALLS;

    // Parking: низкий потолок и стены, без трибун. Stadium: высокий потолок,
    // стены и трибуны. Вместе покрывают весь indoor-набор DoD.
    SpaceBounds parking = open;
    parking.ceiling_z = 3.2f;
    parking.flags = SPACE_HAS_CEILING | SPACE_HAS_WALLS;
    SpaceBounds stadium = open;
    stadium.ceiling_z = 24.0f;
    stadium.stand_h = 4.0f;
    stadium.flags = SPACE_HAS_CEILING | SPACE_HAS_WALLS | SPACE_HAS_STANDS;

    for (u32 k = 0; k < PROP_ANCHOR_COUNT; ++k) {
        const u8 anchor = static_cast<u8>(k);
        u32 frames_open = 0, frames_parking = 0, frames_stadium = 0;
        for (u32 i = 0; i < 64; ++i) {
            const f32 a = 6.2831853f * static_cast<f32>(i) / 64.0f;
            f32 sa, ca;
            det_sincos(a, sa, ca);
            const Vec3 seed = {ca * 45.0f, sa * 45.0f, 1.5f};
            AnchorFrame af;
            if (anchor_frame(anchor, open, seed, Vec3{1.0f, 0.0f, 0.0f}, af)) {
                ++frames_open;
                CHECK(finite3(af.p));
                CHECK(nearf(v3_len(af.normal), 1.0f, 0.05f));
                CHECK(anchor_allowed(anchor, open, af.p));
            }
            if (anchor_frame(anchor, parking, seed, Vec3{0.0f, 1.0f, 0.0f}, af)) {
                ++frames_parking;
                CHECK(finite3(af.p));
                CHECK(nearf(v3_len(af.normal), 1.0f, 0.05f));
                CHECK(anchor_allowed(anchor, parking, af.p));
            }
            if (anchor_frame(anchor, stadium, seed, Vec3{0.0f, 1.0f, 0.0f}, af)) {
                ++frames_stadium;
                CHECK(finite3(af.p));
                CHECK(nearf(v3_len(af.normal), 1.0f, 0.05f));
                CHECK(anchor_allowed(anchor, stadium, af.p));
            }
        }
        // В indoor-границах доступны все анкоры; в open нет потолка/трибун.
        CHECK(frames_parking + frames_stadium > 0);
        if (anchor != PROP_ANCHOR_STAND) CHECK(frames_parking > 0);
        if (anchor == PROP_ANCHOR_CEILING) CHECK(frames_open == 0);
        if (anchor == PROP_ANCHOR_STAND) {
            CHECK(frames_open == 0);
            CHECK(frames_stadium > 0);
        }
    }

    // ── 3. Конкретная геометрия и маски ───────────────────────────────
    AnchorFrame af;
    CHECK(anchor_frame(PROP_ANCHOR_FLOOR, parking, Vec3{3.0f, -4.0f, 0.0f},
                       Vec3{1.0f, 0.0f, 0.0f}, af));
    CHECK(nearf(af.p.z, parking.floor_z, 1e-4f));
    CHECK(af.surface == ANCHOR_SURFACE_FLOOR);

    CHECK(anchor_frame(PROP_ANCHOR_CEILING, parking, Vec3{3.0f, -4.0f, 0.0f},
                       Vec3{1.0f, 0.0f, 0.0f}, af));
    CHECK(nearf(af.p.z, parking.ceiling_z, 1e-4f));
    CHECK(af.normal.z < -0.9f);
    CHECK(af.surface == ANCHOR_SURFACE_CEILING);

    CHECK(anchor_frame(PROP_ANCHOR_WALL, parking, Vec3{12.0f, 0.0f, 1.0f},
                       Vec3{0.0f, 1.0f, 0.0f}, af));
    CHECK(nearf(std::sqrt(af.p.x * af.p.x + af.p.y * af.p.y), parking.wall_radius, 1e-3f));
    CHECK(af.normal.x * af.p.x + af.normal.y * af.p.y < 0.0f);   // нормаль внутрь
    CHECK(af.surface == ANCHOR_SURFACE_WALL);

    CHECK(anchor_frame(PROP_ANCHOR_STAND, stadium, Vec3{50.0f, 0.0f, 0.0f},
                       Vec3{0.0f, 1.0f, 0.0f}, af));
    const f32 stand_r = std::sqrt(af.p.x * af.p.x + af.p.y * af.p.y);
    CHECK(stand_r >= stadium.stand_r0 && stand_r <= stadium.stand_r1);
    CHECK(af.p.z >= stadium.floor_z + stadium.stand_h * 0.5f);

    CHECK(anchor_frame(PROP_ANCHOR_CORNER, parking, Vec3{30.0f, 30.0f, 0.0f},
                       Vec3{1.0f, 0.0f, 0.0f}, af));
    CHECK(anchor_allowed(PROP_ANCHOR_CORNER, parking, af.p));

    // Негативные маски.
    CHECK(!anchor_allowed(PROP_ANCHOR_CEILING, parking, Vec3{0.0f, 0.0f, 1.0f}));
    CHECK(!anchor_allowed(PROP_ANCHOR_WALL, parking, Vec3{0.0f, 0.0f, 1.0f}));
    CHECK(!anchor_allowed(PROP_ANCHOR_STAND, stadium, Vec3{0.0f, 0.0f, 1.0f}));
    CHECK(!anchor_allowed(PROP_ANCHOR_FLOOR, parking,
                          Vec3{0.0f, 0.0f, parking.ceiling_z + 2.0f}));
    CHECK(!anchor_allowed(PROP_ANCHOR_GRID, parking, Vec3{4.0f, 4.0f, 0.0f}));  // не на узле
    CHECK(anchor_allowed(PROP_ANCHOR_GRID, parking, Vec3{8.0f, 16.0f, 0.0f}));

    // ── 4. Полный мир: правила, маски, пересечения, висящие ───────────
    static Track track;
    CHECK(world_generate(DEFAULT_SEED, track));
    const WorldGenStats stats = world_gen_last_stats();
    CHECK(stats.ok);
    CHECK(stats.overflow == 0);
    CHECK(stats.verts <= MAX_VERTS);
    CHECK(track.obs_count == OBSTACLE_COUNT);

    const SpaceBounds world_space = space_bounds_from_track(track);
    CHECK(world_space.wall_radius > 10.0f);

    u32 log_n = 0;
    const PropPlacement* log = structures_placement_log(log_n);
    CHECK(log_n == track.obs_count);
    u32 per_anchor[PROP_ANCHOR_COUNT] = {0};
    for (u32 i = 0; i < log_n; ++i) {
        CHECK(log[i].rule != 0);                     // каждый объект из правила
        CHECK(log[i].anchor < PROP_ANCHOR_COUNT);
        CHECK(log[i].tier < PROP_TIER_COUNT);
        ++per_anchor[log[i].anchor];
    }
    const PlacementStats& ps = structures_placement_stats();
    u32 tier_sum = 0;
    for (u32 t = 0; t < PROP_TIER_COUNT; ++t) tier_sum += ps.placed_tier[t];
    CHECK(tier_sum == track.obs_count);
    for (u32 a = 0; a < PROP_ANCHOR_COUNT; ++a)
        CHECK(per_anchor[a] == ps.placed_anchor[a]);
    // Иерархия 1-3-9 не вырождена: есть hero, supporting и filler.
    CHECK(ps.placed_tier[PROP_TIER_HERO] > 0);
    CHECK(ps.placed_tier[PROP_TIER_SUPPORTING] > 0);
    CHECK(ps.placed_tier[PROP_TIER_FILLER] > 0);

    Polyline pl;
    polyline_init(pl);

    u32 bad_mask = 0, in_corridor = 0, overlaps = 0, floating = 0, bad_z = 0;
    for (u32 i = 0; i < track.obs_count; ++i) {
        const Obstacle& o = track.obs[i];
        const u8 anchor = log[i].anchor;
        if (!anchor_allowed(anchor, world_space, o.p)) ++bad_mask;

        const f32 rad = std::sqrt(o.half.x * o.half.x + o.half.y * o.half.y);
        if (dist_to_polyline(pl, o.p.x, o.p.y) - rad < STRUCT_TRACK_CLEAR - 0.02f)
            ++in_corridor;

        const f32 ground = world_height_at(o.p.x, o.p.y);
        f32 z0, z1;
        obb_z_range(o, z0, z1);
        // Арка/рамка: коллизия — верхняя балка, ноги визуальные и стоят на земле.
        const bool portal = (o.type == OBS_ARCH_ARCH || o.type == OBS_ARCH_FRAME);
        if (!portal && z0 > ground + 0.75f) {
            ++floating;
            std::printf("  floating obs %u type=%u anchor=%s p=(%.1f %.1f %.1f) "
                        "z0=%.2f ground=%.2f\n", i, static_cast<u32>(o.type),
                        prop_anchor_name(anchor), static_cast<double>(o.p.x),
                        static_cast<double>(o.p.y), static_cast<double>(o.p.z),
                        static_cast<double>(z0), static_cast<double>(ground));
        }
        if (z1 < ground - 0.5f) ++bad_z;

        const Box2 a = box2_of(o);
        for (u32 j = i + 1; j < track.obs_count; ++j) {
            if (overlap2(a, box2_of(track.obs[j]))) ++overlaps;
        }
    }
    CHECK(bad_mask == 0);
    CHECK(in_corridor == 0);
    CHECK(overlaps == 0);
    CHECK(floating == 0);
    CHECK(bad_z == 0);

    // Открытый мир использует якоря поверхностей и полосы, indoor-набор
    // (ceiling/stand) зарезервирован для parking/stadium и проверен выше.
    std::printf("  anchors:");
    for (u32 a = 0; a < PROP_ANCHOR_COUNT; ++a)
        if (per_anchor[a]) std::printf(" %s=%u", prop_anchor_name(static_cast<u8>(a)), per_anchor[a]);
    std::printf("\n  tiers: hero=%u supporting=%u filler=%u | rejects: mask=%u corridor=%u "
                "gate=%u slope=%u poisson=%u arena=%u budget=%u | hash=%08x\n",
                ps.placed_tier[PROP_TIER_HERO], ps.placed_tier[PROP_TIER_SUPPORTING],
                ps.placed_tier[PROP_TIER_FILLER], ps.rejected_mask, ps.rejected_corridor,
                ps.rejected_gate, ps.rejected_slope, ps.rejected_poisson,
                ps.rejected_arena, ps.rejected_budget, ps.hash);

    if (failures) {
        std::printf("test_placement: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_placement: PASS\n");
    return 0;
}
