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
// сектора. Размещение: движок правил (якорь → правило → маска), Poisson
// rejection, посадка на террейн через world_height_at, коридор трассы и
// проёмы ворот свободны.

// Архетип ворот: индекс = Gate.type & 3 (стиль задаёт грамматика сектора,
// слой [1], а не голый rng). Обратная совместимость: таксономия v2
// (ниже) кодируется в старших битах type, младшие биты не меняются.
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

// ── A3-32: таксономия ворот v2 ────────────────────────────────────────
// Кодирование без изменения POD Track::Gate:
//   type = arch | (class << 4) | (variant << 8)
// arch (2 бита) сохраняет старых потребителей (scene, lap, world_bake
// читают type & 3); class (4 бита) — класс из таблицы §3 спеки
// world-locations; variant (8 бит) выбирает детали внутри класса.
constexpr u16 GATE_TYPE_ARCH_MASK    = 0x0003;
constexpr u16 GATE_TYPE_CLASS_MASK   = 0x00F0;
constexpr u16 GATE_TYPE_VARIANT_MASK = 0xFF00;
constexpr u32 GATE_TYPE_CLASS_SHIFT   = 4;
constexpr u32 GATE_TYPE_VARIANT_SHIFT = 8;

// 13 классов таблицы §3 + AUTO (0) = класс не задан, легаси-поведение.
enum GateClass : u16 {
    GATE_CLASS_AUTO = 0,
    GATE_CLASS_SQUARE,     // Square race 1.52×1.52 м
    GATE_CLASS_CHAMP,      // Championship 2.13×1.83 м
    GATE_CLASS_HEX,        // Hex, апофема 2.0 м
    GATE_CLASS_RING,       // Ring ⌀ 2.0–2.5 м
    GATE_CLASS_ARCH,       // Arch (whoop) 1.07×0.6 м
    GATE_CLASS_LITE,       // Lite glowing 0.48×0.48 м (19″)
    GATE_CLASS_MICRO,      // Micro 1.02×1.22 м
    GATE_CLASS_DIVE,       // Dive: square, наклон 20–40°, высота
    GATE_CLASS_LAUNCH,     // Launch: вход снизу, выход вверх
    GATE_CLASS_FLAGS,      // Flags/slalom: плоскость без проёма
    GATE_CLASS_START,      // Start/finish 3.0×2.4 м+ с таймингом
    GATE_CLASS_LADDER,     // Ladder/tower/double: составной
    GATE_CLASS_CHECK,      // Invisible checkpoint
    GATE_CLASS_COUNT
};
static_assert(GATE_CLASS_COUNT <= 16, "GateClass должен влезать в 4 бита type");

// Маска проёма (хит-зона A3-35). Хит-зона НЕ участвует в коллизии:
// коллизия — только рама/стойки (A3-33, A3-54).
enum GateMask : u8 {
    GATE_MASK_RECT = 0,     // |u| ≤ hw && |w| ≤ hh
    GATE_MASK_ELLIPSE,     // (u/hw)² + (w/hh)² ≤ 1
    GATE_MASK_HEX,         // |u| ≤ hw && |w| ≤ hh − |u|·k
    GATE_MASK_PLANE,       // без ограничений (флаги/чекпоинт)
    GATE_MASK_MULTI_RECT   // несколько прямоугольных проёмов (ladder)
};

// ── A3-56: раскладка ladder-ворот (одна на геометрию и хит-маску) ──────
// Проёмы симметричны Gate.p: центры k·pitch, k = −1..1. Шаг проёмов:
// номинальный проём 2·half_h плюс зазор LADDER_PITCH_GAP. Хит-зона
// MULTI_RECT получает полуразмеры с запасом на винты дрона
// (half_h + GATE_PASS_DRONE_MARGIN добавляется в gate_pass_segment),
// поэтому перекладина занимает ровно промежуток между хит-зонами
// соседних проёмов: полувысота по Z = pitch/2 − (half_h + margin).
// margin передаётся параметром: structures.h не зависит от gate_pass.h
// (GATE_PASS_DRONE_MARGIN объявлен там).
constexpr f32 LADDER_PITCH_GAP = 0.25f;
inline f32 ladder_pitch(f32 half_h) { return 2.0f * half_h + LADDER_PITCH_GAP; }
inline f32 ladder_crossbar_half(f32 half_h, f32 margin) {
    return 0.5f * ladder_pitch(half_h) - (half_h + margin);
}

