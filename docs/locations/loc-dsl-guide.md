# `.loc` DSL Guide v1 — как писать локации

> **Кому:** ИИ-агентам и разработчикам, которые добавляют локации, не читая C++.
> **Статус:** схема 1; парсер, валидатор и lint реализованы (A3-30/A3-31) в `include/world/loc_dsl.h` и `src/world/loc_dsl.cpp`.
> **Источники истины:** `include/world/loc_dsl.h` (лимиты, коды ошибок), `docs/features/world-locations.md` §1 (спека эпика A9-09), `FPV_SIM_TECH_SPEC.md` §6.7 и Приложение K (пайплайн мира), ресерч `audit/2026-12-13_19-16-46/track-design-research.md` §8.
> **Примеры:** `locations/minimal.loc`, `locations/open_dune.loc`, `locations/parking.loc`, `locations/stadium.loc`.
> **Тесты:** `tests/test_loc_dsl.cpp` (ctest `test_loc_dsl`).

`.loc` — это **рецепт**, а не сохранённая сцена: seed + правила описывают мир, который генерируется заново и детерминированно. В файле нет бинарных ассетов (L-10), только текст. Один и тот же файл на всех платформах даёт один и тот же хэш (`loc_hash`, FNV-1a64).

---

## 0. За 5 шагов: новая локация глазами ИИ-агента

1. **Скопируй пример своего архетипа** (`open_dune.loc` / `parking.loc` / `stadium.loc`) в `locations/<имя>.loc` и переименуй `location "…"`.
2. **Выбери архетип**: `archetype open | garage | stadium` — он задаёт дефолты terrain/palette/lighting/kit/constraints. Явное всегда перекрывает дефолт.
3. **Опиши пространство**: `zone` (объёмы) → `rule` (что и где ставить) → `anchor` (точки для ворот/пропсов). Порядок объявления не важен: ссылки проверяются на валидации.
4. **Проложи трассу**: `route { start (x,y,z) heading deg  sector …  gate … }`. Секторы должны непрерывно покрывать `[0,1]`, ворота — идти по возрастанию `at`.
5. **Задай бюджеты** в `constraints` и проверь файл (§11). Ошибка всегда печатается как `файл:строка: причина`.

Минимальный валидный файл — всего 4 строки:

```
location "Minimal" {
  schema 1
}
```

Короткий каркас с трассой (всё остальное — дефолты `open`):

```
# Минимальная локация: только schema, остальное — дефолты open.
location "My Place" {
  schema 1
  seed 0xC0FFEE
  archetype open

  kit "open_rocks_v1"

  route {
    start (0, 0, 0.5) heading 0
  }
}
```

> **Главное правило:** если ключа нет в этом гайде или в `loc_dsl.h` — его нет в схеме 1. Неизвестный ключ валидатор отвергает с `файл:строка` и списком допустимых.

---

## 1. Формат файла и лексика

| Правило | Детали |
|---|---|
| Кодировка | UTF-8, расширение `.loc`. Кириллица допустима в комментариях и строках `"…"`, но не в идентификаторах. |
| Размер | ≤ 64 KiB (`LOC_FILE_MAX_BYTES`), иначе `CAPACITY`. |
| Комментарии | `#` до конца строки. |
| Исключение `#` | `#` + ровно 6 hex-цифр + разделитель (пробел, `{`, `}`, `,`, `[`, `]`, `(`, `)` или конец файла) — это **цвет** `#RRGGBB`, а не комментарий. |
| Идентификаторы | `[A-Za-z_][A-Za-z0-9_]*`: ключи, enum-значения, имена. Дефис и точка запрещены (`open-rocks` → ошибка; пиши `open_rocks`). |
| Числа | Десятичные: `12`, `-1.0`, `+2`, `0.5`, `1.5e-3`. Обязательна цифра до точки: `.5` невалидно. Целочисленные поля требуют точной записи без `.` и экспоненты. |
| Hex-числа | `0xC0FFEE`, `0X1F` — только без знака. Больше 32 бит → `RANGE` (без молчаливого обрезания). |
| Цвета | Ровно `#RRGGBB` (hex, регистр не важен). `0x8a7a52` цветом **не является** — это hex-число. |
| Строки | `"…"` в одну строку; `\"` не закрывает строку; в именах `\n` превращается в пробел, остальные escape-пары сохраняют второй символ. |
| Булевы | `0`/`1` или `true`/`false`, `on`/`off`. |
| Разделители | `{ } ( ) [ ] ,`. **Точка с запятой `;` не поддерживается** — это недопустимый символ. |
| Векторы | Три числа подряд: `pos 52 12 6`. В `start (…)` и `pin (…)` — в скобках, запятые необязательны. |
| Порядок | Ключи внутри блока можно писать в любом порядке; каждый ключ — не более одного раза (иначе `DUPLICATE`). |

**Ловушка с комментариями:** комментарий, начинающийся с 6 hex-цифр, будет прочитан как цвет. Плохо: `#FFFFFF фон неба`. Хорошо: `# небо: белый фон` или `# фон неба FFFFFF`.

---

## 2. Грамматика v1

Фактическая грамматика парсера (`loc_dsl.cpp`), а не намерение из ресерча:

```ebnf
file        = location EOF ;
location    = "location", name, "{", stmt*, "}" ;
name        = ident | string ;                    (* ≤ 47 символов *)

stmt        = "schema", int
            | "seed", (hex | int)
            | "archetype", ("open" | "garage" | "stadium")
            | "terrain", "{", terrain_kv*, "}"
            | "palette", "{", palette_kv*, "}"
            | "lighting", "{", lighting_kv*, "}"
            | "kit", name
            | "zone", name, "{", zone_kv*, "}"
            | "rule", name, "{", rule_kv*, "}"
            | "anchor", name, "{", anchor_kv*, "}"
            | "route", "{", route_item*, "}"
            | "constraints", "{", constraints_kv*, "}"
            | "pin", name, "(", num, [","], num, [","], num, ")" ;

route_item  = "start", "(", num, [","], num, [","], num, ")", "heading", num
            | "sector", name, "{", sector_kv*, "}"
            | "gate", name, "{", gate_kv*, "}" ;

terrain_kv  = "mode", ident | "cell", num | "height_max", num | "base", num
            | "corridor_flat_in", num | "corridor_flat_out", num
            | "floor_z", num | "ceiling_z", num ;
palette_kv  = ("ground"|"rock"|"track"|"accent"|"glow"|"sky"|"foliage"|"metal"), color
            | "fog", num ;
lighting_kv = "mode", ident | "key_dir", num, num, num
            | "key", num | "ambient", num | "fog_density", num ;

zone_kv     = ("rect", num, num, num, num) | ("circle", num, num, num) | ("ring", num, num)
            | "floor", num | "ceiling", num
            | "theme", name | "tag", name | "overlap", bool ;
rule_kv     = "kit", name | "count", int | "place", place | "zone", name
            | "grid", num, num | "jitter", num
            | "scale_min", num | "scale_max", num
            | "material", name | "cluster", num | "clearance", num ;
anchor_kv   = "pos", num, num, num | "normal", num, num, num | "up", bool ;
sector_kv   = "from", num | "to", num | "style", name | "palette", int ;
gate_kv     = "at", num | "height", num | "size", num, num
            | "angle", num | "anchor", name ;
constraints_kv = "corridor_clear", num | "gate_clear", num
            | "max_verts", int | "max_gates", int
            | "min_gate_spacing", num | "max_turn_deg", num | "climb_max_deg", num
            | "track_length", num ;

bool        = "0" | "1" | "true" | "false" | "on" | "off" ;
place       = "floor" | "ceiling" | "wall" | "grid" | "bay"
            | "stand" | "ridge" | "corner" | "track" | "platform" ;
hex         = "0x" hexdigit+ ;
int         = num ;                               (* целое, ≥ 0 *)
num         = ["+"|"-"], digit+, [".", digit*], [("e"|"E"), ["+"|"-"], digit+] ;
```

