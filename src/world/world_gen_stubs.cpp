// ВРЕМЕННО (A3-19): no-op заглушки слоёв [1]..[6], чтобы контракт
// include/world/world_gen.h собирался до интеграции 3a/3b/3d/3e/3f.
//
// УДАЛИТЬ ЦЕЛИКОМ при интеграции слоёв: каждый слой реализует его владелец
// (см. таблицу в agents/reports/agent3c-world-bake.md), и дубликат символа
// отсюда должен исчезнуть.
#include "world/world_gen.h"

namespace fs {

// [1] Временно: текущая генерация трассы; 3a заменит её грамматикой секторов.
void world_gen_layout(WorldBuilder& b, Rng32& rng, Track& track) {
    (void)b;
    (void)rng;
    track_generate(track.seed, track);
}

// [2] Heightfield-террейн (3d).
void world_gen_terrain(WorldBuilder& b, Rng32& rng, const Track& track) {
    (void)b; (void)rng; (void)track;
}

// [3] Структуры: ворота/препятствия (3b).
void world_gen_structures(WorldBuilder& b, Rng32& rng, Track& track) {
    (void)b; (void)rng; (void)track;
}

// [4] Декорации (3b).
void world_gen_decorations(WorldBuilder& b, Rng32& rng, const Track& track) {
    (void)b; (void)rng; (void)track;
}

// [5] Texture atlas (3e).
void world_gen_textures(Rng32& rng) {
    (void)rng;
}

// [6] Запекание VBO и коллизий (3f).
void world_gen_bake(const WorldBuilder& b, const Track& track) {
    (void)b; (void)track;
}

} // namespace fs
