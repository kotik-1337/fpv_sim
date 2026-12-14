# Agent 3d — World Terrain & Heightfield (A3-16, слой [2])

Ветка: `agent/agent3d-world-terrain/A3-16b-heightfield` · База: `origin/main` (e15978a, контракт 3c внутри)

## [PLAN]

1. `include/world/terrain.h` — публичный контракт слоя [2]:
   - константы `TERRAIN_CELLS=128`, `TERRAIN_CELL_M=2.0f`, `TERRAIN_HEIGHT_MAX=25.0f` (ТЗ §2.6),
     сетка `(TERRAIN_CELLS+1)²`, span 256 м;
   - `terrain_build(const Track&, u32 seed)` + `terrain_ready()`;
   - A3-16b: `world_height_at(x, y)` (bilinear по той же сетке), `world_normal_at`,
     `world_slope_at` — единые функции высоты/уклона для структур 3b, спавна и камеры;
   - секторные сэмплы `TerrainSectorSample` (средняя высота/уклон по 4 квадрантам);
   - A3-16c: `terrain_heights()` и `terrain_hash()` (FNV-1a по битам высот).
2. `src/world/terrain_gen.cpp`:
   - детерминированный value-noise на целочисленном хэше (без таблиц и тригонометрии);
   - формула ТЗ §6.7.3: domain warp (fbm·4 м) → fbm крупных форм + ridged-хребты (0.75/0.25)
     → радиальный профиль арены → секторное смещение из геометрии ворот
     → плоская подложка под линией ворот и стартовой площадкой → box 5×5;
   - `world_gen_terrain(WorldBuilder&, Rng32&, const Track&)`: один `rng.next_u32()` в seed,
     квады сетки материалом земли (MaterialId 0) с нормалями через `push_quad`.
3. Удалить из `src/world/world_gen_stubs.cpp` только блок [2].
4. Временный тест (детерминизм, отсутствие NaN, плоскость коридора, хэш) → удалить перед коммитом.
5. `.\scripts\build_native.ps1` → exit 0, ctest 21/21; отчёт, коммит, push, PR.

## [PROGRESS]

- Созданы `include/world/terrain.h` и `src/world/terrain_gen.cpp`; блок [2] удалён из
  `world_gen_stubs.cpp`, остальные заглушки не тронуты.
- Временный `tests/test_terrain_tmp.cpp` (удалён перед коммитом) проверял:
  два `Rng32` с одним seed → одинаковый хэш сетки; другой seed → другой рельеф и возврат
  к исходному хэшу; высота в воротах и на старте ровно 0; высоты конечны и в [0, 25];
  нормали вверх; меш = полная сетка 128² без дыр (98304 вершины, 16384 квада, секция
  слоя [2] материала 0); `memcmp` вершин двух `world_generate` равен; сетка коллизий
  покрывает площадь 256×256 м, виток вверх, индекс за границей отвергается.

### Формула и параметры рельефа

```
p'  = p + (fbm(p·0.013, 4 окт.), fbm(p·0.013 + сдвиг, 4 окт.)) · 4 м     // domain warp
base  = fbm(p'·0.006, 4 окт.)                                          // [-1,1]
ridge = ridged(p'·0.02, 3 окт.)                                        // [0,1]
hn    = clamp01(0.5 + 0.5 · (0.75·base + 0.25·ridge))
rim   = smoothstep(R/2, R+10, |p|),  R = arena_radius
hn    = hn · (0.30 + 0.70·rim) + 0.25·rim²                              // чаша к краю арены
h     = hn · 25 м + sector_bias(p) · 3 м · rim                         // секторные высоты
h    *= smoothstep(10 м, 20 м, distance_to_track(p))                   // плоский коридор
h     = clamp(h, 0, 25), затем box 5×5 (разделимый, clamp-to-edge)
```

- `distance_to_track` — минимум расстояния до ломаной через центры ворот (замкнутое
  кольцо `gate[]`) и до плоского диска старта радиусом 10 м.
- `sector_bias` — 4 сектора-квадранта; на сектор: средняя высота ворот (выше ворота →
  сектор приподнят) и средний радиус кольца (дальше трасса → ниже и просторнее),
  плавная смесь двух соседних осей без тригонометрии.
