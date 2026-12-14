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

---

# Agent 3c — A3-30 + A3-31: DSL локаций `.loc`

Ветка: `agent/agent3c-world-bake/A3-30-loc-dsl` · База: `origin/main` (ef0bafb)

## [PLAN]

1. `include/world/loc_dsl.h` + `src/world/loc_dsl.cpp`: POD `LocationDesc`
   (мета, terrain, palette, lighting, kit, zone/rule/anchor, route, props/pins,
   constraints), рукописный лексер+парсер без heap, валидатор с `файл:строка`,
   FNV-1a64 хэш, lint.
2. Аддитивная перегрузка `world_generate(const LocationDesc&, Track&, WorldBuilder&)`;
   seed-форма = дефолтная open-локация из seed (поведение не меняется).
3. 4 примера в `locations/` (open, parking, stadium, minimal) с комментариями.
4. `tests/test_loc_dsl.cpp`: валидные/ошибочные тексты, стабильность хэша,
   file IO, примеры, интеграция с `world_generate`.
5. `.\scripts\build_native.ps1` → exit 0, все ctest зелёные; отчёт, коммиты, PR.

## [PROGRESS]

### Грамматика (v1, по EBNF ресерча §8.3)

```
document    = "location", name, "{", stmt*, "}" ;
name        = string | ident ;
stmt        = "schema" int | "seed" (hex|int) | "archetype" ident
            | "terrain" "{" kv* "}" | "palette" "{" kv* "}"
            | "lighting" "{" kv* "}" | "kit" (string|ident)
            | "zone" ident "{" kv* "}" | "rule" ident "{" kv* "}"
            | "anchor" ident "{" kv* "}" | "route" "{" route_item* "}"
            | "constraints" "{" kv* "}" | "pin" ident "(" num "," num "," num ")" ;
route_item  = "start" "(" num "," num "," num ")" "heading" num
            | "sector" name "{" ("from" num | "to" num | "style" name | "palette" int)* "}"
            | "gate" ident "{" ("at" num | "height" num | "size" num num
                                | "angle" num | "anchor" ident)* "}" ;
```

Значения: числа (в т.ч. экспонента), hex `0x…`, цвет `#RRGGBB`, строки `"…"`,
идентификаторы, векторы из 2–4 чисел подряд. `#` — комментарий до конца
строки, кроме `#RRGGBB` (ровно 6 hex-цифр + разделитель). Запятые в `(…)`
необязательны. Списки `[…]` лексятся, но в схеме v1 нет ключей-списков.

### Поля `LocationDesc`

