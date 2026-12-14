# Agent 3f — World Collision Bake, Determinism & Performance

Ветка: `agent/agent3f-world-collision/A3-19c-bake` · база: `origin/main` (7b35e74, слои [1]–[5] влиты)

## [PLAN]

1. `include/world/world_bake.h` + `src/world/world_bake.cpp`: CPU-side merged static VBO
   (секции `(layer, material)` → непрерывные диапазоны), `WorldBaked` и
   `world_bake_result()`, `world_bake_collision()` для `phys_init`.
2. Коллизии: triangle soup террейна (`terrain_collision_triangle`, 2048) +
   OBB препятствий (`Track.obs`, 12 тр./бокс) + стойки ворот (бюджетные квады),
   приоритет террейн > препятствия > ворота, лимит `MAX_TRIS = 8192`.
3. Детерминизм: FNV-1a по merged-вершинам и по треугольникам коллизии;
   два вызова `world_generate` → одинаковые hash/triangle_count.
4. Проверки в bake: `sphere_sweep` от спавна вниз попадает в землю, вокруг
   каждого препятствия есть коллизия, нет NaN/Inf.
5. Метрики: время по слоям из `world_gen_last_stats()`, пик RAM процесса,
   draw calls, tris, hash. `world_gen_bake` реализуется здесь, блок [6] из
   `world_gen_stubs.cpp` удаляется вместе с опустевшим файлом.
6. `.\scripts\build_native.ps1` → exit 0, ctest зелёный; коммит, push, PR.

## [PROGRESS]

- `world_bake.h/cpp` готовы: merged VBO по уникальным парам `(layer, material)`,
  material-батчи с `WorldSection`, `draw_calls = section_count + 3` (дрон, HUD,
  пост), FNV-1a64 по байтам вершин, FNV-1a32 по треугольникам коллизии.
- Коллизии: террейн (2048 тр.) → OBB препятствий (400×12 = 4800 тр.) →
  стойки ворот (100 ворот × 2 квада = 400 тр.). Итого 7248 ≤ 8192.
  Стойки ворот — двусторонние вертикальные квады по центру стойки: полные
  боксы (2×12 тр.) исчерпали бы бюджет уже на 56 воротах из 100, а квады
  покрывают все 100 и достаточны для сферической коллизии дрона.
- `src/world/world_gen_stubs.cpp` удалён (в нём оставался только no-op [6];
  [5] уже реализован в `texture_gen.cpp`).
- `world_gen_bake()` заполняет static-хранилище [6] и строит `CollisionWorld`
  (`world_bake_collision()` совместим с `phys_init(const IWorldQuery*)`).

## [DONE]

### Метрики (Release, `DEFAULT_SEED = 0xC0FFEE`, avg 3 прогонов)

| Метрика | Значение |
|---|---|
| `world_generate`, всего | **102.6 мс** (бюджет 500 мс) |
| [1] layout | 3.1 мс |
| [2] terrain | 19.6 мс |
| [3] structures | 24.4 мс |
| [4] decorations | 0.26 мс |
| [5] textures | 38.4 мс |
| [6] bake | **16.6 мс** |
| merged verts | 180 336 / 200 000 (`MAX_VERTS`) |
| material-батчи (sections) | **9** |
| draw calls | **12** = 9 + 3 (дрон, HUD, пост) ≤ 40 |
| collision tris | **7248** = террейн 2048 + препятствия 4800 + ворота 400 |
| стойки ворот | 200 (2 на каждые 100 ворот) |
| FNV-1a64 merged VBO | `ec268fcd88474e87` |
| FNV-1a32 collision soup | `89ed4f72` |
| merged VBO, занято | 7 748 КБ |
| static-след [6] | **13 123 КБ** (VBO 8.8 МБ + CollisionWorld ~4.3 МБ + результат) |
| пик RAM процесса генерации | **29.55 МБ** working set |
| `ace.exe` (render baseline) | 73.06 МБ working set |
| ctest | **22/22 passed**, `build_native.ps1` exit 0 |

### Детерминизм (A3-19e)