- Коридор гарантированно ровно нулевой: `TERRAIN_FLAT_IN = 10 м` больше радиуса
  box 5×5 (`2·2 м·√2 ≈ 5.66 м`), поэтому сглаживание не поднимает коридор.
- Детерминизм: только `+ − × ÷`, `sqrt`, `floor`, `fabs` на f32; ни тригонометрии,
  ни таблиц, ни платформенных libm-функций; сборка с `-ffp-contract=off`.

## [DONE]

- Файлы: `include/world/terrain.h` (новый), `src/world/terrain_gen.cpp` (новый),
  `src/world/world_gen_stubs.cpp` (удалён только блок [2]), этот отчёт.
- Меш слоя [2]: 98304 вершины / 16384 квада / 1 секция (слой [2], материал 0),
  `overflow 0`, время слоя ≈ 19 мс (бюджет мира 500 мс).
- Хэш сетки FNV-1a при `DEFAULT_SEED` и текущем [1]-стабе: `67da87b4`
  (зависит от геометрии трассы; после макро-грамматики 3a пересчитается, свойство
  «два вызова бит-в-бит» сохраняется).
- Коллизии (A3-16d): `terrain_collision_triangle_count() = 2048` (шаг 8 м, без дыр);
  3f вызывает `terrain_collision_triangle(i, a, b, c)` в `world_gen_bake`.
- Память: сетка высот + буфер сглаживания = 2 × 66.6 КБ в BSS; меш террейна
  ‭98 304 × 44 Б ≈ 4.3 МБ в общем builder-буфере (`MAX_VERTS`). Увеличение RAM-бюджета
  ТЗ не требуется.
- Интеграция: `CollisionWorld::MAX_TRIS = 8192` не хватает на полную сетку (32768
  треугольников) — поэтому для [6] отдаётся прореженная сетка. 3b читает
  `world_height_at` / `world_normal_at` / `world_slope_at` (сигнатура §5.9
  `world_height_at(const Track&, x, z)` заменена на A3-16b `world_height_at(x, y)`:
  сетка уже построена слоем [2] и общая).
- Сборка: `.\scripts\build_native.ps1` → exit 0, **ctest 21/21 passed**.
- Блокеров нет.

---

# A3-40 (P2) — Open Space рельеф: мезы, обрывы, хребты-обрамление

Ветка: `agent/agent3d-world-terrain/A3-40-open-terrain` · База: `origin/main` (40a298a)

## [PLAN]

Владею только `include/world/terrain.h` и `src/world/terrain_gen.cpp`; контракт
builder'а (`world/world_gen.h`) и ID материалов (`world/texture_gen.h`) только читаю.

1. Рельеф открытого мира поверх текущей формулы §6.7.3 (A3-16):
   - **долина вдоль трассы**: базовая высота гасится у линии и растёт к 60 м;
   - **хребты-обрамление**: ridged-компонента в кольцевой полосе 22…74 м от трассы;
   - **мезы/обрывы**: 1 hero-меза на сектор (плюс центральная вершина, если центр
     арены свободен от трассы) — плоская читаемая вершина + крутой обрыв; мезы
     добавляются ПОСЛЕ box 5×5, поэтому обрыв не «замыливается» сглаживанием;
   - коридор и стартовая площадка остаются ровно нулевыми: маска мезы начинается
     за `TERRAIN_FLAT_OUT`, ворота не перекрываются.
2. `terrain.h`: `TerrainPlatform` + `terrain_platform_count/terrain_platform`
   (площадки для dive читают 3a/3b), `terrain_material_at`.
