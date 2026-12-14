#include "world/world_bake.h"
#include "physics/collision.h"
#include "world/terrain.h"
#include "world/structures.h"
#include "core/math.h"
#include "core/constants.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// ── Хранилище [6] ────────────────────────────────────────────────────
// Static, как буфер builder'а: запекание одноразовое, из одного потока.
WorldVertex g_verts[MAX_VERTS];          // merged static VBO (~8.8 МБ BSS)
CollisionWorld g_collision;              // triangle soup + spatial hash
WorldBaked g_baked;                     // результат последнего запекания

// FNV-1a (64 бита) по сырым байтам: детерминизм merged VBO.
u64 fnv1a64_bytes(u64 h, const void* data, u32 bytes) {
    const u8* p = static_cast<const u8*>(data);
    for (u32 i = 0; i < bytes; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}
constexpr u64 FNV64_BASIS = 14695981039346656037ull;

// FNV-1a (32 бита) по битам float/u32: хэш треугольников коллизии.
u32 fnv1a32_u32(u32 h, u32 v) { return (h ^ v) * 16777619u; }
u32 fnv1a32_f32(u32 h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return fnv1a32_u32(h, bits);
}
u32 fnv1a32_vec3(u32 h, Vec3 p) {
    h = fnv1a32_f32(h, p.x);
    h = fnv1a32_f32(h, p.y);
    return fnv1a32_f32(h, p.z);
}
constexpr u32 FNV32_BASIS = 2166136261u;

u32 g_collision_hash = FNV32_BASIS;

bool finite_vec3(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

// Единственная точка добавления треугольника в коллизию: и в мир, и в хэш.
void add_collision_tri(Vec3 a, Vec3 b, Vec3 c, u32 user_id) {
    if (!finite_vec3(a) || !finite_vec3(b) || !finite_vec3(c)) {
        ++g_baked.non_finite;
        return;
    }
    g_collision.add_triangle(a, b, c, user_id);
    g_collision_hash = fnv1a32_vec3(g_collision_hash, a);
    g_collision_hash = fnv1a32_vec3(g_collision_hash, b);
    g_collision_hash = fnv1a32_vec3(g_collision_hash, c);
    g_collision_hash = fnv1a32_u32(g_collision_hash, user_id);
}

// Ориентированный бокс препятствия: 12 треугольников. Та же таблица граней,
// что у track_collision (track_gen.cpp), но с учётом поворота Obstacle.q.
void add_obstacle_obb(const Obstacle& o) {
    const Vec3 lc[8] = {
        {-o.half.x, -o.half.y, -o.half.z}, { o.half.x, -o.half.y, -o.half.z},
        { o.half.x,  o.half.y, -o.half.z}, {-o.half.x,  o.half.y, -o.half.z},
        {-o.half.x, -o.half.y,  o.half.z}, { o.half.x, -o.half.y,  o.half.z},
        { o.half.x,  o.half.y,  o.half.z}, {-o.half.x,  o.half.y,  o.half.z}
    };
    Vec3 c[8];
    for (u32 i = 0; i < 8; ++i) c[i] = v3_add(o.p, q_rotate(o.q, lc[i]));
    static const u32 f[12][3] = {
        {0,2,1},{0,3,2}, {4,5,6},{4,6,7},
        {0,1,5},{0,5,4}, {3,7,6},{3,6,2},
        {0,4,7},{0,7,3}, {1,2,6},{1,6,5}
    };
    const u32 id = WORLD_COL_ID_OBSTACLE + o.id;
    for (u32 i = 0; i < 12; ++i)
        add_collision_tri(c[f[i][0]], c[f[i][1]], c[f[i][2]], id);
}

// Стойки ворот: по два вертикальных квада на ворота, возвращает число
// добавленных треугольников (0, 2 или 4).
// Полный бокс стоек (2×12 тр.) исчерпал бы бюджет MAX_TRIS уже на ~56
// воротах из 100; двусторонний квад по центру стойки достаточен для
// сферической коллизии дрона и покрывает все ворота.
u32 add_gate_posts(const Gate& g, u32 gate_index) {
    // A3-54: полный type (архетип + класс v2 + вариант), а не только младшие
    // 2 бита: стойки коллизии совпадают с визуальной рамой класса.
    const GateSpec s = gate_archetype_spec(g.type);
    const Vec3 ex = q_rotate(g.q, Vec3{1.0f, 0.0f, 0.0f});
    const f32 half_w = s.half_w + s.thickness;
    const f32 top = g.p.z + s.half_h;
    u32 tris = 0;
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = v3_add(g.p, v3_scale(ex, sgn * half_w));
        const f32 ground = terrain_ready() ? world_height_at(base.x, base.y) : 0.0f;
        const f32 z0 = ground - 0.15f;
        if (top - z0 < 0.1f) continue;   // ворота утоплены в склон
        const f32 hx = s.thickness;
        const Vec3 p0 = {base.x - ex.x * hx, base.y - ex.y * hx, z0};
        const Vec3 p1 = {base.x + ex.x * hx, base.y + ex.y * hx, z0};
        const Vec3 p2 = {base.x + ex.x * hx, base.y + ex.y * hx, top};
        const Vec3 p3 = {base.x - ex.x * hx, base.y - ex.y * hx, top};
        const u32 id = WORLD_COL_ID_GATE + gate_index;
        add_collision_tri(p0, p1, p2, id);
        add_collision_tri(p0, p2, p3, id);
        tris += 2;
    }
    return tris;
}

// ── Проверки проходимости ────────────────────────────────────────────
// Спавн: сфера падает в землю (свип длиннее возможного перепада высот).

// Препятствие считается коллизируемым, если сфера попадает в него хотя бы
// одним из трёх зондов: сверху вниз, снизу вверх (когда верх OBB перекрыт
// грубым террейном) или closest_point из центра. Возвращает false только
// если ни один зонд не вернул id препятствия.
bool probe_obstacle(const Obstacle& o, u32 want, bool& buried) {
    Hit h;
    const Vec3 up = q_rotate(o.q, Vec3{0.0f, 0.0f, 1.0f});
    const Vec3 from = v3_add(o.p, v3_scale(up, o.half.z + 0.1f));
    if (g_collision.sphere_sweep(from, o.p, DRONE_SPHERE_R, h)) {
        if (h.user_id == want) return true;
        buried = true;
    }
    const Vec3 below = v3_sub(o.p, v3_scale(up, o.half.z + 1.0f));
    if (g_collision.sphere_sweep(below, o.p, DRONE_SPHERE_R, h) && h.user_id == want)
        return true;
    Vec3 cp, n;
    u32 id = 0;
    return g_collision.closest_point(o.p, cp, n, id) && id == want;
}

// Ворота: свип спереди в центр стойки.
void verify_collisions(const Track& track) {
    if (!g_baked.ok) return;
    Hit hit;
    if (terrain_ready()) {
        const Vec3 from = v3_add(track.spawn, Vec3{0.0f, 0.0f, 1.0f});
        const Vec3 to = {track.spawn.x, track.spawn.y,
                         -TERRAIN_HEIGHT_MAX - 5.0f};
        if (!g_collision.sphere_sweep(from, to, DRONE_SPHERE_R, hit)) {
            ++g_baked.collision_failures;
        }
    }
    for (u32 i = 0; i < track.obs_count; ++i) {
        const Obstacle& o = track.obs[i];
        bool buried = false;
        if (!probe_obstacle(o, WORLD_COL_ID_OBSTACLE + o.id, buried))
            ++g_baked.collision_failures;
        if (buried) ++g_baked.obstacles_buried;
    }
    if (track.gate_count > 0 && g_baked.gate_posts > 0) {
        for (u32 i = 0; i < track.gate_count; ++i) {
            const Gate& g = track.gate[i];
            const GateSpec s = gate_archetype_spec(g.type);   // A3-54: полный type
            const Vec3 ex = q_rotate(g.q, Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 ey = q_rotate(g.q, Vec3{0.0f, 1.0f, 0.0f});
            bool hit_gate = false;
            for (u32 side = 0; side < 2 && !hit_gate; ++side) {
                const f32 sgn = side ? 1.0f : -1.0f;
                const Vec3 base = v3_add(g.p, v3_scale(ex, sgn * (s.half_w + s.thickness)));
                const f32 ground = world_height_at(base.x, base.y);
                const Vec3 mid = {base.x, base.y, (ground + g.p.z + s.half_h) * 0.5f};
                const Vec3 from = v3_add(mid, v3_scale(ey, 1.5f));
                if (g_collision.sphere_sweep(from, mid, DRONE_SPHERE_R, hit) &&
                    hit.user_id == WORLD_COL_ID_GATE + i) {
                    hit_gate = true;
                }
            }
            if (!hit_gate) ++g_baked.collision_failures;

            // A3-54: проём не заперт: свип сферы дрона по нормали ворот
            // (локальная Y) через центр не должен задевать собственные
            // стойки. Хит-зона в коллизии не участвует, но и рама не имеет
            // права перекрывать её.
            bool blocked = false;
            for (u32 side = 0; side < 2 && !blocked; ++side) {
                const f32 sgn = side ? 1.0f : -1.0f;
                const Vec3 from = v3_add(g.p, v3_scale(ey, sgn * 2.0f));
                if (g_collision.sphere_sweep(from, g.p, DRONE_SPHERE_R, hit) &&
                    hit.user_id == WORLD_COL_ID_GATE + i) {
                    blocked = true;
                }
            }
            if (blocked) ++g_baked.collision_failures;
        }
    }

    // Нет дыр под трассой: в точках сплайна вертикальный свип сквозь землю
    // обязан что-то задеть (террейн, препятствие или стойку ворот). Дыра
    // означает, что дрон проваливается сквозь мир.
    constexpr u32 CORRIDOR_SAMPLES = 64;
    for (u32 i = 0; i < CORRIDOR_SAMPLES; ++i) {
        Vec3 p, tan;
        if (!track_layout_at(static_cast<f32>(i) / static_cast<f32>(CORRIDOR_SAMPLES),
                             p, tan)) {
            ++g_baked.corridor_holes;   // сплайн недоступен = покрытие не доказано
            continue;
        }
        ++g_baked.corridor_samples;
        const Vec3 from = {p.x, p.y, p.z + TERRAIN_HEIGHT_MAX + 10.0f};
        const Vec3 to = {p.x, p.y, p.z - TERRAIN_HEIGHT_MAX - 10.0f};
        if (!g_collision.sphere_sweep(from, to, DRONE_SPHERE_R, hit))
            ++g_baked.corridor_holes;
    }
}

// ── Merged VBO: секции (layer, material) → непрерывные диапазоны ─────
void merge_vertices(const WorldBuilder& b) {
    bool used[WORLD_MAX_SECTIONS] = {false};
    u32 w = 0;
    u32 out = 0;

    // Копирование вершин в текущий диапазон: проверка на NaN/Inf и лимит.
    auto copy = [&](WorldSection& m, u32 src_first, u32 src_count) {
        const u32 n = (w + src_count <= MAX_VERTS) ? src_count : (MAX_VERTS - w);
        for (u32 k = 0; k < n; ++k) {
            const WorldVertex& v = b.verts[src_first + k];
            if (!finite_vec3(v.pos) || !std::isfinite(v.normal.x) ||
                !std::isfinite(v.normal.y) || !std::isfinite(v.normal.z) ||
                !std::isfinite(v.u) || !std::isfinite(v.v) ||
                !std::isfinite(v.color.x) || !std::isfinite(v.color.y) ||
                !std::isfinite(v.color.z)) {
                ++g_baked.non_finite;
            }
            g_verts[w++] = v;
        }
        if (n < src_count) g_baked.ok = false;
        m.count += n;
    };

    // Новый диапазон; при переполнении реестра остаток вливается в последний
    // (один атлас, UV решают материал) и контракт помечается ошибкой.
    auto open_section = [&](u16 layer, u16 material) -> WorldSection& {
        if (out < WORLD_MAX_SECTIONS) {
            WorldSection& m = g_baked.sections[out++];
            m.layer = layer;
            m.material = material;
            m.first = w;
            m.count = 0;
            return m;
        }
        g_baked.ok = false;
        return g_baked.sections[WORLD_MAX_SECTIONS - 1];
    };

    for (u32 i = 0; i < b.section_count; ++i) {
        if (used[i]) continue;
        const WorldSection& s = b.sections[i];
        WorldSection& m = open_section(s.layer, s.material);
        for (u32 j = i; j < b.section_count; ++j) {
            if (used[j]) continue;
            const WorldSection& t = b.sections[j];
            if (t.layer != s.layer || t.material != s.material) continue;
            used[j] = true;
            copy(m, t.first, t.count);
        }
    }

    // Вершины вне секций (section_overflow builder'а) не теряем: хвостовой
    // диапазон с неопределённым материалом.
    u32 cursor = 0;
    u32 gap_count = 0;
    for (u32 i = 0; i <= b.section_count; ++i) {
        const u32 begin = (i < b.section_count) ? b.sections[i].first : b.count;
        if (begin > cursor) gap_count += begin - cursor;
        if (i < b.section_count) cursor = b.sections[i].first + b.sections[i].count;
    }
    if (gap_count > 0) {
        WorldSection& m = open_section(0xFFFFu, 0xFFFFu);
        // Разрывы идут по возрастанию: копируем их подряд в один диапазон.
        u32 gap_cursor = 0;
        u32 left = gap_count;
        for (u32 i = 0; i <= b.section_count && left > 0; ++i) {
            const u32 begin = (i < b.section_count) ? b.sections[i].first : b.count;
            if (begin > gap_cursor) {
                const u32 run = begin - gap_cursor;
                const u32 n = (run < left) ? run : left;
                copy(m, gap_cursor, n);
                left -= n;
            }
            if (i < b.section_count) gap_cursor = b.sections[i].first + b.sections[i].count;
        }
        g_baked.ok = false;   // overflow секций builder'а = контракт нарушен
    }
    g_baked.section_count = out;
    g_baked.vert_count = w;
    g_baked.hash = fnv1a64_bytes(FNV64_BASIS, g_verts,
                                w * static_cast<u32>(sizeof(WorldVertex)));
}

// Контракт merged VBO: секции идут подряд без разрывов и перекрытий и
// покрывают ровно [0, vert_count). Материал каждой секции - валидный ID
// атласа (кроме служебного хвостового диапазона 0xFFFF).
bool validate_sections() {
    if (g_baked.section_count == 0 || g_baked.vert_count == 0) return false;
    u32 expect = 0;
    for (u32 i = 0; i < g_baked.section_count; ++i) {
        const WorldSection& s = g_baked.sections[i];
        if (s.count == 0) return false;
        if (s.first != expect) return false;             // разрыв/перекрытие
        if (s.material != 0xFFFFu && s.material >= WORLD_MATERIAL_COUNT) {
            std::fprintf(stderr, "[world] bake: section %u material %u вне атласа\n",
                         i, static_cast<u32>(s.material));
            return false;
        }
        expect += s.count;
    }
    return expect == g_baked.vert_count;
}

} // namespace

// ── Слой [6] контракта world_gen.h ────────────────────────────────────
void world_gen_bake(const WorldBuilder& b, const Track& track) {
    g_baked = WorldBaked{};
    g_baked.verts = g_verts;
    g_baked.vert_capacity = MAX_VERTS;
    g_baked.ok = true;
    g_collision_hash = FNV32_BASIS;

    merge_vertices(b);
    g_baked.vert_bytes = g_baked.vert_count * static_cast<u32>(sizeof(WorldVertex));
    g_baked.sections_ok = validate_sections();
    if (!g_baked.sections_ok) g_baked.ok = false;

    // Коллизии: приоритет террейн → препятствия → стойки ворот.
    g_collision.clear();
    u32 used = 0;
    if (terrain_ready()) {
        const u32 n = terrain_collision_triangle_count();
        for (u32 i = 0; i < n && used < MAX_TRIS; ++i) {
            Vec3 a, bb, c;
            if (!terrain_collision_triangle(i, a, bb, c)) break;
            add_collision_tri(a, bb, c, WORLD_COL_ID_TERRAIN);
            ++used;
            ++g_baked.terrain_tris;
        }
    } else {
        g_baked.ok = false;
    }
    for (u32 i = 0; i < track.obs_count; ++i) {
        if (used + 12 > MAX_TRIS) { ++g_baked.obstacles_skipped; continue; }
        add_obstacle_obb(track.obs[i]);
        used += 12;
        g_baked.obstacle_tris += 12;
    }
    for (u32 i = 0; i < track.gate_count; ++i) {
        if (used + 4 > MAX_TRIS) { ++g_baked.gates_skipped; continue; }
        const u32 tris = add_gate_posts(track.gate[i], i);
        if (tris > 0) {
            used += tris;
            g_baked.gate_post_tris += tris;
            g_baked.gate_posts += tris / 2u;
        } else {
            ++g_baked.gates_skipped;
        }
    }
    g_collision.build();
    g_baked.collision_tris = g_collision.triangle_count();
    g_baked.collision_hash = g_collision_hash;

    verify_collisions(track);

    g_baked.draw_calls = g_baked.section_count + WORLD_BAKE_DRAW_OVERHEAD;
    if (b.overflow > 0) g_baked.ok = false;
    if (g_baked.non_finite > 0) g_baked.ok = false;
    if (g_baked.draw_calls > MAX_DRAW_CALLS) g_baked.ok = false;
    if (g_baked.collision_failures > 0) g_baked.ok = false;
    if (g_baked.corridor_holes > 0) g_baked.ok = false;

    std::fprintf(stderr,
        "[world] bake: verts %u/%u sections %u draw %u | coll tris %u "
        "(terrain %u obs %u gate %u) hash %016llx/%08x | mem %u KB used, "
        "%u KB static | checks fail %u buried %u non-finite %u | "
        "sections %s corridor %u/%u | %s\n",
        g_baked.vert_count, g_baked.vert_capacity, g_baked.section_count,
        g_baked.draw_calls, g_baked.collision_tris, g_baked.terrain_tris,
        g_baked.obstacle_tris, g_baked.gate_post_tris,
        static_cast<unsigned long long>(g_baked.hash), g_baked.collision_hash,
        g_baked.vert_bytes / 1024u, static_cast<u32>(world_bake_static_bytes() / 1024u),
        g_baked.collision_failures, g_baked.obstacles_buried, g_baked.non_finite,
        g_baked.sections_ok ? "ok" : "BAD", g_baked.corridor_samples,
        g_baked.corridor_holes, g_baked.ok ? "OK" : "CONTRACT ERROR");
}

const WorldBaked& world_bake_result() { return g_baked; }
const CollisionWorld& world_bake_collision() { return g_collision; }

u64 world_bake_static_bytes() {
    return static_cast<u64>(sizeof(g_verts)) + sizeof(CollisionWorld) +
           sizeof(WorldBaked);
}

u32 world_bake_used_bytes() {
    return g_baked.vert_count * static_cast<u32>(sizeof(WorldVertex));
}

} // namespace fs
