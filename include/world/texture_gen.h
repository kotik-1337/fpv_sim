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

// ── A3-53: реестр смыслов тайлов ──────────────────────────────────────
// Роль фиксирует, что именно изображает тайл. Отображение «роль → тайл»
// обязано быть биекцией 16↔16 (проверяет texture_validate): два разных
// смысла не могут незаметно слиться в одном тайле, а каждый тайл имеет
// ровно один смысл. Роли внутри одного семейства (скала/меза/обрыв)
// намеренно делят тайл камня, но разные семейства (камень ≠ дерево)
// не пересекаются.
enum WorldMaterialRole : u16 {
    WORLD_ROLE_GROUND = 0,   // трава/песок/грунт
    WORLD_ROLE_GROUND_ROCK,  // каменистый грунт, осыпь, галечник
    WORLD_ROLE_TRACK,        // утоптанная трасса, асфальт разметки
    WORLD_ROLE_CONCRETE,     // бетон: плиты, опоры, порталы
    WORLD_ROLE_BRICK,        // кирпичная кладка
    WORLD_ROLE_METAL,        // металл: рамы, фермы, мачты
    WORLD_ROLE_GATE_FRAME,   // акцентная рама ворот/стартовая арка
    WORLD_ROLE_FLAG,         // ткань: флаги, баннеры, панели
    WORLD_ROLE_TUNNEL,       // тоннель: тёмная арка с разметкой
    WORLD_ROLE_OBSTACLE,     // ржавое препятствие (общий)
    WORLD_ROLE_ROCK,         // скала/меза/обрыв: слоистый камень
    WORLD_ROLE_WOOD,         // дерево: доски, столбы, древки
    WORLD_ROLE_FOLIAGE,      // листва/кустарник
    WORLD_ROLE_DRONE,        // корпус дрона (карбон)
    WORLD_ROLE_EMISSIVE,     // LED/эмиссия: ворота, старт, маркеры
    WORLD_ROLE_HAZARD,       // hazard-полосы
    WORLD_ROLE_COUNT
};

// nullptr вне 0..WORLD_MAT_TILE_COUNT-1; имена машинные ("rock", …).
const char* world_material_name(MaterialId id);
// WORLD_ROLE_COUNT для невалидного ID.
u32 world_material_role(MaterialId id);
// WORLD_MAT_NONE для невалидной роли.
MaterialId world_material_for_role(u32 role);

// Устаревший алиас одиночного тайла (используется scene.cpp до интеграции).
constexpr u32 TEX_SIZE = TEX_TILE_SIZE;

// Число уровней мипмапов: 1024 → 512 → … → 1.
constexpr u32 TEX_MIP_LEVELS = 11;

// ── A3-34: эмиссия/LED ворот и цвета состояний ────────────────────────
//
// LED-полоса ворот рисуется НЕПРОЗРАЧНО (без blend): эмиссивный тайл
// атласа + вершинный цвет состояния. Эмиссивная составляющая задаётся в
// полную яркость: цвет не берётся из палитры сектора, а вершинный цвет
// предкомпенсирован ambient-полом шейдера, поэтому эмиссия не гаснет при
// любом направлении света (см. gate_state_vertex_color).
//
// Состояние ворот ведёт FSM A3-37 (Agent 3): слой [3] (3b) помечает
// LED-элементы материалом gate_state_material(), FSM/HUD переключают цвет
// по таблице gate_state_color().
//
//   состояние  номинал (r, g, b)      смысл
//   LOCKED     0.45, 0.38, 0.10       тусклый жёлтый: ещё не открыты
//   NEXT       0.10, 0.75, 0.18       яркий зелёный: следующие ворота
//   PASSED     0.12, 0.32, 0.14       приглушённый зелёный: пройдены
//   WRONG      0.85, 0.08, 0.05       красный: обратный пролёт/ошибка
//   FINISH     0.90, 0.70, 0.12       золотой: финиш (шахматная перекладина)
enum GateState : u8 {
    GATE_STATE_LOCKED = 0,
    GATE_STATE_NEXT,
    GATE_STATE_PASSED,
    GATE_STATE_WRONG,
    GATE_STATE_FINISH,
    GATE_STATE_COUNT
};