Три вызова `world_generate(DEFAULT_SEED)` подряд: hash `ec268fcd88474e87`,
`triangle_count() = 7248`, побайтово равны `Gate[0]`, `Obstacle[0]`, `spawn`
(`structures_hash_obs = 82a44315`, `terrain_hash = fa9d19c0` стабильны).
Буфер merged VBO не зависит от платформы: порядок секций фиксирован порядком
эмиссии, сравнение float — по битам (FNV по сырым байтам вершин).

### Коллизии

- `sphere_sweep` от спавна вниз попадает в террейн (`user_id = 0`).
- Все 400 препятствий коллизируемы (зонд сверху, при перекрытии грубым
  террейном — зонд снизу / `closest_point`); провалов 0, NaN/Inf 0.
- Все 100 ворот имеют запечённые стойки; свип спереди в стойку попадает.

### Замечания для смежных агентов (не чинил: вне зоны 3f)

1. **Грубый террейн коллизий (3d).** Сетка `TERRAIN_COLLISION_STEP = 4`
   (8 м) на крутых хребтах интерполирует до ~3 м выше fine-сетки: например,
   у препятствия #314 coarse-плоскость z = 3.61 при `world_height_at = 0.58`.
   Из-за этого 6/400 препятствий полностью перекрыты коллизией террейна
   сверху (в отчёте bake: `buried 6`). Дыр нет, но возможны «невидимые»
   бугры. Лечится только более мелкой сеткой коллизий (бюджет `MAX_TRIS`).
   **Решено в A3-21** (ниже): полная 2-м сетка, `buried 0/400`.
2. **Спавн (3a).** `track.spawn.z = 2.49` при земле `0.00` под ним
   (сплайн приподнят, коридор террейна плоский): дрон стартует в 2.5 м
   над площадкой. Свип вниз это учитывает (длинный луч до −30 м).

### Память

Пик процесса генерации мира 29.55 МБ. Однако `ace.exe` без мира уже
занимает 73.06 МБ (SDL/OpenGL/аудио/атлас), поэтому после интеграции [6]
(+13 МБ) приложение выйдет за лимит 80 МБ. Предложение: **увеличить
RAM-бюджет до 96 МБ** (73 baseline + 13 [6] + ~10 запас), либо отдельно
ужать GL-стек. Процедурный мир сам по себе укладывается в 80 МБ с запасом.

---

# A3-21 (P0): кросс-платформенный детерминизм и точность коллизий

Ветка: `agent/agent3f-world-collision/A3-21-determinism-collision` (от `origin/main` `17ddd42`).

## [PLAN]

1. Диагностический прогон `build/det/probe_det.cpp` (не коммитится): хэш состояния
   ПОСЛЕ каждого слоя [1]..[6] в native (MinGW g++) и WASM (em++ → node), плюс
   per-obstacle хэши, чтобы найти первое расхождение.
2. Убрать libm-трансцендентные функции из слоёв, влияющих на геометрию:
   `include/world/world_detmath.h` — только `+ − × ÷`, `floor/fabs/sqrt` и
   целочисленная арифметика (полиномы sin/cos/atan2).
3. Коллизии: полная 2-м сетка террейна вместо 8-м, поднять `MAX_TRIS` с
   обоснованием памяти; проверить, что ни одно препятствие не «закопано».
4. Тест в `tests/test_world.cpp`: вертикальный свип сверху вниз по всем 400 OBB
   попадает в препятствие раньше террейна.
5. `.\scripts\build_native.ps1` → exit 0, ctest; `.\scripts\build_wasm.ps1` → exit 0;
   WASM в браузере: сравнить `[world]` лог с native.

## [PROGRESS]

### Источники расхождения native vs WASM (до фикса)

Прогон по слоям, native → WASM:

