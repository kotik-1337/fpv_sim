# Agent 3a — World Layout: макро-грамматика трассы (A3-16)

Ветка: `agent/agent3a-world-terrain/A3-16-track-layout` · База: `origin/main` (`e15978a`, контракт 3c уже внутри)

## [PLAN]

1. Аддитивно расширить `Track` полями §5.9 (`Sector sector[4]`, `sector_count`, `spawn`,
   `spawn_q`, `terrain_origin`), не меняя существующие поля и размеры перед ними.
2. Создать `src/world/track_layout.cpp` — слой [1]:
   - seed → грамматика 4 секторов (`start`, `sweeper`, `chicane`, `elevation`);
   - контрольные точки в полярных координатах с монотонным углом;
   - замкнутый центростремительный Catmull-Rom;
   - валидация простоты (монотонность угла + мин. зазор между несоседними участками)
     с детерминированным затуханием амплитуд и гарантированным fallback-кругом;
   - равномерная arc-length таблица → ворота, спавн, секторы, арена.
3. Helper для слоёв [2]..[6]: `track_layout_at(t, pos, tangent)` + `track_layout_length()`.
4. Удалить только блок [1] из `world_gen_stubs.cpp`.
5. Детерминизм: два вызова → побитово равный `Track`, FNV-1a вручную.
6. Сборка/тесты, отчёт, коммит, push, PR.

## [PROGRESS]

- `include/world/track.h`:
  - `Sector { Vec3 center; f32 radius; u8 palette; u8 density; u16 style; }`,
    `SECTOR_COUNT = 4`;
  - в конец `Track` добавлены `sector[SECTOR_COUNT]`, `sector_count`, `spawn`, `spawn_q`,
    `terrain_origin` (§5.9). Существующие поля не тронуты, POD/trivially copyable сохранён;
  - объявлены `track_layout_at(f32, Vec3&, Vec3&)` и `track_layout_length()`.
- `src/world/track_layout.cpp` (новый, владелец 3a):
  - грамматика: секторы идут `start → sweeper → chicane → elevation`, угловые размеры
    из rng (π/2 ± 0.12, нормированы к 2π);
  - радиус: база 48 м + общая волна (целое число периодов — замыкание гладкое)
    + мотив сектора (0 на границах, чтобы стыки были C0-непрерывны):
    start — внутрь, sweeper — один широкий вынос, chicane — 3 S-поворота,
    elevation — подъём до ~6 м;
  - контрольные точки `r(θ)` с θ строго по возрастанию → кривая звездообразна,
    самопересечения невозможны; независимая проверка: мин. дистанция 5 м между
    участками, разнесёнными по дуге > 10 м;
  - при провале валидации амплитуды затухают (1 → 0.7 → 0.45 → 0), круг валиден всегда;
  - arc-length таблица 1024 отсчёта (равномерно по длине) — её читают `track_layout_at`,
    ворота и остальные слои;
  - ворота: `GATE_COUNT = 100` вдоль сплайна, шаг `L / 100`, ориентация по тангенсу
    (локальные оси: X = ширина, Y = направление полёта, Z = вверх — совпадает с
    текущим рендером `scene.cpp`), высота по профилю сектора 1..4 м над гоночной
    линией + боковой джиттер в пределах полуширины коридора (3.0/2.6/1.6/2.2 м);
  - `spawn` = точка t=0 + 0.5 м вверх, `spawn_q`: локальный +X дрона вдоль трассы;
  - `terrain_origin` = rng-фаза сетки heightfield для слоя [2];
  - `arena_radius` = max вылет + 6 м, зажат в [40, 70].
- `src/world/world_gen_stubs.cpp`: удалён только блок [1]; [2]..[6] не тронуты.

### Детерминизм (FNV-1a по сырым байтам `Track`, вручную)

`DEFAULT_SEED = 0xC0FFEE`, `sizeof(Track) = 20932`, padding отсутствует:

| Вызов | FNV-1a |
|---|---|
| `world_generate(DEFAULT_SEED, a)` | `0x050BED5B` |
| `world_generate(DEFAULT_SEED, b)` | `0x050BED5B` |

`memcmp(a, b) == 0`; для другого seed (`DEFAULT_SEED + 1`) хэш `0x3382630B` (трасса другая).
10 разных seed: длина 322.6…346.7 м, макс. поворот между воротами 33.6…52.6° (< 70°).

### Метрики слоя [1] (DEFAULT_SEED)

- длина трассы 335.49 м, шаг ворот 3.355 м, `gate_count = 100`, `obs_count = 0` (3b);
- диапазон высот ворот 1.44…10.42 м, все координаты конечны;
- `arena_radius = 63.75` м (вписана в 70);
- секторы: радиусы влияния 35.3 / 40.3 / 37.3 / 36.0 м, палитры 0..3, плотности 77/130/208/165,
  стили 0..3;
- время слоя [1]: ~0.43 мс (< 15 мс).

### Отклонение от `GATE_SPACING_MIN`