Замечания:

- `schema`, `seed`, `archetype`, `terrain`, `palette`, `lighting`, `kit`, `route`, `constraints` — одиночные секции (повтор → `DUPLICATE`).
- `zone`, `rule`, `anchor`, `pin` и элементы `route` (`start`/`sector`/`gate`) — повторяемые.
- `archetype` читается предварительным проходом: он применяет дефолты **независимо от того, где записан** в файле.
- Обязателен только `schema`. Всё остальное имеет дефолты, включая имя локации (по умолчанию — имя архетипа).

---

## 3. Справочник полей

Типы: `num` — число, `int` — целое ≥ 0, `enum` — идентификатор из списка, `bool` — 0/1, `name` — идентификатор или строка, `color` — `#RRGGBB`, `vec3` — три числа.
«Обяз.» — обязательность в схеме 1 (после дефолтов архетипа).
Колонка «Дефолт»: одно значение = одинаково для всех архетипов; `A · B · C` = `open · garage · stadium`.

### 3.1. Верхний уровень

| Ключ | Тип | Дефолт | Обяз. | Влияние на мир |
|---|---|---|---|---|
| `schema` | int | — (должно быть `1`) | **да** | Версия схемы. Нет → `REQUIRED`, не `1` → `SCHEMA`. |
| `seed` | hex/int | `0` | нет | Общий seed всех слоёв мира (CLI `--seed` перекрывает, A4-13). |
| `archetype` | enum `open`/`garage`/`stadium` | `open` | нет | Пресет дефолтов terrain/palette/lighting/kit/constraints и набор hero-элементов. |
| `kit` | name ≤ 31 | `open_rocks_v1` · `garage_concrete_v1` · `stadium_modular_v1` | нет | Каталог модулей для правил и декораций. |
| `terrain { … }` | блок | по архетипу | нет | Слой [2]: рельеф/плиты/чаша. |
| `palette { … }` | блок | по архетипу | нет | Слой [5] и декор [4]: цвета материалов, небо, туман. |
| `lighting { … }` | блок | по архетипу | нет | Сценарий света и туман в кадре. |
| `zone <имя> { … }` | блоки ≤ 16 | — | нет | Именованные объёмы-маски для размещения. |
| `rule <имя> { … }` | блоки ≤ 24 | — | нет | Правила размещения пропсов (A3-38). |
| `anchor <имя> { … }` | блоки ≤ 16 | — | нет | Именованные точки с нормалью для ворот/пропсов. |
| `route { … }` | блок | — | нет | Трасса: старт, секторы, ворота. |
| `constraints { … }` | блок | по архетипу | нет | Бюджеты и проверяемость. |
| `pin <имя> ( x y z )` | точки ≤ 16 | — | нет | Точная позиция-исключение (редко). |

### 3.2. `terrain` — профиль мира (читает слой [2], Agent 3d)

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `mode` | enum | `flat` · `heightfield` · `bowl` · `levels` | `heightfield` · `levels` · `bowl` | Профиль рельефа / плит. |
| `cell` | num | [0.25, 32] м | `2.0` | Шаг сетки высот. |
| `height_max` | num | [0, 200] м | `25` · `0` · `12` | Амплитуда рельефа. Для `levels` обязан быть `0`. |
| `base` | num | [-100, 100] м | `-1` · `0` · `0` | Базовая отметка рельефа. |
| `corridor_flat_in` | num | [0, 200] м | `10` · `2` · `8` | Радиус полностью плоской зоны у трассы. |
| `corridor_flat_out` | num | [0, 200] м | `20` · `4` · `14` | Радиус затухания; должен быть ≥ `corridor_flat_in` (если > 0). |
| `floor_z` | num | [-100, 100] м | `0` | Нижняя граница мира. |
| `ceiling_z` | num | [-100, 200] м | `30` · `3.2` · `24` | Верхняя граница; строго > `floor_z`. |

### 3.3. `palette` — цвета (читает слой [5], Agent 3e)

Все значения — `color`; `fog` — num [0,1].

| Ключ | open | garage | stadium | Смысл |
|---|---|---|---|---|
| `ground` | `#8a7a52` | `#4a4a4c` | `#3f7a2e` | Земля/газон/пол. |
| `rock` | `#6b5f4c` | `#555555` | `#8a8a8a` | Камень/бетон/трибуны. |
| `track` | `#a08a5e` | `#3c3c3e` | `#c02a2a` | Материал трассы. |
| `accent` | `#e8b23a` | `#ffcc33` | `#f0f0f0` | Фокус: разметка, ворота. |
| `glow` | `#ffd25a` | `#33ddff` | `#fff2b0` | Эмиссия/неон/прожекторы. |
| `sky` | `#7fa7c9` | `#101014` | `#1a2030` | Небо/фон/горизонт. |
| `foliage` | `#5c7a3a` | `#223322` | `#2e5a22` | Растительность. |
| `metal` | `#8c8c8c` | `#9a9a9a` | `#b0b0b0` | Металл, конструкции. |
| `fog` | `0.25` | `0.6` | `0.3` | Плотность тумана палитры, [0,1]. |

### 3.4. `lighting` — свет

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `mode` | enum | `outdoor_day` · `outdoor_dusk` · `interior` · `night_stadium` | `outdoor_day` · `interior` · `night_stadium` | Сценарий света. |
| `key_dir` | vec3 | не нулевой | `0.4 0.3 -0.85` · `0 0 -1` · `0 0.3 -0.95` | Направление основного света. Нулевой → `SEMANTIC`. |
| `key` | num | [0, 100] | `1.0` · `0.5` · `1.2` | Яркость основного света. |
| `ambient` | num | [0, 100] | `0.45` · `0.15` · `0.2` | Заливка. |
| `fog_density` | num | [0, 10] | `0` · `0.02` · `0.01` | Плотность тумана в кадре. |

### 3.5. `zone` — именованный объём

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `rect x0 y0 x1 y1` | 4 num | требует `x1 ≥ x0`, `y1 ≥ y0` | — | Прямоугольник в плане. |
| `circle x y r` | 3 num | `r > 0` | — | Круг. |
| `ring r0 r1` | 2 num | `0 ≤ r0 < r1` | — | Кольцо. |
| `floor` | num | [-1000, 1000] | `0` | Нижняя граница объёма. |
| `ceiling` | num | [-1000, 1000] | `0` | Верхняя граница; ≥ `floor`. |
| `theme` | name ≤ 31 | — | `""` | Стиль/палитра зоны (метка для слоёв). |
| `tag` | name ≤ 31 | — | `""` | Роль зоны (`spawn`, `ramp`, `parking`, …). |
| `overlap` | bool | — | `0` | `1` = пересечение с другими зонами разрешено. |

Ровно одна форма на зону: `rect`, `circle` и `ring` делят один слот, вторая форма → `DUPLICATE`. Имя зоны уникально (≤ 23 симв.). Зона должна лежать внутри мира: `floor ≥ terrain floor_z`, `ceiling ≤ terrain ceiling_z`. Вложенные зоны (например, стартовая площадка внутри бассейна) требуют явного `overlap 1`, иначе пересечение → `SEMANTIC`.