| Слой | native | WASM | Вывод |
|---|---|---|---|
| [1] layout | track `4f85a6d1`, sectors `95fab6cd` | track `00d47312`, sectors `4f83cb26` | gates-хэш `b550a6ed` и spawn/длина сплайна совпали → расходится только полярный угол `atan2f` (границы секторов) |
| [2] terrain | `fa9d19c0` | `fa9d19c0` | террейн детерминирован (только `+ − × ÷`, sqrt) |
| [3] structures | obs `82a44315`, verts +79644 | obs `edc165fb`, verts +79476 | `std::sin/cos/atan2/acos`, `q_axis_angle`, порядок rng |
| [4] decorations | verts +2388 | verts +2262 | то же + `atan2` ориентаций |
| [5] textures | atlas `2cc24af1` | `2cc24af1` | атлас детерминирован |
| [6] bake | verts 180336, merged `ec268fcd88474e87`, coll hash `89ed4f72` | verts 180042, merged `6523266dfc96a226`, coll hash `af022208` | следствие [1]..[4]; `collision_tris` совпали (7248) |

Корневые причины:

1. **libm-трансцендентные функции.** `atan2f` в [1] (`build_samples` → границы
   секторов → плотности/центры секторов → размещение структур), `sinf/cosf` в
   грамматике [1], `std::sin/cos/atan2/acos` и `q_axis_angle` (sinf/cosf) в [3]/[4].
   Реализации в MSVC/MinGW/glibc/musl расходятся в младших битах, а решения
   (`if`, принят/отвергнут кандидат) усиливают расхождение до разных миров.
2. **Неопределённый порядок вычисления аргументов.** В ветке `OBS_ARCH_SLAB`
   было два `rng.range()` внутри одного выражения `q_mul(...)`: GCC вычисляет
   аргументы справа налево, Clang слева направо. Число вызовов rng одинаково,
   поэтому состояние после совпадает (следующее препятствие то же), но
   `Obstacle.q` получает перепутанные yaw/tilt. Это и было первым побитовым
   расхождением (obstacle o2).

### Исправления

- **`include/world/world_detmath.h` (новый).** `det_sincos/det_sin/det_cos`
  (приведение к квадранту `k = floor(x·2/π + 0.5)`, полиномы Cephes),
  `det_atan/det_atan2` (полином A&S 4.4.49, точность ~1e-5 рад),
  `det_yaw_quat`, `det_axis_angle`. Контракт: только IEEE-операции,
  `-ffp-contract=off` уже задан глобально в CMake.
- **`src/world/track_layout.cpp`** (слой [1]): `sinf/cosf/atan2f` → `det_*`.
- **`src/world/structures.cpp`** (слои [3]/[4]): `std::sin/cos/atan2` и
  `q_axis_angle` → `det_*`; `acos(dot) < 0.30` заменён на сравнение
  `dot > cos(0.30)` (acos не нужен); в `OBS_ARCH_SLAB` вызовы rng вынесены в
  отдельные операторы с фиксированным порядком.
- **`src/world/track_gen.cpp`** (legacy fallback из `sim/loop.cpp`):
  `sinf/cosf/atan2f/q_axis_angle` → `det_*`.
- `include/world/terrain.h`, `include/physics/collision.h`,
  `tests/test_world.cpp` — см. раздел «Коллизии».

### После фикса: native == WASM

Побайтовое сравнение диагностического прогона: **406/406 строк совпали**
(включая все 400 препятствий и merged hash). Отдельная проверка самой
`world_detmath` на 100k значений: hash `7a8a102e` в native и WASM.

| Слой | native == WASM |
|---|---|
| [1] layout | track `24f42269`, gates `5eafc194`, sectors `ae046d05`, spawn `c0ba0dda/422e1c57/401f1ac0`, длина `43a7be50` |
| [2] terrain | `4992cdbf` |
| [3] structures | obs `2c2359f5`, track `7209a993`, obs_count 400, verts +79548 |
| [4] decorations | track `7209a993`, verts +2154 |
| [5] textures | atlas `2cc24af1` |
| [6] bake | verts **180006**, merged **`cd07b4ad2066e64b`**, collision **37968**, coll hash **`78087771`**, buried **0** |

Мир изменился по сравнению с A3-20 (`ec268fcd…`/180336): детерминированная
тригонометрия даёт другие значения, чем libm. Это ожидаемо; важно, что теперь
один seed даёт один мир на всех платформах. Любые сохранённые старые хэши
(отчёты A6-15/A3-20) устарели.

Логи приложения (native `ace.exe --bench=1` и WASM в браузере):