// Полное описание класса: размеры проёма (half_w/half_h), толщина профиля,
// маска хит-зоны, материал рамы и признак эмиссии (A3-34: яркий vertex
// color, не зависящий от освещения).
struct GateClassSpec {
    f32 half_w;
    f32 half_h;
    f32 thickness;
    u8 mask;       // GateMask
    u8 base_arch;  // GateArchetype для младших бит type
    u16 material;  // MaterialId (реестр 3e)
    u8 emissive;   // 1 = LED/эмиссия
    u8 solid;      // 1 = рама участвует в коллизии, 0 = только хит-зона
};

// Спека по полному type: если class == AUTO, поведение легаси (4 архетипа).
GateClassSpec gate_class_spec(u16 type);

// Кодирование/декодирование type.
u16 gate_type_encode(u16 arch, u16 gate_class, u16 variant);
u16 gate_type_arch(u16 type);
u16 gate_type_class(u16 type);
u16 gate_type_variant(u16 type);
// Имя класса для отчётов/логов ("square", "champ", ...).
const char* gate_class_name(u16 type);

// Флаги Gate.flags (конвенция 3b).
constexpr u16 GATE_FLAG_START_FINISH = 0x1;
constexpr u16 GATE_FLAG_EMISSIVE     = 0x2;   // класс с LED/эмиссией (A3-34)

// Параметры размещения и бюджеты (§6.7.4/§6.7.5).
constexpr f32 STRUCT_OBSTACLE_MIN_DIST = OBSTACLE_MIN_DIST;  // Poisson, м (2.5)
constexpr f32 STRUCT_TRACK_CLEAR      = 5.5f;   // свободный коридор у трассы, м
constexpr f32 STRUCT_GATE_CLEAR_R     = 6.0f;   // свободная зона ворот (в плоскости), м
constexpr f32 STRUCT_GATE_CLEAR_DEPTH = 6.0f;   // ...и по нормали ворот, м
constexpr f32 STRUCT_START_CLEAR_R    = 12.0f;  // запретная зона стартовой площадки
constexpr u32 DECOR_PER_SECTOR_MAX    = 32;     // лимит декораций на сектор
constexpr u32 DECOR_MAX_ITEMS         = 160;    // общий лимит декораций

// Архетип ворот → параметры проёма, м (half_w/half_h — внутренний проём).
// Для полного v2-type возвращает размеры класса; для 0..3 (без class) —
// легаси-размеры, на которые опираются world_bake и lap.
struct GateSpec {
    f32 half_w;
    f32 half_h;
    f32 thickness;
};
GateSpec gate_archetype_spec(u16 archetype);

// ── A3-33/A3-38: движок правил размещения ────────────────────────────
// Каждый объект появляется из правила с якорем и маской; rng выбирает
// только вариант внутри правила. Набор анкоров совпадает с перечислением
// `place` схемы .loc (docs/locations/loc-dsl-guide.md §3.6):
//   floor · ceiling · wall · grid · bay · stand · ridge · corner ·
//   track · platform (+ zone/cluster как служебные маски композиций).
// Порядок первых пяти значений зафиксирован (журнал/статистика A3-33),
// новые анкоры добавляются в конец.
enum PropAnchor : u8 {
    PROP_ANCHOR_ZONE = 0,   // именованная зона/площадка
    PROP_ANCHOR_GRID,       // регулярная сетка модулей
    PROP_ANCHOR_BAY,        // ряды/парковочные места
    PROP_ANCHOR_RIDGE,      // линия хребта/склона
    PROP_ANCHOR_CLUSTER,    // центр композиции (hero)
    PROP_ANCHOR_FLOOR,      // плоскость пола/земли
    PROP_ANCHOR_CEILING,    // плоскость потолка (свисает вниз)
    PROP_ANCHOR_WALL,       // стена/граница арены (нормаль внутрь)
    PROP_ANCHOR_CORNER,     // углы пространства
    PROP_ANCHOR_STAND,      // ярус трибуны
    PROP_ANCHOR_TRACK,      // полоса вдоль трассы
    PROP_ANCHOR_PLATFORM,   // ровная площадка на рельефе
    PROP_ANCHOR_COUNT
};
const char* prop_anchor_name(u8 anchor);