// Ambient-пол шейдера мира (src/render/gfx_gl.cpp):
//   v_col = a_color * (0.35 + 0.65·max(dot(n, u_light), 0))
// Вершинный цвет LED предкомпенсирован делением на пол, поэтому при любом
// направлении света видимая яркость не меньше номинала: эмиссия «не
// гаснет» в тени. Значение дублирует константу шейдера; менять только
// вместе с ней (test_world проверяет гарантию «≥ номинала» для d ∈ [0,1]).
constexpr f32 GATE_EMISSIVE_LIGHT_FLOOR = 0.35f;

// Номинальный цвет состояния (таблица выше, значения в [0,1]).
Vec3 gate_state_color(GateState s);
// Общая эмиссия (A3-43): номинал → вершинный цвет и цвет при косинусе
// освещения light_dot. Используется LED ворот, огнями стартовой арки и
// эмиссивными маркерами: формула одна, меняются только номиналы.
Vec3 emissive_vertex_color(Vec3 nominal);
Vec3 emissive_shade(Vec3 nominal, f32 light_dot);
// Вершинный цвет LED = номинал / GATE_EMISSIVE_LIGHT_FLOOR. Может быть > 1
// (как glow lite-ворот): LDR-выход насыщается, но hue сохраняется, пока
// старший канал не упрётся в 1.
Vec3 gate_state_vertex_color(GateState s);
// Видимый цвет LED при косинусе освещения light_dot (та же формула, что в
// шейдере). Для любого light_dot ∈ [0,1] покомпонентно ≥ gate_state_color.
Vec3 gate_emissive_shade(GateState s, f32 light_dot);
// Эмиссивный тайл состояния. ABI атласа зафиксирован (16 материалов),
// поэтому все состояния используют один LED-тайл, а различаются цветом
// вершины; функция — авторитетная точка отображения для [3]/HUD.
MaterialId gate_state_material(GateState s);
// true = тайл светится: непрозрачная полная яркость, затенение не применять.
bool material_is_emissive(MaterialId id);

// ── Палитра секторов (A3-18b · A3-43) ────────────────────────────────
// 4 темы секторов трассы (3a) для согласования цветов материалов,
// структур и декораций (3b). Цвета абсолютные; tint — множитель ≈1
// для вершинного тинта WorldVertex.color.
//
// A3-43: для Open Space темы задают единый цветовой сценарий:
//   0 sandstone_day  тёплый песчаник, день (старт, бассейн)
//   1 golden_ridge   золотой хребет, высокое солнце
//   2 shadow_canyon  холодный каньон в тени
//   3 sunset_finish  закат, старт/финиш
// Value-контраст: обрыв темнее мезы, меза темнее скалы, акцент/glow —
// самые яркие (проверяется world_sector_palette_contrast_ok).
struct SectorPalette {
    Vec3 ground;    // основной грунт сектора
    Vec3 rock;      // скалы/камень
    Vec3 track;     // утоптанная трасса
    Vec3 accent;    // ворота, маркеры
    Vec3 foliage;   // листва
    Vec3 wood;      // дерево/мачты
    Vec3 tint;      // множитель для вершинного тинта (≈1)
    f32 brightness; // общая яркость сектора
    // A3-43: окружение Open Space. Поля в конце структуры: агрегатные
    // инициализаторы и читатели прежних полей (3b) не меняются.
    Vec3 sky;       // небо у горизонта
    Vec3 fog;       // туман по дистанции
    Vec3 glow;      // эмиссивные акценты (огни старта, LED)
    Vec3 mesa;      // меза/плато
    Vec3 cliff;     // обрыв/теневая круча
};