```
[world] bake: verts 180006/200000 sections 9 draw 12 | coll tris 37968
 (terrain 32768 obs 4800 gate 400) hash cd07b4ad2066e64b/78087771
 | mem 7734 KB used, 15642 KB static | checks fail 0 buried 0 non-finite 0 | OK
[sim] spawn -5.81 43.53 2.00 (world)
```

## Коллизии

Причина «закопанных» препятствий: коллизионный террейн — грубая сетка 8 м,
визуальный — 2 м; на хребтах грубая плоскость уходит на метры выше fine-сетки
и накрывает OBB препятствий сверху.

- `include/world/terrain.h`: `TERRAIN_COLLISION_STEP` 4 → **1** (2 м).
  `terrain_collision_triangle*` уже параметризованы шагом, `terrain_gen.cpp`
  не менялся. Коллизионный меш теперь совпадает с визуальным (те же узлы и та
  же диагональ квада): «невидимой земли» нет нигде, а не только у трассы.
  `TERRAIN_COLLISION_TRIS` = 128·128·2 = **32768**.
- `include/physics/collision.h`: `MAX_TRIS` 8192 → **40000**;
  `MAX_ENTRIES = MAX_TRIS * 16` (было ×64). Обоснование: 2-м треугольник
  занимает ≤ 2×2×4 ячейки, бокс-препятствие (башня 16 м) ≤ 81; замеренный
  пик узлов — **199963 из 640000 (31 %)**, запас 3×. Итоговая статика
  `CollisionWorld` 7.2 МБ (было 4.5 МБ).
- Запекание: **37968** = 32768 террейн + 4800 препятствия + 400 стойки ворот
  (лимит 40000). `buried` **0/400** (было 6), `top-blocked` 0, `checks fail` 0.
- `tests/test_world.cpp`: для всех 400 препятствий вертикальный свип сверху
  вниз через центр OBB обязан попасть в своё препятствие
  (`CHECK(buried_vertical == 0)`); существующие проверки сохранены.

## Метрики

| Метрика | До A3-21 | После A3-21 |
|---|---|---|
| merged verts (`DEFAULT_SEED`) | 180336 | **180006** |
| merged FNV-1a64 | `ec268fcd88474e87` (только native) | **`cd07b4ad2066e64b` (native == WASM)** |
| collision tris | 7248 | **37968** |
| buried препятствий | 6/400 | **0/400** |
| [6] статическая память | 13123 КБ | **15642 КБ** (+2519) |
| пик RAM генерации мира (test_world) | 29.55 МБ | **31.35 МБ** |
| `ace.exe` BSS (собственная статика) | — | **47.8 МБ** |
| `ace.exe` working set с миром | 73.06 МБ (A3-20, без мира) | **109.7 МБ** (private 187 МБ — в основном драйвер GL) |
| `world_generate` native | 102.6 мс | **112.2 мс** (бюджет 500) |
| `world_generate` WASM (браузер) | 148 мс | **122.8 мс** |
| ctest native | 22/22 | **23/23** |

Слои native: layout 3.0 · terrain 20.2 · structures 26.7 · decor 0.3 ·
atlas 39.7 · bake 21.9 мс. WASM: 1.5 · 24.1 · 13.7 · 0.2 · 44.0 · 37.4 мс.

### Память: предложение

- WASM по-прежнему укладывается в фиксированные `INITIAL_MEMORY = 64 МБ`
  (`ALLOW_MEMORY_GROWTH=0`): сборка и браузер работают, менять CMake не нужно.
- Собственная статика native 47.8 МБ BSS + ~31 МБ пик генерации: в исходные
  80 МБ укладывается. Но рабочий набор процесса с GL-драйвером уже ~110 МБ.
- **Предложение: зафиксировать бюджет 128 МБ на процесс** (110 замерено +
  запас). Если бюджет считается только по памяти игры (без драйвера GL),
  достаточно 80 МБ: собственные данные ≈ 50 МБ.
- Резерв для уменьшения: в `sim/loop.cpp` живут второй буфер `WorldVertex`
  (8.8 МБ) и legacy `CollisionWorld` (7.2 МБ) для fallback'а; их дедупликация
  вернёт ~16 МБ (зона Agent 3/2, не 3f).