### 3.6. `rule` — правило размещения пропсов (A3-38)

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `kit` | name ≤ 23 | — | — | **Обязателен**: имя пропс-модуля. |
| `count` | int | [0, 400] | `1` | Сколько пропсов; сумма по всем правилам ≤ 400. |
| `place` | enum | `floor` · `ceiling` · `wall` · `grid` · `bay` · `stand` · `ridge` · `corner` · `track` · `platform` | `floor` | Якорь размещения (см. §6). |
| `zone` | name | — | `""` = вся арена | Маска-зона; зона должна существовать (порядок объявления не важен: ссылки разрешаются после разбора). |
| `grid dx dy` | 2 num | [0, 1000] | `0 0` | Шаг регулярной сетки для `place grid`. |
| `jitter` | num | [0, 1000] | `0` | Случайное смещение в пределах маски. |
| `scale_min` | num | [0.001, 1000] | `1.0` | Мин. масштаб; `scale_min ≤ scale_max`. |
| `scale_max` | num | [0.001, 1000] | `1.0` | Макс. масштаб. |
| `material` | enum | имена `WorldMaterial` (см. §3.12) | `""` = материал кита | Переопределение материала. |
| `cluster` | num | [0, 1000] | `0` | Радиус кластера (Poisson + cluster kernel). |
| `clearance` | num | [0, 1000] | `0` | Обязательный зазор вокруг пропса. |

### 3.7. `anchor` — точка с нормалью

| Ключ | Тип | Дефолт | Обяз. | Влияние |
|---|---|---|---|---|
| `pos` | vec3 | — | **да** | Позиция (метры). |
| `normal` | vec3 | `0 0 1` | нет | Нормаль; нулевая → `SEMANTIC`. |
| `up` | bool | `1` | нет | `1` = нормаль смотрит вверх. |

### 3.8. `route` — трасса

`route` может содержать только `start`, `sector` и `gate` (другое → `UNKNOWN_KEY`).

**`start (x, y, z) heading deg`** — один раз на локацию. Задаёт позицию спавна и направление. Ключевое слово `heading` и число после него обязательны; `heading` ∈ [-360, 360]. Нет `start`, но есть `gate` → `SEMANTIC`.

**`sector <имя> { … }`** (≤ 8, имена уникальны):

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `from` | num | [0,1] | `0` | Начало сектора по нормированной длине трассы. |
| `to` | num | [0,1] | `0` | Конец; `from < to`. Фактически `from`/`to` обязательны. |
| `style` | enum | тип ворот (§3.11) или `""` | `""` | Стиль сектора: одно из 13 имён ворот. |
| `palette` | int | -1…3 | `-1` = наследовать | Палитра сектора (3e); `-1` можно писать явно, `LOC_SECTOR_THEME_MAX = 4`. |

Семантика покрытия: если секторы есть, первый начинается с `0`, каждый следующий начинается там, где кончился предыдущий (±1e-4), последний кончается на `1`.

**`gate <тип> { … }`** (≤ 100, как `Track`):

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `at` | num | [0, 1e6] м | `0` | Позиция вдоль трассы; монотонно не убывает, дистанция до предыдущего ≥ `min_gate_spacing`; при заданном `track_length` — не больше него. |
| `height` | num | [0, 100] м | `1.5` | Высота центра проёма над полом; проём целиком в пределах `floor_z..ceiling_z` мира. |
| `size w h` | 2 num | [0.01, 100] м | `2.0 2.0` | Габариты проёма. |
| `angle` | num | [-90, 90]° | `0` | Наклон: только для `dive`, 20–40°; другим типам нельзя. |
| `anchor` | name | — | `""` | Привязка к якорю; неизвестный якорь → `SEMANTIC`. Якорь может быть объявлен и после `route` (проверка на валидации). |

### 3.9. `pin` — точная точка

`pin <имя> ( x, y, z )`, имя уникально ≤ 23 симв., координаты конечны, ≤ 16 точек. Зарезервировано для редких исключений; в схеме 1 хранится в описании и не участвует в генерации мира.

### 3.10. `constraints` — бюджеты и проверки

| Ключ | Тип | Диапазон | Дефолт | Влияние |
|---|---|---|---|---|
| `corridor_clear` | num | [0, 100] | `2.0` | Мин. зазор коридора трассы. |
| `gate_clear` | num | [0, 100] | `4.0` | Мин. зазор ворот. |
| `max_verts` | int | [1, 200000] | `180000` | Бюджет вершин (`MAX_VERTS` = 200 000). |
| `max_gates` | int | [0, 100] | `36` · `30` · `34` | Лимит ворот; `gate_count > max_gates` → `SEMANTIC`. |
| `min_gate_spacing` | num | [0, 500] | `8` | Мин. дистанция между соседними воротами (действует по умолчанию 8 м!). |
| `max_turn_deg` | num | [0, 180] | `70` · `90` · `90` | Макс. поворот между воротами. |
| `climb_max_deg` | num | [0, 90] | `30` · `25` · `35` | Макс. угол набора высоты. |
| `track_length` | num | [0, 100000] | `0` = неизвестна | Длина трассы, м: `gate.at ≤ track_length`; задай для проверки маршрута. |

### 3.11. Каталог ворот (13 типов схемы 1)

Валидатор проверяет только имя типа; геометрия, маски и материалы реализуются в A3-33 (см. `docs/features/world-locations.md` §3).

| Тип в DSL | Класс | Проём Ш×В | Маска | Где применять |
|---|---|---|---|---|
| `square` | Square race | 1.52×1.52 м | rect | универсально |
| `champ` | Championship | 2.13×1.83 м | rect | стадион, поле |
| `hex` | Hex | 2.0 м апофема | hex | flow, высотные |
| `ring` | Ring | 2.0–2.5 м ⌀ | ellipse | sweepers |
| `arch` | Arch | 1.07×0.6 м | rect + верх-дуга | паркинг, зал |
| `lite` | Lite glowing | 0.48×0.48 м | rect/ellipse | индор, ночь |
| `micro` | Micro | 1.02×1.22 м | rect | индор |
| `dive` | Dive | как square, наклон 20–40° | rect | finale |
| `launch` | Launch | вход снизу, выход вверх | rect | старт/тоннель |
| `flags` | Flags/slalom | нет проёма, плоскость | plane | разметка линии |
| `start` | Start/finish | 3.0×2.4 м+ | rect + timing | старт |
| `ladder` | Ladder/tower/double | составной из square | multi-rect | стадион |
| `check` | Invisible checkpoint | любые | rect/plane | на пропсах |

### 3.12. Каталог китов

| Где | Значение | Статус |
|---|---|---|
| `kit` верхнего уровня | `open_rocks_v1`, `garage_concrete_v1`, `stadium_modular_v1` | Реестр закрыт: неизвестное имя → `ENUM` (`loc_kit_name`, дефолты архетипов). |
| `rule kit` | свободный идентификатор ≤ 23 симв. | Каталог пропс-китов создают A3-41 (open), A3-45 (parking), A3-49 (stadium). Имена **не проверяются по реестру** (пользовательские киты): опечатка не будет поймана. |
| `rule material` | имя `WorldMaterial`: `ground`, `ground_rock`, `track`, `concrete`, `brick`, `metal`, `gate`, `gate_flag`, `tunnel`, `obstacle`, `rock`, `wood`, `foliage`, `drone`, `marker`, `hazard` | Проверяется по реестру 3e → иначе `ENUM`. |
| `zone theme` / `zone tag` | свободная метка ≤ 31 симв. | Пользовательские теги: не проверяются, читаются слоями как подсказки. |
| Примеры имён в `locations/*.loc` | `rock_cluster`, `desert_shrub`, `track_post`, `column_square`, `car_sedan`, `neon_lamp`, `vent_duct`, `stand_block`, `floodlight`, `ad_board`, `flag_pole` | Декларативные: реализация в задачах китов A3-41/45/49. |

### 3.13. Жёсткие лимиты

