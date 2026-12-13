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
