#pragma once
#include "core/types.h"
#include "world/world_gen.h"

namespace fs {

// ── [3]+[4] Структуры и декорации (A3-17 · ТЗ §6.7.4/§6.7.5) ───────────
// Владелец: Agent 3b. Контракт слоёв объявлен в world/world_gen.h
// (world_gen_structures / world_gen_decorations), здесь — только
// архетипы, лимиты размещения и диагностические хэши.
//
// Грамматика вместо случайных кубов: каждый архетип собирается
// параметрической функцией (базовая форма → детали → декор), материал
// берётся из реестра 3e (world/texture_gen.h), оттенок — из палитры
// сектора. Размещение: jittered grid + Poisson rejection, посадка на
// террейн через world_height_at, коридор трассы и проёмы ворот свободны.

// Архетип ворот: индекс = Gate.type & 3 (стиль задаёт грамматика сектора,
// слой [1], а не голый rng).
constexpr u32 GATE_ARCHETYPES = 4;
enum GateArchetype : u16 {
    GATE_ARCH_SQUARE = 0,   // квадратная рама: стойки, перекладина, раскосы
    GATE_ARCH_HEX    = 1,   // шестигранное кольцо
    GATE_ARCH_RING   = 2,   // круговое кольцо (10 сегментов)
    GATE_ARCH_ARCH   = 3    // арка: стойки + полукруг
};

// Архетип препятствия: индекс = Obstacle.type.
constexpr u32 OBSTACLE_ARCHETYPES = 8;
enum ObstacleArchetype : u16 {
    OBS_ARCH_BLOCK = 0,   // скальный блок
    OBS_ARCH_COLUMN,      // восьмигранная колонна
    OBS_ARCH_ARCH,        // арка-портал (коллизия — верхняя балка)
    OBS_ARCH_CONE,        // конус
    OBS_ARCH_FRAME,       // рамка-билборд (коллизия — верхняя балка)
    OBS_ARCH_SLAB,        // наклонная плита
    OBS_ARCH_TOWER,       // многоярусная башня
    OBS_ARCH_BARRIER      // сегментный барьер
};

// Флаги Gate.flags (конвенция 3b для старта/финиша).
constexpr u16 GATE_FLAG_START_FINISH = 0x1;

// Параметры размещения и бюджеты (§6.7.4/§6.7.5).
constexpr f32 STRUCT_OBSTACLE_MIN_DIST = OBSTACLE_MIN_DIST;  // Poisson, м (2.5)
constexpr f32 STRUCT_TRACK_CLEAR      = 5.5f;   // свободный коридор у трассы, м
constexpr f32 STRUCT_GATE_CLEAR_R     = 6.0f;   // свободная зона ворот (в плоскости), м
constexpr f32 STRUCT_GATE_CLEAR_DEPTH = 6.0f;   // ...и по нормали ворот, м
constexpr u32 DECOR_PER_SECTOR_MAX    = 32;     // лимит декораций на сектор
constexpr u32 DECOR_MAX_ITEMS         = 160;    // общий лимит декораций

// Архетип ворот → параметры проёма, м (half_w/half_h — внутренний проём).
struct GateSpec {
    f32 half_w;
    f32 half_h;
    f32 thickness;
};
GateSpec gate_archetype_spec(u16 archetype);

// ── Детерминизм ──────────────────────────────────────────────────────
// FNV-1a по битам полей: используется отчётом и будущими тестами
// (A6-15) для сравнения двух вызовов world_generate(seed).
u32 structures_hash_obs(const Track& track);
u32 structures_hash_verts(const WorldBuilder& builder);

} // namespace fs