| Параметр | Лимит | Константа |
|---|---|---|
| Размер файла | 64 KiB | `LOC_FILE_MAX_BYTES` |
| Имя локации | 47 символов | `LOC_NAME_MAX` |
| `kit` верхнего уровня | 31 символ | `LOC_KIT_MAX` |
| Имена zone/rule/anchor/pin/sector/style/тип ворот | 23 символа | `LOC_IDENT_MAX` |
| `theme`/`tag` | 31 символ | `LOC_TAG_MAX` |
| Зон | 16 | `LOC_MAX_ZONES` |
| Правил | 24 | `LOC_MAX_RULES` |
| Якорей | 16 | `LOC_MAX_ANCHORS` |
| Секторов | 8 | `LOC_MAX_SECTORS` |
| Ворот | 100 (парсер) / 100 (`Track`) / `max_gates` | `LOC_MAX_GATES` |
| `pin` | 16 | `LOC_MAX_PINS` |
| Пропсов суммарно | 400 | `LOC_RULE_COUNT_MAX` |
| Палитр сектора | 4 | `LOC_SECTOR_THEME_MAX` |
| Lint-сообщений | 32 | `LOC_MAX_LINT` |

---

## 4. Дефолты архетипов

`archetype` применяет пресет до разбора секций. Всё, что отличается от общего набора:

| Поле | `open` | `garage` | `stadium` |
|---|---|---|---|
| `terrain mode` | `heightfield` | `levels` | `bowl` |
| `terrain height_max` | 25 | 0 | 12 |
| `terrain base` | -1 | 0 | 0 |
| `corridor_flat_in/out` | 10 / 20 | 2 / 4 | 8 / 14 |
| `floor_z` / `ceiling_z` | 0 / 30 | 0 / 3.2 | 0 / 24 |
| `lighting mode` | `outdoor_day` | `interior` | `night_stadium` |
| `key_dir` | `0.4 0.3 -0.85` | `0 0 -1` | `0 0.3 -0.95` |
| `key` / `ambient` | 1.0 / 0.45 | 0.5 / 0.15 | 1.2 / 0.2 |
| `fog_density` | 0 | 0.02 | 0.01 |
| `kit` | `open_rocks_v1` | `garage_concrete_v1` | `stadium_modular_v1` |
| `max_gates` | 36 | 30 | 34 |
| `max_turn_deg` | 70 | 90 | 90 |
| `climb_max_deg` | 30 | 25 | 35 |

Одинаково у всех: `schema 1`, `seed 0`, `cell 2`, `floor_z 0`, `corridor_clear 2`, `gate_clear 4`, `max_verts 180000`, `min_gate_spacing 8`. Имя локации по умолчанию = имя архетипа (`open`/`garage`/`stadium`). Палитры — в §3.3.

---

## 5. Четыре примера построчно

### 5.1. `locations/minimal.loc` — минимальный валидный файл

```
1  # Минимальная валидная локация: только schema, остальное — дефолты open.
2  location "Minimal" {
3    schema 1
4  }
```

| Строка | Разбор |
|---|---|
| 1 | Комментарий до конца строки. |
| 2 | `location` + строка `"Minimal"` + `{`. `archetype` не задан → предпроход не находит его → `loc_defaults(open)`. Имя `Minimal` перекрывает дефолтное `open`. |
| 3 | Обязательная версия схемы. |
| 4 | Конец файла после `}`. |

Результат: все дефолты `open`, ворот нет. Валидно; lint предупредит «в route нет ворот».

### 5.2. `locations/open_dune.loc` — Open Space

```
1  # Open Space «Dune Basin»: открытая песчаная котловина, хребты-обрамление,
2  # трасса по дну. Archetype задаёт дефолты, явные секции их перекрывают.
3  location "Dune Basin" {
4    schema 1
5    seed 0xC0FFEE
6    archetype open
7
8    terrain  { mode heightfield cell 2.0 height_max 25 base -1.0 corridor_flat_in 10 corridor_flat_out 20 }
9    palette  { ground #8a7a52 rock #6b5f4c track #a08a5e accent #e8b23a glow #ffd25a sky #7fa7c9 fog 0.25 }
10   lighting { mode outdoor_day key_dir 0.4 0.3 -0.85 key 1.0 ambient 0.45 }
11
12   kit "open_rocks_v1"
13
14   # Именованные объёмы: всё размещение привязано к зонам, не к шуму.
15   zone basin { circle 0 0 70 floor 0 ceiling 30 theme desert }
16   zone start { circle 0 0 10 floor 0 ceiling 30 tag spawn overlap 1 }
17
18   # Правила пропсов: kit + count + place + zone. Никаких «просто кубов».
19   rule rocks   { kit rock_cluster count 40 place ridge zone basin clearance 4.0 }
20   rule shrubs  { kit desert_shrub count 30 place floor zone basin cluster 6.0 }
21   rule markers { kit track_post   count 24 place track zone basin }
22
23   # Якорь для dive-ворот с обрыва.
24   anchor mesa_a { pos 52 12 6 normal -0.6 0.8 0 up 1 }
25
26   route {
27     start (0, 0, 0.5) heading 0
28     sector "start" { from 0.00 to 0.20 style square }
29     sector "flow"  { from 0.20 to 0.55 style hex }
30     sector "tech"  { from 0.55 to 0.80 style lite }
31     sector "final" { from 0.80 to 1.00 style dive }
32     gate square { at 12  height 1.6 size 2.4 2.2 }
33     gate hex    { at 40  height 3.2 size 2.6 2.6 }
34     gate lite   { at 90  height 1.2 size 1.2 1.2 }
35     gate dive   { at 140 height 5.0 size 2.4 2.2 angle 30 anchor mesa_a }
36   }
37
38   constraints { corridor_clear 2.0 gate_clear 4.0 max_verts 180000 max_gates 36 track_length 420 }
39 }
```

| Строка | Разбор |
|---|---|
| 3 | Имя `"Dune Basin"` (строка), открытие блока. |
| 4 | `schema 1`. |
| 5 | `seed 0xC0FFEE` — hex-токен, seed = 12 648 430. |
| 6 | `archetype open` — предпроход применяет дефолты open ещё до разбора; здесь они совпадают с дефолтом. |
| 8 | `terrain`: все ключи, кроме `floor_z`/`ceiling_z`, заданы явно (они остаются 0/30). `heightfield`, сетка 2 м, амплитуда 25 м, база −1 м, плоский коридор 10 м с затуханием до 20 м. |
| 9 | `palette`: 7 значений; `foliage`/`metal` не заданы → дефолты `#5c7a3a`/`#8c8c8c`. |
| 10 | `lighting`: `fog_density` не задан → 0. |
| 12 | `kit` — строка; совпадает с дефолтом open. |
| 15 | `zone basin`: `circle x=0 y=0 r=70`, объём `floor 0 … ceiling 30`, тема `desert`; `tag` пуст, `overlap 0`. |
| 16 | `zone start`: круг r=10, тег `spawn`; вложена в `basin` → `overlap 1`. |
| 19 | `rule rocks`: 40 скальных кластеров, якорь `ridge`, маска `basin`, зазор 4 м. |
| 20 | `rule shrubs`: 30 кустов на `floor` в `basin`, кластер 6 м. |
| 21 | `rule markers`: 24 столбика на `track` в `basin`; `count` явно. |
| 24 | `anchor mesa_a`: точка (52, 12, 6), нормаль (−0.6, 0.8, 0), `up 1`. |
| 27 | `start`: спавн (0, 0, 0.5), курс 0°. Запятые в скобках допустимы и необязательны. |
| 28–31 | 4 сектора: 0–0.2, 0.2–0.55, 0.55–0.8, 0.8–1.0 — непрерывно покрывают [0,1]. `style` — свободные метки. |
| 32–35 | 4 ворот: `at` 12/40/90/140 (монотонно, зазоры 28/50/50 ≥ 8), высоты 1.6/3.2/1.2/5.0, размеры проёма, у dive `angle 30` и `anchor mesa_a`. |
| 38 | `constraints`: 4 ключа; остальные — дефолты (в т.ч. `min_gate_spacing 8`, `max_turn_deg 70`, `climb_max_deg 30`). |