constexpr u32 SECTOR_THEME_COUNT = 4;  // == SECTOR_COUNT (§2.6)

// sector приводится по модулю SECTOR_THEME_COUNT.
const SectorPalette& world_sector_palette(u32 sector);
// tint × brightness: готовый множитель для WorldVertex.color.
Vec3 world_sector_tint(u32 sector);
// A3-43: машинное имя темы ("sandstone_day", …) для CLI/отчётов/линта.
const char* world_sector_palette_name(u32 sector);
// Перцептивная яркость Rec.709 (0..1): grayscale-проверка читаемости.
f32 world_luminance(Vec3 c);
// Цвет неба сектора на высоте up ∈ [0,1]: 0 = горизонт, 1 = зенит.
// Горизонт = sky палитры, зенит темнее и сдвинут к синему.
Vec3 world_sector_sky(u32 sector, f32 up);
// Инварианты value-контраста палитры (акцент ярче грунта и всех
// поверхностей, glow не тусклее акцента, обрыв < меза < скала, трасса
// отличима от грунта). true = палитра читается в grayscale.
bool world_sector_palette_contrast_ok(u32 sector);

// ── A3-53: палитры трёх архетипов мира ────────────────────────────────
// Порядок архетипов = LocArchetype (.loc DSL, loc_dsl.h): open, garage,
// stadium. world_sector_palette(s) остаётся open-палитрой (совместимость
// с 3b); когда архетип текущей локации известен, 3b/3c читают
// world_archetype_palette(archetype, sector). Все 3×4 палитры проходят
// value-контраст (world_archetype_palette_contrast_ok).
enum WorldPaletteArchetype : u32 {
    WORLD_PAL_OPEN = 0,     // открытое пространство
    WORLD_PAL_GARAGE,       // подземная парковка: бетон, неон, hazard
    WORLD_PAL_STADIUM,      // стадион: газон, трибуны, прожекторы
    WORLD_PAL_COUNT
};

// sector приводится по модулю SECTOR_THEME_COUNT; archetype вне
// [0, WORLD_PAL_COUNT) трактуется как open (безопасный дефолт).
const SectorPalette& world_archetype_palette(u32 archetype, u32 sector);
// Машинное имя темы ("sandstone_day", "neon_bay", "field_night", …).
const char* world_archetype_palette_name(u32 archetype, u32 sector);
bool world_archetype_palette_contrast_ok(u32 archetype, u32 sector);

// ── A3-43: материалы контента Open Space ──────────────────────────────
// Архетипы кита open_rocks_v1. Соглашение с 3b (structures.cpp):
// primary идёт в WorldBuilder::push_quad, secondary (если не NONE) —
// панель/баннер/листва поверх; эмиссивная часть (огни старта, LED)
// рисуется материалом start_light_material()/gate_state_material().
enum OpenPropKind : u16 {
    OPEN_PROP_GROUND = 0,   // земля: трава/песок
    OPEN_PROP_GROUND_ROCK,  // каменистый грунт/осыпь
    OPEN_PROP_ROCK,         // скала
    OPEN_PROP_MESA,         // меза/плато
    OPEN_PROP_CLIFF,        // обрыв
    OPEN_PROP_BOULDER,      // камень-валун
    OPEN_PROP_SHRUB,        // куст
    OPEN_PROP_TREE,         // дерево-гигант
    OPEN_PROP_MARKER,       // столбик-маркер
    OPEN_PROP_START_ARCH,   // стартовая арка
    OPEN_PROP_FLAG,         // флаг
    OPEN_PROP_COUNT
};

// Сентинел «вторичного материала нет» (не пересекается с тайлами 0..15).
constexpr MaterialId WORLD_MAT_NONE = 0xFFFFu;

MaterialId world_open_prop_material(u32 kind);   // основной тайл
MaterialId world_open_prop_secondary(u32 kind);  // доп. тайл или WORLD_MAT_NONE