## Замечания смежным агентам

1. **A2 (physics/collision):** `CollisionWorld::build()` при переполнении
   `MAX_ENTRIES` делает `break` только во внутреннем цикле z и молча теряет
   узлы (= дыры в коллизии). Сейчас запас 3×, но стоит добавить счётчик
   переполнения/assert.
2. **A3d:** `TERRAIN_COLLISION_STEP = 1`; `terrain_collision_triangle*` не
   менялись и теперь отдают полную сетку. Если шаг больше не нужен как
   параметр — можно упростить позже.
3. **A6:** тест `test_world` теперь строго проверяет все 400 препятствий;
   старые эталонные хэши мира изменились (см. таблицу выше).

## [DONE]

- Изменено: `include/world/world_detmath.h` (новый), `src/world/track_layout.cpp`,
  `src/world/structures.cpp`, `src/world/track_gen.cpp`, `include/world/terrain.h`,
  `include/physics/collision.h`, `tests/test_world.cpp`;
  `agents/reports/agent3f-world-collision.md`.
- Native: `build_native.ps1` exit 0, ctest **23/23**. WASM: `build_wasm.ps1` exit 0,
  `ace.wasm` 573.7 КБ; браузер `http://127.0.0.1:8766/index.html` — `[world]`
  лог бит-в-бит как native, ошибок нет.
- Детерминизм: `verts 180006`, merged `cd07b4ad2066e64b`, collision `78087771`,
  `collision_tris 37968` — одинаковы в native и WASM.
- PR: https://github.com/kotik-1337/fpv_sim/pull/34 (`gh.exe`, не мержить).

---

# A3-54 (P1): коллизия ворот по полному v2-type

Ветка: `agent/agent3f-world-collision/A3-54-gate-collision-fulltype`
(от `origin/main` `46ee391`).

## [PLAN]

1. `src/world/world_bake.cpp`: стойки ворот и проверка коллизий используют
   `gate_archetype_spec(g.type)` (архетип + класс v2 + вариант), а не
   `g.type & 3u` (легаси-размеры). Коллизия обязана совпадать с визуальной
   рамой класса и не перекрывать хит-зону.
2. Добавить в `verify_collisions` проверку «проём не заперт»: свип сферы
   дрона по нормали ворот через центр не задевает собственные стойки.
3. Бюджет: `collision_tris <= MAX_TRIS`, `gates_skipped == 0`.
4. Детерминизм: два вызова `world_generate` и сравнение `[world]` лога
   native/WASM (`build_native.ps1` + `build_wasm.ps1`).
5. `test_world`, `test_track`, `test_qa_regressions` зелёные; golden
   collision hash обновляется осознанно, с пояснением для A6.

## [PROGRESS]

- Замена в двух местах: `add_gate_posts` (геометрия стоек) и
  `verify_collisions` (зонд в стойку). v2-классы заметно меньше легаси-
  архетипов (lite 0.24×0.24 м против 2.6×2.2 м), поэтому раньше стойки
  стояли на ±2.7 м от центра ворот, а теперь на ±(half_w + thickness)
  своего класса.
- Новая проверка проёма: два свипа с ±2 м по локальной Y (нормаль ворот) в
  центр; провал, если первое попадание несёт id ворот. Хит-зона в коллизии
  не участвует, рама её не перекрывает: внутренняя грань стойки ровно на
  `half_w`.
- Проверка проверена негативным прогоном (временно стойка в центре):
  bake дал `checks fail 200` и `CONTRACT ERROR`; после отката снова 0.

## [DONE]

| Метрика | До A3-54 | После A3-54 |
|---|---|---|
| collision tris | 37968 | **37968** (не изменилось) |
| … террейн / препятствия / ворота | 32768 / 4800 / 400 | **32768 / 4800 / 400** |
| стоек ворот | 200 | **200** |
| `gates_skipped` / `checks fail` | 0 / 0 | **0 / 0** |
| FNV-1a32 collision soup | `f2fff977` | **`2d87aa31`** |
| FNV-1a64 merged VBO | `5f522ea42ded2086` | **`5f522ea42ded2086`** (не изменился) |