| Секция | Поля |
|---|---|
| meta | `name`, `schema`, `seed`, `archetype` (open/garage/stadium) |
| terrain | `mode` (flat/heightfield/bowl/levels), `cell`, `height_max`, `base`, `corridor_flat_in/out`, `floor_z`, `ceiling_z` |
| palette | `ground rock track accent glow sky foliage metal` (#RRGGBB), `fog` 0..1 |
| lighting | `mode` (outdoor_day/outdoor_dusk/interior/night_stadium), `key_dir` xyz, `key`, `ambient`, `fog_density` |
| kit | имя модульного кита |
| zone | форма `rect x0 y0 x1 y1` / `circle x y r` / `ring r0 r1`; `floor ceiling theme tag overlap` |
| rule | `kit count place zone grid dx dy jitter scale_min scale_max material cluster clearance` |
| anchor | `pos xyz normal xyz up 0/1` |
| route | `start (x,y,z) heading deg`; секторы `from to style palette`; ворота `type at height size w h angle anchor` |
| constraints | `corridor_clear gate_clear max_verts max_gates min_gate_spacing max_turn_deg climb_max_deg` |
| pin | именованная точка `(x,y,z)` |

### Коды ошибок (`LocErrorCode`, `loc_error_code_name`)

| Код | Когда |
|---|---|
| `IO` | файл не открылся |
| `SYNTAX` | недопустимый символ, некорректное число, незакрытая строка |
| `UNEXPECTED` | неожиданный токен: «ожидалось …» |
| `UNKNOWN_KEY` | неизвестный ключ/блок/элемент route/объявление |
| `DUPLICATE` | дубль ключа в блоке, секции, имени зоны/правила/якоря/pin/сектора |
| `RANGE` | значение вне диапазона, слишком длинная строка, count > бюджета |
| `ENUM` | недопустимый enum (mode/place/archetype/тип ворот) |
| `REQUIRED` | нет `schema`, формы зоны, `pos` якоря, `kit` правила |
| `SCHEMA` | версия схемы не поддерживается |
| `TRUNCATED` | неожиданный конец ввода (обрезка/пустой файл) |
| `CAPACITY` | превышен статический лимит (зон/правил/ворот/…), файл > 64 КБ |
| `SEMANTIC` | from ≥ to, разрыв секторов, немонотонные ворота, неизвестная зона/якорь, ворота без start, ceiling ≤ floor и т.п. |

Формат: `loc_error_string(err, buf, cap)` → `файл:строка: причина`;
для текста без файла — `<loc>:строка: причина`.

### Хэш и интеграция

- `loc_hash` = FNV-1a64 по доменному тегу `LOC1`, `schema`, `seed`, имени,
  архетипу, всем полям секций (float — по битам, строки — длина+байты,
  без padding и без номеров строк). Комментарии/пробелы/порядок объявления
  секций не влияют; любое семантическое поле влияет.
- `world_generate(const LocationDesc&, Track&, WorldBuilder&)` валидирует
  описание, использует `loc.seed` как единый seed пайплайна [1]..[6]
  (substream на слой), пишет `location=… seed=… schema=… hash=…` в stderr;
  `WorldGenStats` дополнен `location_hash`/`location_archetype`.
- `world_generate(u32 seed, …)` = `loc_defaults(open) + seed`: бит-в-бит
  прежнее поведение (test_world/test_track зелёные).

### Примеры и тест

- `locations/open_dune.loc` (Open Space), `locations/parking.loc` (Garage),
  `locations/stadium.loc` (Stadium), `locations/minimal.loc` (минимум).
- `tests/test_loc_dsl.cpp`: минимальный/полный файл, дефолты архетипов,
  стабильность и чувствительность хэша, 10+ ошибочных текстов (код+строка),
  мусор/обрезки без падений, переполнение лимита, file IO + формат
  `файл:строка`, разбор всех `locations/*.loc`, lint, интеграция
  с `world_generate` (хэш локации в статистике, seed в Track).

## [DONE]

- `.\scripts\build_native.ps1` → exit 0; **ctest 32/32 passed** (включая
  новый `test_loc_dsl`, `test_world`, `test_track`).
- Контракт `world_gen.h` расширен аддитивно; старые вызовы не сломаны.
- PR: https://github.com/kotik-1337/fpv_sim/pull/43

---

# Agent 3c — A3-31b: hardening DSL по итогам A8-16

Ветка: `agent/agent3c-world-bake/A3-31b-dsl-hardening` · База: `origin/main` (89647af, PR #44)

## [PLAN]

Закрыть §10 гайда `docs/locations/loc-dsl-guide.md`: 10 пунктов (дубли
секторов, диапазоны, зоны, ссылки, реестры, хэш, точность чисел,
`palette -1`, лимит ворот, `angle`/`pin`), тест на каждый пункт, не
сломать `locations/*.loc`, минимально обновить гайд.

## [PROGRESS]

| № | Решение |
|---|---|
| 1 | Дубль имени сектора → `DUPLICATE` (parse-time с номером строки и повторно в `loc_validate`). |
| 2 | `heading` ∈ [-360, 360] (`RANGE`); `gate.at ≤ constraints.track_length` (новый опциональный ключ, `0` = неизвестна); вертикальный габарит ворот (`floor_z + height ± size_h/2`) в пределах `floor_z..ceiling_z` (`SEMANTIC`). `height` с сектором не сверяется: у сектора нет высот — зафиксировано в §10 гайда. |
| 3 | Пересечения зон: точные 2D-тесты rect/circle/ring (ring центрирован в 0,0) + вертикальное перекрытие; пара пропускается, если у любой зоны `overlap 1`. Зона обязана лежать в `floor_z..ceiling_z` мира. |
| 4 | Ссылки `rule zone` и `gate anchor` разрешаются на валидации (код уже был симметричен — гайд был неточен); добавлен тест с зоной/якорем ниже правила/route. |
| 5 | `ENUM` по реестрам: верхний `kit` (3 кита), `sector style` (13 типов ворот или пусто), `rule material` (16 имён `WorldMaterial`, `static_assert` с 3e). Свободны и явно задокументированы: `rule kit` (реестр A3-41/45/49), `zone theme/tag`. |
| 6 | Хэш каноничен для именованных множеств `zone/anchor/pin` (сортировка по имени) и порядко-зависим для `rule/gate/sector` — порядок применения правил и маршрута семантичен (§1.6 спеки). Обещание в `loc_dsl.h` исправлено, §10 гайда обновлён. |
| 7 | Hex > 32 бит → `RANGE` в лексере (без обрезания); в токене появилось точное целое (`int_value`): десятичный seed 2²⁴+1 сохраняется бит-в-бит, u32-диапазон проверяется. Дробная/экспоненциальная запись в целых полях → `RANGE`. |
| 8 | `palette` сектора читается знаковым читателем: `-1` явно = наследовать, 0..3 = палитра, иначе `RANGE`. |
| 9 | `LOC_MAX_GATES = 100` (== `Track.gate[100]`); тест 100 ворот валиден, 101 → `CAPACITY`. |
| 10 | `angle` валидируется: `dive` 20–40°, прочим типам нельзя (`SEMANTIC`). `pin` задокументирован как reserved (хранится и хэшируется, в генерации не участвует) в `loc_dsl.h` и §10 гайда. |

Примеры `locations/*.loc` поправлены под новые проверки: вложенные зоны
получили `overlap 1`, у parking `terrain ceiling_z 6.4` (рампа), start-ворота
стадиона подняты до height 1.2, добавлен `track_length` (280/360/420).

Гайд обновлён точечно: §1 (hex/числа), §2 (`track_length`), §3.5/3.6/3.8/
3.10/3.12/3.13, примеры §5, каталог ошибок §8, чек-лист §11.3, скелет §12 и
переписанный §10 (9 оставшихся ограничений). Изменения для A8-16/A8: см. §10.

### Тесты (`tests/test_loc_dsl.cpp`, секция 11)

На каждый пункт — валидный и/или невалидный кейс с кодом ошибки и строкой:
дубль сектора; heading 1000; `at 150` при `track_length 100`; ворота выше
потолка garage; пересечение зон без/с `overlap 1`; зона за `ceiling_z`;
`rule`→`zone` и `gate`→`anchor` вперёд; неизвестные `kit`/`style`/`material`
и свободные `rule kit`/`theme`/`tag`; хэш при перестановке `zone` (равен) и
`rule` (различается); seed 2²⁴+1, `0xFFFFFFFF`, `0x100000000`, `0x1FFFFFFFF`;
`palette -1` и `palette 4`; 100/101 ворот; `dive angle 10`, `square angle 30`,
`dive angle 30`; `pin` меняет хэш.

## [DONE]

- `.\scripts\build_native.ps1` → exit 0; **ctest 32/32 passed**
  (`test_loc_dsl`, `test_world`, `test_track`, `test_qa_regressions` зелёные).
- PR: https://github.com/kotik-1337/fpv_sim/pull/48

---

# Agent 3c � A3-52: location-aware assembly

�����: `agent/agent3c-world-bake/A3-52-location-assembly` � ����: `origin/main` (e8732f1)

## [PLAN]

1. �������� `LocationDesc` ����� ���� �������� `world_generate(loc)`, �� �����
   ��������� ����: substream ������� ���� = `world_layer_seed(seed, layer) ^ salt`,
   ��� salt = ������� ������� �� ��������� open-������� � ��� �� seed.
   ��� ������� salt = 0 > `world_generate(seed)` ���-�-��� �������.
2. ��������� � `Track` (����� ���� ����) ��, ��� DSL ����� ���� � ���� ���
   ������: ������� �������� � ���� ����� �������� (����� �������� � `gate { at }`).
3. ���� ����� ����� ��� ��������� ���������� (terrain mode/���������, kit,
   �������, ����): `world_location_current()` �� ����� ���������.
4. �������� ������� `ok` �� ����� ��������: ������� ����� `WorldGenContractError`
   (builder, gates, obs, sectors, route, route-range, bake, atlas), ����
   ����������� ������� �������� � �������� �������.
5. �������������� ���� �� ��� ��������; ������ � ��� ctest ������.

## [PROGRESS]

### �������� (`include/world/world_gen.h`, ���������)

- `world_location_layer_rng(seed, layer, salt)` � substream ���� � ����� �������.
- `world_location_stream_salt(loc)` = `hash(loc) ^ hash(loc_defaults(open, loc.seed))`
  (�������/������� 32 ���� FNV-1a64). ��� ���� �������, ����� ������� �����,
  ���������; ��� ������� ������ � ������������ ���� (�1.6 �����).
- `world_location_current()` � `const LocationDesc*` �� ����� `world_generate`
  (nullptr ����� [6]): ����� ����������, ������� ��� ����� � `Track`.
- `WorldLocApplied { PALETTE, GATE_STYLE, GATE_AT }` �
  `WorldGenContractError { BUILDER, GATES, OBS, SECTORS, ROUTE, ROUTE_RANGE, BAKE, ATLAS }`.
- `WorldGenStats`: `location_salt`, `location_applied`, `route_fits_profile`,
  `gates_over_budget`, `verts_over_budget`, `contract_errors`; `ok` ������
  ������ `contract_errors == 0`.

### ����������� (`src/world/world_gen.cpp`)

- ��� ���� [1]..[6] �������� `Rng32(world_layer_seed(loc.seed, layer) ^ salt)`:
  ������� ������ �� ������ ����, �� ���� ������� � ���� substream.
- ����� [1] � �� [2]..[5]: ������� ������� ������� > `Sector.palette`;
  `sector style` > ����� ����� �������� ����� �������� (������� ���� ��������
  �����������); `gate <type> { at s }` > ����� ���������� ����� �������� ��
  ������������� ����� (`constraints.track_length` ��� ����� ������� [1]).
- `ok` ���������: `builder.healthy()`, `gate_count == GATE_COUNT`,
  `obs_count <= OBSTACLE_COUNT`, `sector_count == SECTOR_COUNT`,
  `track_route_audit` (���������� ��������), `route_count/length` � �������
  ���� [1] (Open Space), `world_bake_result().ok`, ����� � ������ ��������
  �������� �� 1?1.
- `route_fits_profile` (������� ��������), `gates_over_budget` (`max_gates`)
  � `verts_over_budget` (`max_verts`) � ����������� � stats � ����, �� � `ok`
  (��. �����������).
- ���: ����� �� �����, verts/tris/quads/sections, overflow, applied/salt,
  gates/route/length, profile in/OUT, �������, ������� `CONTRACT ERROR`.

### ���� (`tests/test_location_assembly.cpp`)

- `world_generate(seed)` == `world_generate(loc_defaults(open)+seed)` ���-�-���;
  salt ������� 0; �������� ��� ������.
- ��� ������� (`open_dune`, `parking`, `stadium`): �������� ���������, ��������
  ������/�����������/�����/�����������, `gate_count == 100`, ��� overflow,
  ������� ������� � � ��������� `24..36` ����� / `300..450` �, �������� [6]
  �� �����, bake � ����� ��; hash ���� � bake ��������� �� ���� ��������.
- ���� ������� ������ � substream ������� �� ����� ���� (������ ����������
  �� �������� � �� ��������� ����� ������).
- �� �� seed, ������ ������� > ������ ���� � ������ ��� (��������� ������).

## [DONE]

| ������� | ������� | verts | route | �����, � | salt | track hash | bake hash |
|---|---|---|---|---|---|---|---|
| `open_dune.loc` | open | 192063 | 30 | 336.3 | `0x10903FC0` | `0x2FD46E63` | `0x78A21D07BCF6F58A` |
| `parking.loc` | garage | 193746 | 28 | 333.9 | `0xAE0E23F3` | `0xD1F741CA` | `0x49B5963A6986525A` |
| `stadium.loc` | stadium | 191568 | 29 | 324.8 | `0x91EDE957` | `0xE161C2F0` | `0x516865677ECD1C42` |

- `.\scripts\build_native.ps1` > exit 0; **ctest 42/42 passed** (������� �����
  `test_location_assembly`, `test_world`, `test_track`, `test_loc_dsl`,
  `test_loc_golden`, `test_open_layout`, `test_qa_regressions`).

### ����������� (�� � `ok`, ����� � stats/����)

- �����/��������� ��������, kit, ������� �������, ����, ������� ��� ���� ��
  �������� ������������ ����: ��� �������� ����� `world_location_current()`,
  �� ����������� � `terrain_gen.cpp`/`structures.cpp`/`texture_gen.cpp` �
  ���� 3d/3b/3e (A3-40�A3-51). ����������� �� ��������� �� ���.
- `route_fits_profile = 0` � parking: ���� [1] ������ Open Space-����������
  (333.9 � > 300 � ������� ������) �� A3-46.
- `verts_over_budget = 1` � ���� ���: ������� open-������ ~192�194k ������
  ������ `max_verts` ������� 150�190k; ������� ��������� ������� ������ �
  ����������� ����������� (A3-46/A3-50).
- �������� `height/size/angle/anchor` ����� �� �����������: ������� �
  ���������� ����� ����������� ���� [1], ����� ����� ����� `at`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/70
