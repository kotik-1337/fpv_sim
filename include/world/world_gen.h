#pragma once
#include "core/types.h"
#include "core/rng.h"
#include "core/constants.h"
#include "world/track.h"

namespace fs {

// Описание локации из DSL `.loc` (world/loc_dsl.h): только объявление,
// чтобы контракт мира не тянул парсер в каждый включающий файл.
struct LocationDesc;

// ── Общий builder-контракт мира (§6.7) ────────────────────────────────
// Слои [1]..[6] пишут сюда геометрию и читают/дополняют Track.
// Всё POD, без heap: буфер вершин предоставляет вызывающий (static или Arena §4.4).

// Вершина статического мира: ровно формат gfx (§5.10, GFX_STRIDE = 44 байта).
struct WorldVertex {
    Vec3 pos;
    Vec3 normal;
    f32 u, v;      // UV в метрах мировых осей; перевод в тайл атласа делает 3e
    Vec3 color;    // тинт материала/палитры сектора (3b)
};
constexpr u32 WORLD_VERTEX_FLOATS = 11;
static_assert(sizeof(WorldVertex) == WORLD_VERTEX_FLOATS * sizeof(f32),
              "WorldVertex должен совпадать с GFX_STRIDE");

// ID материала = индекс тайла атласа 4×4. Конкретные значения задаёт 3e
// (include/world/texture_gen.h); здесь фиксируется только мощность набора.
using MaterialId = u16;
constexpr u32 WORLD_MATERIAL_COUNT = 16;   // TEX_TILE_COUNT (§2.6)

// ID слоёв пайплайна: используются как domain для substream RNG (§6.7.1).
enum WorldLayerId : u32 {
    WORLD_LAYER_LAYOUT      = 1,   // [1] макро-грамматика трассы (3a)
    WORLD_LAYER_TERRAIN     = 2,   // [2] heightfield (3d)
    WORLD_LAYER_STRUCTURES  = 3,   // [3] ворота/препятствия (3b)
    WORLD_LAYER_DECORATIONS = 4,   // [4] декорации (3b)
    WORLD_LAYER_TEXTURES    = 5,   // [5] texture atlas (3e)
    WORLD_LAYER_BAKE        = 6,   // [6] merged VBO + collision bake (3f)
    WORLD_LAYER_COUNT       = 6
};

// Целочисленный микс без платформенных зависимостей (финализатор splitmix32).
inline u32 world_mix_u32(u32 x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Seed substream'а слоя: hash(seed, layer_id) (§6.7.1).
inline u32 world_layer_seed(u32 seed, u32 layer_id) {
    return world_mix_u32(seed ^ world_mix_u32(layer_id + 0x9E3779B9U));
}

// Отдельный PRNG на слой: добавление слоя не меняет результаты предыдущих.
inline Rng32 world_layer_rng(u32 seed, u32 layer_id) {
    return Rng32(world_layer_seed(seed, layer_id));
}

// ── Секции: непрерывные диапазоны вершин одного (слой, материал) ───────
// Единица батчинга для [6]: материал-батчи и merged VBO.
constexpr u32 WORLD_MAX_SECTIONS = 128;

struct WorldSection {
    u16 layer;
    u16 material;
    u32 first;   // индекс первой вершины в буфере builder'а
    u32 count;   // число вершин
};

// ── Builder ───────────────────────────────────────────────────────────
struct WorldBuilder {
    WorldVertex* verts;   // внешний буфер (владелец — вызывающий)
    u32 capacity;         // лимит вершин, ≤ MAX_VERTS
    u32 count;            // записано вершин
    u32 overflow;         // отвергнуто вершин из-за лимита (диагностика)
    u32 tri_count;
    u32 quad_count;
    u16 layer;            // текущий слой
    u16 material;         // текущий материал
    Vec3 color;           // текущий тинт
    f32 uv_scale;         // масштаб UV (метры → uv)
    WorldSection sections[WORLD_MAX_SECTIONS];
    u32 section_count;
    u32 section_overflow; // вершины, не попавшие в секции (переполнение реестра)

    // Сброс счётчиков; буфер и capacity сохраняются.
    void reset();
    void begin_layer(u32 layer_id);
    void set_material(MaterialId material_id);
    void set_color(Vec3 tint);
    bool full() const { return count >= capacity; }
    bool healthy() const { return overflow == 0 && section_overflow == 0; }

    bool push_vertex(const WorldVertex& v);
    // Материал применяется к примитиву; нормаль и UV считаются здесь.
    bool push_tri(Vec3 a, Vec3 b, Vec3 c, MaterialId material_id);
    bool push_quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, MaterialId material_id);
};

// Привязка builder'а к буферу (POD без конструкторов).
void world_builder_init(WorldBuilder& b, WorldVertex* buffer, u32 capacity);

// ── Слои пайплайна [1]..[6] ────────────────────────────────────────────
// Владельцы: [1] 3a · [2] 3d · [3] 3b · [4] 3b · [5] 3e · [6] 3f.
// До интеграции слоёв объявлены заглушки в src/world/world_gen_stubs.cpp.

// [1] Макро-грамматика: сплайн, секторы, ворота; заполняет Track.
void world_gen_layout(WorldBuilder& b, Rng32& rng, Track& track);
// [2] Heightfield-террейн: сетка высот и геометрия; Track только читает.
void world_gen_terrain(WorldBuilder& b, Rng32& rng, const Track& track);
// [3] Структуры: архетипы ворот/препятствий; дополняет Track и эмитит меши.
void world_gen_structures(WorldBuilder& b, Rng32& rng, Track& track);
// [4] Декорации по секторам и палитре, без коллизий.
void world_gen_decorations(WorldBuilder& b, Rng32& rng, const Track& track);
// [5] Процедурный атлас. Отдельный тип атласа в контракт не вводится:
// владелец буфера RGBA TEX_ATLAS_SIZE², мипмапов и ID материалов — 3e
// (include/world/texture_gen.h); слой лишь заполняет их по rng.
void world_gen_textures(Rng32& rng);
// [6] Запекание: merged static VBO + collision triangle soup (3f).
void world_gen_bake(const WorldBuilder& b, const Track& track);

// ── Оркестратор ───────────────────────────────────────────────────────
// Фиксированный порядок [1]→[6], один seed, substream на слой.
// Builder сбрасывается сам; буфер и capacity должны быть заданы заранее.
bool world_generate(u32 seed, Track& out, WorldBuilder& builder);
// §5.9-совместимый вариант: внутренний static builder на MAX_VERTS.
bool world_generate(u32 seed, Track& out);

// A3-30/A3-52: генерация по описанию локации (.loc DSL, world/loc_dsl.h).
// Старая перегрузка выше = дефолтная open-локация из seed и не меняет
// поведение: world_generate(seed) == world_generate(loc_defaults(open, seed)).
// Невалидное описание возвращает false (причина печатается в stderr).
bool world_generate(const LocationDesc& loc, Track& out, WorldBuilder& builder);
bool world_generate(const LocationDesc& loc, Track& out);

// Диагностика последнего вызова (A3-19f): время по слоям и счётчики.
struct WorldGenStats {
    u64 layer_us[WORLD_LAYER_COUNT + 1];   // [0] всего, [1..6] по слоям
    u32 verts, tris, quads, sections;
    u32 overflow, section_overflow;
    bool ok;
    // A3-30: локация последнего вызова (0 для пустого описания).
    u64 location_hash;
    u32 location_archetype;
};
const WorldGenStats& world_gen_last_stats();

} // namespace fs