- Бюджет: 32768 + 4800 + 400 = 37968 ≤ `MAX_TRIS` 40000 (запас 2032).
- Native == WASM: `[world] bake` лог из браузера (Emscripten,
  `web/index.html`) совпадает с native:
  `coll tris 37968 (terrain 32768 obs 4800 gate 400) hash 5f522ea42ded2086/2d87aa31 … checks fail 0 | OK`.
- Тесты: `build_native.ps1` exit 0, ctest **33/33**; `test_world`,
  `test_track`, `test_qa_regressions` зелёные. `build_wasm.ps1` exit 0
  (`ace.wasm` 658.7 КБ).
- Golden: в `test_qa_regressions` обновлён только `collision_hash`
  (`f2fff977` → `2d87aa31`). **Для A6:** это осознанная смена контента
  коллизии (стойки ворот по v2-классам), а не регрессия; merged hash и
  `collision_tris` не менялись, `test_world` подтверждает детерминизм двух
  прогонов.
- Замечание (не блокер): `GateClassSpec.solid == 0` у классов flags/check
  в коллизии пока не учитывается (у check-ворот нет меша, у flags только
  мачты). Если их пропускать, изменятся `gates_skipped` и golden
  `collision_tris` — это отдельное решение с A6/3b.
- PR: https://github.com/kotik-1337/fpv_sim/pull/51 (`gh.exe`, не мержить).

---

# A3-54 (P1): финальные бюджеты и приёмка слоя [6]

Ветка: `agent/agent3f-world-collision/A3-54-final-budgets` (от `origin/main` `e8732f1`).

## [PLAN]

1. Merged VBO: draw calls ≤ 40 на всех мирах; в bake добавить проверку
   целостности секций (непрерывность, полное покрытие, валидные материалы).
2. Коллизии: террейн + препятствия + ворота в пределах `MAX_TRIS`, отсутствие
   дыр под трассой, `buried 0/400`, `checks fail 0`.
3. RAM: пик процесса и разложение (VBO, CollisionWorld, буфер builder'а,
   атлас, GL baseline); предложить бюджет.
4. Время `world_generate` по слоям (probe на тех же исходниках, 5 прогонов).
5. Детерминизм бит-в-бит: native vs WASM (node-probe и реальное приложение
   в браузере).
6. `.\scripts\build_native.ps1` + ctest, `.\scripts\build_wasm.ps1`.

## [PROGRESS]