// ── A3-43: огни стартовой арки ────────────────────────────────────────
// Светофор старта: красный → жёлтый → зелёный; белый — подсветка арки.
// Цвета эмиссивные: вершинный цвет предкомпенсирован ambient-полом
// шейдера, как у LED ворот (gate_state_vertex_color).
enum StartLight : u8 {
    START_LIGHT_RED = 0,
    START_LIGHT_AMBER,
    START_LIGHT_GREEN,
    START_LIGHT_WHITE,
    START_LIGHT_COUNT
};
Vec3 start_light_color(StartLight s);
Vec3 start_light_vertex_color(StartLight s);
Vec3 start_light_shade(StartLight s, f32 light_dot);
MaterialId start_light_material(StartLight s);   // эмиссивный LED-тайл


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

// ── A3-53: валидатор атласа ───────────────────────────────────────────
// Проверяет текущий сгенерированный атлас (если он ещё не готов, вызывает
// ленивую генерацию дефолтным seed'ом, как texture_ground):
//   LAYOUT   POT-размеры, padding ≥ 2, ATLAS = TILE·4, цепочка до 1×1;
//   BORDER   каждый пиксель рамки padding = продолжению периода контента;
//   MIPS     ручная цепочка box 2×2 совпадает с пересчётом из уровня 0
//            (уровни с тайлом ≥ 1 px строго по тайлам, без bleeding);
//   ALPHA    все тексели непрозрачны (атлас рисуется без blend);
//   EMPTY    каждый тайл не пуст (есть разброс яркости);
//   ROLES    «роль ↔ тайл» — биекция 16↔16;
//   EMITTERS функции-эмиттеры материалов возвращают тайл своей роли;
//   PALETTE  value-контраст всех 3×4 палитр;
//   TIME     время генерации < 100 мс (бюджет §6.7.6).
// errors = 0 означает, что атлас корректен. atlas_hash (FNV-1a по всем
// уровням) позволяет проверять детерминизм между прогонами.
enum TextureCheck : u32 {
    TEX_CHECK_OK = 0,
    TEX_CHECK_LAYOUT   = 1u << 0,
    TEX_CHECK_BORDER   = 1u << 1,
    TEX_CHECK_MIPS     = 1u << 2,
    TEX_CHECK_ALPHA    = 1u << 3,
    TEX_CHECK_EMPTY    = 1u << 4,
    TEX_CHECK_ROLES    = 1u << 5,
    TEX_CHECK_EMITTERS = 1u << 6,
    TEX_CHECK_PALETTE  = 1u << 7,
    TEX_CHECK_TIME     = 1u << 8
};

// Бюджет генерации атласа, мкс (§6.7.6: < 100 мс).
constexpr u64 TEX_GEN_BUDGET_US = 100000;

struct TextureValidation {
    u32 errors;            // маска TextureCheck; 0 = атлас корректен
    u32 atlas_hash;        // FNV-1a по уровням 0..TEX_MIP_LEVELS-1
    u64 gen_us;            // world_atlas_last_gen_us()
    u32 tiles_checked;     // проверено тайлов (16)
    u32 border_texels;     // проверено текселей рамки
    u32 border_failures;
    u32 mip_texels;        // проверено текселей мипмапов
    u32 mip_failures;
    u32 alpha_failures;
    u32 empty_tiles;
    u32 role_failures;     // нарушения биекции «роль ↔ тайл»
    u32 emitter_failures;  // эмиттер вернул не тот тайл/невалидный ID
    u32 palette_failures;  // (архетип, сектор) с невалидным контрастом
};

TextureValidation texture_validate();

// ── Совместимость с текущим рендером ──────────────────────────────────
// Одиночный тайл земли 256² до интеграции атласа в scene.cpp.
const u8* texture_ground();

// Время последней генерации атласа, мкс (для лога/отчёта).
u64 world_atlas_last_gen_us();

} // namespace fs
