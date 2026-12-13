# Agent 3b — World Structures, Decorations & Style (A3-32, A3-33, слои [3]+[4])

Ветка: `agent/agent3b-world-content/A3-32-gate-taxonomy-v2` · База: `origin/main` (`ef0bafb`)

## [PLAN]

1. **A3-32. Таксономия ворот v2** в своём модуле (`include/world/structures.h`,
   `src/world/structures.cpp`): 13 классов из таблицы §3 спеки `world-locations.md`,
   кодирование `Gate.type = arch | (class << 4) | (variant << 8)` без изменения POD
   `Track::Gate`, параметрические эмиттеры через `WorldBuilder`, материал и признак
   эмиссии в `GateClassSpec`, обратная совместимость `type & 3` для scene/lap/world_bake.
2. **A3-33. Движок правил размещения**: якоря `zone/grid/bay/ridge/cluster`, уровни
   `hero/supporting/filler` (1/3/9 в композиции), маски (коридор, проём ворот,
   стартовая зона, арена, склон, Poisson/OBB, габарит объекта), посадка на
   `world_height_at`, негативное пространство; журнал «объект → правило → якорь».
3. Совместимость: `world_gen_structures`/`world_gen_decorations` в текущем пайплайне,
   детерминизм по seed, `test_track`/`test_world`/`test_qa_regressions` зелёные.
4. `.\scripts\build_native.ps1` → exit 0, отчёт, коммиты, push, PR.

## [PROGRESS]

### A3-32: ворот v2 (13 классов)

Кодирование без изменения `Track`:

```
Gate.type = arch | (class << 4) | (variant << 8)
arch   (2 бита)  — старый GateArchetype, читают scene.cpp / lap.cpp / world_bake.cpp
class  (4 бита)  — GateClass таксономии (0 = AUTO/легаси)
variant(8 бит)   — детали внутри класса (hash(seed, index))
```

| # | Класс | Проём (ресерч §7.1) | Маска хит-зоны | Материал рамы | Эмиссия | Геометрия |
|---|---|---|---|---|---|---|
| 1 | `square` | 1.52×1.52 м | rect | `GATE` | — | рама + раскосы, стойки от земли |
| 2 | `champ` | 2.13×1.83 м | rect | `GATE` | — | двойная рама, раскосы |
| 3 | `hex` | 2.0 м апофема | hex | `GATE` | — | 6-сегментное кольцо + 2 опоры |
| 4 | `ring` | ⌀ 2.0–2.5 м | ellipse | `GATE` | — | 10-сегментное кольцо + 2 опоры |
| 5 | `arch` | 1.07×0.6 м | rect | `GATE` | — | стойки + полуэллипс |
| 6 | `lite` | 0.48×0.48 м (19″) | rect | `MARKER` | LED | мини-рама, 4 LED-угла |
| 7 | `micro` | 1.02×1.22 м (40×48″) | rect | `GATE` | — | рама + X-раскосы |
| 8 | `dive` | как square, наклон −30° | rect | `GATE` | — | наклонная рама |
| 9 | `launch` | вход снизу, выход вверх (+60°) | rect | `METAL` | LED | наклонная рама |
| 10 | `flags` | плоскость без проёма | plane | `WOOD`+`GATE_FLAG` | — | 2 мачты + двусторонние полотнища |
| 11 | `start` | 3.0×2.4 м+ | rect | `GATE` | LED | шахматная перекладина + тайминг-огни |
| 12 | `ladder` | 3× square (multi) | multi-rect | `METAL` | — | башня с 3 проёмами |
| 13 | `check` | любые габариты | plane | `MARKER` | — | невидимый чекпоинт (без меша) |

- `GATE_FLAG_EMISSIVE = 0x2` в `Gate.flags`; `GATE_FLAG_START_FINISH = 0x1` только у ворот 0.
- `GateClassSpec { half_w, half_h, thickness, mask, base_arch, material, emissive, solid }`;
  `gate_archetype_spec(type)` для полного type возвращает размеры класса, для `type & 3`
  (world_bake/lap) — прежние легаси-размеры.
- Грамматика классов по секторам: start/sweeper/chicane/elevation → семейства
  (square/champ/micro, hex/ring/dive…), редкие слоты каталога (start, flags, ladder, check)
  детерминированы индексом и hash. В мире с seed `0xC0FFEE` присутствуют все 13 классов:
  square 23, champ 4, hex 4, ring 13, arch 8, lite 6, micro 14, dive 11, launch 6,
  flags 5, start 1, ladder 3, check 2.

### A3-33: движок правил размещения

- **Композиция** = обозримая область: 48 кластеров вокруг трассы (смещение 9–18 м от
  линии, сторона и радиус из hash seed). В каждом: 1 hero (якорь `cluster`), 3 supporting
  (якорь сектора), 3–9 filler (число пропорционально `Sector.density`).
- **Якоря:** `zone` (start plaza), `grid` (sweeper), `bay` (chicane), `ridge` (elevation),
  `cluster` (hero). Все пять присутствуют в мире.
- **Иерархия и масштаб:** hero ×1.7, supporting ×1.2, filler ×0.85; hero получает больше
  попыток и крупные архетипы (tower/arch/column), filler — block/cone/slab/barrier.
