#pragma once
#include "core/types.h"

namespace fs {

struct Track;

// ── [2] Heightfield-террейн (A3-16, владелец 3d) ───────────────────────
// Сетка (TERRAIN_CELLS+1)² узлов над ареной, ось Z вверх: z = высота(x, y).
// Span = TERRAIN_CELLS · TERRAIN_CELL_M = 256 м (арена R=70 с запасом).
// Константы совпадают с ТЗ §2.6 (TERRAIN_CELLS / TERRAIN_CELL_M / TERRAIN_HEIGHT_MAX).
constexpr u32 TERRAIN_CELLS      = 128;
constexpr f32 TERRAIN_CELL_M     = 2.0f;
constexpr f32 TERRAIN_HEIGHT_MAX = 25.0f;
constexpr u32 TERRAIN_SIDE       = TERRAIN_CELLS + 1;              // узлов на сторону
constexpr u32 TERRAIN_POINTS     = TERRAIN_SIDE * TERRAIN_SIDE;    // 16641
constexpr f32 TERRAIN_SPAN_M     = TERRAIN_CELLS * TERRAIN_CELL_M; // 256 м
constexpr f32 TERRAIN_HALF_M     = TERRAIN_SPAN_M * 0.5f;          // 128 м

// Коридор вдоль линии ворот и стартовая площадка плоские (z = 0), чтобы
// ворота и коридор полёта были гарантированно проходимы. TERRAIN_FLAT_IN
// с запасом больше 2·TERRAIN_CELL_M·√2 (радиус box 5×5): после сглаживания
// коридор остаётся ровно нулевым.
constexpr f32 TERRAIN_FLAT_IN  = 10.0f;   // м: полностью плоско у трассы
constexpr f32 TERRAIN_FLAT_OUT = 20.0f;   // м: полный рельеф
constexpr f32 TERRAIN_START_R = 10.0f;    // м: радиус плоской стартовой площадки
constexpr u32 TERRAIN_SECTORS = 4;        // сектора = квадранты кольца ворот

// Материал земли. ID тайла атласа уточняет 3e (0 = ground по умолчанию).
// A3-40: слой [2] различает траву/камень/обрыв/трассу подмножеством
// WorldMaterial из world/texture_gen.h (ID 0..15): GROUND, GROUND_ROCK,
// ROCK, TRACK. terrain_material_at отдаёт фактический ID клетки.
constexpr u16 TERRAIN_MATERIAL_GROUND = 0;

// Строит сетку высот по трассе: fbm + domain warp + ridge + box 5×5.
// Идемпотентна, без heap, вызывается слоем [2]. Высота относится к последнему
// построенному миру (единая статическая сетка, как и world_height_at).
void terrain_build(const Track& track, u32 seed);
bool terrain_ready();

// A3-16b: единая высота террейна для структур (3b), спавна и камеры.
// Bilinear по той же сетке, что уходит в меш и коллизии; вне сетки — край.
f32 world_height_at(f32 x, f32 y);

// Нормаль поверхности (нормированная, вверх) и уклон: 0 = плоско, 1 = стена.
Vec3 world_normal_at(f32 x, f32 y);
f32  world_slope_at(f32 x, f32 y);

// Секторные высоты/уклоны: средние по сектору-квадранту после генерации.
struct TerrainSectorSample { f32 height; f32 slope; };
TerrainSectorSample terrain_sector_sample(u32 sector);

// A3-16c: сетка для диагностики/тестов и FNV-1a хэш по битам высот.
const f32* terrain_heights();
u32 terrain_hash();

// ── A3-40: площадки-мезы (Open Space) ─────────────────────────────────
// Плоская читаемая вершина над крутым обрывом: якорь для dive-ворот (3a/3b)
// и hero-лендмарк сектора. Коридор трассы меза не перекрывает по построению.
struct TerrainPlatform {
    Vec3 center;      // x, y и абсолютная высота плоской вершины z
    f32 top_radius;   // гарантированно плоский радиус вершины
    f32 base_radius;  // внешний радиус подошвы обрыва
};
u32 terrain_platform_count();
bool terrain_platform(u32 index, TerrainPlatform& out);

// Материал земли в точке: ID тайла атласа (WorldMaterial, 0..15).
// Вне сетки — край, как у world_height_at; до генерации — TERRAIN_MATERIAL_GROUND.
u16 terrain_material_at(f32 x, f32 y);

// A3-16d: треугольники земли для запекания в коллизии ([6], 3f).
// A3-21: шаг 1 клетка (2 м) — коллизионная сетка совпадает с визуальным
// мешем: дрон не встречает «невидимую землю», а препятствия, посаженные на
// world_height_at, не оказываются под грубой интерполяцией. Полная сетка
// 128² = 32768 треугольников; бюджет CollisionWorld::MAX_TRIS поднят
// (physics/collision.h), память обоснована в отчёте 3f. Виток CCW сверху.
constexpr u32 TERRAIN_COLLISION_STEP = 1;
constexpr u32 TERRAIN_COLLISION_TRIS =
    (TERRAIN_CELLS / TERRAIN_COLLISION_STEP) * (TERRAIN_CELLS / TERRAIN_COLLISION_STEP) * 2;
static_assert(TERRAIN_CELLS % TERRAIN_COLLISION_STEP == 0,
              "TERRAIN_COLLISION_STEP должен делить TERRAIN_CELLS");

u32 terrain_collision_triangle_count();
bool terrain_collision_triangle(u32 index, Vec3& a, Vec3& b, Vec3& c);

} // namespace fs
