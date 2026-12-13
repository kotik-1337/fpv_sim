#pragma once
#include "core/types.h"
#include "core/constants.h"
#include "core/rng.h"

namespace fs {

// ── Процедурный атлас материалов (A3-18 · ТЗ §6.7.6) ───────────────────
//
// Один RGBA8-атлас TEX_ATLAS_SIZE² (1024²) = 4×4 тайлов TEX_TILE_SIZE² (256²).
// Внутри тайла: контент 248² и рамка TEX_PADDING = 4 px с каждой стороны.
// Рамка заполняется продолжением периодического материала (период 248),
// поэтому билинейная фильтрация на краю тайла не смешивает соседние
// материалы. Мипмапы (1024 → 512 → … → 1) строятся вручную box-фильтром
// ПО ТАЙЛАМ: кросс-тайлового усреднения нет, bleeding при мипмаппинге
// исключён. Загрузка атласа в GPU и включение мипмапов — интеграция
// (gfx_texture_rgba_mips/gfx_texture_filter, отдельный major change, gfx.h).

// ID материала = u16 (контракт world/world_gen.h). Значения — ниже.
using MaterialId = u16;

// 16 материалов = индексы тайлов атласа, порядок фиксирован (ABI шейдера).
enum WorldMaterial : u16 {
    WORLD_MAT_GROUND = 0,   // трава/грунт
    WORLD_MAT_GROUND_ROCK,  // каменистый грунт
    WORLD_MAT_TRACK,        // утоптанная трасса
    WORLD_MAT_CONCRETE,     // бетон
    WORLD_MAT_BRICK,        // кирпич
    WORLD_MAT_METAL,        // металл
    WORLD_MAT_GATE,         // стойки/рама ворот
    WORLD_MAT_GATE_FLAG,    // флаги ворот
    WORLD_MAT_TUNNEL,       // тоннель
    WORLD_MAT_OBSTACLE,     // препятствия (общий)
    WORLD_MAT_ROCK,         // скала
    WORLD_MAT_WOOD,         // дерево/мачты
    WORLD_MAT_FOLIAGE,      // листва
    WORLD_MAT_DRONE,        // дрон (карбон)
    WORLD_MAT_MARKER,       // маркеры/разметка
    WORLD_MAT_HAZARD        // hazard-полосы
};
constexpr u32 WORLD_MAT_TILE_COUNT = 16;  // == TEX_TILE_COUNT (§2.6)

// Устаревший алиас одиночного тайла (используется scene.cpp до интеграции).
constexpr u32 TEX_SIZE = TEX_TILE_SIZE;

// Число уровней мипмапов: 1024 → 512 → … → 1.
constexpr u32 TEX_MIP_LEVELS = 11;

// ── Палитра секторов (A3-18b) ─────────────────────────────────────────
// 4 темы секторов трассы (3a) для согласования цветов материалов,
// структур и декораций (3b). Цвета абсолютные; tint — множитель ≈1
// для вершинного тинта WorldVertex.color.
struct SectorPalette {
    Vec3 ground;    // основной грунт сектора
    Vec3 rock;      // скалы/камень
    Vec3 track;     // утоптанная трасса
    Vec3 accent;    // ворота, маркеры
    Vec3 foliage;   // листва
    Vec3 wood;      // дерево/мачты
    Vec3 tint;      // множитель для вершинного тинта (≈1)
    f32 brightness; // общая яркость сектора
};

constexpr u32 SECTOR_THEME_COUNT = 4;  // == SECTOR_COUNT (§2.6)

// sector приводится по модулю SECTOR_THEME_COUNT.
const SectorPalette& world_sector_palette(u32 sector);
// tint × brightness: готовый множитель для WorldVertex.color.
Vec3 world_sector_tint(u32 sector);

// ── Слой [5] пайплайна (§6.7) ─────────────────────────────────────────
// Декларация контракта живёт в world/world_gen.h; здесь реализация
// в texture_gen.cpp. Заполняет базовый уровень атласа по rng и строит
// мипмапы. Детерминирован: один и тот же поток rng → бит-в-бит атлас.
void world_gen_textures(Rng32& rng);

// ── Доступ к сгенерированному атласу ──────────────────────────────────
const u8* world_atlas_rgba();          // уровень 0: TEX_ATLAS_SIZE² RGBA8
u32 world_atlas_size();                // TEX_ATLAS_SIZE
// nullptr при level >= TEX_MIP_LEVELS; размер уровня = 1024 >> level.
const u8* world_atlas_mip(u32 level);
u32 world_atlas_mip_size(u32 level);

// ── UV материалов ────────────────────────────────────────────────────
// Метры мира → координаты атласа: тайл материала + повтор с учётом
// рамки padding. Вызывается при эмиссии вершин (3b/3f).
void world_atlas_uv(MaterialId id, f32 u_m, f32 v_m, f32& out_u, f32& out_v);
// Прямоугольник контента тайла в UV атласа (без рамки).
void world_material_uv_rect(MaterialId id, f32& u0, f32& v0, f32& u1, f32& v1);

// ── Архетип → материал (A3-18c) ───────────────────────────────────────
// Ворота: 4 архетипа (§2.6 GATE_ARCHETYPES); препятствия: 8
// (OBSTACLE_ARCHETYPES); декорации: тип декорации 3b.
MaterialId world_gate_material(u32 archetype);
MaterialId world_obstacle_material(u32 archetype);
MaterialId world_decor_material(u32 archetype);

// ── Совместимость с текущим рендером ──────────────────────────────────
// Одиночный тайл земли 256² до интеграции атласа в scene.cpp.
const u8* texture_ground();

// Время последней генерации атласа, мкс (для лога/отчёта).
u64 world_atlas_last_gen_us();

} // namespace fs
