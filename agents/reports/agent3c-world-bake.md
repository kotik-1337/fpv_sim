# Agent 3c — World Assembly & Builder Contract (A3-19)

Ветка: `agent/agent3c-world-bake/A3-19-builder-contract` · База: `origin/main` (8804d8e, включает PR #14/A8-13)

## [PLAN]

1. Зафиксировать общий POD-контракт мира в `include/world/world_gen.h`:
   `WorldVertex` (= `GFX_STRIDE` 44 байта), `MaterialId`, ID слоёв, substream RNG,
   секции `(слой, материал)`, `WorldBuilder` с `push_tri/push_quad/push_vertex`.
2. Объявить функции слоёв [1]..[6] с владельцами 3a/3d/3b/3b/3e/3f.
3. Написать оркестратор `src/world/world_gen.cpp`: фиксированный порядок слоёв,
   `Rng32(hash(seed, layer_id))` на слой, замер времени (stderr), счётчики, ошибки контракта.
4. Временные заглушки слоёв (`src/world/world_gen_stubs.cpp`) до интеграции.
5. `.\scripts\build_native.ps1` → exit 0, ctest зелёный; отчёт, коммит, push, PR.

## [PROGRESS]

- `include/world/world_gen.h` — контракт:
  - `WorldVertex { Vec3 pos; Vec3 normal; f32 u,v; Vec3 color; }` — ровно 11 float
    (`static_assert == 44` = `GFX_STRIDE` §5.10).
  - `MaterialId = u16`, `WORLD_MATERIAL_COUNT = 16` (значения тайлов и палитру задаёт 3e).
  - `WorldLayerId { LAYOUT=1 .. BAKE=6 }` — domain substream'ов.
  - `world_layer_seed(seed, layer)` / `world_layer_rng(seed, layer)` = `Rng32(hash(seed, layer))`
    (splitmix32-микс, без платформенных зависимостей).
  - `WorldSection { u16 layer, material; u32 first, count; }`, `WORLD_MAX_SECTIONS = 128` —
    единица материал-батчинга для [6].
  - `WorldBuilder` — POD без heap: внешний буфер, `capacity ≤ MAX_VERTS`, счётчики
    `count/tri_count/quad_count/overflow/section_overflow`, лимит и текущие
    `layer/material/color/uv_scale`. `push_quad` даёт 6 вершин (2 tri, одна нормаль),
    UV — планарные в метрах по доминирующей оси нормали.
  - `world_builder_init(b, buffer, capacity)`; буфер предоставляет вызывающий (static/Arena §4.4).
- `src/world/world_gen.cpp`:
  - порядок строго [1] layout → [2] terrain → [3] structures → [4] decorations →
    [5] textures → [6] bake; `out = Track{}`, `out.seed = seed`, `builder.reset()` до старта;
  - каждый слой: свой `world_layer_rng(seed, layer_id)`, замер `timer_now_us()`,
    печать `[world] <layer> <ms>` в stderr и итоговой строки со счётчиками;
  - `WorldGenStats` + `world_gen_last_stats()` для A3-19f и тестов (время по слоям,
    verts/tris/quads/sections/overflow, `ok`);
  - `bool world_generate(u32 seed, Track& out, WorldBuilder&)` — основная форма;
    `bool world_generate(u32 seed, Track& out)` — §5.9-совместимая обёртка со static builder
    на `MAX_VERTS` (временный двойник буфера scene.cpp; исчезнет при интеграции).
- `src/world/world_gen_stubs.cpp` — ВРЕМЕННЫЕ заглушки [1]..[6]; [1] пока вызывает
  `track_generate(track.seed, track)`, остальные no-op. Удаляются при интеграции слоёв.

### Контракт функций и владельцев

| Символ | Файл реализации (владелец) | Слой |
|---|---|---|
| `world_builder_init`, `WorldBuilder::*`, `world_layer_*` | `src/world/world_gen.cpp` (3c) | контракт |
| `world_gen_layout(WorldBuilder&, Rng32&, Track&)` | 3a (`track_layout.cpp`) | [1] макро-грамматика |
| `world_gen_terrain(WorldBuilder&, Rng32&, const Track&)` | 3d (`terrain_gen.cpp`) | [2] heightfield |
| `world_gen_structures(WorldBuilder&, Rng32&, Track&)` | 3b (`structures.cpp`) | [3] структуры |
| `world_gen_decorations(WorldBuilder&, Rng32&, const Track&)` | 3b (`structures.cpp`) | [4] декорации |
| `world_gen_textures(Rng32&)` | 3e (`texture_gen.cpp`) | [5] atlas |
| `world_gen_bake(const WorldBuilder&, const Track&)` | 3f (`world_bake.cpp`) | [6] bake |
| `world_generate`, `world_gen_last_stats` | `src/world/world_gen.cpp` (3c) | оркестратор |

Примечания для параллельной работы:
- Атлас не вводится отдельным типом в контракте: буфер RGBA `TEX_ATLAS_SIZE²`,
  мипмапы и ID материалов принадлежат 3e (`include/world/texture_gen.h`).
- `Track` остаётся как есть; поля §5.9 (`sector[]`, `spawn`, `terrain_origin`) добавляет 3a.
- Временные заглушки удаляются по мере интеграции; одноимённый символ из заглушек
  конфликтует при линковке намеренно.

## [PROGRESS] Проверки

- Временный тест контракта (builder-лимиты/секции, детерминизм `world_generate`
  по `memcmp(Track)`, различие seed/substream'ов) прошёл; файл удалён перед коммитом.
- `.\scripts\build_native.ps1` → exit 0, **ctest 21/21 passed**.

## [DONE]

- Контракт builder'а и оркестратор слоёв готовы к параллельному запуску 3a/3b/3d/3e/3f.
- Блокеров нет. `world_gen_bake`/атлас/террейн пока заглушки — до PR владельцев.
