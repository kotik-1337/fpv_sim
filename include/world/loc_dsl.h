#pragma once
#include "core/types.h"

namespace fs {

// ── DSL локаций `.loc` (A3-30 парсер, A3-31 валидатор/lint) ────────────
// Владелец: Agent 3c. Спека: docs/features/world-locations.md §1,
// ресерч audit/2026-12-13_19-16-46/track-design-research.md §8.
//
// Формат: UTF-8 текст, комментарии '#', блочный синтаксис
//   location "Имя" { schema 1  terrain { mode heightfield }  ... }
// Значения: числа, hex (0xC0FFEE), цвета #RRGGBB, строки "…",
// идентификаторы и векторы из 1..3 чисел подряд.
//
// Лексические правила: '#' открывает комментарий до конца строки, кроме
// случая '#RRGGBB' (ровно 6 hex-цифр и разделитель после них) — это цвет.
//
// Всё POD без heap: статические массивы фиксированных размеров, строки —
// массивы char с NUL. Разбор один раз на старте (в dev — hot reload).
// Ошибки несут файл:строку и причину (LocError).
//
// Детерминизм: loc_hash() хэширует поля побитно (FNV-1a64), без padding
// структур. Порядок объявления не влияет для именованных множеств
// (zone/anchor/pin: хэшируются в каноническом порядке по имени) и влияет
// для последовательностей (rule/gate/sector: порядок применения и маршрута).

constexpr u32 LOC_SCHEMA_VERSION = 1;

// ── Лимиты статических буферов ─────────────────────────────────────────
constexpr u32 LOC_NAME_MAX   = 48;    // имя локации
constexpr u32 LOC_KIT_MAX    = 32;    // имя кита
constexpr u32 LOC_IDENT_MAX  = 24;    // имена зон/правил/якорей/типов
constexpr u32 LOC_TAG_MAX    = 32;    // theme/tag зоны
constexpr u32 LOC_PATH_MAX   = 160;   // путь в ошибке
constexpr u32 LOC_MSG_MAX    = 160;   // текст ошибки/предупреждения
constexpr u32 LOC_FILE_MAX_BYTES = 64 * 1024;  // буфер loc_parse_file

constexpr u32 LOC_MAX_ZONES   = 16;
constexpr u32 LOC_MAX_RULES   = 24;
constexpr u32 LOC_MAX_ANCHORS = 16;
constexpr u32 LOC_MAX_SECTORS = 8;
constexpr u32 LOC_MAX_GATES   = 100;   // == лимит Gate в Track (§5.9)
constexpr u32 LOC_MAX_PINS    = 16;
constexpr u32 LOC_MAX_LINT    = 32;

constexpr u32 LOC_RULE_COUNT_MAX   = 400;  // бюджет пропсов на локацию
constexpr u32 LOC_SECTOR_THEME_MAX = 4;    // число палитр секторов (3e)
constexpr u32 LOC_MATERIAL_NAME_COUNT = 16;  // == WORLD_MAT_TILE_COUNT (3e)
constexpr u32 LOC_KIT_NAME_COUNT = 3;        // зарегистрированные модульные киты

// Предел «разумного» числа в свободных координатах (м/град): защита от inf.
constexpr f32 LOC_NUM_MAX = 1.0e6f;

// ── Архетипы локаций ──────────────────────────────────────────────────
enum LocArchetype : u32 {
    LOC_ARCH_OPEN = 0,   // открытое пространство
    LOC_ARCH_GARAGE,     // подземная парковка
    LOC_ARCH_STADIUM,    // стадион
    LOC_ARCH_COUNT
};

enum LocTerrainMode : u32 {
    LOC_TERRAIN_FLAT = 0,
    LOC_TERRAIN_HEIGHTFIELD,
    LOC_TERRAIN_BOWL,
    LOC_TERRAIN_LEVELS,
    LOC_TERRAIN_MODE_COUNT
};

enum LocLightingMode : u32 {
    LOC_LIGHT_OUTDOOR_DAY = 0,
    LOC_LIGHT_OUTDOOR_DUSK,
    LOC_LIGHT_INTERIOR,
    LOC_LIGHT_NIGHT_STADIUM,
    LOC_LIGHT_MODE_COUNT
};

enum LocZoneShape : u32 {
    LOC_ZONE_RECT = 0,
    LOC_ZONE_CIRCLE,
    LOC_ZONE_RING
};

// Анкер размещения пропсов (A3-38).
enum LocPlace : u32 {
    LOC_PLACE_FLOOR = 0,
    LOC_PLACE_CEILING,
    LOC_PLACE_WALL,
    LOC_PLACE_GRID,
    LOC_PLACE_BAY,
    LOC_PLACE_STAND,
    LOC_PLACE_RIDGE,
    LOC_PLACE_CORNER,
    LOC_PLACE_TRACK,
    LOC_PLACE_PLATFORM,
    LOC_PLACE_COUNT
};

// ── Элементы описания (все POD) ───────────────────────────────────────

// Именованный объём; поля p трактуются по shape:
//   rect: x0 y0 x1 y1 · circle: x y r · ring: r0 r1
struct LocZone {
    char name[LOC_IDENT_MAX];
    u32 shape;            // LocZoneShape
    f32 p[4];
    f32 floor;
    f32 ceiling;
    u32 overlap;          // 1 = пересечение с другими зонами разрешено
    char theme[LOC_TAG_MAX];   // свободная метка стиля (пользовательский тег)
    char tag[LOC_TAG_MAX];     // роль зоны (spawn/ramp/…): свободная метка
    u32 line;
};

// Правило размещения пропсов (исполняет 3b / A3-38).
struct LocRule {
    char name[LOC_IDENT_MAX];
    char kit[LOC_IDENT_MAX];      // свободное имя пропс-кита (реестр A3-41/45/49)
    u32 count;
    u32 place;            // LocPlace
    char zone[LOC_IDENT_MAX];      // пусто = вся арена
    f32 grid_dx, grid_dy;
    f32 jitter;
    f32 scale_min, scale_max;
    char material[LOC_IDENT_MAX];  // пусто = материал кита
    f32 cluster;
    f32 clearance;
    u32 line;
};

// Именованная точка с нормалью для ворот/пропсов.
struct LocAnchor {
    char name[LOC_IDENT_MAX];
    Vec3 pos;
    Vec3 normal;
    u32 up;               // 1 = нормаль смотрит вверх (по умолчанию)
    u32 line;
};

struct LocSector {
    char name[LOC_IDENT_MAX];     // уникально
    f32 from, to;         // нормированная длина трассы [0,1]
    char style[LOC_IDENT_MAX];    // тип ворот или пусто (свободная метка запрещена)
    i32 palette;          // -1 = наследовать у архетипа (можно задать явно)
    u32 line;
};

struct LocGate {
    char type[LOC_IDENT_MAX];     // тип таксономии v2 (A3-32)
    f32 at;                       // позиция вдоль трассы, м (как в примере спеки)
    f32 height;                   // высота центра проёма над полом/трассой, м
    f32 size_w, size_h;           // габариты проёма, м
    f32 angle;                    // наклон, град: только dive, 20..40
    char anchor[LOC_IDENT_MAX];   // пусто = якорь не задан
    u32 line;
};

// Резерв схемы 1: точка хранится и хэшируется, но в генерации мира не
// участвует (задел под ручные исключения/редактор).
struct LocPin {
    char name[LOC_IDENT_MAX];
    Vec3 pos;
    u32 line;
};

// Полное описание локации. Заполняется loc_parse / loc_defaults.
struct LocationDesc {
    char name[LOC_NAME_MAX];
    u32 schema;
    u32 seed;
    u32 archetype;        // LocArchetype