Шаг ворот `L / GATE_COUNT ≈ 3.4 м` меньше `GATE_SPACING_MIN = 8 м`. При `GATE_COUNT = 100`
минимум 8 м требует трассы ≥ 800 м; в арене 70 м простая (без самопересечений) трасса с
ограничением `GATE_TURN_MAX_DEG = 70°` даёт аналитически максимум ~480 м. Увеличение
длины возможно только «улиткой» с разворотами (радиус < 5 м) либо самопересечениями,
что противоречит простоте и достижимости. Текущая трасса уже упирается в лимит поворота
(до 52.6° на ворота), поэтому приоритет отдан `GATE_TURN_MAX_DEG` и простоте; шаг
документируется как `L / GATE_COUNT`.

## [PROGRESS] Проверки

- `.\scripts\build_native.ps1` → exit 0; **ctest 21/21 passed**.
- Временные probe-программы (вне репозитория): простоты/замыкание (`|tan|=1`, p(0)↔p(0.999)
  сходятся на шаг таблицы 0.34 м), конечность координат, FNV-1a двух вызовов, 10 seeds.
- `test_track` (legacy `track_generate`) не затронут и зелёный.

## [DONE]

- Слой [1] реализован; `Track` расширен по §5.9; helper `track_layout_at` готов для
  [2] террейна (3d), структур (3b) и bake (3f).
- Сборка и все 21 тест зелёные; блокеров нет.
- PR: см. ссылку в задаче/ответу координатору.

## A3-16f: спавн на поверхности трассы (A9-07a)

Ветка: `agent/agent3a-world-terrain/A3-16f-spawn-height` (от `origin/main` `17ddd42`).

### [PLAN]

- Источник бага (находка A6-15): `world_gen_layout` брал точку сплайна t=0 (z ≈ 1.99 м)
  и добавлял 0.5 м → `spawn.z = 2.49` при земле 0.00. Но коридор трассы и стартовая
  площадка по контракту слоя [2] плоские (`z = 0`), значит спавн должен стоять на
  поверхности + клиренс, а не на высоте гоночной линии.
- Исправить только `track_layout.cpp`: `spawn` в XY на гоночной линии t=0,
  `spawn.z = клиренс`, `spawn_q` по тангенсу. Секторы/ворота не трогать.
- Проверка: `tests/test_spawn.cpp` (CMake подхватывает `tests/test_*.cpp`);
  `test_world.cpp` принадлежит A6 и не изменяется.

### [PROGRESS]

- `LAYOUT_SPAWN_CLEARANCE = 0.5f`, обоснование: нижняя точка корпуса дрона —
  центральная сфера `DRONE_SPHERE_R = 0.03 м` под центром (лучевые сферы
  `ARM_SPHERE_R = 0.022 м`, камера 0.018 м на +0.015 м), т.е. остаётся ≥ 0.47 м
  посадочного запаса; 0.5 м совпадает с нижней границей зажима высоты спавна в
  `sim/loop.cpp` (`ground + 0.5`).
- `world_gen_layout`: z сплайна больше не переносится на спавн (секторная волна
  высоты строится для ворот и рельефа); `spawn_q = spawn_quat(tan)` без изменений.
- `tests/test_spawn.cpp`: `spawn.z <= 0.6`, `|spawn.z − (world_height_at + 0.5)| ≤ 0.05`,
  `clearance ≥ DRONE_SPHERE_R`, XY совпадает с `track_layout_at(0)`, `q_rotate(spawn_q, +X)`
  совпадает с тангенсом.

### Результат

```
до:    spawn z=2.49 ground=0.00
после: spawn (-5.81 43.53 0.50) ground 0.00 clearance 0.50 q=(-0.18 -0.05 -0.01 0.98)
```

`test_world` (A6): `spawn z=0.50 ground=0.00`, коридор по-прежнему плоский
(`corridor 0.000`), остальные метрики мира не изменились.

### [DONE]

