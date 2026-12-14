// [2] Heightfield-террейн (A3-16 / A3-40, владелец 3d): fbm + domain warp +
// ridged-хребты + мезы с обрывами, сглаживание 5×5, долина вдоль трассы,
// плоская подложка под трассой/стартом, единая функция высоты.
//
// Детерминизм (A3-16c): вся арифметика высот — только + − × ÷ и sqrt на f32
// (IEEE-754, без тригонометрии и таблиц), контракт сборки держит
// -ffp-contract=off. Поэтому один seed даёт бит-в-бит одинаковый рельеф на
// Win/Linux/WASM, а не только на одной платформе.
#include "world/terrain.h"
#include "world/world_gen.h"
#include "world/track.h"
#include "world/loc_dsl.h"       // A3-44: LocationDesc, режим levels, зоны
#include "world/texture_gen.h"   // WorldMaterial: единый источник ID тайлов
#include "core/math.h"

#include <cmath>
#include <cstring>

namespace fs {

namespace {

// ── Статическая сетка высот ───────────────────────────────────────────
// Единственный экземпляр мира: слой [2] строит её, структуры 3b / спавн /
// камера читают через world_height_at. 129² float = 66.6 КБ в BSS, без heap.
f32 g_height[TERRAIN_POINTS];
f32 g_scratch[TERRAIN_POINTS];          // временный буфер сглаживания
f32 g_track_dist[TERRAIN_POINTS];       // расстояние до линии трассы, м
u8  g_cell_material[TERRAIN_CELLS * TERRAIN_CELLS];  // ID материала клетки
bool g_ready = false;
TerrainSectorSample g_sector[TERRAIN_SECTORS];
u32 g_mode = LOC_TERRAIN_HEIGHTFIELD;   // A3-44: режим последней генерации

// ── A3-44: многоуровневый рельеф (garage) ─────────────────────────────
// Всё POD и статическое (без heap в горячем пути), как у heightfield.
// Поверхность зоны: плита пола (плоская или рампа) — 4 высоты по углам
// AABB, — и высота потолка. Запросы и коллизии читают одни и те же данные,
// поэтому видимый меш, пол/потолок и коллизии совпадают.
struct LevelSurface {
    u32 shape;          // LocZoneShape
    f32 p[4];           // параметры формы (как у LocZone)
    f32 x0, x1, y0, y1; // AABB (для меша и коллизий)
    f32 z00, z10, z01, z11; // высоты поверхности пола по углам AABB
    f32 ceil;           // высота потолка над зоной
    i32 level;          // индекс уровня (0 — нижний)
    u8  is_ramp;        // 1 = рампа (наклонный пол)
    u8  contained;      // 1 = плита уже покрыта другой зоной (не эмитим)
    u8  open;           // 1 = проём въезда/выезда (без плит)
};
LevelSurface g_surf[LOC_MAX_ZONES];
u32 g_surf_count = 0;
struct LevelBand { f32 floor; f32 ceiling; };
LevelBand g_level[LEVELS_MAX];
u32 g_level_count = 0;
f32 g_base_floor = 0.0f;
f32 g_base_half = 0.0f;

// Коллизионные плиты: плоскость с высотами по углам, нарезанная сеткой
// LEVEL_COLLISION_STEP. Индекс треугольника → (плита, ячейка).
struct ColPlate {
    f32 x0, x1, y0, y1;
    f32 z00, z10, z01, z11;
    u8  up;             // 1 = нормаль вверх (пол), 0 = вниз (потолок/низ плиты)
    u32 first;          // первый треугольник в общем списке
    u32 nx, ny;         // число ячеек по X и Y
};
constexpr u32 LEVEL_COL_PLATES_MAX = (LOC_MAX_ZONES + 1u) * 3u;
ColPlate g_col[LEVEL_COL_PLATES_MAX];
u32 g_col_count = 0;
u32 g_col_tris = 0;

bool zone_contains(u32 shape, const f32* p, f32 x, f32 y) {
    if (shape == LOC_ZONE_CIRCLE) {
        const f32 dx = x - p[0], dy = y - p[1];
        return dx * dx + dy * dy <= p[2] * p[2];
    }
    if (shape == LOC_ZONE_RING) {
        const f32 r2 = x * x + y * y;
        return r2 >= p[0] * p[0] && r2 <= p[1] * p[1];
    }
    return x >= p[0] && x <= p[2] && y >= p[1] && y <= p[3];
}

void zone_aabb(u32 shape, const f32* p, f32& x0, f32& x1, f32& y0, f32& y1) {
    if (shape == LOC_ZONE_CIRCLE) {
        x0 = p[0] - p[2]; x1 = p[0] + p[2];
        y0 = p[1] - p[2]; y1 = p[1] + p[2];
    } else if (shape == LOC_ZONE_RING) {
        x0 = -p[1]; x1 = p[1]; y0 = -p[1]; y1 = p[1];
    } else {
        x0 = p[0]; x1 = p[2]; y0 = p[1]; y1 = p[3];
    }
}

// Билинейная высота поверхности пола в точке AABB (плоская = константа).
f32 surface_height(const LevelSurface& s, f32 x, f32 y) {
    const f32 dx = (s.x1 > s.x0) ? (x - s.x0) / (s.x1 - s.x0) : 0.0f;
    const f32 dy = (s.y1 > s.y0) ? (y - s.y0) / (s.y1 - s.y0) : 0.0f;
    const f32 z0 = lerp(s.z00, s.z10, dx);
    const f32 z1 = lerp(s.z01, s.z11, dx);
    return lerp(z0, z1, dy);
}

f32 plate_height(const ColPlate& p, f32 x, f32 y) {
    const f32 dx = (p.x1 > p.x0) ? (x - p.x0) / (p.x1 - p.x0) : 0.0f;
    const f32 dy = (p.y1 > p.y0) ? (y - p.y0) / (p.y1 - p.y0) : 0.0f;
    return lerp(lerp(p.z00, p.z10, dx), lerp(p.z01, p.z11, dx), dy);
}

void add_col_plate(f32 x0, f32 x1, f32 y0, f32 y1,
                   f32 z00, f32 z10, f32 z01, f32 z11, bool up) {
    if (g_col_count >= LEVEL_COL_PLATES_MAX) return;   // защита от переполнения
    f32 wx = x1 - x0, wy = y1 - y0;
    if (wx <= 0.0f || wy <= 0.0f) return;
    u32 nx = static_cast<u32>(wx / LEVEL_COLLISION_STEP);
    u32 ny = static_cast<u32>(wy / LEVEL_COLLISION_STEP);
    if (static_cast<f32>(nx) * LEVEL_COLLISION_STEP < wx - 1e-4f) ++nx;
    if (static_cast<f32>(ny) * LEVEL_COLLISION_STEP < wy - 1e-4f) ++ny;
    if (nx == 0) nx = 1;
    if (ny == 0) ny = 1;
    ColPlate& p = g_col[g_col_count++];
    p.x0 = x0; p.x1 = x1; p.y0 = y0; p.y1 = y1;
    p.z00 = z00; p.z10 = z10; p.z01 = z01; p.z11 = z11;
    p.up = up ? 1u : 0u;
    p.first = g_col_tris;
    p.nx = nx; p.ny = ny;
    g_col_tris += nx * ny * 2u;
}

// Один квад плиты (видимый меш): толщина задаётся отдельными верхом/низом.
void emit_plate(WorldBuilder& b, f32 x0, f32 x1, f32 y0, f32 y1,
                f32 z00, f32 z10, f32 z01, f32 z11, bool up, MaterialId mat) {
    const Vec3 a = {x0, y0, z00};
    const Vec3 bb = {x1, y0, z10};
    const Vec3 c = {x1, y1, z11};
    const Vec3 d = {x0, y1, z01};
    if (up) b.push_quad(a, bb, c, d, mat);
    else    b.push_quad(a, d, c, bb, mat);   // CCW снизу → нормаль вниз
}

// ── Параметры рельефа (§6.7.3, A3-40) ─────────────────────────────────
constexpr f32 WARP_FREQ     = 0.013f;  // частота искажения координат
constexpr f32 WARP_AMP_M    = 4.0f;    // амплитуда искажения, м
constexpr f32 BASE_FREQ     = 0.006f;  // крупные формы
constexpr f32 RIDGE_FREQ    = 0.02f;   // хребты
constexpr u32 RIDGE_OCTAVES = 3;
constexpr u32 SMOOTH_R      = 2;       // box 5×5
constexpr f32 SECTOR_SHIFT_M = 3.0f;   // амплитуда секторного смещения

// A3-40: долина вдоль трассы: у линии ниже, к 60 м полная высота.
constexpr f32 VALLEY_R0    = 16.0f;
constexpr f32 VALLEY_R1    = 62.0f;
constexpr f32 VALLEY_FLOOR = 0.30f;    // доля высоты на дне долины

// A3-40: хребты-обрамление долины (ridged в кольцевой полосе вокруг трассы).
constexpr f32 WALL_R0    = 22.0f;
constexpr f32 WALL_R1    = 34.0f;
constexpr f32 WALL_R2    = 52.0f;
constexpr f32 WALL_R3    = 74.0f;
constexpr f32 WALL_AMP_M = 7.0f;
constexpr f32 WALL_FREQ  = 0.03f;

// A3-40: мезы-лендмарки: 1 hero на сектор + центральная вершина.
constexpr u32 TERRAIN_MESA_MAX    = TERRAIN_SECTORS + 1;
constexpr f32 MESA_SKIRT_M        = 9.0f;   // ширина обрыва
constexpr f32 MESA_RISE_MIN_M     = 6.0f;   // подъём вершины над подошвой
constexpr f32 MESA_RISE_MAX_M     = 12.0f;
constexpr f32 MESA_TOP_MIN_M      = 7.0f;   // абсолютная высота вершины
constexpr f32 MESA_CLEAR_M        = 6.0f;   // обрыв начинается за коридором
constexpr f32 MESA_CENTER_CLEAR_M = 42.0f;  // центральная вершина только вне трассы

// ── Детерминированный value-noise ─────────────────────────────────────
// Целочисленный хэш решётки → [0,1): только умножения/сдвиги, без таблиц
// и платформенных зависимостей.
f32 lattice(u32 seed, i32 x, i32 y) {
    u32 h = seed;
    h ^= static_cast<u32>(x) * 0x27D4EB2DU;
    h = world_mix_u32(h);
    h ^= static_cast<u32>(y) * 0x165667B1U;
    h = world_mix_u32(h);
    return static_cast<f32>(h >> 8) * (1.0f / 16777216.0f);
}

// Билинейный value-noise со smoothstep-интерполяцией → [-1,1].
f32 value_noise(u32 seed, f32 x, f32 y) {
    const f32 fx = std::floor(x), fy = std::floor(y);
    const i32 ix = static_cast<i32>(fx), iy = static_cast<i32>(fy);
    f32 tx = x - fx, ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    const f32 a = lattice(seed, ix,     iy);
    const f32 b = lattice(seed, ix + 1, iy);
    const f32 c = lattice(seed, ix,     iy + 1);
    const f32 d = lattice(seed, ix + 1, iy + 1);
    return lerp(lerp(a, b, tx), lerp(c, d, tx), ty) * 2.0f - 1.0f;
}

// fbm: октавы с лаккунарностью 2 и гейном 0.5, нормировка → [-1,1].
f32 fbm(u32 seed, f32 x, f32 y, u32 octaves) {
    f32 sum = 0.0f, amp = 1.0f, norm = 0.0f;
    for (u32 i = 0; i < octaves; ++i) {
        sum += value_noise(seed + i * 0x9E3779B9U, x, y) * amp;
        norm += amp;
        amp *= 0.5f;
        x *= 2.0f;
        y *= 2.0f;
    }
    return (norm > 0.0f) ? sum / norm : 0.0f;
}

// ridged: хребты из (1 - |n|)² → [0,1], острые гребни поверх fbm.
f32 ridged(u32 seed, f32 x, f32 y, u32 octaves) {
    f32 sum = 0.0f, amp = 1.0f, norm = 0.0f;
    for (u32 i = 0; i < octaves; ++i) {
        f32 n = 1.0f - std::fabs(value_noise(seed + i * 0x85EBCA6BU, x, y));
        n *= n;
        sum += n * amp;
        norm += amp;
        amp *= 0.5f;
        x *= 2.0f;
        y *= 2.0f;
    }
    return (norm > 0.0f) ? sum / norm : 0.0f;
}

f32 smoothstep01(f32 edge0, f32 edge1, f32 v) {
    if (edge1 <= edge0) return (v < edge0) ? 0.0f : 1.0f;
    const f32 t = clampf((v - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Расстояние от точки до отрезка в плоскости XY.
f32 dist_seg2d(f32 px, f32 py, f32 ax, f32 ay, f32 bx, f32 by) {
    const f32 ex = bx - ax, ey = by - ay;
    const f32 l2 = ex * ex + ey * ey;
    f32 t = 0.0f;
    if (l2 > 1e-9f) t = clampf(((px - ax) * ex + (py - ay) * ey) / l2, 0.0f, 1.0f);
    const f32 dx = px - (ax + ex * t), dy = py - (ay + ey * t);
    return std::sqrt(dx * dx + dy * dy);
}

// Ближайшая ось сектора без тригонометрии: 0=+X, 1=+Y, 2=−X, 3=−Y.
u32 sector_axis(f32 x, f32 y) {
    if (std::fabs(x) >= std::fabs(y)) return (x >= 0.0f) ? 0u : 2u;
    return (y >= 0.0f) ? 1u : 3u;
}

// Билинейная выборка готовой сетки (та же, что у world_height_at).
f32 grid_bilinear(f32 x, f32 y) {
    f32 gx = (x + TERRAIN_HALF_M) / TERRAIN_CELL_M;
    f32 gy = (y + TERRAIN_HALF_M) / TERRAIN_CELL_M;
    gx = clampf(gx, 0.0f, static_cast<f32>(TERRAIN_CELLS));
    gy = clampf(gy, 0.0f, static_cast<f32>(TERRAIN_CELLS));
    const u32 i0 = static_cast<u32>(gx);
    const u32 j0 = static_cast<u32>(gy);
    const u32 i1 = (i0 < TERRAIN_CELLS) ? i0 + 1 : i0;
    const u32 j1 = (j0 < TERRAIN_CELLS) ? j0 + 1 : j0;
    const f32 tx = gx - static_cast<f32>(i0);
    const f32 ty = gy - static_cast<f32>(j0);
    const f32 h00 = g_height[j0 * TERRAIN_SIDE + i0];
    const f32 h10 = g_height[j0 * TERRAIN_SIDE + i1];
    const f32 h01 = g_height[j1 * TERRAIN_SIDE + i0];
    const f32 h11 = g_height[j1 * TERRAIN_SIDE + i1];
    return lerp(lerp(h00, h10, tx), lerp(h01, h11, tx), ty);
}

// ── Домен генерации: всё, что нужно формуле высоты ─────────────────────
struct TerrainDomain {
    u32 seed;
    const Gate* gates;
    u32 gate_count;
    f32 arena_r;
    f32 sector_bias[TERRAIN_SECTORS];   // −1..1: приподнять/опустить сектор
};

// Секторное смещение точки: плавная смесь двух ближайших осей квадранта.
f32 sector_bias_at(const TerrainDomain& d, f32 x, f32 y) {
    const f32 ax = std::fabs(x), ay = std::fabs(y);
    const f32 sum = ax + ay;
    if (sum < 1e-6f) return 0.0f;
    const f32 t = smoothstep01(0.0f, 1.0f, ax / sum);  // 0 у оси Y → 1 у оси X
    const u32 sx = (x >= 0.0f) ? 0u : 2u;
    const u32 sy = (y >= 0.0f) ? 1u : 3u;
    return lerp(d.sector_bias[sy], d.sector_bias[sx], t);
}

// Расстояние до «трассы»: ломаная через ворота + плоский диск старта.
f32 track_distance(const TerrainDomain& d, f32 x, f32 y) {
    f32 best = 1e30f;
    for (u32 i = 0; i < d.gate_count; ++i) {
        const u32 j = (i + 1u < d.gate_count) ? i + 1u : 0u;
        const f32 dd = dist_seg2d(x, y,
                                 d.gates[i].p.x, d.gates[i].p.y,
                                 d.gates[j].p.x, d.gates[j].p.y);
        if (dd < best) best = dd;
    }
    const f32 r = std::sqrt(x * x + y * y);
    const f32 start_d = (r > TERRAIN_START_R) ? r - TERRAIN_START_R : 0.0f;
    return (start_d < best) ? start_d : best;
}

// Сырая высота до сглаживания (формула ТЗ §6.7.3 + A3-40).
f32 raw_height(const TerrainDomain& d, f32 x, f32 y, f32 dist) {
    // 1) domain warp: p' = p + fbm(p·0.013)·4 м.
    const f32 wx = fbm(d.seed ^ 0x68E31DA4U, x * WARP_FREQ, y * WARP_FREQ,
                       NOISE_OCTAVES) * WARP_AMP_M;
    const f32 wy = fbm(d.seed ^ 0xB5297A4DU, x * WARP_FREQ + 31.7f,
                       y * WARP_FREQ - 11.3f, NOISE_OCTAVES) * WARP_AMP_M;
    const f32 qx = x + wx;
    const f32 qy = y + wy;

    // 2) крупные формы fbm + хребты ridged (0.75/0.25) → 0..1.
    const f32 base = fbm(d.seed ^ 0x1B56C4E9U, qx * BASE_FREQ, qy * BASE_FREQ,
                         NOISE_OCTAVES);
    const f32 ridge = ridged(d.seed ^ 0x7F4A7C15U, qx * RIDGE_FREQ, qy * RIDGE_FREQ,
                             RIDGE_OCTAVES);
    f32 hn = clampf(0.5f + 0.5f * (base * 0.75f + ridge * 0.25f), 0.0f, 1.0f);

    // 3) радиальный профиль: внутри арены полого, к краю поднимается валом.
    const f32 r = std::sqrt(x * x + y * y);
    const f32 rim = smoothstep01(d.arena_r * 0.5f, d.arena_r + 10.0f, r);
    hn *= 0.30f + 0.70f * rim;
    hn += rim * rim * 0.25f;

    f32 h = hn * TERRAIN_HEIGHT_MAX;

    // 4) A3-40: долина вдоль трассы и хребты-обрамление.
    h *= VALLEY_FLOOR + (1.0f - VALLEY_FLOOR) * smoothstep01(VALLEY_R0, VALLEY_R1, dist);
    const f32 wall_band = smoothstep01(WALL_R0, WALL_R1, dist) *
                          (1.0f - smoothstep01(WALL_R2, WALL_R3, dist));
    h += ridged(d.seed ^ 0x2545F491U, qx * WALL_FREQ, qy * WALL_FREQ, 2) *
         WALL_AMP_M * wall_band;

    // 5) секторная высота (квадранты ворот): гаснет к центру арены.
    h += sector_bias_at(d, x, y) * SECTOR_SHIFT_M * rim;

    // 6) плоская подложка под трассой и стартом; коридор линии ворот = 0.
    h *= smoothstep01(TERRAIN_FLAT_IN, TERRAIN_FLAT_OUT, dist);
    return clampf(h, 0.0f, TERRAIN_HEIGHT_MAX);
}

// Разделимый box 5×5 с clamp-to-edge: без сглаживания остаются грани и «иглы».
void box_blur_5() {
    constexpr i32 R = static_cast<i32>(SMOOTH_R);
    constexpr f32 INV = 1.0f / static_cast<f32>(2 * R + 1);
    const i32 last = static_cast<i32>(TERRAIN_CELLS);

    for (u32 j = 0; j < TERRAIN_SIDE; ++j) {        // по X
        for (u32 i = 0; i < TERRAIN_SIDE; ++i) {
            f32 s = 0.0f;
            for (i32 k = -R; k <= R; ++k) {
                i32 ii = static_cast<i32>(i) + k;
                ii = (ii < 0) ? 0 : ((ii > last) ? last : ii);
                s += g_height[j * TERRAIN_SIDE + static_cast<u32>(ii)];
            }
            g_scratch[j * TERRAIN_SIDE + i] = s * INV;
        }
    }
    for (u32 j = 0; j < TERRAIN_SIDE; ++j) {        // по Y
        for (u32 i = 0; i < TERRAIN_SIDE; ++i) {
            f32 s = 0.0f;
            for (i32 k = -R; k <= R; ++k) {
                i32 jj = static_cast<i32>(j) + k;
                jj = (jj < 0) ? 0 : ((jj > last) ? last : jj);
                s += g_scratch[static_cast<u32>(jj) * TERRAIN_SIDE + i];
            }
            g_height[j * TERRAIN_SIDE + i] = s * INV;
        }
    }
}

// Нормаль в узле сетки по центральным разностям.
Vec3 grid_normal(u32 i, u32 j) {
    const u32 im = (i > 0) ? i - 1 : 0;
    const u32 ip = (i < TERRAIN_CELLS) ? i + 1 : TERRAIN_CELLS;
    const u32 jm = (j > 0) ? j - 1 : 0;
    const u32 jp = (j < TERRAIN_CELLS) ? j + 1 : TERRAIN_CELLS;
    const f32 hx = (g_height[j * TERRAIN_SIDE + ip] - g_height[j * TERRAIN_SIDE + im]) /
                   (static_cast<f32>(ip - im) * TERRAIN_CELL_M);
    const f32 hy = (g_height[jp * TERRAIN_SIDE + i] - g_height[jm * TERRAIN_SIDE + i]) /
                   (static_cast<f32>(jp - jm) * TERRAIN_CELL_M);
    return v3_norm(Vec3{-hx, -hy, 1.0f});
}

// Средние высота/уклон по секторам-квадрантам (для отчёта и структур).
void compute_sector_samples() {
    f32 hsum[TERRAIN_SECTORS] = {0};
    f32 ssum[TERRAIN_SECTORS] = {0};
    u32 nsum[TERRAIN_SECTORS] = {0};
    for (u32 j = 0; j < TERRAIN_SIDE; ++j) {
        for (u32 i = 0; i < TERRAIN_SIDE; ++i) {
            const f32 x = -TERRAIN_HALF_M + static_cast<f32>(i) * TERRAIN_CELL_M;
            const f32 y = -TERRAIN_HALF_M + static_cast<f32>(j) * TERRAIN_CELL_M;
            const u32 s = sector_axis(x, y);
            const Vec3 n = grid_normal(i, j);
            hsum[s] += g_height[j * TERRAIN_SIDE + i];
            ssum[s] += std::sqrt(n.x * n.x + n.y * n.y);
            ++nsum[s];
        }
    }
    for (u32 s = 0; s < TERRAIN_SECTORS; ++s) {
        g_sector[s].height = nsum[s] ? hsum[s] / static_cast<f32>(nsum[s]) : 0.0f;
        g_sector[s].slope  = nsum[s] ? ssum[s] / static_cast<f32>(nsum[s]) : 0.0f;
    }
}

// ── A3-40: мезы с плоской читаемой вершиной и крутым обрывом ──────────
struct MesaShape {
    f32 cx, cy;   // центр в XY
    f32 top_r;    // радиус плоской вершины до волнистости кромки
    f32 skirt;    // ширина обрыва
    f32 top_z;    // абсолютная высота плоской вершины
    u32 seed;     // соль волнистости кромки
};
MesaShape g_mesa[TERRAIN_MESA_MAX];
u32 g_mesa_count = 0;
TerrainPlatform g_platform[TERRAIN_MESA_MAX];
u32 g_platform_count = 0;

// Волнистость кромки: низкочастотный шум, чтобы меза не была цилиндром.
// Внутри 0.78·top_r маска гарантированно равна 1.
f32 mesa_mask(const MesaShape& m, f32 x, f32 y) {
    const f32 dx = x - m.cx, dy = y - m.cy;
    const f32 dist = std::sqrt(dx * dx + dy * dy);
    const f32 wob = value_noise(m.seed ^ 0x51ED270BU, x * 0.045f, y * 0.045f);
    const f32 top_r = m.top_r * (1.0f + 0.22f * wob);
    const f32 t = (dist - top_r) / m.skirt;
    return 1.0f - smoothstep01(0.0f, 1.0f, t);
}

// Параметры мез: по одной на сектор трассы (+ центральная вершина, если
// центр арены свободен). Для сектора перебираются смещения наружу от
// кольца трассы; берётся ближайшее к трассе, где плоская вершина не
// задевает коридор. Высота вершины = база в центре + подъём.
void build_mesas(const Track& track, const TerrainDomain& d) {
    g_mesa_count = 0;
    g_platform_count = 0;
    const u32 nsec = (track.sector_count < TERRAIN_SECTORS) ? track.sector_count
                                                           : TERRAIN_SECTORS;
    static const f32 kOffsets[3] = {18.0f, 26.0f, 34.0f};

    for (u32 s = 0; s < nsec && g_mesa_count < TERRAIN_MESA_MAX; ++s) {
        const Sector& sec = track.sector[s];
        const f32 r = std::sqrt(sec.center.x * sec.center.x +
                               sec.center.y * sec.center.y);
        const f32 ux = (r > 1e-3f) ? sec.center.x / r : 0.0f;
        const f32 uy = (r > 1e-3f) ? sec.center.y / r : 1.0f;
        const f32 r01 = 0.5f + 0.5f * value_noise(d.seed ^ 0xC8013EA4U,
                                                 static_cast<f32>(s) * 3.1f, 5.2f);
        const f32 jitter = value_noise(d.seed ^ 0xA341316CU,
                                      static_cast<f32>(s) * 7.3f, 1.7f) * 6.0f;
        const f32 rise01 = 0.5f + 0.5f * value_noise(d.seed ^ 0x7FEB352DU,
                                                    static_cast<f32>(s) * 5.7f, 9.1f);
        for (u32 oi = 0; oi < 3; ++oi) {
            MesaShape m;
            const f32 out_r = sec.radius + kOffsets[oi] + jitter;
            m.cx = clampf(sec.center.x + ux * out_r,
                          -TERRAIN_HALF_M + 26.0f, TERRAIN_HALF_M - 26.0f);
            m.cy = clampf(sec.center.y + uy * out_r,
                          -TERRAIN_HALF_M + 26.0f, TERRAIN_HALF_M - 26.0f);
            m.top_r = lerp(7.0f, 11.0f, r01);
            m.skirt = MESA_SKIRT_M + 3.0f * (1.0f - r01);
            m.seed  = d.seed ^ (0x9E3779B9U * (s + 1u));
            // Клиренс: плоская вершина целиком за коридором.
            if (track_distance(d, m.cx, m.cy) <
                TERRAIN_FLAT_OUT + MESA_CLEAR_M + m.top_r) continue;
            // Перекрытие с уже принятой мезой.
            bool overlap = false;
            for (u32 k = 0; k < g_mesa_count; ++k) {
                const f32 dx = m.cx - g_mesa[k].cx, dy = m.cy - g_mesa[k].cy;
                const f32 rr = m.top_r + g_mesa[k].top_r + 4.0f;
                if (dx * dx + dy * dy < rr * rr) { overlap = true; break; }
            }
            if (overlap) continue;
            m.top_z = clampf(grid_bilinear(m.cx, m.cy) +
                                 lerp(MESA_RISE_MIN_M, MESA_RISE_MAX_M, rise01),
                             MESA_TOP_MIN_M, TERRAIN_HEIGHT_MAX);
            g_mesa[g_mesa_count++] = m;
            TerrainPlatform& p = g_platform[g_platform_count++];
            p.center = Vec3{m.cx, m.cy, m.top_z};
            p.top_radius = m.top_r * 0.70f;   // маска вершины = 1
            p.base_radius = m.top_r + m.skirt;
            break;
        }
    }

    // Центральная вершина-лендмарк: только если трасса далеко от центра.
    if (g_mesa_count < TERRAIN_MESA_MAX &&
        track_distance(d, 0.0f, 0.0f) > MESA_CENTER_CLEAR_M) {
        MesaShape m;
        m.cx = 0.0f;
        m.cy = 0.0f;
        m.top_r = 10.0f;
        m.skirt = MESA_SKIRT_M;
        m.seed  = d.seed ^ 0x51ED270BU;
        const f32 rise01 = 0.5f + 0.5f * value_noise(d.seed ^ 0x7FEB352DU, 3.3f, 8.8f);
        m.top_z = clampf(grid_bilinear(m.cx, m.cy) +
                             lerp(MESA_RISE_MIN_M, MESA_RISE_MAX_M, rise01),
                         MESA_TOP_MIN_M, TERRAIN_HEIGHT_MAX);
        g_mesa[g_mesa_count++] = m;
        TerrainPlatform& p = g_platform[g_platform_count++];
        p.center = Vec3{m.cx, m.cy, m.top_z};
        p.top_radius = m.top_r * 0.70f;
        p.base_radius = m.top_r + m.skirt;
    }
}

// Наложение мез на сглаженную сетку: h = lerp(рельеф, вершина, маска).
// Внутри вершины маска ровно 1 → площадка идеально плоская; на склоне вниз
// это обрыв, на склоне вверх — терраса-полка. Сглаживание обрыв не трогает
// (мезы добавляются после box 5×5), а маска коридора гарантирует
// неизменность рельефа в 20 м от трассы и на старте.
void add_mesas() {
    for (u32 j = 0; j < TERRAIN_SIDE; ++j) {
        const f32 y = -TERRAIN_HALF_M + static_cast<f32>(j) * TERRAIN_CELL_M;
        for (u32 i = 0; i < TERRAIN_SIDE; ++i) {
            const u32 idx = j * TERRAIN_SIDE + i;
            const f32 clear = smoothstep01(TERRAIN_FLAT_OUT,
                                          TERRAIN_FLAT_OUT + MESA_CLEAR_M,
                                          g_track_dist[idx]);
            if (clear <= 0.0f) continue;
            const f32 x = -TERRAIN_HALF_M + static_cast<f32>(i) * TERRAIN_CELL_M;
            f32 h = g_height[idx];
            for (u32 k = 0; k < g_mesa_count; ++k) {
                const f32 t = mesa_mask(g_mesa[k], x, y) * clear;
                if (t > 0.0f) h = lerp(h, g_mesa[k].top_z, t);
            }
            g_height[idx] = clampf(h, 0.0f, TERRAIN_HEIGHT_MAX);
        }
    }
}

// Материал клетки: трасса → обрыв → камень → трава (ID тайлов 3e).
void classify_materials() {
    constexpr f32 TRACK_MAT_R = 3.5f;   // ширина утоптанной полосы, м
    constexpr f32 SLOPE_CLIFF = 0.50f;  // ≈ 27°: обрыв
    constexpr f32 SLOPE_ROCK  = 0.15f;  // ≈ 9°: каменистый грунт
    constexpr f32 H_ROCK      = 22.0f;  // высокие вершины — голая скала
    constexpr f32 H_ROUGH     = 6.0f;

    for (u32 j = 0; j < TERRAIN_CELLS; ++j) {
        for (u32 i = 0; i < TERRAIN_CELLS; ++i) {
            const u32 i0 = j * TERRAIN_SIDE + i;
            const f32 h00 = g_height[i0];
            const f32 h10 = g_height[i0 + 1];
            const f32 h01 = g_height[i0 + TERRAIN_SIDE];
            const f32 h11 = g_height[i0 + TERRAIN_SIDE + 1];
            const f32 dx = ((h10 + h11) - (h00 + h01)) * 0.5f / TERRAIN_CELL_M;
            const f32 dy = ((h01 + h11) - (h00 + h10)) * 0.5f / TERRAIN_CELL_M;
            const f32 slope = std::sqrt(dx * dx + dy * dy);
            const f32 h_avg = 0.25f * (h00 + h10 + h01 + h11);
            const f32 dist = g_track_dist[i0];

            MaterialId mat = WORLD_MAT_GROUND;
            if (dist < TRACK_MAT_R)          mat = WORLD_MAT_TRACK;
            else if (slope >= SLOPE_CLIFF ||
                     h_avg >= H_ROCK)       mat = WORLD_MAT_ROCK;
            else if (slope >= SLOPE_ROCK ||
                     h_avg >= H_ROUGH)      mat = WORLD_MAT_GROUND_ROCK;
            g_cell_material[j * TERRAIN_CELLS + i] = static_cast<u8>(mat);
        }
    }
}

// ── A3-44: построение уровней из зон локации ─────────────────────────
// Уровень = вертикальная полоса [floor, ceiling]. Источник — зоны DSL:
//   • обычная зона даёт уровень (floor, ceiling) и плиту пола на floor;
//   • зона с tag ramp — наклонный пол от floor к (ceiling − headroom), где
//     headroom = минимальная высота этажа среди обычных зон (3.2 м в parking);
//     её верх добавляет верхний уровень (ramp_top, ceiling).
// Пересекающиеся зоны одного уровня (bay внутри hall) эмитятся один раз.
void build_levels(const LocationDesc& loc, const Track& track) {
    g_mode = LOC_TERRAIN_LEVELS;
    g_surf_count = 0;
    g_level_count = 0;
    g_col_count = 0;
    g_col_tris = 0;
    g_platform_count = 0;
    g_mesa_count = 0;
    g_base_floor = loc.floor_z;
    const f32 arena = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;
    g_base_half = arena + LEVEL_BASE_MARGIN_M;

    // Высота этажа (headroom) — минимум span обычных зон; дефолт 3.2 м.
    f32 headroom = 3.2f;
    bool have_span = false;
    for (u32 i = 0; i < loc.zone_count; ++i) {
        const LocZone& z = loc.zones[i];
        if (std::strcmp(z.tag, "ramp") == 0) continue;
        const f32 span = z.ceiling - z.floor;
        if (span > 1e-3f && (!have_span || span < headroom)) {
            headroom = span;
            have_span = true;
        }
    }

    // Уровень по высоте пола (дедуп с допуском); потолок — максимум.
    auto add_level = [&](f32 floor_z, f32 ceil_z) -> i32 {
        for (u32 k = 0; k < g_level_count; ++k) {
            if (std::fabs(g_level[k].floor - floor_z) < 1e-3f) {
                if (ceil_z > g_level[k].ceiling) g_level[k].ceiling = ceil_z;
                return static_cast<i32>(k);
            }
        }
        // Вставка с сохранением порядка по высоте пола.
        u32 pos = g_level_count;
        for (u32 k = 0; k < g_level_count; ++k) {
            if (floor_z < g_level[k].floor) { pos = k; break; }
        }
        if (g_level_count >= LEVELS_MAX) {
            return (g_level_count > 0) ? static_cast<i32>(g_level_count - 1) : -1;
        }
        for (u32 k = g_level_count; k > pos; --k) g_level[k] = g_level[k - 1];
        g_level[pos].floor = floor_z;
        g_level[pos].ceiling = ceil_z;
        ++g_level_count;
        // Сдвиг индексов уже разобранных поверхностей после вставки.
        for (u32 s = 0; s < g_surf_count; ++s)
            if (g_surf[s].level >= static_cast<i32>(pos)) ++g_surf[s].level;
        return static_cast<i32>(pos);
    };

    for (u32 i = 0; i < loc.zone_count; ++i) {
        const LocZone& z = loc.zones[i];
        const bool is_ramp = std::strcmp(z.tag, "ramp") == 0;
        const bool is_open = std::strcmp(z.tag, "entry") == 0 ||
                             std::strcmp(z.tag, "exit") == 0 ||
                             std::strcmp(z.tag, "opening") == 0;
        if (z.ceiling <= z.floor) continue;   // вырожденная по высоте зона

        LevelSurface s = LevelSurface{};
        s.shape = z.shape;
        for (u32 k = 0; k < 4; ++k) s.p[k] = z.p[k];
        zone_aabb(z.shape, z.p, s.x0, s.x1, s.y0, s.y1);
        s.ceil = z.ceiling;
        s.is_ramp = is_ramp ? 1u : 0u;
        s.open = is_open ? 1u : 0u;

        if (is_ramp) {
            // Рампа соединяет нижний пол с верхним: верх = ceiling − headroom.
            const f32 top = clampf(z.ceiling - headroom, z.floor, z.ceiling);
            const bool x_major = (s.x1 - s.x0) >= (s.y1 - s.y0);
            // Низ — конец ближе к центру, верх — дальше (детерминированно).
            if (x_major) {
                const bool low_at_x0 = std::fabs(s.x0) <= std::fabs(s.x1);
                s.z00 = s.z01 = low_at_x0 ? z.floor : top;
                s.z10 = s.z11 = low_at_x0 ? top : z.floor;
            } else {
                const bool low_at_y0 = std::fabs(s.y0) <= std::fabs(s.y1);
                s.z00 = s.z10 = low_at_y0 ? z.floor : top;
                s.z01 = s.z11 = low_at_y0 ? top : z.floor;
            }
            s.level = add_level(top, z.ceiling);
        } else {
            s.z00 = s.z10 = s.z01 = s.z11 = z.floor;
            s.level = add_level(z.floor, z.ceiling);
        }
        if (s.level < 0) s.level = 0;
        if (g_surf_count < LOC_MAX_ZONES) g_surf[g_surf_count++] = s;
    }

    // Дедуп: зона целиком внутри уже принятой плиты того же уровня — пропуск.
    for (u32 i = 0; i < g_surf_count; ++i) {
        for (u32 j = 0; j < i; ++j) {
            const LevelSurface& a = g_surf[i];
            const LevelSurface& b = g_surf[j];
            if (b.contained || a.is_ramp || b.is_ramp) continue;
            if (std::fabs(a.z00 - b.z00) > 1e-3f || std::fabs(a.ceil - b.ceil) > 1e-3f)
                continue;
            if (a.x0 >= b.x0 - 1e-3f && a.x1 <= b.x1 + 1e-3f &&
                a.y0 >= b.y0 - 1e-3f && a.y1 <= b.y1 + 1e-3f) {
                g_surf[i].contained = 1;
                break;
            }
        }
    }

    // Коллизионные плиты: база (пол мира) + пол/потолок каждой зоны.
    add_col_plate(-g_base_half, g_base_half, -g_base_half, g_base_half,
                  g_base_floor, g_base_floor, g_base_floor, g_base_floor, true);
    for (u32 i = 0; i < g_surf_count; ++i) {
        const LevelSurface& s = g_surf[i];
        if (s.contained || s.open) continue;
        const bool has_floor = s.is_ramp || (s.z00 > g_base_floor + 1e-3f ||
                                             s.z10 > g_base_floor + 1e-3f ||
                                             s.z01 > g_base_floor + 1e-3f ||
                                             s.z11 > g_base_floor + 1e-3f);
        if (has_floor) {
            add_col_plate(s.x0, s.x1, s.y0, s.y1,
                          s.z00, s.z10, s.z01, s.z11, true);
            add_col_plate(s.x0, s.x1, s.y0, s.y1,
                          s.z00 - LEVEL_SLAB_T, s.z10 - LEVEL_SLAB_T,
                          s.z01 - LEVEL_SLAB_T, s.z11 - LEVEL_SLAB_T, false);
        }
        if (s.ceil > g_base_floor + LEVEL_SLAB_T) {
            add_col_plate(s.x0, s.x1, s.y0, s.y1,
                          s.ceil, s.ceil, s.ceil, s.ceil, false);
        }
    }

    // Секторные сэмплы не нужны в гараже; обнуляем для предсказуемости.
    for (u32 s = 0; s < TERRAIN_SECTORS; ++s) g_sector[s] = TerrainSectorSample{0.0f, 0.0f};
    g_ready = true;
}

// Видимый меш уровней: базовая плита + пол/потолок каждой зоны. Плоские
// плиты — один квад (нормаль плоская), рампы — наклонный квад.
void emit_levels(WorldBuilder& b) {
    b.set_color(Vec3{1.0f, 1.0f, 1.0f});
    // Базовая плита пола мира (закрывает коридор и пространство вне зон).
    emit_plate(b, -g_base_half, g_base_half, -g_base_half, g_base_half,
               g_base_floor, g_base_floor, g_base_floor, g_base_floor,
               true, WORLD_MAT_CONCRETE);
    for (u32 i = 0; i < g_surf_count; ++i) {
        const LevelSurface& s = g_surf[i];
        if (s.contained || s.open) continue;
        const bool has_floor = s.is_ramp || (s.z00 > g_base_floor + 1e-3f ||
                                             s.z10 > g_base_floor + 1e-3f ||
                                             s.z01 > g_base_floor + 1e-3f ||
                                             s.z11 > g_base_floor + 1e-3f);
        if (has_floor) {
            emit_plate(b, s.x0, s.x1, s.y0, s.y1,
                       s.z00, s.z10, s.z01, s.z11, true, WORLD_MAT_TRACK);
            emit_plate(b, s.x0, s.x1, s.y0, s.y1,
                       s.z00 - LEVEL_SLAB_T, s.z10 - LEVEL_SLAB_T,
                       s.z01 - LEVEL_SLAB_T, s.z11 - LEVEL_SLAB_T,
                       false, WORLD_MAT_CONCRETE);
        }
        if (s.ceil > g_base_floor + LEVEL_SLAB_T) {
            emit_plate(b, s.x0, s.x1, s.y0, s.y1,
                       s.ceil, s.ceil, s.ceil, s.ceil, false, WORLD_MAT_CONCRETE);
        }
    }
}

// Меш террейна: 4 прохода по материалам (≤ 4 секции builder'а), нормали
// считает builder. Вершин столько же, сколько у одного прохода: клетка
// попадает ровно в один материал.
void emit_terrain(WorldBuilder& b) {
    if (g_mode == LOC_TERRAIN_LEVELS) { emit_levels(b); return; }
    static const MaterialId kOrder[4] = {
        WORLD_MAT_GROUND, WORLD_MAT_GROUND_ROCK, WORLD_MAT_TRACK, WORLD_MAT_ROCK
    };
    b.set_color(Vec3{1.0f, 1.0f, 1.0f});   // тинт оставляет палитре 3e/3b
    for (u32 pass = 0; pass < 4; ++pass) {
        const MaterialId mat = kOrder[pass];
        b.set_material(mat);
        for (u32 j = 0; j < TERRAIN_CELLS; ++j) {
            const f32 y0 = -TERRAIN_HALF_M + static_cast<f32>(j) * TERRAIN_CELL_M;
            const f32 y1 = y0 + TERRAIN_CELL_M;
            for (u32 i = 0; i < TERRAIN_CELLS; ++i) {
                if (g_cell_material[j * TERRAIN_CELLS + i] != mat) continue;
                const f32 x0 = -TERRAIN_HALF_M + static_cast<f32>(i) * TERRAIN_CELL_M;
                const f32 x1 = x0 + TERRAIN_CELL_M;
                const u32 i0 = j * TERRAIN_SIDE + i;
                const u32 i1 = i0 + 1;
                const u32 i2 = i0 + TERRAIN_SIDE + 1;
                const u32 i3 = i0 + TERRAIN_SIDE;
                const Vec3 a = {x0, y0, g_height[i0]};
                const Vec3 c = {x1, y0, g_height[i1]};
                const Vec3 e = {x1, y1, g_height[i2]};
                const Vec3 f = {x0, y1, g_height[i3]};
                // Виток CCW сверху: нормаль вверх (важно для коллизий [6]).
                b.push_quad(a, c, e, f, mat);
            }
        }
    }
}

} // namespace

void terrain_build(const Track& track, u32 seed) {
    // A3-44: режим `levels` (гараж) строит плиты/рампы из зон локации.
    // Контекст локации выставляет оркестратор до слоя [2]; без него — heightfield.
    const LocationDesc* loc = world_location_current();
    if (loc && loc->terrain_mode == LOC_TERRAIN_LEVELS && loc->zone_count > 0) {
        build_levels(*loc, track);
        return;
    }

    g_mode = LOC_TERRAIN_HEIGHTFIELD;
    TerrainDomain d;
    // A3-40: terrain_origin (слой [1]) сдвигает фазу рельефа каждого мира.
    d.seed = seed ^ track.terrain_origin;
    d.gates = track.gate;
    d.gate_count = track.gate_count;
    d.arena_r = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;

    // Секторный профиль из геометрии ворот: средняя высота и радиус колец.
    // Сектор — квадрант: 0=+X, 1=+Y, 2=−X, 3=−Y.
    f32 zsum[TERRAIN_SECTORS] = {0}, rsum[TERRAIN_SECTORS] = {0};
    u32 cnt[TERRAIN_SECTORS] = {0};
    for (u32 i = 0; i < d.gate_count; ++i) {
        const Vec3 p = d.gates[i].p;
        const u32 s = sector_axis(p.x, p.y);
        zsum[s] += p.z;
        rsum[s] += std::sqrt(p.x * p.x + p.y * p.y);
        ++cnt[s];
    }
    for (u32 s = 0; s < TERRAIN_SECTORS; ++s) {
        const f32 z = cnt[s] ? zsum[s] / static_cast<f32>(cnt[s])
                             : 0.5f * (GATE_H_MIN + GATE_H_MAX);
        const f32 r = cnt[s] ? rsum[s] / static_cast<f32>(cnt[s]) : d.arena_r * 0.6f;
        // Выше ворота → сектор приподнят; дальше трасса → просторнее и ниже.
        const f32 ez = clampf((z - GATE_H_MIN) / (GATE_H_MAX - GATE_H_MIN), 0.0f, 1.0f) - 0.5f;
        const f32 er = clampf(r / d.arena_r, 0.0f, 1.0f) - 0.6f;
        d.sector_bias[s] = clampf(ez * 2.0f - er * 2.0f, -1.0f, 1.0f);
    }

    // [2a] базовый рельеф + расстояние до трассы.
    for (u32 j = 0; j < TERRAIN_SIDE; ++j) {
        const f32 y = -TERRAIN_HALF_M + static_cast<f32>(j) * TERRAIN_CELL_M;
        for (u32 i = 0; i < TERRAIN_SIDE; ++i) {
            const f32 x = -TERRAIN_HALF_M + static_cast<f32>(i) * TERRAIN_CELL_M;
            const u32 idx = j * TERRAIN_SIDE + i;
            const f32 dist = track_distance(d, x, y);
            g_track_dist[idx] = dist;
            g_height[idx] = raw_height(d, x, y, dist);
        }
    }
    // [2b] сглаживание шумовой основы (коридор остаётся ровно нулевым:
    // TERRAIN_FLAT_IN больше радиуса box 5×5).
    box_blur_5();
    // [2c] мезы/обрывы добавляются после сглаживания: кромка остаётся крутой.
    build_mesas(track, d);
    add_mesas();
    // [2d] материалы клеток и секторные сэмплы по итоговой сетке.
    classify_materials();
    compute_sector_samples();
    g_ready = true;
}

bool terrain_ready() { return g_ready; }

f32 world_height_at(f32 x, f32 y) {
    if (!g_ready) return 0.0f;
    if (g_mode == LOC_TERRAIN_LEVELS) return world_floor_at(x, y);
    return grid_bilinear(x, y);
}

// ── A3-44: запросы высоты пола/потолка/уровня ─────────────────────────
f32 world_floor_at(f32 x, f32 y) {
    if (!g_ready) return 0.0f;
    if (g_mode != LOC_TERRAIN_LEVELS) return grid_bilinear(x, y);
    f32 best = g_base_floor;
    for (u32 i = 0; i < g_surf_count; ++i) {
        const LevelSurface& s = g_surf[i];
        if (s.open) continue;
        if (!zone_contains(s.shape, s.p, x, y)) continue;
        const f32 z = surface_height(s, x, y);
        if (z > best) best = z;
    }
    return best;
}

f32 world_ceiling_at(f32 x, f32 y) {
    if (!g_ready) return LEVEL_INF_CEILING;
    if (g_mode != LOC_TERRAIN_LEVELS) return LEVEL_INF_CEILING;
    f32 best = LEVEL_INF_CEILING;
    for (u32 i = 0; i < g_surf_count; ++i) {
        const LevelSurface& s = g_surf[i];
        if (s.open) continue;
        if (!zone_contains(s.shape, s.p, x, y)) continue;
        if (s.ceil < best) best = s.ceil;
    }
    return best;
}

i32 world_level_at(f32 x, f32 y) {
    if (!g_ready || g_mode != LOC_TERRAIN_LEVELS) return -1;
    i32 found = -1;
    f32 best = g_base_floor - 1e-3f;
    for (u32 i = 0; i < g_surf_count; ++i) {
        const LevelSurface& s = g_surf[i];
        if (s.open) continue;
        if (!zone_contains(s.shape, s.p, x, y)) continue;
        const f32 z = surface_height(s, x, y);
        if (z > best) { best = z; found = s.level; }
    }
    return found;
}

u32 terrain_mode() { return g_mode; }

u32 terrain_level_count() {
    return (g_ready && g_mode == LOC_TERRAIN_LEVELS) ? g_level_count : 0u;
}

bool terrain_level(u32 index, f32& floor_z, f32& ceiling_z) {
    if (!g_ready || g_mode != LOC_TERRAIN_LEVELS || index >= g_level_count)
        return false;
    floor_z = g_level[index].floor;
    ceiling_z = g_level[index].ceiling;
    return true;
}

Vec3 world_normal_at(f32 x, f32 y) {
    if (!g_ready) return Vec3{0.0f, 0.0f, 1.0f};
    const f32 e = TERRAIN_CELL_M * 0.5f;
    const f32 hx = (world_height_at(x + e, y) - world_height_at(x - e, y)) / (2.0f * e);
    const f32 hy = (world_height_at(x, y + e) - world_height_at(x, y - e)) / (2.0f * e);
    return v3_norm(Vec3{-hx, -hy, 1.0f});
}

f32 world_slope_at(f32 x, f32 y) {
    const Vec3 n = world_normal_at(x, y);
    return std::sqrt(n.x * n.x + n.y * n.y);   // 0 = плоско, 1 = стена
}

TerrainSectorSample terrain_sector_sample(u32 sector) {
    TerrainSectorSample s = {0.0f, 0.0f};
    if (sector < TERRAIN_SECTORS) s = g_sector[sector];
    return s;
}

const f32* terrain_heights() { return g_height; }

namespace {
inline u32 hash_f32(u32 h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return (h ^ bits) * 16777619u;
}
} // namespace

u32 terrain_hash() {
    u32 h = 2166136261u;   // FNV-1a по битам высот
    if (g_mode == LOC_TERRAIN_LEVELS) {
        // A3-44: хэш уровней — база, полосы уровней и плиты зон. Один seed
        // и одна локация → одинаковый хэш; правка зон меняет хэш.
        h = hash_f32(h, g_base_floor);
        h = hash_f32(h, g_base_half);
        h = (h ^ g_level_count) * 16777619u;
        for (u32 i = 0; i < g_level_count; ++i) {
            h = hash_f32(h, g_level[i].floor);
            h = hash_f32(h, g_level[i].ceiling);
        }
        h = (h ^ g_surf_count) * 16777619u;
        for (u32 i = 0; i < g_surf_count; ++i) {
            const LevelSurface& s = g_surf[i];
            h = (h ^ s.shape) * 16777619u;
            for (u32 k = 0; k < 4; ++k) h = hash_f32(h, s.p[k]);
            h = hash_f32(h, s.z00); h = hash_f32(h, s.z10);
            h = hash_f32(h, s.z01); h = hash_f32(h, s.z11);
            h = hash_f32(h, s.ceil);
            h = (h ^ static_cast<u32>(s.level)) * 16777619u;
            h = (h ^ static_cast<u32>(s.is_ramp)) * 16777619u;
            h = (h ^ static_cast<u32>(s.contained)) * 16777619u;
        }
        return h;
    }
    for (u32 i = 0; i < TERRAIN_POINTS; ++i) {
        u32 bits = 0;
        std::memcpy(&bits, &g_height[i], sizeof(bits));
        h = (h ^ bits) * 16777619u;
    }
    return h;
}

u32 terrain_platform_count() { return g_ready ? g_platform_count : 0u; }

bool terrain_platform(u32 index, TerrainPlatform& out) {
    if (!g_ready || index >= g_platform_count) return false;
    out = g_platform[index];
    return true;
}

u16 terrain_material_at(f32 x, f32 y) {
    if (!g_ready) return TERRAIN_MATERIAL_GROUND;
    if (g_mode == LOC_TERRAIN_LEVELS) return WORLD_MAT_CONCRETE;
    f32 gx = (x + TERRAIN_HALF_M) / TERRAIN_CELL_M;
    f32 gy = (y + TERRAIN_HALF_M) / TERRAIN_CELL_M;
    const f32 last = static_cast<f32>(TERRAIN_CELLS - 1);
    gx = clampf(gx, 0.0f, last);
    gy = clampf(gy, 0.0f, last);
    const u32 i = static_cast<u32>(gx);
    const u32 j = static_cast<u32>(gy);
    return static_cast<u16>(g_cell_material[j * TERRAIN_CELLS + i]);
}

u32 terrain_collision_triangle_count() {
    if (g_mode == LOC_TERRAIN_LEVELS) return g_col_tris;
    return TERRAIN_COLLISION_TRIS;
}

// Треугольник плиты уровня: индекс → (плита, ячейка сетки LEVEL_COLLISION_STEP).
// Верх/низ плиты дают нормаль вверх/вниз; виток совпадает с видимым мешем.
static bool level_collision_triangle(u32 index, Vec3& a, Vec3& b, Vec3& c) {
    for (u32 p = 0; p < g_col_count; ++p) {
        const ColPlate& pl = g_col[p];
        const u32 n = pl.nx * pl.ny * 2u;
        if (index < pl.first || index >= pl.first + n) continue;
        const u32 local = index - pl.first;
        const u32 quad = local / 2u;
        const u32 ci = quad % pl.nx;
        const u32 cj = quad / pl.nx;
        const f32 xa = pl.x0 + (pl.x1 - pl.x0) * static_cast<f32>(ci) / static_cast<f32>(pl.nx);
        const f32 xb = pl.x0 + (pl.x1 - pl.x0) * static_cast<f32>(ci + 1u) / static_cast<f32>(pl.nx);
        const f32 ya = pl.y0 + (pl.y1 - pl.y0) * static_cast<f32>(cj) / static_cast<f32>(pl.ny);
        const f32 yb = pl.y0 + (pl.y1 - pl.y0) * static_cast<f32>(cj + 1u) / static_cast<f32>(pl.ny);
        const Vec3 p00 = {xa, ya, plate_height(pl, xa, ya)};
        const Vec3 p10 = {xb, ya, plate_height(pl, xb, ya)};
        const Vec3 p11 = {xb, yb, plate_height(pl, xb, yb)};
        const Vec3 p01 = {xa, yb, plate_height(pl, xa, yb)};
        if (pl.up) {
            if ((local & 1u) == 0u) { a = p00; b = p10; c = p11; }
            else                    { a = p00; b = p11; c = p01; }
        } else {
            if ((local & 1u) == 0u) { a = p00; b = p11; c = p10; }
            else                    { a = p00; b = p01; c = p11; }
        }
        return true;
    }
    return false;
}

// Треугольник прореженной сетки: два треугольника на квад шага STEP.
// Индексы узлов те же, что у меша, поэтому коллизии совпадают с картинкой.
bool terrain_collision_triangle(u32 index, Vec3& a, Vec3& b, Vec3& c) {
    if (g_mode == LOC_TERRAIN_LEVELS) {
        return g_ready && level_collision_triangle(index, a, b, c);
    }
    if (index >= TERRAIN_COLLISION_TRIS || !g_ready) return false;
    const u32 cells = TERRAIN_CELLS / TERRAIN_COLLISION_STEP;
    const u32 quad = index / 2u;
    const u32 ci = quad % cells;
    const u32 cj = quad / cells;
    const u32 i0 = ci * TERRAIN_COLLISION_STEP;
    const u32 j0 = cj * TERRAIN_COLLISION_STEP;
    const u32 i1 = i0 + TERRAIN_COLLISION_STEP;
    const u32 j1 = j0 + TERRAIN_COLLISION_STEP;
    const f32 x0 = -TERRAIN_HALF_M + static_cast<f32>(i0) * TERRAIN_CELL_M;
    const f32 x1 = -TERRAIN_HALF_M + static_cast<f32>(i1) * TERRAIN_CELL_M;
    const f32 y0 = -TERRAIN_HALF_M + static_cast<f32>(j0) * TERRAIN_CELL_M;
    const f32 y1 = -TERRAIN_HALF_M + static_cast<f32>(j1) * TERRAIN_CELL_M;
    const Vec3 p00 = {x0, y0, g_height[j0 * TERRAIN_SIDE + i0]};
    const Vec3 p10 = {x1, y0, g_height[j0 * TERRAIN_SIDE + i1]};
    const Vec3 p11 = {x1, y1, g_height[j1 * TERRAIN_SIDE + i1]};
    const Vec3 p01 = {x0, y1, g_height[j1 * TERRAIN_SIDE + i0]};
    if ((index & 1u) == 0u) { a = p00; b = p10; c = p11; }
    else                   { a = p00; b = p11; c = p01; }
    return true;
}

// ── Слой [2] контракта world_gen.h ────────────────────────────────────
void world_gen_terrain(WorldBuilder& b, Rng32& rng, const Track& track) {
    // Ровно одно число из substream: рельеф не зависит от будущих слоёв.
    terrain_build(track, rng.next_u32());
    emit_terrain(b);
}

} // namespace fs
