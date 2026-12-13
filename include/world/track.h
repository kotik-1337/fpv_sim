#pragma once
#include "core/types.h"

namespace fs {

class CollisionWorld;

struct Gate {
    Vec3 p;
    Quat q;
    u16 type;
    u16 flags;
};

struct Obstacle {
    Vec3 p;
    Quat q;
    Vec3 half;
    u16 type;
    u16 id;
};

// A9-07 (§6.7.2): сектор макро-грамматики трассы. Слой [1] (3a) задаёт
// центр влияния и радиус, палитру и плотность для слоёв [3]..[5], стиль ворот.
struct Sector {
    Vec3 center;
    f32 radius;
    u8 palette;   // индекс палитры материала (3e)
    u8 density;   // плотность структур 0..255 (3b)
    u16 style;    // архетип ворот (3b)
};

// Грамматика трассы: start → sweeper → chicane → elevation (замкнутый цикл).
constexpr u32 SECTOR_COUNT = 4;

struct Track {
    Gate gate[100];
    u32 gate_count;
    Obstacle obs[400];
    u32 obs_count;
    f32 arena_radius;
    u32 seed;

    // A9-07 (§5.9): аддитивные поля макро-грамматики. Существующие поля выше
    // не меняются, POD остаётся trivially copyable.
    Sector sector[SECTOR_COUNT];
    u32 sector_count;
    Vec3 spawn;         // старт на трассе (центр дрона)
    Quat spawn_q;       // ориентация: локальный +X дрона = направление трассы
    u32 terrain_origin; // фаза/смещение сетки heightfield для слоя [2] (3d)
};

bool track_generate(u32 seed, Track& out);

// Земля (z=0) + препятствия → triangle soup для коллизий.
void track_collision(const Track& track, CollisionWorld& world);

// Точка трассы по нормированной длине дуги t ∈ [0,1): позиция на гоночной
// линии и единичный тангенс (направление движения). Таблицу строит слой [1]
// (world_gen_layout); до этого возвращает false. Не потокобезопасно:
// генерация мира выполняется из одного потока на старте.
bool track_layout_at(f32 t, Vec3& pos, Vec3& tangent);

// Длина замкнутой трассы в метрах (0, пока слой [1] не отработал).
f32 track_layout_length();

} // namespace fs
