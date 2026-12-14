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

// ── A3-42: активный гоночный маршрут (Open Space) ─────────────────────
// Бюджет gate[100] нужен рендеру и коллизиям, а гонка идёт по активному
// маршруту 24–36 ворот (docs/features/world-locations.md §7.1). Маршрут —
// отдельный слой данных: индексы в gate[] в порядке облёта, замыкание
// последний → первый. Поля Track аддитивные, POD остаётся trivially copyable.
constexpr u32 ROUTE_MAX = 64;
constexpr u32 ROUTE_COUNT_MIN = 24;      // Open Space: §7.1
constexpr u32 ROUTE_COUNT_MAX = 36;
constexpr f32 ROUTE_LENGTH_MIN = 300.0f; // м, длина круга Open Space
constexpr f32 ROUTE_LENGTH_MAX = 450.0f;
// Лимит поворота между соседними активными воротами: GATE_TURN_MAX_DEG (70°).
constexpr f32 ROUTE_TURN_MAX_DEG = 70.0f;
// Лимит набора высоты между воротами. Тяга 5" (T/W ≈ 6.2) допускает ~80°,
// 50° оставляет запас на разворот и просадку оборотов (ТЗ §2.2).
constexpr f32 ROUTE_CLIMB_MAX_DEG = 50.0f;
// Ворота не в склоне: tan(15°) по нормали поверхности (правило §6 спеки).
constexpr f32 ROUTE_SLOPE_MAX = 0.268f;
// Радиус «видимости» мезы-обрыва от dive-ворот (контекст лендмарка), м.
constexpr f32 ROUTE_MESA_SIGHT_M = 80.0f;

// Вид элемента маршрута (тематические секторы Open Space).
enum RouteGateKind : u8 {
    ROUTE_KIND_START = 0,  // старт/финиш
    ROUTE_KIND_FLAG  = 1,   // стартовые флаги/слаломная плоскость
    ROUTE_KIND_FLOW  = 2,   // скоростной сектор
    ROUTE_KIND_TECH  = 3,   // шиканы/узкие ворота
    ROUTE_KIND_DIVE  = 4,   // dive: высокий вход и сброс вниз
    ROUTE_KIND_COUNT
};
const char* route_gate_kind_name(u8 kind);

// Профиль маршрута по архетипу локации (LocArchetype: 0 open, 1 garage,
// 2 stadium; docs/features/world-locations.md §7.1). Архетипы garage/stadium
// реализуются в A3-46/A3-50; здесь фиксируются их целевые диапазоны.
struct RouteProfile {
    u32 gate_min, gate_max;   // активных ворот
    f32 length_min, length_max;  // м
    f32 turn_max_deg;
    f32 climb_max_deg;
};
void route_profile(u32 archetype, RouteProfile& out);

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

    // A3-42: активный маршрут. route[] — индексы активных ворот в gate[]
    // в порядке облёта (маршрут замкнут); route_kind[] — вид элемента.
    u16 route[ROUTE_MAX];
    u8  route_kind[ROUTE_MAX];
    u32 route_count;
    f32 route_length;   // длина замкнутого маршрута по центрам ворот, м
    u32 route_hash;     // FNV-1a по (route[], route_kind[], route_count)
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

// ── A3-42: проверка активного маршрута ─────────────────────────────────
// Отчёт track_route_audit: целостность маршрута, достижимость и посадка
// относительно рельефа. Склоны/земля проверяются по террейну, только если
// он уже построен слоем [2] (terrain_ready); иначе terrain = false и эти
// счётчики нулевые. Мезы (terrain_platform) дают контекст для dive-ворот.
struct RouteAudit {
    bool valid;          // индексы в диапазоне, уникальны, старт первым
    bool terrain;        // проверки склона/земли выполнены по террейну [2]
    u32 gates;           // route_count
    u32 flags;           // стартовых флагов (ROUTE_KIND_FLAG)
    u32 dive;            // dive-ворот (ROUTE_KIND_DIVE)
    u32 dive_from_mesa;  // dive-ворот, у которых меза в радиусе видимости
    u32 in_slope;        // ворот на склоне круче ROUTE_SLOPE_MAX
    u32 below_ground;    // ворот ниже поверхности земли
    u32 dive_blocked;    // точки dive-сегмента, упирающиеся в рельеф
    f32 max_turn_deg;    // макс. поворот между соседними воротами
    f32 max_climb_deg;   // макс. угол набора высоты между соседними воротами
    f32 dive_drop_m;     // макс. сброс высоты dive → следующий ворот, м
    f32 nearest_mesa_m;  // до ближайшей мезы от dive-ворот, м (1e9 если нет)
    f32 length;          // длина маршрута, м
    u32 hash;            // отпечаток маршрута (совпадает с Track::route_hash)
};
bool track_route_audit(const Track& track, RouteAudit& out);

} // namespace fs