### 5.3. `locations/parking.loc` — Underground Parking

```
1  # Underground Parking «Sublevel B»: бетонные уровни, сетка колонн, неон.
2  location "Sublevel B" {
3    schema 1
4    seed 0x006A2E01
5    archetype garage
6
7    terrain  { mode levels cell 2.0 floor_z 0 ceiling_z 6.4 corridor_flat_in 2 corridor_flat_out 4 }
8    palette  { ground #4a4a4c rock #555555 track #3c3c3e accent #ffcc33 glow #33ddff sky #101014 fog 0.6 metal #9a9a9a }
9    lighting { mode interior key_dir 0 0 -1 key 0.5 ambient 0.15 fog_density 0.02 }
10
11   kit "garage_concrete_v1"
12
13   zone hall  { rect -40 -30 40 30 floor 0 ceiling 3.2 theme concrete }
14   zone ramp  { rect 40 -6 52 6 floor 0 ceiling 6.4 theme concrete tag ramp }
15   zone bay_a { rect -40 -30 -24 -18 floor 0 ceiling 3.2 tag parking overlap 1 }
16
17   # Колонны строго по сетке 8 м; машины только в bay-паттернах; лампы на потолке.
18   rule columns { kit column_square count 120 place grid zone hall grid 8 8 clearance 1.2 }
19   rule cars    { kit car_sedan     count 24  place bay zone bay_a scale_min 0.9 scale_max 1.1 }
20   rule lamps   { kit neon_lamp     count 40  place ceiling zone hall cluster 4.0 }
21   rule vents   { kit vent_duct     count 16  place ceiling zone hall clearance 0.5 }
22
23   anchor ramp_top  { pos 46 0 3.2 normal 0 0 1 up 1 }
24   anchor gate_lamp { pos -30 0 2.4 normal 1 0 0 up 0 }
25
26   route {
27     start (0, 0, 1.2) heading 90
28     sector "entry" { from 0.00 to 0.30 style lite }
29     sector "bays"  { from 0.30 to 0.70 style square }
30     sector "ramp"  { from 0.70 to 1.00 style ring }
31     gate lite   { at 8   height 1.2 size 0.6 0.6 }
32     gate square { at 30  height 1.4 size 1.6 1.6 }
33     gate ring   { at 60  height 1.6 size 2.0 2.0 }
34     gate arch   { at 90  height 1.0 size 1.1 0.6 anchor gate_lamp }
35     gate launch { at 120 height 1.0 size 1.6 1.6 anchor ramp_top }
36   }
37
38   constraints { corridor_clear 1.5 gate_clear 2.5 max_verts 150000 max_gates 30 min_gate_spacing 6 max_turn_deg 90 climb_max_deg 25 track_length 280 }
39 }
```

| Строка | Разбор |
|---|---|
| 4 | Hex-seed; крупные значения лучше писать hex'ом (см. §10). |
| 5 | Дефолты garage: `levels`, потолок 3.2, `interior`, kit паркинга. |
| 7 | `height_max`/`base` не заданы → 0/0 (дефолты garage). `levels` требует `height_max 0`. |
| 8 | 8 цветов; `foliage` не задан → дефолт garage `#223322`. |
| 9 | `interior`, свет сверху вниз, `fog_density 0.02`. |
| 13 | `hall`: прямоугольник −40..40 × −30..30, высота 0..3.2. |
| 14 | `ramp`: пандус 40..52 × −6..6, потолок 6.4; `terrain ceiling_z` тоже 6.4, иначе зона вышла бы за мир (§10). |
| 15 | `bay_a`: парковочные места −40..−24 × −30..−18; внутри `hall` → `overlap 1`. |
| 18 | Колонны: 120 шт. по сетке 8×8 м в `hall`, зазор 1.2 м. |
| 19 | Машины: 24 шт., якорь `bay`, только в `bay_a`, масштаб 0.9–1.1. |
| 20 | Лампы: 40 шт. на потолок `hall`, кластер 4 м. |
| 21 | Вентиляция: 16 шт. на потолок, зазор 0.5 м. Сумма пропсов 200 ≤ 400. |
| 23 | `ramp_top`: нормаль вверх, `up 1`. |
| 24 | `gate_lamp`: нормаль горизонтальная (+X), `up 0`. |
| 27 | Спавн на высоте 1.2 м, курс 90°. |
| 28–30 | Секторы покрывают [0,1] без разрывов. |
| 31–35 | 5 ворот: зазоры 22/30/30/30 ≥ `min_gate_spacing 6`; `arch`/`launch` привязаны к якорям. |
| 38 | Явные бюджеты: коридор 1.5, ворота 2.5, 150k вершин, 30 ворот, spacing 6, turn 90, climb 25. |

### 5.4. `locations/stadium.loc` — Stadium

```
1  # Stadium «Night Bowl»: чаша с трибунами, 4 прожектора, вертикальная трасса
2  # поле → ярусы → dive обратно на поле.
3  location "Night Bowl" {
4    schema 1
5    seed 0x0057AD10
6    archetype stadium
7
8    terrain  { mode bowl cell 2.0 height_max 12 base 0 corridor_flat_in 8 corridor_flat_out 14 floor_z 0 ceiling_z 24 }
9    palette  { ground #3f7a2e rock #8a8a8a track #c02a2a accent #f0f0f0 glow #fff2b0 sky #1a2030 fog 0.3 foliage #2e5a22 }
10   lighting { mode night_stadium key_dir 0 0.3 -0.95 key 1.2 ambient 0.2 fog_density 0.01 }
11
12   kit "stadium_modular_v1"
13
14   zone pitch  { rect -50 -30 50 30 floor 0 ceiling 24 theme grass }
15   zone stands { ring 50 70 floor 0 ceiling 18 theme concrete overlap 1 }
16   zone tunnel { rect -8 -44 8 -30 floor 0 ceiling 3.0 tag launch }
17
18   rule seats  { kit stand_block count 200 place stand  zone stands }
19   rule lights { kit floodlight  count 4   place corner zone stands clearance 6.0 }
20   rule boards { kit ad_board    count 24  place wall   zone pitch clearance 1.0 }
21   rule flags  { kit flag_pole   count 12  place floor  zone pitch }
22
23   # Табло — hero-элемент; тоннель — точка launch/check.
24   anchor scoreboard  { pos 0 55 14 normal 0 -1 0 up 0 }
25   anchor tunnel_exit { pos 0 -30 1.5 normal 0 1 0 up 1 }
26
27   route {
28     start (0, -25, 1.0) heading 0
29     sector "field"  { from 0.00 to 0.35 style start }
30     sector "climb"  { from 0.35 to 0.65 style hex }
31     sector "stands" { from 0.65 to 0.85 style ladder }
32     sector "dive"   { from 0.85 to 1.00 style dive }
33     gate start  { at 5   height 1.2  size 3.0 2.4 }
34     gate hex    { at 50  height 4.0  size 2.0 2.0 }
35     gate ladder { at 90  height 8.0  size 2.0 2.0 anchor scoreboard }
36     gate dive   { at 130 height 10.0 size 2.4 2.2 angle 35 }
37     gate check  { at 160 height 2.0  size 4.0 4.0 anchor tunnel_exit }
38   }
39
40   constraints { corridor_clear 2.0 gate_clear 5.0 max_verts 190000 max_gates 34 min_gate_spacing 8 max_turn_deg 90 climb_max_deg 35 track_length 360 }
41 }
```