- Изменённые файлы: `src/world/track_layout.cpp`, `tests/test_spawn.cpp` (новый),
  `agents/reports/agent3a-world-terrain.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0; ctest **24/24 passed**.
- Коммит: `A3-16: world: fix spawn height on track surface` (66c945b).
- PR: [#27](https://github.com/kotik-1337/fpv_sim/pull/27)
  `A3-16: world: fix spawn height on track surface` (создан через
  `C:\Program Files\GitHub CLI\gh.exe`; не смержен).

## A3-42: активный маршрут Open Space (layout)

Ветка: `agent/agent3a-world-terrain/A3-42-open-layout` (от `origin/main` `7967e85`;
перед PR подтянут `fde17ee` fast-forward).

### [PLAN]

1. Разделить бюджет ворот и гоночный маршрут: `gate[100]` остаётся для рендера и
   коллизий, активный маршрут 24–36 ворот хранится аддитивно в `Track`.
2. Отбирать маршрут из уже готового кольца ворот, не меняя геометрию `gate[]`:
   иначе сдвинутся golden-хэши мира A3-20/A3-21 (`test_qa_regressions`).
3. Шаг обхода адаптивный по достижимости: поворот между плоскостями ворот ≤ 70°
   (`GATE_TURN_MAX_DEG`), набор высоты минимизируется (в пределах тяги 5″).
4. Тематическая разметка элементов по секторам грамматики: старт, флаги, flow,
   tech, dive.
5. Аудит относительно рельефа (после слоя [2]): склон, посадка, клиренс dive,
   контекст мезы-обрыва (`terrain_platform`/`world_height_at`).
6. Тест `tests/test_open_layout.cpp`: диапазоны, достижимость, детерминизм.

### [PROGRESS]

Файлы:

- `include/world/track.h` (аддитивно, существующие поля не тронуты):
  `ROUTE_MAX = 64`, `ROUTE_COUNT_MIN/MAX = 24/36`, `ROUTE_LENGTH_MIN/MAX = 300/450 м`,
  `ROUTE_TURN_MAX_DEG = 70`, `ROUTE_CLIMB_MAX_DEG = 50`, `ROUTE_SLOPE_MAX = tan(15°)`;
  `RouteGateKind` (start/flag/flow/tech/dive); в конец `Track` добавлены
  `u16 route[64]`, `u8 route_kind[64]`, `u32 route_count`, `f32 route_length`,
  `u32 route_hash`; объявлены `route_profile`, `route_gate_kind_name`,
  `RouteAudit`/`track_route_audit`.
- `src/world/track_layout.cpp`: `fill_route` в слое [1] (после `fill_gates`):
  обход кольца от ворот 0 с адаптивным шагом 1..5, минимизирующим набор высоты
  при повороте ≤ 70°, замыкание последний → первый проверяется отдельно;
  `fill_route_kinds` (первый — START, ещё два FLAG на старте, chicane → TECH,
  максимальный сброс высотного сектора → DIVE); `track_route_audit` — целостность,
  поворот/набор высоты, по террейну: склон ≤ tan(15°), зазор над землёй,
  клиренс dive-сегмента, ближайшая меза. Отдельный substream
  (`track.seed ^ 0xA3A34242`) не меняет поток rng слоя, поэтому golden-хэши мира
  остались прежними (`test_qa_regressions` зелёный без правок).
- `tests/test_open_layout.cpp` (новый): контракт полей, аудит, детерминизм на двух
  прогонах, другой seed → другой маршрут, робастность по 64 seed'ам.

Метрики (`locations/open_dune.loc`: archetype open, seed 0xC0FFEE):

```
route: 30 gates, length 331.82 m, hash 48288b10, turn 65.3 deg,
       climb 26.6 deg, dive drop 2.69 m, mesa 55.4 m
64 seeds: gates 25..33, length 316.9..354.9 m
```

Карта маршрута (индекс ворот:вид@высота, м):

```
0:start@4.1  5:flag@3.9  8:flag@3.7  12:flow@3.3  14:flow@3.5  18:flow@2.9
20:flow@2.9  23:flow@3.0  26:flow@2.9  31:flow@2.6  34:flow@2.6  39:flow@3.6
40:flow@3.6  44:flow@3.2  49:flow@3.3  51:tech@3.4  55:tech@3.6  57:tech@3.5
60:tech@3.2  63:tech@3.3  66:tech@3.4  68:tech@3.2  73:tech@2.1  76:tech@1.9
81:flow@6.7  85:flow@8.3  90:flow@8.7  91:flow@8.7  94:dive@8.8  99:flow@6.1
```

Детерминизм: два вызова `world_generate(open, 0xC0FFEE)` дают бит-в-бит одинаковые
`route[]`, `route_kind[]`, `route_count`, `route_length`, `route_hash`; FNV-1a
маршрута `0x48288B10` (тест повторяет побайтовый FNV-1a независимо).
`seed 0xC0FFEF` → другой маршрут.

### Ограничения и точки интеграции

- `LocationDesc` в слой [1] оркестратор пока не передаёт (в `world_generate_impl`
  доходит только `loc.seed`), поэтому маршрут строится по профилю Open Space
  `route_profile(0)`; seed локации берётся из `.loc`. Профили garage/stadium
  зафиксированы в `route_profile` для A3-46/A3-50.
- Слой [1] идёт до террейна [2]: dive-ворота стоят в высотном секторе с
  гарантированным сбросом, а посадка/склон/меза проверяются аудитом после [2].
  Перенос dive-ворота на мезу потребует post-terrain хука в оркестраторе (3c) и
  пересчёта golden-хэшей (6/3f), поэтому сделан не здесь.
- `route[]` ещё не подключён к lap/HUD (A3-35/A3-36, гейт 3): данные готовы,
  потребители появятся отдельной задачей.

### [DONE]

- `.\scripts\build_native.ps1` → exit 0; ctest **41/41 passed** (40 прежних + `test_open_layout`).
- Меза в контексте dive: ближайший `terrain_platform` в 55.4 м (< 80 м видимости).
- Сборка и тесты зелёные; блокеров нет.
- Коммит: `A3-42: world: open space race route layout` (efb25ce).
- PR: [#68](https://github.com/kotik-1337/fpv_sim/pull/68) `A3-42: world: open space race route layout`
  (создан через REST API GitHub CLI-токеном: `gh` в этой среде не проходит TLS до
  `api.github.com`, а `git push` работает; PR не смержен).