    // terrain (читает 3d)
    u32 terrain_mode;     // LocTerrainMode
    f32 terrain_cell;
    f32 terrain_height_max;
    f32 terrain_base;
    f32 corridor_flat_in;
    f32 corridor_flat_out;
    f32 floor_z;
    f32 ceiling_z;

    // palette (читает 3e)
    Vec3 pal_ground, pal_rock, pal_track, pal_accent;
    Vec3 pal_glow, pal_sky, pal_foliage, pal_metal;
    f32 pal_fog;

    // lighting
    u32 light_mode;       // LocLightingMode
    Vec3 light_key_dir;
    f32 light_key;
    f32 light_ambient;
    f32 light_fog_density;

    char kit[LOC_KIT_MAX];

    LocZone zones[LOC_MAX_ZONES];
    u32 zone_count;
    LocRule rules[LOC_MAX_RULES];
    u32 rule_count;
    LocAnchor anchors[LOC_MAX_ANCHORS];
    u32 anchor_count;

    // route
    u32 route_has_start;
    Vec3 route_start;
    f32 route_heading;
    LocSector sectors[LOC_MAX_SECTORS];
    u32 sector_count;
    LocGate gates[LOC_MAX_GATES];
    u32 gate_count;

    LocPin pins[LOC_MAX_PINS];
    u32 pin_count;