| Строка | Разбор |
|---|---|
| 5 | Hex-seed. |
| 6 | Дефолты stadium: чаша, ночной свет, kit стадиона. |
| 8 | `bowl`: чаша, амплитуда 12 м, плоский коридор 8/14, потолок 24. |
| 9 | `metal` не задан → дефолт stadium `#b0b0b0`. |
| 10 | `night_stadium`, свет почти сверху (−Z), туман 0.01. |
| 14 | Поле: −50..50 × −30..30, высота до 24. |
| 15 | Трибуны: кольцо r 50..70, высота 0..18; перекрывается с полем → `overlap 1`. |
| 16 | Тоннель: 8×14 м коридор у края поля, тег `launch`. |
| 18 | 200 блоков трибун на якорь `stand` в кольце трибун. |
| 19 | 4 прожектора по углам (`corner`) трибун, зазор 6 м. |
| 20 | 24 рекламных щита на `wall` поля. |
| 21 | 12 флагштоков на `floor` поля. Сумма 240 пропсов. |
| 24 | Табло: точка (0, 55, 14), нормаль (0, −1, 0) смотрит на поле, `up 0`. |
| 25 | Выход тоннеля: нормаль наружу (+Y), `up 1`. |
| 28 | Спавн (0, −25, 1.0), курс 0°. |
| 29–32 | Секторы 0–0.35/0.35–0.65/0.65–0.85/0.85–1.0. |
| 33–37 | 5 ворот по возрастанию `at` 5/50/90/130/160 (зазоры 45/40/40/30 ≥ 8): start → hex → ladder (у табло) → dive 35° → check (у тоннеля). |
| 40 | Бюджеты стадиона: ворота 5 м, 190k вершин, 34 ворот, climb 35. |

---

## 6. Рецепты по архетипам

Общее для всех: `schema 1`; один seed; каждый пропс из правила с якорем и маской; коридор трассы свободен; hero-лендмарк обязателен. Архетип задаёт дефолты, файл их уточняет.

### 6.1. Open Space (`open`)

**Ощущение:** большая пустота + один акцент; ведущие линии — хребты и сухое русло; три плана: foreground rocks / midground track / background mountains.

**Что менять в первую очередь:**

| Что | Рекомендация |
|---|---|
| `terrain` | `heightfield`; `height_max` 20–40; `corridor_flat_in/out` 10/20; плоская стартовая площадка |
| `palette` | тёплый грунт + зелёный + серый камень + голубое небо; `fog` 0.2–0.35 |
| `lighting` | `outdoor_day` или `outdoor_dusk`; `key_dir` сбоку, чтобы читались хребты |
| `kit` | `open_rocks_v1` |
| `zone` | `basin` (circle/ring), `start` с `tag spawn`; зоны под каждую функцию |
| `rule place` | `ridge` (скалы), `floor` (кусты), `track` (маркеры), `platform` (меса) |
| `gate` | `square`/`hex`/`ring`/`arch`; флаги на старте; `dive` с обрыва; `check` на герое |
| `constraints` | `max_turn_deg` 70, `climb_max_deg` 30 (дефолты) |

**Каркас:**

```
location "My Open" {
  schema 1
  seed 0xC0FFEE
  archetype open

  terrain  { mode heightfield cell 2.0 height_max 25 base -1 corridor_flat_in 10 corridor_flat_out 20 }
  palette  { ground #8a7a52 rock #6b5f4c track #a08a5e accent #e8b23a glow #ffd25a sky #7fa7c9 fog 0.25 }
  lighting { mode outdoor_day key_dir 0.4 0.3 -0.85 key 1.0 ambient 0.45 }

  kit "open_rocks_v1"

  zone arena { circle 0 0 70 floor 0 ceiling 30 theme desert }
  zone start { circle 0 0 10 floor 0 ceiling 30 tag spawn overlap 1 }

  rule rocks   { kit rock_cluster count 40 place ridge zone arena clearance 4.0 }
  rule shrubs  { kit desert_shrub count 30 place floor zone arena cluster 6.0 }
  rule markers { kit track_post   count 24 place track zone arena }

  anchor mesa_a { pos 52 12 6 normal -0.6 0.8 0 up 1 }

  route {
    start (0, 0, 0.5) heading 0
    sector "start" { from 0.00 to 0.20 style square }
    sector "flow"  { from 0.20 to 0.60 style hex }
    sector "final" { from 0.60 to 1.00 style dive }
    gate square { at 12  height 1.6 size 2.4 2.2 }
    gate hex    { at 40  height 3.2 size 2.6 2.6 }
    gate dive   { at 120 height 5.0 size 2.4 2.2 angle 30 anchor mesa_a }
  }

  constraints { corridor_clear 2.0 gate_clear 4.0 max_verts 180000 max_gates 36 track_length 420 }
}
```

**Запрещено:** равномерно рассыпанные кубы/камни; деревья в коридоре; «шумный fbm» без хребтов; висящие камни; ворота в склоне.

### 6.2. Underground Parking (`garage`)

**Ощущение:** низкий потолок = компрессия; сильные перспективные линии; чередование «зал/щель»; световые пулы как чекпоинты.

**Что менять:**

| Что | Рекомендация |
|---|---|
| `terrain` | `levels`; `height_max 0`; этаж `ceiling_z` 3.0–3.5; рампы |
| `palette` | серый бетон + неон + hazard-жёлтый; `fog` 0.4–0.7 |
| `lighting` | `interior`; `key` 0.4–0.6, `ambient` 0.1–0.2, `fog_density` 0.01–0.03 |
| `kit` | `garage_concrete_v1` |
| `zone` | `hall`, `ramp` (`tag ramp`), `bay_*` (`tag parking`), `tunnel` |
| `rule place` | `grid` (колонны 8×8), `bay` (машины), `ceiling` (лампы/вентиляция), `wall` (знаки) |
| `gate` | `lite`, `square`, `ring`, `arch`, `launch` с рампы |
| `constraints` | `max_turn_deg 90`, `climb_max_deg 25`, `min_gate_spacing` 6–8 |

**Правила:** машины только в bay-паттернах и одного масштаба; тёмный угол только с лампой; ворота не торчат из потолка; разные высоты потолка только со стыками.

**Запрещено:** случайные кубы; машины поперёк проезда или в воздухе; ворота в потолке; непроницаемая тьма без света.

### 6.3. Stadium (`stadium`)

**Ощущение:** осевая симметрия чаши, сломанная одним hero-элементом (табло/башня); поле = негативное пространство; вертикальная трасса поле → ярусы → dive.

**Что менять:**

| Что | Рекомендация |
|---|---|
| `terrain` | `bowl`; высота трибун 10–18; потолок 20–30 |
| `palette` | газон/бетон/красный акцент/белый свет; `fog` 0.2–0.35 |
| `lighting` | `night_stadium`; `key_dir` почти сверху; `key` 1.0–1.3 |
| `kit` | `stadium_modular_v1` |
| `zone` | `pitch` (rect), `stands` (ring), `tunnel` (`tag launch`) |
| `rule place` | `stand` (трибуны), `corner` (прожекторы), `wall` (щиты), `floor` (флаги) |
| `gate` | `start` на поле, `square`/`hex` на поле, `ladder` у табло, `dive` с яруса, `launch` из тоннеля, `check` на выходе |
| `constraints` | `gate_clear` 4–5, `climb_max_deg` 35, `max_gates` 34 |

**Правила:** трасса использует поле и ярусы; gate-поток из тоннеля на поле и обратно; ночной режим с прожекторами; табло не загораживать.

**Запрещено:** трибуны внутри поля; висящие кресла; одинаковые ряды без проходов; случайные кубы на поле.

---

## 7. Правила красоты («без случайного скаттера»)

Источник: `docs/features/world-locations.md` §6, ТЗ §6.7, ресерч §8.