3. Материалы (ID 0..15 из `texture_gen.h`): трава `WORLD_MAT_GROUND`,
   камень `WORLD_MAT_GROUND_ROCK`, обрыв `WORLD_MAT_ROCK`, утоптанная трасса
   `WORLD_MAT_TRACK`; эмиссия в 4 прохода по материалу (≤ 4 секции builder'а).
4. Детерминизм: только `+ − × ÷`, `sqrt`, `floor`, `fabs`; `track.terrain_origin`
   используется как соль фазы; hash FNV-1a по высотам стабилен.
5. Бюджет: меш 128² квадов (65 536 вершин ≤ `MAX_VERTS`), коллизии
   `TERRAIN_COLLISION_TRIS = 32768` ≤ `MAX_TRIS = 40000`; BSS +~100 КБ (маски).
6. `.\scripts\build_native.ps1` → exit 0, ctest 35/35; `.\scripts\build_wasm.ps1`
   → exit 0; скриншот native в `agents/verification/`; отчёт, коммит, push, PR.

## [PROGRESS]

- Baseline до изменений: `build_native.ps1` → exit 0, ctest 35/35 passed.
- `terrain.h`: добавлены `TerrainPlatform` + `terrain_platform_count/terrain_platform`
  и `terrain_material_at`.
- `terrain_gen.cpp`:
  - долина вдоль трассы (`VALLEY_FLOOR = 0.30`, полная высота к 62 м) и
    ridged-хребты-обрамление (`WALL_AMP_M = 7`, полоса 22…74 м от линии);
  - мезы: перебор смещений 18/26/34 м наружу от сектора, проверка клиренса
    (плоская вершина целиком за коридором: ≥ 26 м + top_r), перекрытий и
    плоского радиуса; вершина = база в центре + 6…12 м, clamp ≤ 25 м;
  - мезы добавляются ПОСЛЕ box 5×5: сглаживание не «замыливает» обрыв;
  - вершина плоская по построению: `h = lerp(h, top_z, mask)`, маска ровно 1
    внутри 0.78·top_r → API отдаёт консервативные 0.70·top_r;
  - материалы клеток (ID 0..15 из `texture_gen.h`): трасса → обрыв (slope ≥ 0.50
    или h ≥ 22) → камень (slope ≥ 0.15 или h ≥ 6) → трава; эмиссия четырьмя
    проходами по материалу, чтобы не плодить секции builder'а;
  - `track.terrain_origin` используется как соль фазы рельефа.

### Итоговые параметры (DEFAULT_SEED = 0xC0FFEE)

- Секторные средние (высота, уклон): s0 (16.07, 0.214), s1 (15.36, 0.207),
  s2 (12.20, 0.193), s3 (12.81, 0.217).
- Площадки-мезы (центр x y z, плоский радиус, радиус подошвы, перепад к низшей стороне):
  - 0: (-72.8, 54.5, 21.82), 5.7, 19.3, 15.4 м
  - 1: (-60.4, -84.1, 25.00), 5.1, 19.1, 13.0 м
  - 2: (83.3, -56.4, 25.00), 6.2, 19.5, 15.7 м
  - 3: (58.8, 78.0, 25.00), 6.5, 19.6, 9.1 м
- Коридор вдоль сплайна: max = 0.0000 м (плоско); старт z = 0.
- Hash FNV-1a сетки высот: `0x0a547060`; два вызова с одним seed → бит-в-бит.
- Материалы (выборка по сетке с шагом 4 м): GROUND 495, GROUND_ROCK 1746,
  TRACK 183, ROCK 1297 клеток.
- Меш [2]: 16384 квада = 98 304 вершины, 4 секции по материалам (было 1).
- Мир: verts 191 082 / `MAX_VERTS` 200 000, draw 16 / `MAX_DRAW_CALLS` 40,
  coll 37 968 / `MAX_TRIS` 40 000 (terrain 32 768 + obs 4800 + gate 400),
  overflow 0/0, buried 0, время слоя [2] ≈ 24 мс.

## [DONE]

- Файлы: `include/world/terrain.h`, `src/world/terrain_gen.cpp`,
  `tests/test_qa_regressions.cpp` (ТОЛЬКО два golden-хэша мира + комментарий:
  см. ниже), `agents/verification/A3-40_open_space_terrain.png`, этот отчёт.
- Сборка: `.\scripts\build_native.ps1` → exit 0, **ctest 36/36 passed**;
  `.\scripts\build_wasm.ps1` → exit 0 (`web/index.html`, `ace.wasm` 684.2 KB).
- WASM-скриншот не снят: в этой сессии нет браузерного инструмента; native
  скриншот в `agents/verification/A3-40_open_space_terrain.png`.
- Кросс-зона (на ревью QA/Agent 6): `tests/test_qa_regressions.cpp` пиновал
  merged/collision-хэши всего мира (`0xa02e9f4f07d88b8f`/`0xd327bee5`) и не мог
  остаться зелёным после осознанной смены рельефа. Обновлены на
  `0xabbbf18f5361129f`/`0xa31d4803` в принятом в файле стиле (история
  пересчётов A3-32/33/34/38/54); структурные проверки не менялись.
- Память: BSS слоя [2] ≈ 211 КБ (3×66.6 КБ сетки/масок + 16 КБ материалов
  клеток + мезы/сектора); RAM-бюджет ТЗ (80 МБ) повышать не требуется.
- Ветка: `agent/agent3d-world-terrain/A3-40-open-terrain` (90ac6ef), PR #59:
  https://github.com/kotik-1337/fpv_sim/pull/59
- Блокеров нет.

---

## A3-44 — Underground Parking: многоуровневый рельеф (уровни/плиты/рампы)

### [PLAN]

1. `include/world/terrain.h` — контракт зоны A3d:
   - `terrain_mode()` (LocTerrainMode последней генерации);
   - уровни: `LEVELS_MAX=3`, `terrain_level_count()`, `terrain_level(i, floor, ceiling)`;
   - запросы: `world_floor_at(x,y)`, `world_ceiling_at(x,y)`, `world_level_at(x,y)`;
   - константы плит: `LEVEL_SLAB_T=0.30`, `LEVEL_COLLISION_STEP=4.0`, `LEVEL_INF_CEILING`.
   Контракт: для `levels` пол/потолок — из зон; для прочих режимов пол = `world_height_at`
   (heightfield/bowl), потолок = `LEVEL_INF_CEILING`, уровень = -1.
2. `src/world/terrain_gen.cpp`:
   - статические POD-буферы уровней (без heap в горячем пути): поверхности зон и
     коллизионные плиты;
   - режим `levels` строится из `LocationDesc` зон: обычная зона → уровень и плита
     пола/потолка; зона `tag ramp` → наклонная полоса от `floor` к
     `ceiling - headroom` (headroom = минимальная высота этажа обычных зон);
     пересекающиеся зоны одного уровня (bay внутри hall) эмитятся один раз;
   - базовая плита пола мира (перекрывает коридор/пространство вне зон);
   - видимый меш: квады плит (пол/потолок/рампа, толщина `LEVEL_SLAB_T`, материалы
     TRACK/CONCRETE); коллизии: те же плиты, нарезанные шагом `LEVEL_COLLISION_STEP`,
     попадают в `terrain_collision_triangle*`;
   - `world_height_at` в режиме `levels` = `world_floor_at`; `terrain_hash()` учитывает
     уровни (база, полосы, поверхности, рампы).
3. Cross-zone минимальная правка `src/world/world_gen.cpp`: в режиме `levels` после
   слоя [2] клампить сгенерированные ворота в полосу уровня (`floor..ceiling`), чтобы
   рама не торчала из перекрытия; контракт builder/Track не меняется.
4. Тесты A3-44 в `tests/test_world.cpp` (без правки CMakeLists).
5. Сборка `build_native.ps1`, ctest 44/44, скриншот (если получится), отчёт, коммит, push, PR.

### [PROGRESS]

- `include/world/terrain.h`: добавлен API уровней и запросов; контракт задокументирован.
- `src/world/terrain_gen.cpp`: `build_levels`/`emit_levels`, level-совместимые
  `terrain_collision_triangle_count/triangle`, `world_floor_at/world_ceiling_at/
  world_level_at/terrain_mode/terrain_level*`, хэш уровней; heightfield-путь не изменён.
- `src/world/world_gen.cpp` (**cross-zone, 3c**): `clamp_level_gates(out)` после слоя [2]
  только для `LOC_TERRAIN_LEVELS`; кламп консервативный по вертикальному запасу
  (слой [3] переназначает класс/размер ворот после [2]).
- `tests/test_world.cpp`: блок A3-44 (parking.loc): уровни, пол/потолок, монотонность
  рампы, непрерывность запросов, вне уровней, коллизионные треугольники плит/рампы,
  кламп ворот в полосу уровня, детерминизм и чувствительность хэша к уровням.
- По ходу: первичная реализация давала 1 failed bake-check в parking — ворота слоя [1]
  на z=6.2 (выше потолка hall 3.2) роняли проверку стоек; исправлено cross-zone
  клампом ворот к полосе уровня.

### [DONE]

**Изменённые файлы**
- `include/world/terrain.h` — API уровней/запросов (зона A3d).
- `src/world/terrain_gen.cpp` — levels-геометрия, плиты/рампы, коллизии, хэш (зона A3d).
- `src/world/world_gen.cpp` — **cross-zone (3c)**: кламп ворот гаража в полосу уровня.
- `tests/test_world.cpp` — тесты A3-44.
- `agents/reports/agent3d-world-terrain.md` — этот раздел.

**Тесты** (test-first, внутри `test_world.cpp`; до правок parking-секции не было):
- до реализации: новые проверки падали (нет API/уровней);
- после: `test_world` PASS, `test_location_assembly` PASS, **ctest 44/44 passed**,
  `build_native.ps1` exit 0.

**Числа (parking.loc, seed 0x006A2E01, native)**
- Уровни: 2 — `[0.00..3.20]` (hall/bay) и `[3.20..6.40]` (рампа), headroom 3.2 м.
- Запросы (`world_floor_at` / `world_ceiling_at` / `world_level_at`):
  - hall (0,0): 0.00 / 3.20 / 0;
  - hall (-36,-24)..(36,24): пол 0.00, потолок 3.20 (постоянно, floor ≤ ceil);
  - рампа (40,0): 0.00 / 3.20 (общая граница hall) → (46,0): 1.60 / 6.40 / 1 →
    (52,0): 3.20 / 6.40 / 1; монотонно 0.00 → 3.20, шаг 0.5 м без скачков (>0.30);
  - вне уровней (60,0): 0.00 / `LEVEL_INF_CEILING` / -1.
- Коллизии: плиты/рампы — `terrain_collision_triangle_count = 3542`
  (пол/низ 2888, потолок 618, наклонная рампа 36); всего collision tris 8742 из
  `MAX_TRIS = 40000` (terrain 3542 + obs 4800 + gate 400), checks fail 0, corridor 64/0.
- Меш/бюджеты: verts 95145 / 200000, draw calls 18 ≤ 40, RAM merged VBO 4088 KB,
  overflow 0/0, sections ok.
- Время генерации parking: `world_generate` ≈ 87.9 мс (слой [2] levels < 0.01 мс),
  бюджет < 500 мс.
- Хэши: terrain `0xd4a8f625` (levels), bake `0xbac280d651a83627`, collision `0x6be853f8`;
  одинаковый seed → равные хэши; другой seed → другой bake; правка зоны (ceiling 3.2→3.4)
  → другой `terrain_hash` (уровни учтены).
- Ворота: все 100 в полосе уровня (нет выхода за потолок/пол с допуском 0.05 м).

**Скриншот:** нет. `capture_window.ps1` не смог снять окно (`PrintWindow size=0x0`),
`build/ace.exe --loc=locations/parking.loc` печатает сводку локации и завершается, окно
в этой среде не создаётся. Вместо скриншота — числовой отчёт выше.

**Остатки/риски**
- Киты/палитра/декор и компоновка гаража — A3-45/A3-46/A3-47 (здесь только рельеф:
  плиты/рампы и запросы пола/потолка).
- Коллизии плит нарезаны шагом 4 м (бюджет MAX_TRIS); collision bake/профилирование — A3-54.
- Кламп ворот гаража в полосу уровня — минимальная cross-zone правка (3c) в
  `world_gen.cpp`; для корректной «гаражной» раскладки ворот нужна A3-46.
- `world_level_at` возвращает индекс по зоне; на общей границе зон (x=40) — уровень 0
  (hall), потолок = min(3.2, 6.4) = 3.2 — задокументировано и проверено.
- Вне зон в режиме `levels`: пол = `floor_z` (база), потолок «бесконечный» — по контракту.
- Ветка: `agent/agent3d-world-terrain/A3-44-parking-levels`.