// Поверхность анкера: определяет, как объект «садится» на якорь.
enum AnchorSurface : u8 {
    ANCHOR_SURFACE_FLOOR = 0,   // стоит на полу/земле/ярусе
    ANCHOR_SURFACE_CEILING,     // крепится к потолку
    ANCHOR_SURFACE_WALL,        // крепится к стене
    ANCHOR_SURFACE_FREE        // свободная точка в объёме
};

// Реестр анкеров: имя, поверхность, обязательный зазор и радиус пятна.
// Эти данные читают движок размещения и валидатор .loc (A3-31).
struct AnchorSpec {
    const char* name;
    u8 surface;     // AnchorSurface
    f32 clearance;  // обязательный зазор до соседей/стен, м
    f32 radius;     // радиус пятна якоря, м
};
const AnchorSpec& anchor_spec(u8 anchor);

// Границы пространства локации: пол/потолок/стена/трибуны. Для open-мира
// потолок и трибуны отсутствуют (флаги), стена = граница арены; для
// garage/stadium границы задаёт DSL (A3-52) или тест.
constexpr u8 SPACE_HAS_CEILING = 0x1;
constexpr u8 SPACE_HAS_WALLS   = 0x2;
constexpr u8 SPACE_HAS_STANDS  = 0x4;

struct SpaceBounds {
    f32 floor_z;
    f32 ceiling_z;
    f32 wall_radius;
    f32 stand_r0;
    f32 stand_r1;
    f32 stand_h;   // высота яруса
    u8 flags;
};

// Границы текущего мира: арена как стена, потолка/трибун в open-мире нет
// (их включат архетипы parking/stadium, A3-44/A3-48).
SpaceBounds space_bounds_from_track(const Track& track);

// Кадр анкера: точка, нормаль наружу из поверхности и касательная.
struct AnchorFrame {
    Vec3 p;
    Vec3 normal;
    Vec3 tangent;
    u8 surface;   // AnchorSurface
};

// Предлагает точку анкера от seed-точки (детерминированно, без rng).
// false = анкер недоступен в этих границах (ceiling без потолка и т.п.).
bool anchor_frame(u8 anchor, const SpaceBounds& space, Vec3 seed, Vec3 track_t,
                  AnchorFrame& out);

// Маска допустимой области анкера: точка p принадлежит поверхности/пятну.
bool anchor_allowed(u8 anchor, const SpaceBounds& space, Vec3 p);

// Иерархия композиции (правило 1-3-9): hero/supporting/filler.
enum PropTier : u8 {
    PROP_TIER_HERO = 0,
    PROP_TIER_SUPPORTING,
    PROP_TIER_FILLER,
    PROP_TIER_COUNT
};
const char* prop_tier_name(u8 tier);

// ── A3-39: квоты композиций и маска плотности ─────────────────────────
// На каждый сектор трассы ровно 1 hero-композиция, 3 supporting и 9 filler
// (правило 1-3-9). Композиция = якорный кластер: hero задаёт лендмарк,
// supporting/filler группируют модули вокруг него. Остаток бюджета Track
// добирается плотностным проходом (только filler): вероятность размещения
// падает к коридору трассы и растёт к кромке арены, поэтому у трассы
// остаётся негативное пространство.
constexpr u32 STRUCT_COMP_QUOTA[PROP_TIER_COUNT] = {1, 3, 9};
u32 structures_composition_quota(u8 tier);

// Дистанция, на которой плотность достигает максимума, м. Внутри коридора
// трассы плотность 0; множитель плотности сектора (Sector.density 0..255)
// масштабирует кривую. Арена open-мира компактная (R ≈ 40–70 м), поэтому
// полная плотность достигается уже в 16 м от трассы.
constexpr f32 STRUCT_DENSITY_FULL_M = 16.0f;
f32 structures_density_at(f32 dist_to_track, u32 sector_density);

// Вариантов одного модуля: минимум 3 (A3-39), у растительности до 5
// (A3-41: кусты 3–5 вариантов).
constexpr u32 PROP_MAX_VARIANTS = 5;