- `world_bake.cpp`: в `WorldBaked` добавлены `sections_ok`, `corridor_samples`,
  `corridor_holes`.
  - `validate_sections()`: merged-секции идут подряд без разрывов и
    перекрытий, покрывают ровно `[0, vert_count)`, материал каждой секции —
    валидный ID атласа (кроме служебного хвоста `0xFFFF` для вершин вне
    секций builder'а).
  - Проверка коридора (в конце `verify_collisions`): 64 точки сплайна
    `track_layout_at`, вертикальный свип сферы дрона сквозь весь диапазон
    высот; отсутствие попадания = дыра под трассой.
  - Оба результата входят в `ok` и печатаются в `[world] bake`
    (`sections ok corridor 64/0`).
- Метрики сняты probe-программой (не коммитится, `build/det/probe_world.cpp`)
  на тех же исходниках, что и оба таргета; память полного приложения —
  `ace.exe --bench` с опросом `WorkingSet64`/`PrivateMemorySize64` каждые 10 мс.

## [DONE]

### Таблица бюджетов (факт / цель)

| Метрика | Цель | Факт | Статус |
|---|---|---|---|
| Draw calls (включая дрон/HUD/пост) | ≤ `MAX_DRAW_CALLS` 40 | **20** = 17 секций + 3 (open, stadium, minimal); **19** (parking) | OK, запас 2× |
| Merged-вершины | ≤ `MAX_VERTS` 200 000 | **193 659** (parking; худший) = 96.8 % | OK, запас 3.2 % |
| Секции merged VBO | корректны, overflow 0 | **16–17**, `sections ok`, builder overflow 0/0, section_overflow 0 | OK |
| Коллизия, всего | ≤ `MAX_TRIS` 40 000 | **37 968** = террейн 32 768 + препятствия 4 800 + ворота 400 | OK, запас 2 032 (5 %) |
| Ворота / препятствия без коллизии | 0 / 0 | **0 / 0** (200 стоек, 400 OBB) | OK |
| Закопанные препятствия | 0 / 400 | **0 / 400** (bake и вертикальный свип в `test_world`) | OK |
| Проваленные проверки коллизий | 0 | **0** (спавн, 400 препятствий, проём и стойки ворот, 64 точки трассы) | OK |
| Дыры под трассой | 0 | **0 из 64** точек сплайна | OK |
| NaN/Inf | 0 | **0** | OK |
| `world_generate` native | < 500 мс | **118.5 мс** min (open); 113.8–118.1 мс остальные миры | OK, запас 4× |
| `world_generate` WASM (браузер) | < 500 мс | **145.0 мс** | OK |
| ctest native | все зелёные | **41/41**, `build_native.ps1` exit 0 | OK |
| WASM-сборка | exit 0 | `build_wasm.ps1` exit 0, `ace.wasm` 731.3 КБ | OK |

Все миры дают одинаковую коллизию (37 968 тр.) и `ok 1`; merged-вершины и
секции различаются контентом локации:

| Локация | merged verts | секции | draw | merged hash | coll hash |
|---|---|---|---|---|---|
| open / open_dune | 192 003 | 17 | 20 | `81fb9538ed9a55cf` | `478fa135` |
| parking | 193 659 | 16 | 19 | `5d918b01b01f952d` | `d17b0bff` |
| stadium | 192 642 | 17 | 20 | `c1013ff9154d3924` | `f46ff996` |
| minimal | 192 630 | 17 | 20 | `18af17dc02ec9237` | `57f102ce` |

Фактический кадр рисует статику ещё экономнее: `scene.cpp` заливает merged VBO
целиком одним `gfx_draw`; `+3` в контракте [6] — консервативная оценка
(дрон, HUD, пост), реально в кадре ~8–9 draw calls.

### Профиль по слоям (probe, Release, 5 прогонов open, мс)

| Слой | min | median |
|---|---|---|
| [1] layout | 0.59 | 0.61 |
| [2] terrain | 22.89 | 22.94 |
| [3] structures | 25.96 | 26.13 |
| [4] decorations | 0.46 | 0.59 |
| [5] textures | 38.77 | 38.89 |
| [6] bake | 28.98 | 29.22 |
| **всего** | **118.5** | **118.8** |

Другие миры, всего min/median: open_dune 118.0/121.2 · parking 113.8/114.7 ·
stadium 118.1/118.3 · minimal 115.7/115.8.

`[6]` вырос с ~20 мс: новые приёмочные проверки (секции + 64 свипа коридора)
стоят ~9 мс, бюджет позволяет. WASM-слои (браузер): layout 1.2 · terrain 21.7 ·
structures 24.5 · decor 0.7 · textures 45.7 · bake 49.3 · всего 145.0 мс.

**Замечание о загруженной машине.** При параллельных сборках других агентов
wall-clock `ace.exe` на тех же данных доходил до 586 мс (в `[6]` до 275 мс).
Это конкуренция за CPU, а не регрессия: probe на тех же исходниках даёт
118 мс, `test_world` в ctest прошёл с gen=145.6 мс (< 500), а при меньшей
нагрузке приложение показало 135 мс.

### Память

Собственная статика процесса (Windows, `ace.exe --loc-check` даёт
private 48.9 МБ ещё до окна):

| Компонент | Размер |
|---|---|
| merged VBO (`world_bake.cpp`, 200 000 × 44 Б) | 8 593 КБ (занято 8 250 КБ) |
| `CollisionWorld` слоя [6] | 7 047 КБ |
| буфер builder'а в `sim/loop.cpp` | 8 593 КБ |
| копия статики для GL в `render/scene.cpp` | 8 593 КБ |
| legacy `CollisionWorld` в `sim/loop.cpp` (fallback) | 7 047 КБ |
| атлас 1024² RGBA + 11 мипмапов | 5 461 КБ |
| прочее (Track, LocationDesc, replay, HUD/UI, аудио, стек, heap) | ~4.6 МБ |
| **итого private при старте** | **48.9 МБ** |

| Замер (пик) | Значение |
|---|---|
| Генерация мира без GL (probe: VBO + CollisionWorld + builder + атлас) | **30.2 МБ WS**, 31.6 МБ private |
| Полное приложение (`ace.exe`), working set | **113.8 МБ** open · 113.4 parking · 112.7 stadium |
| Полное приложение, private bytes | **193.1 МБ** за 10 с; до 235 МБ за 220 с (растёт драйвер GL, WS стабилен ~113 МБ) |
| GL/SDL/окно/аудио/драйвер (выведено: приложение − probe) | **≈ 84 МБ WS**, ≈ 161 МБ private |
| WASM | фиксированные 64 МБ `INITIAL_MEMORY`, рост запрещён — приложение работает |

**Предложение по бюджету.** Память самой игры (48.9 МБ статики + ~10 МБ
heap/стека) укладывается в исходные **80 МБ** с запасом, а в WASM доказанно
влезает в 64 МБ. В 80 МБ не влезает драйвер OpenGL/SDL: поэтому для процесса
native предлагаю **128 МБ working set** (факт 113.8 + 14 МБ запаса). Private
bytes (193–235 МБ) почти целиком принадлежат драйверу и как дизайн-бюджет не
годится; для CI-алерта можно зафиксировать 256 МБ. Резерв: дедупликация
второго буфера вершин и legacy `CollisionWorld` в `loop.cpp` вернёт ~15.6 МБ
статики (зона Agent 3/2).

### Детерминизм native/WASM (бит-в-бит)

| Таргет | Track hash | merged VBO | collision tris/hash |
|---|---|---|---|
| native (MinGW g++ 16.2, Release) | `941f3de4` | `81fb9538ed9a55cf` | `37968` / `478fa135` |
| WASM (Emscripten, node probe) | `941f3de4` | `81fb9538ed9a55cf` | `37968` / `478fa135` |
| WASM (реальное приложение, браузер) | — | `81fb9538ed9a55cf` | `37968` / `478fa135` |

- Строка `[world] bake` в браузере совпадает с native:
  `verts 192003/200000 sections 17 draw 20 | coll tris 37968 (terrain 32768 obs 4800 gate 400) hash 81fb9538ed9a55cf/478fa135 … sections ok corridor 64/0 | OK`;
  `location=open … hash=0x0C078F4A5AE6FF47` — тот же.
- Все 4 мира: 8/8 строк probe (bake + track hash) совпали native == WASM.
- Два вызова `world_generate` в одном процессе дают тот же FNV-1a hash `Track`
  (включая сырые байты `Track`, `test_world`) и тот же
  `CollisionWorld::triangle_count()`.
- Linux в этом окружении не проверялся (хост Windows); детерминизм опирается
  на контракт `world_detmath.h` (только IEEE-операции), проверенный
  native == WASM.

### Тесты

- `.\scripts\build_native.ps1` → **exit 0**, ctest **41/41 passed**
  (`test_world`, `test_track`, `test_collision`, `test_qa_regressions` зелёные;
  golden-хэши не менялись).
- `.\scripts\build_wasm.ps1` → **exit 0**, `ace.wasm` 731.3 КБ.
- Браузер `http://127.0.0.1:8766/index.html`: `[world]` лог бит-в-бит как native,
  ошибок нет (только deprecated ScriptProcessorNode от аудио).

### Замечания смежным агентам

1. **A6:** `MAX_VERTS` занят на 96.8 % (193 659) — новый контент в слоях
   [1]–[4] может выбить merged VBO из бюджета; проверка в bake это поймает
   (`ok=false`), но лучше держать запас.
2. **A3/A2:** `loop.cpp` держит дубли VBO (8.6 МБ) и `CollisionWorld`
   (7 МБ) ради fallback'а; удаление вернёт ~15.6 МБ статики.
3. **A3 (render):** считать реальные draw calls кадра (сейчас статика — один
   вызов, контракт [6] резервирует +3).

- PR: https://github.com/kotik-1337/fpv_sim/pull/72 (`gh.exe`, не мержить).