    // constraints (бюджеты и проверяемость)
    f32 corridor_clear;
    f32 gate_clear;
    u32 max_verts;
    u32 max_gates;
    f32 min_gate_spacing;
    f32 max_turn_deg;
    f32 climb_max_deg;
    f32 track_length;     // длина трассы, м; 0 = неизвестна (gate.at не сверяется)

    u32 source_lines;     // для диагностики/лога
};
static_assert(sizeof(LocationDesc) < 32 * 1024, "LocationDesc должен оставаться компактным");
static_assert(LOC_MAX_GATES <= 100, "не больше лимита Gate в Track");

// ── Ошибки ────────────────────────────────────────────────────────────
// Код + позиция + причина. Строка/колонка 1-based; 0 = вся локация.
enum LocErrorCode : u32 {
    LOC_ERR_NONE = 0,
    LOC_ERR_IO,          // файл не открылся/не прочитался
    LOC_ERR_SYNTAX,      // недопустимый символ, строка, число
    LOC_ERR_UNEXPECTED,   // неожиданный токен («ожидалось …»)
    LOC_ERR_UNKNOWN_KEY, // неизвестный ключ/блок/значение-идентификатор
    LOC_ERR_DUPLICATE,   // дубль ключа или имени
    LOC_ERR_RANGE,       // значение вне диапазона/слишком длинное
    LOC_ERR_ENUM,        // недопустимое значение enum
    LOC_ERR_REQUIRED,    // обязательное поле не задано
    LOC_ERR_SCHEMA,      // неподдерживаемая версия схемы
    LOC_ERR_TRUNCATED,   // неожиданный конец ввода (обрезка)
    LOC_ERR_CAPACITY,    // превышен статический лимит массива
    LOC_ERR_SEMANTIC,    // from>=to, сектора не покрывают [0,1], ссылки…
    LOC_ERR_COUNT
};

struct LocError {
    LocErrorCode code;
    u32 line;
    u32 col;
    char file[LOC_PATH_MAX];
    char message[LOC_MSG_MAX];
};

// ── API ──────────────────────────────────────────────────────────────

// Дефолты архетипа: заполняет все поля, включая terrain/palette/lighting/
// kit/constraints. schema = LOC_SCHEMA_VERSION, seed = 0, имя = архетип.
void loc_defaults(LocationDesc& out, u32 archetype);

// Разбор текста: лексер → секции → семантическая валидация.
// При ошибке out может быть частично заполнен, err содержит файл:строку.
bool loc_parse(const char* text, u32 len, LocationDesc& out, LocError& err);

// Разбор файла (native: fopen; WASM: тот же код читает MEMFS-подложку).
bool loc_parse_file(const char* path, LocationDesc& out, LocError& err);

// Семантическая валидация готового описания (loc_parse вызывает сам).
bool loc_validate(const LocationDesc& desc, LocError& err);

// Детерминированный хэш описания: FNV-1a64 по битам полей (без padding).
u64 loc_hash(const LocationDesc& desc);

// "файл:строка: причина" → buf; возвращает buf.
const char* loc_error_string(const LocError& err, char* buf, u32 cap);
// Машинное имя кода ошибки: "UNKNOWN_KEY", "SCHEMA", …
const char* loc_error_code_name(LocErrorCode code);

const char* loc_archetype_name(u32 archetype);
const char* loc_terrain_mode_name(u32 mode);
const char* loc_lighting_mode_name(u32 mode);
const char* loc_place_name(u32 place);
// Реестры имён (порядок фиксирован): материал = WorldMaterial (3e), кит = kit_defaults.
const char* loc_material_name(u32 index);   // nullptr вне [0, LOC_MATERIAL_NAME_COUNT)
const char* loc_kit_name(u32 index);        // nullptr вне [0, LOC_KIT_NAME_COUNT)

// ── Lint (A3-31): стиль-предупреждения, не блокируют загрузку ─────────
enum LocLintLevel : u32 {
    LOC_LINT_INFO = 1,
    LOC_LINT_WARN = 2
};

struct LocLintItem {
    u32 level;           // LocLintLevel
    u32 line;
    char message[LOC_MSG_MAX];
};

struct LocLint {
    LocLintItem items[LOC_MAX_LINT];
    u32 count;
    u32 overflow;
};

void loc_lint(const LocationDesc& desc, LocLint& out);

} // namespace fs