// ── A3-41: модульный кит Open Space `open_rocks_v1` ───────────────────
// Каталог модулей кита (docs/features/world-locations.md §2.1): лендмарки
// «скала-палец, меса, каменная арка, дерево-гигант», растительность и
// стартовая инфраструктура. Модуль всегда появляется из правила с якорем и
// маской; силуэт параметрический, материал — из палитры сектора.
enum OpenKitModule : u16 {
    KIT_ROCK_FINGER = 0,   // скала-палец (колонна, ярусная)
    KIT_ROCK_MESA,        // меса: плато на ярусах обрыва
    KIT_ROCK_ARCH,        // каменная арка
    KIT_TREE_GIANT,       // одинокое дерево-гигант
    KIT_ROCK_CLUSTER,     // гряда камней у хребта
    KIT_BUSH,             // куст (3–5 вариантов)
    KIT_FLAG,             // флагшток
    KIT_WINDSOCK,         // ветроуказатель
    KIT_START_ARCH,       // стартовая арка
    KIT_DIVE_PLATFORM,    // площадка для dive с обрыва
    KIT_MODULE_COUNT
};
const char* open_kit_module_name(u16 module);

// ── A3-45: модульный кит Underground Parking `garage_concrete_v1` ──────
// Дополнительные архетипы препятствий гаража. Значения лежат ВНЕ
// OBSTACLE_ARCHETYPES: сам лимит 8 не меняется, поэтому массивы
// variants[8][5], rule_archetype/pick_variant открытого мира и их
// golden-хэши остаются прежними (o.type % OBSTACLE_ARCHETYPES безопасен
// для индексации). Гаражное размещение пишет эти коды явно.
constexpr u16 OBS_ARCH_CAR      = 8;    // машина (sedan/hatch/suv/hero-фургон)
constexpr u16 OBS_ARCH_GCOLUMN  = 9;    // бетонная колонна (square/round) + hazard
constexpr u16 OBS_ARCH_GBARRIER = 10;   // колёсный упор / барьер гаража

// Каталог модулей кита (docs/features/world-locations.md §2.2): колонны,
// плита/рампа (геометрию уровней строит A3-44), барьеры, машины, свет,
// вентиляция, знаки и огнетушитель. Каждый модуль — из правила с якорем:
// grid (колонны), bay (машины/упоры), ceiling (лампы/короба), wall (знаки).
enum GarageKitModule : u16 {
    GARAGE_COLUMN_SQUARE = 0,
    GARAGE_COLUMN_ROUND,
    GARAGE_CAR_SEDAN,
    GARAGE_CAR_HATCH,
    GARAGE_CAR_SUV,
    GARAGE_CAR_VAN,        // hero: фургон (1–2 на локацию)
    GARAGE_BARRIER,
    GARAGE_WHEEL_STOP,
    GARAGE_LAMP,
    GARAGE_VENT_DUCT,
    GARAGE_VENT_GRILLE,
    GARAGE_VENT_PIPE,
    GARAGE_SIGN_HAZARD,
    GARAGE_SIGN_EXIT,
    GARAGE_SIGN_ZONE,
    GARAGE_EXTINGUISHER,
    GARAGE_MODULE_COUNT
};
const char* garage_kit_module_name(u16 module);

// Метрики гаража: сетка колонн 8×8 м, высота до потолка этажа, машины
// одного масштаба, лампы/короба у потолка. Константы — единый источник
// для размещения (grid/bay/ceiling) и тестов (A3-45).
constexpr f32 GARAGE_GRID_STEP   = 8.0f;    // шаг сетки колонн, м
constexpr f32 GARAGE_COLUMN_HALF = 0.30f;   // полусторона колонны, м (0.6)
constexpr f32 GARAGE_COLUMN_H    = 3.2f;    // высота этажа (до потолка), м
constexpr f32 GARAGE_HAZARD_H    = 0.60f;   // hazard-полоса снизу, м
constexpr f32 GARAGE_LAMP_DROP   = 0.12f;   // подвес лампы от потолка, м
constexpr f32 GARAGE_CAR_HALF_W  = 0.85f;   // полуширина кузова, м
constexpr f32 GARAGE_CAR_HALF_L  = 2.05f;   // полудлина кузова, м
constexpr f32 GARAGE_CAR_HALF_H  = 0.75f;   // полувысота кузова, м
constexpr f32 GARAGE_VAN_HALF_W  = 0.95f;   // фургон: шире и длиннее
constexpr f32 GARAGE_VAN_HALF_L  = 2.55f;
constexpr f32 GARAGE_VAN_HALF_H  = 1.05f;
constexpr u32 GARAGE_CAR_VARIANTS = 4;      // sedan / hatch / suv / hero-фургон

