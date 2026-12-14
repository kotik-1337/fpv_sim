#pragma once
#include "core/types.h"
#include "world/world_gen.h"

namespace fs {

class CollisionWorld;

// ── [6] Запекание мира: merged static VBO + collision soup (A3-19, 3f) ──
//
// Слой [6] сводит геометрию слоёв [1]..[5] в один статический VBO (CPU-side)
// и в triangle soup для CollisionWorld. GL здесь не вызывается: мир не
// зависит от render/; загрузку VBO и атласа в GPU делает Agent 3.
//
// Батчи: вершины WorldBuilder сгруппированы по парам (layer, material) в
// непрерывные диапазоны. Каждый диапазон = один draw call статики.
// Всего в кадре ≤ MAX_DRAW_CALLS = 40, включая дрон, HUD и пост.

// Служебные draw calls кадра вне статического мира: дрон, HUD, пост.
constexpr u32 WORLD_BAKE_DRAW_OVERHEAD = 3;

// Пространство user_id треугольников коллизии (для тестов и отладки).
constexpr u32 WORLD_COL_ID_TERRAIN  = 0u;         // террейн
constexpr u32 WORLD_COL_ID_OBSTACLE = 0x10000u;   // + Obstacle.id
constexpr u32 WORLD_COL_ID_GATE     = 0x20000u;   // + индекс ворот

// Результат запекания: всё POD, указатель verts живёт в world_bake.cpp
// (static-буфер MAX_VERTS вершин, как у builder'а).
struct WorldBaked {
    const WorldVertex* verts;               // merged static VBO
    u32 vert_count;                         // записано вершин
    u32 vert_capacity;                      // ёмкость буфера (MAX_VERTS)
    u32 section_count;                      // material-батчи (draw ranges)
    WorldSection sections[WORLD_MAX_SECTIONS];
    u32 draw_calls;                         // section_count + WORLD_BAKE_DRAW_OVERHEAD
    u64 hash;                               // FNV-1a по байтам вершин
    u32 collision_tris;                     // CollisionWorld::triangle_count()
    u32 collision_hash;                     // FNV-1a по треугольникам коллизии
    u32 terrain_tris;                       // запечено треугольников террейна
    u32 obstacle_tris;                      // ... препятствий
    u32 gate_post_tris;                     // ... стоек ворот
    u32 gate_posts;                         // запечено стоек ворот
    u32 gates_skipped;                      // ворота без коллизии (бюджет MAX_TRIS)
    u32 obstacles_skipped;                  // препятствия без коллизии (бюджет)
    u32 obstacles_buried;                   // верх OBB под грубым террейном (диагностика)
    u32 non_finite;                         // вершин/треугольников с NaN/Inf
    u32 corridor_samples;                   // точек вдоль трассы проверено
    u32 corridor_holes;                     // точек без коллизии под трассой
    bool sections_ok;                       // merged-секции непрерывны и полны
    u32 collision_failures;                 // проваленные проверки sphere_sweep
    u32 vert_bytes;                         // занятая память merged VBO, байт
    bool ok;
};

// Последний результат [6]; до первого world_gen_bake() пустой (verts = 0).
const WorldBaked& world_bake_result();

// Коллизионный мир [6]: террейн + препятствия + стойки ворот.
// Интеграция: phys_init(&world_bake_collision()).
const CollisionWorld& world_bake_collision();

// Статический след [6] в RAM: merged VBO + CollisionWorld + результат.
u64 world_bake_static_bytes();
// Занятая часть merged VBO (vert_count · sizeof(WorldVertex)).
u32 world_bake_used_bytes();

} // namespace fs