| Правило | Как проверить |
|---|---|
| Всё стоит на поверхности | `z ≈ world_height_at(x,y)` или плита/потолок |
| Нет пересечений | OBB-OBB (`obb2_overlap`) |
| Коридор трассы свободен | расстояние до сплайна ≥ `gate_clear + margin` |
| Ворота не в стене/склоне | уклон < 15°, клиренс в плоскости и по нормали |
| Пропсы не перекрывают следующий ворот | рейкаст ворот-в-ворота |
| Плотность по маске | `density_mask(x,y)` из зоны/склона/расстояния |
| Кластеры | Poisson-диск + cluster kernel |
| Палитра сектора | материал из палитры сектора |
| Масштаб согласован | высота ограничена зоной (паркинг: потолок) |

- **Иерархия 1-3-9:** 1 hero, 3 supporting, ~9 filler на обозримую область; остальное режется. Плотность растёт к краям арены и падает у трассы (коридор ≥ 2 диаметров ворот).
- **Негативное пространство:** 40–60 % кадра «тихие».
- **Повторение с вариацией:** модуль × 3–5 вариантов × поворот/масштаб в допустимых пределах (иначе kit fatigue).
- **Палитра:** dominant + secondary + один accent; accent только на трассе/воротах; проверка в grayscale.
- **Якоря:** `place` из фиксированного списка; rng выбирает только вариант внутри правила, а не место «где попало».

---

## 8. Каталог ошибок валидатора (`LocErrorCode`)

Формат вывода: `loc_error_string` → `файл:строка: сообщение` (колонка хранится в `LocError`, но не печатается). Код можно получить машинно: `loc_error_code_name(code)`.

| Код | Когда возникает | Пример сообщения | Как починить |
|---|---|---|---|
| `IO` | Файл не открылся, путь пуст | `locations/x.loc: не удалось открыть файл` | Проверь путь и имя файла. |
| `SYNTAX` | Недопустимый символ, плохое число, незакрытая строка | `недопустимый символ ';'`; `незакрытая строка` | Убери `;`; закрой кавычку; число начинай с цифры (`0.5`, не `.5`). |
| `UNEXPECTED` | Неожиданный токен: не тот тип значения, лишний текст | `ожидалось число для 'cell'`; `лишний текст после '}'` | Сверь тип значения по §3; после финальной `}` не должно быть текста. |
| `UNKNOWN_KEY` | Опечатка ключа/блока/элемента route | `неизвестный ключ 'hieght_max' в блоке terrain (допустимо: …)` | Возьми ключ из списка в сообщении. |
| `DUPLICATE` | Ключ дважды в блоке; две секции; две зоны/правила/якоря/pin/сектора с одним именем; две формы зоны | `дубль секции 'terrain'`; `дубль имени зоны 'hall'` | Удали повтор; у зоны ровно одна форма. |
| `RANGE` | Число вне диапазона; слишком длинное имя | `'cell' вне диапазона [0.25, 32]: 0.1` | Подставь значение из диапазона §3. |
| `ENUM` | Недопустимое enum-значение | `недопустимое значение 'mountain' для 'mode' (допустимо: flat, heightfield, bowl, levels)` | Используй одно из перечисленных. |
| `REQUIRED` | Нет `schema`; у зоны нет формы; у правила нет `kit`; у якоря нет `pos` | `обязательное поле 'schema' не задано` | Добавь обязательное поле. |
| `SCHEMA` | Версия схемы не поддерживается | `неподдерживаемая версия схемы 2 (поддерживается 1)` | Пиши `schema 1`. |
| `TRUNCATED` | Неожиданный конец файла | `неожиданный конец файла: ожидалось '}' в конце location` | Закрой все `{`; проверь пустой файл. |
| `CAPACITY` | Превышен лимит массива или размера файла | `превышен лимит зон: 16` | Укрупни зоны, объедини правила; файл ≤ 64 KiB. |
| `SEMANTIC` | Внутреннее противоречие или битая ссылка | см. ниже | Исправь связку значений. |

Частые `SEMANTIC`:

| Сообщение | Причина | Починка |
|---|---|---|
| `сектор 'x': from (0.2) должен быть меньше to (0.2)` | `from`/`to` не заданы или перепутаны | Задай оба, `from < to`. |
| `секторы должны начинаться с from 0` | Первый сектор не с 0 | Начни с 0.00. |
| `разрыв секторов: …` | Секторы не стыкуются | Сделай `to` предыдущего = `from` следующего. |
| `секторы должны покрывать [0,1]` | Последний `to` ≠ 1 | Закончи на 1.00. |
| `ворота заданы, но нет 'start' в route` | Есть `gate`, но нет `start` | Добавь `start (x,y,z) heading deg`. |
| `ворота 'hex': at 50 меньше предыдущего 60 (должны быть монотонны)` | Порядок `at` | Переупорядочь ворота по возрастанию. |
| `ворота 'lite': дистанция 4 меньше min_gate_spacing 8` | Слишком близко (дефолт 8 м!) | Раздвинь или уменьши `min_gate_spacing` в `constraints`. |
| `ворот 40 больше max_gates 36` | Много ворот | Уменьши `gate_count` или подними `max_gates`. |
| `правило 'x' ссылается на неизвестную зону 'y'` | Зона объявлена **после** правила или не существует | Объяви зону выше правила; проверь имя. |
| `ворота 'dive' ссылаются на неизвестный якорь 'm'` | Опечатка/нет якоря | Добавь `anchor m { pos … }` (можно после route). |
| `ceiling_z (0) должен быть больше floor_z (0)` | Потолок ≤ пола | Подними `ceiling_z`. |
| `corridor_flat_in (30) больше corridor_flat_out (20)` | Перепутаны радиусы | `in ≤ out`. |
| `terrain mode levels не использует height_max` | `levels` + `height_max > 0` | Убери `height_max` или поставь 0. |
| `якорь 'a': нулевая нормаль` | `normal 0 0 0` | Задай ненулевой вектор. |
| `lighting key_dir нулевой/нечисловой` | `key_dir 0 0 0` | Задай направление. |
| `правило 'x': нужно 0 < scale_min <= scale_max` | Перепутаны масштабы | `scale_min ≤ scale_max`. |
| `зона 'x': rect требует x1 >= x0 и y1 >= y0` | Углы в обратном порядке | Упорядочь координаты. |
| `дубль имени сектора 'x'` | Два `sector` с одним именем | Переименуй сектор. |
| `зона 'b' пересекается с 'a' (разреши явно: overlap 1)` | Зоны перекрываются, а `overlap` не задан | Добавь `overlap 1` или раздвинь зоны. |
| `зона 'x' [..] выходит за пределы мира [..]` | Зона выше `ceiling_z` или ниже `floor_z` | Уменьши зону или подними `terrain ceiling_z`. |
| `ворота 'x': верх проёма … выше потолка мира …` | Ворота не влезают по высоте | Уменьши `height`/`size` или подними `ceiling_z`. |
| `ворота 'x': at … больше длины трассы …` | `track_length` меньше маршрута | Подними `track_length` или сдвинь ворота. |
| `ворота dive: angle … вне [20, 40]°` / `angle допустим только для dive` | Наклон не по типу | 20–40° только для `dive`. |
| `недопустимое значение 'x' для 'kit'/'style'/'material'` | Опечатка в реестре | Возьми имя из §3.11/§3.12. |

---

## 9. Lint-предупреждения (`loc_lint`, A3-31)

Lint не блокирует загрузку. Испускает до 32 сообщений (`LOC_LINT_INFO = 1`, `LOC_LINT_WARN = 2`).

| Уровень | Сообщение | Как исправить |
|---|---|---|
| WARN | `не задан kit: архетипные дефолты не применятся` | Убери `kit ""`; задай kit или не указывай ключ вовсе. |
| WARN | `в route нет ворот` | Добавь `gate` или оставь осознанно (минимальные примеры). |
| WARN | `много ворот без якорей: проверьте привязку к лендмаркам` | > 8 ворот и 0 `anchor`: добавь якоря на hero-элементы. |
| WARN | `туман %g > 0.8: горизонт и ворота могут пропасть` | Уменьши `palette fog`. |
| WARN | `accent и glow совпадают: фокус не выделяется` | Разведи цвета: accent — ворота/трасса, glow — эмиссия. |
| INFO | `open space с плоским рельефом: нет ведущих линий` | Для `open` используй `heightfield`/`bowl`, а не `flat`. |
| INFO | `зона 'x' не используется правилами` | Сошлись на зону из `rule` или удали её. |