// Диагностика кита за последнюю генерацию (обнуляется вне гаража).
// Проверки A3-45: колонны на сетке, машины на floor_ref, лампы/короба у
// ceiling_ref, наличие коллизий (collisions = объекты кита в Track.obs).
struct GarageKitStats {
    u32 columns;
    u32 columns_square;
    u32 columns_round;
    u32 cars;
    u32 hero_vans;
    u32 barriers;
    u32 wheel_stops;
    u32 lamps;
    u32 vent_ducts;
    u32 vent_grilles;
    u32 vent_pipes;
    u32 signs;
    u32 extinguishers;
    u32 modules[GARAGE_MODULE_COUNT];
    u32 collisions;      // колонны + машины + упоры/барьеры в Track.obs
    f32 floor_ref;       // пол hall (0 вне гаража)
    f32 ceiling_ref;     // потолок hall (0 вне гаража)
    f32 lamp_z_min;      // абсолютные z ламп/коробов
    f32 lamp_z_max;
    f32 vent_z_min;
    f32 vent_z_max;
    u32 hash;
};
const GarageKitStats& garage_kit_stats();

// Диагностика последнего размещения: сколько объектов дал каждый якорь/
// уровень и сколько кандидатов отсеяно какой маской.
struct PlacementStats {
    u32 placed_tier[PROP_TIER_COUNT];
    u32 placed_anchor[PROP_ANCHOR_COUNT];
    u32 gate_classes[GATE_CLASS_COUNT];   // сколько ворот каждого класса
    u32 rejected_corridor;   // коридор трассы
    u32 rejected_gate;       // проём/подход ворот
    u32 rejected_slope;      // склон/посадка
    u32 rejected_poisson;    // минимальная дистанция / пересечение OBB
    u32 rejected_arena;      // за ареной или в стартовой зоне
    u32 rejected_mask;       // точка вне маски/границ анкера
    u32 rejected_budget;    // вершины/лимит Track
    u32 rejected_density;    // A3-39: маска плотности (шум у трассы)
    u32 anchors;             // всего якорных слотов
    u32 clusters;            // композиций hero/supporting/filler
    // A3-39: квоты 1-3-9 по секторам (композиции, а не отдельные объекты).
    u32 comp_placed[SECTOR_COUNT][PROP_TIER_COUNT];
    u32 placed_sector[SECTOR_COUNT];
    u32 variants[OBSTACLE_ARCHETYPES][PROP_MAX_VARIANTS];
    // A3-39/A3-41: покрытие и негативное пространство.
    u32 structure_verts;     // вершин эмитировано слоем [3]
    u32 decor_verts;         // вершин эмитировано слоем [4]
    // A3-41: покрытие кита open_rocks_v1 и декораций.
    u32 kit_modules[KIT_MODULE_COUNT];
    u32 decor_items;         // декораций размещено
    u32 decor_sector[SECTOR_COUNT];
    u32 decor_rule[16];      // по DecorRule слоя [4] (см. structures.cpp)
    f32 negative_space;      // доля площади арены без объектов (0..1)
    f32 quiet_near_track;    // доля 20-м полосы вдоль трассы без объектов
    u32 hash;                // FNV-1a по (rule, anchor, tier, type)
};
const PlacementStats& structures_placement_stats();

// Журнал размещения [3]: на каждый Obstacle.id записаны правило, якорь,
// уровень иерархии и вариант модуля. count = число размещённых препятствий
// в последнем мире.
struct PropPlacement {
    u8 rule;    // PropTier + 1 (0 = слот не размещён)
    u8 anchor;  // PropAnchor
    u8 tier;    // PropTier
    u8 variant; // A3-39: вариант модуля (0..PROP_MAX_VARIANTS-1)
    u8 sector;  // A3-39: сектор палитры (для отчёта и группировки эмиссии)
};
const PropPlacement* structures_placement_log(u32& count);

// ── Детерминизм ──────────────────────────────────────────────────────
// FNV-1a по битам полей: используется отчётом и будущими тестами
// (A6-15) для сравнения двух вызовов world_generate(seed).
u32 structures_hash_obs(const Track& track);
u32 structures_hash_verts(const WorldBuilder& builder);

} // namespace fs
