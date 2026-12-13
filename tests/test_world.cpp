// A6-15: приёмочные тесты процедурного мира (A9-07, ТЗ §6.7).
//
// Покрывает контракт world/world_gen.h: детерминизм по seed, полноту Track,
// конечность полей, коллизии [6] (world_bake), высоту террейна [2] и атлас [5].
// Легаси-путь track_generate остаётся в test_track.cpp и здесь не дублируется.
#include "world/world_gen.h"
#include "world/world_bake.h"
#include "world/track.h"
#include "world/terrain.h"
#include "world/texture_gen.h"
#include "world/structures.h"
#include "physics/collision.h"
#include "core/constants.h"
#include "core/math.h"
#include "core/timer.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// ── Побитовые хэши: сравнение двух миров без хрупкости к padding'у ──────
static u32 fnv1a_bytes(u32 h, const void* data, u32 bytes) {
    const u8* p = static_cast<const u8*>(data);
    for (u32 i = 0; i < bytes; ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static u32 fnv1a_u32(u32 h, u32 v) { return fnv1a_bytes(h, &v, sizeof(v)); }
static u32 fnv1a_f32(u32 h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return fnv1a_u32(h, bits);
}
static u32 fnv1a_vec3(u32 h, Vec3 p) {
    h = fnv1a_f32(h, p.x); h = fnv1a_f32(h, p.y);
    return fnv1a_f32(h, p.z);
}
static u32 fnv1a_quat(u32 h, Quat q) {
    h = fnv1a_f32(h, q.w); h = fnv1a_f32(h, q.x); h = fnv1a_f32(h, q.y);
    return fnv1a_f32(h, q.z);
}

static bool finite3(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
static bool finiteq(Quat q) {
    return std::isfinite(q.w) && std::isfinite(q.x) &&
           std::isfinite(q.y) && std::isfinite(q.z);
}
static f32 quat_len(Quat q) {
    return std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

// Хэш всего значимого состояния Track: массивы и счётчики по полям
// (padding не участвует, поэтому сравнение переносимо между сборками).
static u32 hash_track(const Track& t) {
    u32 h = 2166136261u;
    h = fnv1a_u32(h, t.gate_count);
    for (u32 i = 0; i < GATE_COUNT; ++i) {
        h = fnv1a_vec3(h, t.gate[i].p);
        h = fnv1a_quat(h, t.gate[i].q);
        h = fnv1a_u32(h, t.gate[i].type);
        h = fnv1a_u32(h, t.gate[i].flags);
    }
    h = fnv1a_u32(h, t.obs_count);
    for (u32 i = 0; i < OBSTACLE_COUNT; ++i) {
        h = fnv1a_vec3(h, t.obs[i].p);
        h = fnv1a_quat(h, t.obs[i].q);
        h = fnv1a_vec3(h, t.obs[i].half);
        h = fnv1a_u32(h, t.obs[i].type);
        h = fnv1a_u32(h, t.obs[i].id);
    }
    h = fnv1a_f32(h, t.arena_radius);
    h = fnv1a_u32(h, t.seed);
    h = fnv1a_u32(h, t.sector_count);
    for (u32 i = 0; i < SECTOR_COUNT; ++i) {
        h = fnv1a_vec3(h, t.sector[i].center);
        h = fnv1a_f32(h, t.sector[i].radius);
        h = fnv1a_u32(h, t.sector[i].palette);
        h = fnv1a_u32(h, t.sector[i].density);
        h = fnv1a_u32(h, t.sector[i].style);
    }
    h = fnv1a_vec3(h, t.spawn);
    h = fnv1a_quat(h, t.spawn_q);
    return fnv1a_u32(h, t.terrain_origin);
}

// Сырые байты Track (как в спеке A9-07): доказывает бит-в-бит равенство,
// включая поля без padding-хрупкости на этой сборке.
static u32 hash_track_bytes(const Track& t) {
    return fnv1a_bytes(2166136261u, &t, static_cast<u32>(sizeof(Track)));
}

// Хэш всей цепочки мипмапов атласа (уровни 0..TEX_MIP_LEVELS-1).
static u32 hash_atlas_mips() {
    u32 h = 2166136261u;
    for (u32 level = 0; level < TEX_MIP_LEVELS; ++level) {
        const u8* p = world_atlas_mip(level);
        const u32 dim = world_atlas_mip_size(level);
        if (!p) return 0;
        h = fnv1a_bytes(h, p, dim * dim * 4u);
    }
    return h;
}

int main() {
    // ── Генерация №1: полный пайплайн [1]..[6] ─────────────────────────
    static Track a;
    const u64 t0 = timer_now_us();
    const bool ok_a = world_generate(DEFAULT_SEED, a);
    const u64 dt = timer_now_us() - t0;
    CHECK(ok_a);
    constexpr u64 WORLD_GEN_BUDGET_US = 500000;   // ТЗ §2.6: WORLD_GEN_BUDGET_MS = 500
    CHECK(dt < WORLD_GEN_BUDGET_US);
    const WorldGenStats stats_a = world_gen_last_stats();
    CHECK(stats_a.ok);
    CHECK(stats_a.overflow == 0);
    CHECK(stats_a.section_overflow == 0);

    const WorldBaked baked_a = world_bake_result();
    const u32 col_tris_a = world_bake_collision().triangle_count();
    const u32 track_hash_a = hash_track(a);
    const u32 track_bytes_a = hash_track_bytes(a);
    const u32 terrain_hash_a = terrain_hash();
    const u32 atlas_hash_a = hash_atlas_mips();

    // ── Полнота и валидность Track ─────────────────────────────────────
    CHECK(a.gate_count == GATE_COUNT);
    CHECK(a.obs_count == OBSTACLE_COUNT);
    CHECK(a.sector_count == SECTOR_COUNT);
    CHECK(a.seed == DEFAULT_SEED);
    CHECK(a.arena_radius > 0.0f);

    u32 bad = 0;
    for (u32 i = 0; i < a.gate_count && i < GATE_COUNT; ++i) {
        const Gate& g = a.gate[i];
        if (!finite3(g.p) || !finiteq(g.q) ||
            std::fabs(quat_len(g.q) - 1.0f) > 1e-3f || g.p.z < 0.0f) ++bad;
    }
    for (u32 i = 0; i < a.obs_count && i < OBSTACLE_COUNT; ++i) {
        const Obstacle& o = a.obs[i];
        if (!finite3(o.p) || !finiteq(o.q) || !finite3(o.half) ||
            o.half.x <= 0.0f || o.half.y <= 0.0f || o.half.z <= 0.0f ||
            std::fabs(quat_len(o.q) - 1.0f) > 1e-3f ||
            o.id != static_cast<u16>(i)) ++bad;
    }
    for (u32 i = 0; i < a.sector_count && i < SECTOR_COUNT; ++i) {
        const Sector& s = a.sector[i];
        if (!finite3(s.center) || !std::isfinite(s.radius) || s.radius <= 0.0f ||
            static_cast<u32>(s.palette) >= SECTOR_THEME_COUNT) ++bad;
    }
    if (!finite3(a.spawn) || !finiteq(a.spawn_q) ||
        std::fabs(quat_len(a.spawn_q) - 1.0f) > 1e-3f) ++bad;
    CHECK(bad == 0);

    // ── Контракт запекания [6] ─────────────────────────────────────────
    CHECK(baked_a.ok);
    CHECK(baked_a.non_finite == 0);
    CHECK(baked_a.collision_failures == 0);
    CHECK(baked_a.draw_calls <= MAX_DRAW_CALLS);
    CHECK(baked_a.vert_count > 0);
    CHECK(world_bake_used_bytes() ==
          baked_a.vert_count * static_cast<u32>(sizeof(WorldVertex)));
    CHECK(col_tris_a > 0);
    CHECK(col_tris_a == baked_a.collision_tris);

    // ── Детерминизм: второй вызов с тем же seed ───────────────────────
    static Track b;
    CHECK(world_generate(DEFAULT_SEED, b));
    const WorldBaked baked_b = world_bake_result();
    CHECK(hash_track(b) == track_hash_a);
    CHECK(hash_track_bytes(b) == track_bytes_a);   // FNV-1a по байтам Track
    CHECK(baked_b.hash == baked_a.hash);
    CHECK(baked_b.vert_count == baked_a.vert_count);
    CHECK(baked_b.collision_hash == baked_a.collision_hash);
    CHECK(baked_b.collision_tris == baked_a.collision_tris);
    CHECK(world_bake_collision().triangle_count() == col_tris_a);
    CHECK(terrain_hash() == terrain_hash_a);

    // ── Коллизии: спавн, выборка препятствий ──────────────────────────
    const CollisionWorld& cw = world_bake_collision();
    Hit hit;
    const Vec3 above = {b.spawn.x, b.spawn.y, b.spawn.z + 1.0f};
    const Vec3 below = {b.spawn.x, b.spawn.y, -TERRAIN_HEIGHT_MAX - 5.0f};
    CHECK(cw.sphere_sweep(above, below, DRONE_SPHERE_R, hit));
    CHECK(hit.hit);
    CHECK(hit.user_id == WORLD_COL_ID_TERRAIN);

    // Спавн не под поверхностью (зазор над землёй печатается в итоге).
    const f32 spawn_ground = world_height_at(b.spawn.x, b.spawn.y);
    CHECK(b.spawn.z >= spawn_ground);

    // Выборка препятствий: свип вдоль каждой локальной оси OBB снаружи к
    // центру; попадание должно нести id именно этого препятствия.
    const u32 probe_n = b.obs_count < 20u ? b.obs_count : 20u;
    u32 obs_missed = 0;
    for (u32 i = 0; i < probe_n; ++i) {
        const Obstacle& o = b.obs[i];
        const Vec3 axis[3] = {
            q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f}),
            q_rotate(o.q, Vec3{0.0f, 1.0f, 0.0f}),
            q_rotate(o.q, Vec3{0.0f, 0.0f, 1.0f})};
        const f32 ext[3] = {o.half.x, o.half.y, o.half.z};
        const u32 want = WORLD_COL_ID_OBSTACLE + o.id;
        bool got = false;
        for (u32 ax = 0; ax < 3 && !got; ++ax) {
            const Vec3 from = v3_add(o.p, v3_scale(axis[ax], ext[ax] + 0.5f));
            if (cw.sphere_sweep(from, o.p, DRONE_SPHERE_R, hit) &&
                hit.user_id == want) got = true;
        }
        if (!got) {
            ++obs_missed;
            std::printf("  missed obstacle %u id=%u p=(%.1f %.1f %.1f) "
                        "half=(%.2f %.2f %.2f) ground=%.2f\n",
                        i, static_cast<u32>(o.id),
                        static_cast<double>(o.p.x), static_cast<double>(o.p.y),
                        static_cast<double>(o.p.z), static_cast<double>(o.half.x),
                        static_cast<double>(o.half.y), static_cast<double>(o.half.z),
                        static_cast<double>(world_height_at(o.p.x, o.p.y)));
        }
    }
    CHECK(obs_missed == 0);

    // Диагностика (не провал): верх OBB перекрыт другой геометрией при зонде
    // сверху. Bake находит такие препятствия альтернативными зондами, но для
    // дрона они частично «под землёй» коллизии (см. отчёт A6-15).
    u32 top_blocked = 0, top_blocked_terrain = 0;
    for (u32 i = 0; i < b.obs_count; ++i) {
        const Obstacle& o = b.obs[i];
        const Vec3 up = q_rotate(o.q, Vec3{0.0f, 0.0f, 1.0f});
        const Vec3 from = v3_add(o.p, v3_scale(up, o.half.z + 0.1f));
        if (cw.sphere_sweep(from, o.p, DRONE_SPHERE_R, hit) &&
            hit.user_id != WORLD_COL_ID_OBSTACLE + o.id) {
            ++top_blocked;
            if (hit.user_id == WORLD_COL_ID_TERRAIN) ++top_blocked_terrain;
        }
    }

    // A3-21: ни одно из 400 препятствий не «закопано» под коллизией террейна.
    // Вертикальный свип сверху вниз через центр OBB обязан попасть в само
    // препятствие раньше, чем в террейн: коллизионная сетка земли полная 2 м
    // и совпадает с визуальным мешем, поэтому «невидимой земли» над
    // препятствием быть не может.
    u32 buried_vertical = 0;
    for (u32 i = 0; i < b.obs_count; ++i) {
        const Obstacle& o = b.obs[i];
        f32 top = o.p.z;
        for (u32 k = 0; k < 8; ++k) {
            const Vec3 lc = {(k & 1u) ? o.half.x : -o.half.x,
                             (k & 2u) ? o.half.y : -o.half.y,
                             (k & 4u) ? o.half.z : -o.half.z};
            const f32 z = v3_add(o.p, q_rotate(o.q, lc)).z;
            if (z > top) top = z;
        }
        const Vec3 from = {o.p.x, o.p.y, top + 1.0f};
        const Vec3 to = {o.p.x, o.p.y, o.p.z - o.half.x - o.half.y - o.half.z - 0.5f};
        if (!cw.sphere_sweep(from, to, DRONE_SPHERE_R, hit) ||
            hit.user_id != WORLD_COL_ID_OBSTACLE + o.id) {
            ++buried_vertical;
            std::printf("  buried obstacle %u id=%u p=(%.1f %.1f %.1f) half=(%.2f %.2f %.2f) "
                        "hit=%u ground=%.2f\n", i, static_cast<u32>(o.id),
                        static_cast<double>(o.p.x), static_cast<double>(o.p.y),
                        static_cast<double>(o.p.z), static_cast<double>(o.half.x),
                        static_cast<double>(o.half.y), static_cast<double>(o.half.z),
                        hit.user_id, static_cast<double>(world_height_at(o.p.x, o.p.y)));
        }
    }
    CHECK(buried_vertical == 0);

    // ── Террейн [2]: конечность, коридор, стабильность ────────────────
    CHECK(terrain_ready());
    u32 bad_h = 0;
    f32 h_min = 1e30f, h_max = -1e30f;
    for (i32 y = -128; y <= 128; y += 8) {
        for (i32 x = -128; x <= 128; x += 8) {
            const f32 h = world_height_at(static_cast<f32>(x), static_cast<f32>(y));
            if (!std::isfinite(h) || h < 0.0f || h > TERRAIN_HEIGHT_MAX + 0.01f) ++bad_h;
            if (h < h_min) h_min = h;
            if (h > h_max) h_max = h;
        }
    }
    CHECK(bad_h == 0);

    f32 corridor_max = 0.0f;
    u32 layout_ok = 0;
    for (u32 i = 0; i < 256; ++i) {
        Vec3 p, tan;
        if (!track_layout_at(static_cast<f32>(i) / 256.0f, p, tan)) continue;
        ++layout_ok;
        const f32 h = world_height_at(p.x, p.y);
        if (h > corridor_max) corridor_max = h;
    }
    CHECK(layout_ok == 256);
    // TERRAIN_FLAT_IN = 10 м: коридор вдоль линии ворот должен быть плоским.
    CHECK(corridor_max <= 0.05f);

    // ── Атлас [5]: размер, 11 мипмапов, детерминизм ────────────────────
    CHECK(world_atlas_rgba() != nullptr);
    CHECK(world_atlas_size() == TEX_ATLAS_SIZE);
    u32 prev_dim = TEX_ATLAS_SIZE + 1u;
    u32 mips_ok = 0;
    for (u32 level = 0; level < TEX_MIP_LEVELS; ++level) {
        const u32 dim = world_atlas_mip_size(level);
        if (world_atlas_mip(level) && dim == (TEX_ATLAS_SIZE >> level) &&
            dim < prev_dim) ++mips_ok;
        prev_dim = dim;
    }
    CHECK(mips_ok == TEX_MIP_LEVELS);   // 1024 → 512 → … → 1, строго убывают
    CHECK(prev_dim == 1);
    CHECK(world_atlas_mip(TEX_MIP_LEVELS) == nullptr);
    CHECK(world_atlas_mip_size(TEX_MIP_LEVELS) == 0);

    Rng32 rng_tex = world_layer_rng(DEFAULT_SEED, WORLD_LAYER_TEXTURES);
    world_gen_textures(rng_tex);
    CHECK(hash_atlas_mips() == atlas_hash_a);
    Rng32 rng_tex2 = world_layer_rng(DEFAULT_SEED, WORLD_LAYER_TEXTURES);
    world_gen_textures(rng_tex2);
    CHECK(hash_atlas_mips() == atlas_hash_a);

    // ── A3-34: LED ворот и цвета состояний ─────────────────────────────
    u32 led_verts_total = 0;
    {
        // Таблица цветов: конечная, в [0,1], все пары различимы.
        Vec3 cols[GATE_STATE_COUNT];
        u32 finite_states = 0;
        for (u32 s = 0; s < GATE_STATE_COUNT; ++s) {
            const GateState st = static_cast<GateState>(s);
            const Vec3 c = gate_state_color(st);
            cols[s] = c;
            if (finite3(c) && c.x >= 0.0f && c.x <= 1.0f && c.y >= 0.0f &&
                c.y <= 1.0f && c.z >= 0.0f && c.z <= 1.0f) ++finite_states;
            CHECK(material_is_emissive(gate_state_material(st)));
            // Эмиссия не зависит от освещения: при любом косинусе d шейдер
            // (0.35 + 0.65·d) даёт не меньше номинала; цвет конечен.
            for (i32 k = 0; k <= 10; ++k) {
                const f32 d = static_cast<f32>(k) * 0.1f;
                const Vec3 sh = gate_emissive_shade(st, d);
                CHECK(finite3(sh));
                CHECK(sh.x >= c.x - 1e-5f && sh.y >= c.y - 1e-5f &&
                      sh.z >= c.z - 1e-5f);
            }
        }
        CHECK(finite_states == GATE_STATE_COUNT);
        u32 pairs = 0, distinct = 0;
        for (u32 i = 0; i < GATE_STATE_COUNT; ++i) {
            for (u32 j = i + 1; j < GATE_STATE_COUNT; ++j) {
                ++pairs;
                const f32 d = std::fmax(std::fmax(
                    std::fabs(cols[i].x - cols[j].x), std::fabs(cols[i].y - cols[j].y)),
                    std::fabs(cols[i].z - cols[j].z));
                if (d > 0.2f) ++distinct;
            }
        }
        CHECK(pairs == 10u);
        CHECK(distinct == pairs);   // LOCKED/NEXT/PASSED/WRONG/FINISH отличимы

        // LED-тайл атласа: яркий и нейтральный (hue задаёт только вершина).
        f32 u0, v0, u1, v1;
        world_material_uv_rect(gate_state_material(GATE_STATE_NEXT), u0, v0, u1, v1);
        const u32 ax0 = static_cast<u32>(u0 * static_cast<f32>(TEX_ATLAS_SIZE));
        const u32 ay0 = static_cast<u32>(v0 * static_cast<f32>(TEX_ATLAS_SIZE));
        const u32 ax1 = static_cast<u32>(u1 * static_cast<f32>(TEX_ATLAS_SIZE));
        const u32 ay1 = static_cast<u32>(v1 * static_cast<f32>(TEX_ATLAS_SIZE));
        const u8* rgba = world_atlas_rgba();
        f32 sum[3] = {0.0f, 0.0f, 0.0f};
        f32 sum_a = 0.0f;
        u32 n_tex = 0;
        for (u32 y = ay0; y < ay1; y += 4) {
            for (u32 x = ax0; x < ax1; x += 4) {
                const u8* p = rgba + (y * TEX_ATLAS_SIZE + x) * 4u;
                sum[0] += static_cast<f32>(p[0]);
                sum[1] += static_cast<f32>(p[1]);
                sum[2] += static_cast<f32>(p[2]);
                sum_a += static_cast<f32>(p[3]);
                ++n_tex;
            }
        }
        CHECK(n_tex > 0);
        const f32 mr = sum[0] / static_cast<f32>(n_tex) / 255.0f;
        const f32 mg = sum[1] / static_cast<f32>(n_tex) / 255.0f;
        const f32 mb = sum[2] / static_cast<f32>(n_tex) / 255.0f;
        CHECK(mr > 0.5f && mg > 0.5f && mb > 0.5f);   // яркий
        CHECK(std::fabs(mr - mg) < 0.02f && std::fabs(mg - mb) < 0.02f);  // нейтральный
        CHECK(sum_a / static_cast<f32>(n_tex) > 254.0f);  // непрозрачный: без blend

        // В merged VBO LED-полоса идёт хвостом секции (слой [3], LED-тайл):
        // цвет каждой вершины = вершинный цвет LOCKED, одинаковый во всех
        // секторах (эмиссия не зависит от палитры).
        const Vec3 led = gate_state_vertex_color(GATE_STATE_LOCKED);
        u32 led_tail = 0, led_sections = 0;
        for (u32 si = 0; si < baked_a.section_count; ++si) {
            const WorldSection& sec = baked_a.sections[si];
            if (sec.layer != WORLD_LAYER_STRUCTURES ||
                sec.material != gate_state_material(GATE_STATE_LOCKED)) continue;
            ++led_sections;
            u32 k = sec.first + sec.count;
            while (k > sec.first) {
                const Vec3& c = baked_a.verts[k - 1].color;
                if (std::fabs(c.x - led.x) > 1e-6f ||
                    std::fabs(c.y - led.y) > 1e-6f ||
                    std::fabs(c.z - led.z) > 1e-6f) break;
                --k;
            }
            led_tail = sec.first + sec.count - k;
        }
        CHECK(led_sections == 1u);
        CHECK(led_tail >= 108u);       // минимум одно LED-кольцо (3 бокса)
        CHECK(led_tail % 108u == 0u);  // целые кольца: 3 бокса × 36 вершин
        // Каждые видимые ворота дали ровно одно LED-кольцо (CHECK невидимы).
        const u32 check_gates =
            structures_placement_stats().gate_classes[GATE_CLASS_CHECK];
        CHECK(led_tail == (a.gate_count - check_gates) * 108u);
        led_verts_total = led_tail;
    }

    // ── Другой seed → другой мир (хэш чувствителен) ───────────────────
    static Track c;
    CHECK(world_generate(DEFAULT_SEED + 1, c));
    CHECK(hash_track(c) != track_hash_a);

    std::printf("  world: gen=%llu us | gates=%u obs=%u sectors=%u | "
                "verts=%u draw=%u coll=%u (terrain %u obs %u gate %u) "
                "buried=%u top-buried=%u skipped=%u/%u top-blocked=%u (terrain %u) | "
                "heights %.2f..%.2f corridor %.3f spawn z=%.2f ground=%.2f | "
                "LED verts=%u\n",
                static_cast<unsigned long long>(dt), a.gate_count, a.obs_count,
                a.sector_count, baked_a.vert_count, baked_a.draw_calls,
                baked_a.collision_tris, baked_a.terrain_tris, baked_a.obstacle_tris,
                baked_a.gate_post_tris, baked_a.obstacles_buried, buried_vertical,
                baked_a.obstacles_skipped, baked_a.gates_skipped,
                top_blocked, top_blocked_terrain,
                static_cast<double>(h_min), static_cast<double>(h_max),
                static_cast<double>(corridor_max),
                static_cast<double>(b.spawn.z), static_cast<double>(spawn_ground),
                led_verts_total);

    if (failures) {
        std::printf("test_world: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_world: PASS\n");
    return 0;
}