---

## 10. Известные ограничения схемы 1

Честный список того, что валидатор **пока не ловит** (проверено по `loc_dsl.cpp`). Не полагайся на проверку этих мест вручную:

1. **`heading` ограничен ±360°**, но не нормализуется: 360 и 0 по смыслу совпадают.
2. **`gate.at` сверяется с длиной трассы только при заданном `track_length`** (0 = неизвестна); `height` сверяется с `floor_z`/`ceiling_z` мира, а не с сектором (у сектора нет высот).
3. **Целочисленные поля принимают только точную запись** без `.` и экспоненты (`1e3` → `RANGE`); hex > 32 бит → `RANGE` (молчаливого обрезания нет).
4. **Свободные строки `rule kit`, `zone theme`, `zone tag`** не проверяются по реестру (пользовательские метки); `kit`, `style`, `material` проверяются.
5. **Порядок `rule`/`gate`/`sector` влияет на хэш** (порядок применения и маршрут); `zone`/`anchor`/`pin` хэшируются канонически по имени.
6. **`pin` зарезервирован**: хранится и хэшируется, в генерации мира не участвует.
7. **`angle` допустим только у `dive` (20–40°)**: наклон прочих ворот схема 1 не поддерживает.
8. **Нет include/шаблонов/констант**: палитры и constraints дублируются в каждом файле.
9. **Комментарий, начинающийся с 6 hex-цифр**, читается как цвет (§1).

---

## 11. Workflow: добавить локацию, проверить, сдать

### 11.1. Добавление

1. Выбери архетип и ближайший пример в `locations/`.
2. Скопируй его в `locations/<имя>.loc`, переименуй `location "…"`.
3. Поставь новый `seed` (hex).
4. Уточни `terrain`/`palette`/`lighting`/`kit` под задуманный мир (§6).
5. Опиши `zone` → `rule` → `anchor` (§3.5–3.7).
6. Проложи `route`: `start`, секторы на [0,1], ворота по возрастанию `at`.
7. Подбери `constraints`.
8. Проверь (§11.2) и приложи доказательства к PR (§11.3).

### 11.2. Как проверить

**Сейчас (схема 1):**

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFS_WITH_SDL2=ON
cmake --build build
ctest --test-dir build -R test_loc_dsl --output-on-failure
```

`test_loc_dsl` (`tests/test_loc_dsl.cpp`) парсит ровно четыре поставляемых файла из `locations/` (`open_dune`, `parking`, `stadium`, `minimal`) и проверяет ошибки, lint, хэш и интеграцию с `world_generate`. Чтобы проверить **новый** файл, его имя нужно добавить в массив `names[]` теста (зона A6/A3c) либо прогнать временный харнесс через `loc_parse_file`. Ошибка печатается как `файл:строка: причина`.

**CLI локаций (A4-13/A4-14):**

```
ace --loc=locations/<имя>.loc                                    # сводка + валидация
ace --loc-check=locations                                       # проверить каталог/файл
ace --loc=locations/<имя>.loc --loc-watch                        # запуск + hot reload
ace --loc-export=locations/<имя>.loc --loc-export-out=<файл>.loc   # нормализованный дамп
```

`--loc-export` пишет полный документ схемы 1: все хэшируемые поля явно, имена в кавычках с экранированием, числа f32 с 9 значащими цифрами. Поэтому повторный разбор выгрузки даёт **тот же `loc_hash`** бит-в-бит (round-trip; хэш в конце файла — только `#`-комментарий). Удобно для форматирования, диффов и проверки «что реально увидел парсер»: `ace --loc-check=<файл>.loc` печатает хэш.

Hot reload (A4-14): правка `.loc` → пересборка < 1 с; ошибка сохраняет старый мир и печатает `файл:строка`.

### 11.3. Чек-лист перед PR

- [ ] `schema 1`; имя уникально; файл ≤ 64 KiB и ≤ 60 строк для полной локации (10 — минимум).
- [ ] `test_loc_dsl` зелёный; новых ошибок/lint-предупреждений нет (кроме осознанных).
- [ ] Секторы непрерывно покрывают [0,1]; ворота монотонны по `at`; зазоры ≥ `min_gate_spacing`.
- [ ] `gate_count ≤ max_gates`; сумма `rule count` ≤ 400; зоны/правила/якоря в лимитах.
- [ ] Ссылки (`rule zone`, `gate anchor`) разрешаются после разбора: порядок объявления не важен.
- [ ] Коридор трассы свободен; пропсы не в потолке/стене/коридоре; hero-лендмарк есть.
- [ ] Палитра ≤ 5 значимых цветов; accent ≠ glow; grayscale-читаемость.
- [ ] Нет случайного равномерного скаттера: каждый пропс из правила с якорем и маской.
- [ ] Детерминизм: два прогона дают одинаковый `loc_hash`.
- [ ] Скриншоты native + WASM (для приёмки A9-09a); отчёт в `IMPLEMENTATION_LOG.md`.
- [ ] Только `.md`/`.loc` изменения; C++ не тронут.

---

## 12. Каркас для копирования

```
# <Название>: одна строка о мире.
location "My Location" {
  schema 1
  seed 0xC0FFEE
  archetype open            # open | garage | stadium

  terrain  { mode heightfield cell 2.0 height_max 25 base -1 corridor_flat_in 10 corridor_flat_out 20 }
  palette  { ground #8a7a52 rock #6b5f4c track #a08a5e accent #e8b23a glow #ffd25a sky #7fa7c9 fog 0.25 }
  lighting { mode outdoor_day key_dir 0.4 0.3 -0.85 key 1.0 ambient 0.45 }

  kit "open_rocks_v1"

  # 1) Объёмы-маски (до правил!).
  zone arena { circle 0 0 70 floor 0 ceiling 30 theme desert }
  zone start { circle 0 0 10 floor 0 ceiling 30 tag spawn overlap 1 }

  # 2) Правила: kit + count + place + zone (+ маски).
  rule rocks   { kit rock_cluster count 40 place ridge zone arena clearance 4.0 }
  rule shrubs  { kit desert_shrub count 30 place floor zone arena cluster 6.0 }
  rule markers { kit track_post   count 24 place track zone arena }

  # 3) Якоря для ворот/пропсов.
  anchor mesa_a { pos 52 12 6 normal -0.6 0.8 0 up 1 }

  # 4) Трасса: start -> секторы [0,1] -> ворота по возрастанию at.
  route {
    start (0, 0, 0.5) heading 0
    sector "start" { from 0.00 to 0.25 style square }
    sector "flow"  { from 0.25 to 0.65 style hex }
    sector "final" { from 0.65 to 1.00 style dive }
    gate square { at 12  height 1.6 size 2.4 2.2 }
    gate hex    { at 40  height 3.2 size 2.6 2.6 }
    gate dive   { at 120 height 5.0 size 2.4 2.2 angle 30 anchor mesa_a }
  }

  # 5) Бюджеты.
  constraints { corridor_clear 2.0 gate_clear 4.0 max_verts 180000 max_gates 36 track_length 420 }
}
```

---

**Ссылки:** [Локации и трассы 2.0 (A9-09)](../features/world-locations.md) · [ТЗ §6.7](../../FPV_SIM_TECH_SPEC.md) · [Ресерч A7-11 §8](../../audit/2026-12-13_19-16-46/track-design-research.md) · [Бэклог A8-16/A8-17](../../FEATURE_BACKLOG.md) · [Примеры](../../locations)