- **Маски:** коридор трассы 5.5 м (с учётом OBB-радиуса), капсула проёма ворот 6×6 м
  (+ габарит), стартовая зона 12 м, граница арены, склон архетипа, Poisson 2.5 м и
  точное SAT-пересечение OBB, бюджет вершин.
- **Посадка:** `world_height_at` → коллизионный бокс на поверхности; высокие архетипы
  (column/arch/frame/tower/barrier) отсекаются на склоне.
- **Негативное пространство:** плотность падает к трассе, props живут кластерами,
  внутренняя арена и «тихие» секторы остаются пустыми.
- **Декорации [4]** получили те же поля `rule`/`anchor` (7 правил: маркеры трассы,
  флаги ворот, шевроны поворотов, стартовая ферма, шахматная линия, кусты, стойки),
  лимиты 32/сектор и 160 всего, без коллизий.
- **Журнал и диагностика:** `structures_placement_log()` (rule/anchor/tier на каждый
  `Obstacle.id`), `structures_placement_stats()` (уровни, якоря, отсев по маскам, hash).

#### Таблица «объект → правило → якорь → маска»

| Объект | Правило | Якорь | Маска/проверка |
|---|---|---|---|
| hero tower/arch/column | hero (1) | cluster | коридор+OBB, проём ворот, склон, Poisson |
| supporting frame/arch/column/barrier | supporting (2) | zone/grid/bay/ridge/cluster | те же + масштаб ×1.2 |
| filler block/cone/slab/barrier | filler (3..9) | grid/сектор | те же + масштаб ×0.85, плотность сектора |
| grid-добор (если бюджет не полон) | filler | grid | те же, низший приоритет |
| маркер трассы | track_marker | grid | вне коридора, вне ворот, вне OBB |
| флаг ворот | gate_flag | cluster | стойка ворот, вне проёма |
| шеврон поворота | corner_chevron | zone | внешняя сторона поворота |
| стартовая ферма/линия | start_farm/start_stripe | cluster/zone | стартовая зона |
| кусты/стойки | bush_cluster/wood_post | ridge/bay | вне препятствий и ворот |

Статистика размещения (seed `0xC0FFEE`): hero 27, supporting 62, filler 311 (400);
якоря zone 17, grid 283, bay 16, ridge 20, cluster 64; отсев: коридор 1536,
ворота 353, склон 1568, Poisson 1894, арена 1033, бюджет 0. Ни одного объекта без
правила (`no_rule = 0`).

### Детерминизм

- Единственный источник случайности — substream слоя (`Rng32`); слот использует
  `hash(seed, slot_id)`, поэтому порядок отвергнутых кандидатов не влияет на других.
- Два вызова `world_generate(0xC0FFEE)` дают бит-в-бит одинаковые `Track`, вершины и
  bake-хэш (`test_world`).

## [DONE]

- Файлы: `include/world/structures.h`, `src/world/structures.cpp`,
  `tests/test_qa_regressions.cpp` (только golden-значения), этот отчёт.
- `DEFAULT_SEED = 0xC0FFEE`, полный буфер `MAX_VERTS`:
  - `gate_count = 100`, `obs_count = 400`, секторов 4;
  - вершины builder'а: **181896** (лимит 200000), 30304 квада + 24 треугольника,
    секций 21, `overflow 0 / section_overflow 0`;
  - bake: **10 секций → 13 draw calls** (≤ 40), коллизия **37968** треугольников
    (террейн 32768 + препятствия 4800 + стойки ворот 400);
  - **hash**: merged VBO `0x5f522ea42ded2086`, коллизия `0xf2fff977`,
    размещение `0xad950d18`;
  - распределение препятствий: block 74, column 30, arch 11, cone 96, frame 8, slab 73,
    tower 9, barrier 99.
- Время (native, Release): слой [3] ≈ 35 мс, [4] ≈ 0.3 мс, `world_generate` ≈ 126 мс
  (бюджет 500 мс).
- Сборка: `.\scripts\build_native.ps1` → exit 0, **ctest 31/31 passed**.
- Обновление теста: `test_qa_regressions` хранит golden-хэши мира отчёта 3f; смена
  контента мира (таксономия+размещение) осознанно меняет merged VBO и collision hash.
  Обновлены только три golden-значения (два хэша; `collision_tris` не изменился),
  структурные проверки и бюджеты не тронуты. Координация с A6: отметить в PR.
- Интеграционное замечание для 3f (не блокер): `world_bake.cpp` ставит стойки ворот по
  `gate_archetype_spec(g.type & 3u)` (легаси-размеры). Визуальные ворота v2 меньше
  (lite 0.24 м против 2.6 м легаси), поэтому стойки коллизии не совпадают с рамой
  класса. Пока хит-зона не в коллизии и проверки bake согласованы внутри себя; при
  переходе на `gate_archetype_spec(g.type)` (полный type) коллизия станет точной.
- Блокеров нет.

## Архив: предыдущая волна A3-17

Первая реализация слоёв [3]+[4] (4 архетипа ворот, 8 препятствий, jittered grid +
Poisson, декорации, 180336 вершин, ctest 22/22) описана в истории ветки
`agent/agent3b-world-content/A3-17-structures`; её контракты (`GateSpec`,
`structures_hash_obs/verts`, лимиты) сохранены без изменений.
