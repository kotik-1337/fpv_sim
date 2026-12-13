# Agent 6 (QA) — отчёт

## A6-15: приёмочные тесты процедурного мира (A9-07)

Ветка: `agent/agent6-qa/A6-15-world-tests` (worktree `docs-ui`, от `origin/main` `1e1d2c2`).

### [PLAN]
- Добавить `tests/test_world.cpp` (CMake подхватывает `tests/test_*.cpp`), `test_track` не трогать:
  его проверки `track_generate`/`track_collision` относятся к легаси-пути.
- Детерминизм: два `world_generate(0xC0FFEE, ...)` → равный FNV-1a по байтам `Track`,
  равные `WorldBaked::hash` (merged VBO), `collision_hash` и `collision_tris`.
- Полнота: `gate_count == GATE_COUNT`, `obs_count == OBSTACLE_COUNT`,
  `sector_count == SECTOR_COUNT`, радиусы секторов > 0.
- Конечность: все позиции/кватернионы конечны (нет NaN/Inf), кватернионы нормированы.
- Коллизии: `world_bake_collision()` не пуст; `sphere_sweep` от спавна вниз попадает в
  террейн; для первых 20 препятствий свип вдоль локальных осей OBB даёт попадание с их id.
- Террейн: `world_height_at` конечен на сетке и в коридоре, коридор у трассы плоский
  (допуск), `terrain_hash` стабилен между вызовами.
- Атлас: `world_atlas_rgba() != nullptr`, размер 1024, 11 мипмапов, размеры строго
  уменьшаются (1024→…→1), `world_atlas_mip(11) == nullptr`; `world_gen_textures` бит-в-бит
  детерминирован (два вызова с одним seed → одинаковый хэш).
- Сборка `.\scripts\build_native.ps1`, ctest 23/23, отчёт, push, PR через
  `C:\Program Files\GitHub CLI\gh.exe`.

### [PROGRESS]
- Добавлен `tests/test_world.cpp`; `test_track.cpp` не тронут (его проверки
  `track_generate`/`track_collision` относятся к легаси-пути).
- Покрытие нового теста:
  - **детерминизм:** FNV-1a по сырым байтам `Track` и по полям, `WorldBaked::hash`,
    `collision_hash`, `collision_tris`, `terrain_hash` совпадают у двух
    `world_generate(0xC0FFEE, ...)`; другой seed → другой хэш `Track`;
  - **полнота:** `gate_count == GATE_COUNT`, `obs_count == OBSTACLE_COUNT`,
    `sector_count == SECTOR_COUNT`, `Obstacle.id == i`, радиусы секторов > 0;
  - **конечность:** все позиции/полуразмеры конечны, все кватернионы конечны и
    нормированы (|q|−1 ≤ 1e-3), у препятствий `half > 0`;
  - **контракт [6]:** `WorldBaked::ok`, `non_finite == 0`, `collision_failures == 0`,
    `draw_calls <= MAX_DRAW_CALLS`, коллизия не пуста и совпадает с
    `CollisionWorld::triangle_count()`;
  - **коллизии:** свип от спавна вниз попадает в террейн (`WORLD_COL_ID_TERRAIN`);
    первые 20 препятствий ловятся свипом вдоль трёх локальных осей OBB и дают
    именно свой `WORLD_COL_ID_OBSTACLE + id`;
  - **террейн:** `world_height_at` конечен и в `[0, TERRAIN_HEIGHT_MAX]` на сетке
    8 м; коридор трассы плоский (256 точек `track_layout_at`, max = 0.000 м);
    `terrain_hash` стабилен между вызовами;
  - **атлас:** `world_atlas_rgba() != nullptr`, размер 1024, 11 мипмапов
    1024→…→1 строго убывают, `mip(11) == nullptr`; два повторных
    `world_gen_textures` с тем же seed дают тот же хэш всей цепочки мипмапов;
  - **бюджет:** `world_generate` ~110 мс < 500 мс (`WORLD_GEN_BUDGET_MS`, ТЗ §2.6).

### Результат прогона (DEFAULT_SEED)
```
world: gen=110308 us | gates=100 obs=400 sectors=4 | verts=180336 draw=12
coll=7248 (terrain 2048 obs 4800 gate 400) buried=6 skipped=0/0
top-blocked=6 (terrain 6) | heights 0.00..25.00 corridor 0.000
spawn z=2.49 ground=0.00
```
Время по слоям: layout 3 мс, terrain 19 мс, structures 24 мс, decorations 0.3 мс,
textures 38 мс, bake 18 мс; draw calls 12 ≤ 40, вершины 180336 ≤ `MAX_VERTS`.

### Найденные проблемы мира
1. **Buried obstacles (6 из 400):** верх OBB перекрыт коллизионной геометрией
   террейна (диагностика теста: все 6 блокируются именно террейном). Причина —
   коллизионная сетка прорежена `TERRAIN_COLLISION_STEP = 4` (квад 8 м) против
   визуального меша 2 м: интерполированные треугольники коллизии проходят выше
   OBB. Bake не считает это ошибкой (альтернативные зонды находят препятствие),
   но дрон встретит «невидимую» землю раньше препятствия. Адресат:
   A3f (world_collision) / A3d (terrain).
2. **Расхождение визуального и коллизионного террейна 4×** (2 м vs 8 м) —
   осознанный бюджет `MAX_TRIS` (2048 + 4800 + 400 = 7248 из 8192), но на
   склонах это даёт парение/проникновение над видимой поверхностью. Стоит
   зафиксировать как известный трейд-офф в HANDOFF/ТЗ.
3. **Высота спавна:** `spawn.z = 2.49` при земле `0.00` на плоской стартовой
   площадке — спавн берётся с гоночной линии + 0.5 м, а не с поверхности
   террейна. Приёмка `docs/features/world-generation.md` требует «спавн на
   поверхности»: расхождение, если старт в воздухе не задуман. Адресат:
   A3a (track_layout) / A3.
4. **Интеграция в рантайм:** `sim_run` всё ещё использует легаси
   `track_generate` + `track_collision` и `phys_reset(Vec3{0,0,1})`
   (`src/sim/loop.cpp:216-218,237`); новый мир, коллизия [6] и `track.spawn`
   не подключены. За пределами A6-15, но HANDOFF должен это отражать.

### [DONE]
- Изменённые файлы: `tests/test_world.cpp` (новый), `agents/reports/agent6-qa.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0; ctest **23/23 passed**
  (`test_world` 0.45 с). Регрессии `test_bounce`, `test_dynamic`, `test_integration`,
  `test_physics`, `test_track` зелёные.
- Ветка: `agent/agent6-qa/A6-15-world-tests`; коммит `A6-15: qa: world generation tests`.
- PR: [#25](https://github.com/kotik-1337/fpv_sim/pull/25)
  `A6-15: qa: world generation acceptance tests` (создан через
  `C:\Program Files\GitHub CLI\gh.exe`; не смержен).

## A6-09: регрессия инерции yaw после возврата стика в центр (A9-01)

Ветка: `agent/agent6-qa/A6-09-yaw-inertia-test`

### [PLAN]
- Создать `tests/test_yaw_inertia.cpp` (подхватывается CMake автоматически).
- Сценарий: газ 0.5, yaw стик 0→0.5→0 с рампой 2.5/с, замер `w.z` и `att_yaw`
  через 0.2/0.5/1.0/2.0 с после центра (+0.3 с — точка из DoD).
- Порог DoD: `|w.z| <= 0.1 рад/с` через 0.3 с после центра (проверяется на 0.3/0.5/1.0/2.0 с).
- Санити: пик `|w.z|` после центра > 1 рад/с, иначе стимул ничего не проверяет.
- Доказать красное состояние на текущем коде; продуктовый код НЕ трогать (это A2-08).

### [PROGRESS]
- `git fetch origin`, `main` актуален (`6789271`), создана ветка `agent/agent6-qa/A6-09-yaw-inertia-test`.
- Написан `tests/test_yaw_inertia.cpp`.
- Сборка: `.\scripts\build_native.ps1` → configure/build OK, новый exe собран
  (`[33/34] Linking CXX executable test_yaw_inertia.exe`), exit code 1 — из-за нового теста,
  остальные 16/16 тестов прошли.
- Красное состояние подтверждено: `build\test_yaw_inertia.exe` → exit code 1.

### Красный тест (доказательство, текущий код)
```
> .\build\test_yaw_inertia.exe
peak |w.z| in first 0.5 s after center: 2.317 rad/s
  +0.2 s after center: w.z=-0.823 rad/s  att_yaw=-167.2 deg
  +0.3 s after center: w.z=-0.212 rad/s  att_yaw=-170.0 deg
  +0.5 s after center: w.z=+0.214 rad/s  att_yaw=-169.0 deg
  +1.0 s after center: w.z=-0.028 rad/s  att_yaw=-167.6 deg
  +2.0 s after center: w.z=-0.000 rad/s  att_yaw=-167.7 deg
  check +0.3 s: |w.z|=0.212 <= 0.100
FAIL C:/Users/Kot/Documents/fpv_sim/tests/test_yaw_inertia.cpp:92: std::fabs(w_sample[i]) <= 0.1f
  check +0.5 s: |w.z|=0.214 <= 0.100
FAIL C:/Users/Kot/Documents/fpv_sim/tests/test_yaw_inertia.cpp:92: std::fabs(w_sample[i]) <= 0.1f
  check +1.0 s: |w.z|=0.028 <= 0.100
  check +2.0 s: |w.z|=0.000 <= 0.100
test_yaw_inertia: FAILED (2)
EXIT=1
```
Вывод: через 0.3 и 0.5 с после центра yaw-скорость ~0.21 рад/с (в 2× выше DoD),
с затуханием к 1.0 с. Баг «доедания» воспроизводится; передать A2-08 (Physics/FC).

### [DONE]
- Изменённые файлы: `tests/test_yaw_inertia.cpp`, `agents/reports/agent6-qa.md`.
- Сборка: `.\scripts\build_native.ps1` — build OK; ctest 16/17 passed,
  падает только новый `test_yaw_inertia` (ожидаемо, красный до фикса A2-08).
- Регрессии `test_bounce`, `test_dynamic`, `test_integration`, `test_physics` зелёные.
- Ветка: `agent/agent6-qa/A6-09-yaw-inertia-test` (запушена).
- PR: не создан — `gh` не установлен в системе. Ветка запушена:
  `agent/agent6-qa/A6-09-yaw-inertia-test` (commit `e8257cc`). Решение о PR принимает оркестратор.

## A6-16: проверка рантайм-пути ремапа ввода (A4-12)

Ветка: `agent/agent6-qa/A6-16-input-path-verify`

### [PLAN]
- Проследить `EmulatorHid::poll` → `emulator_targets` → `StickSample` → `make_fc_input` → `FCInput.rc` → FC.
- Найти все чтения `SDL_SCANCODE_*` и формирования rc-каналов в `src/`; исключить второй путь, перетирающий значения.
- Сверить Mode 2: CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw; W/S→throttle, A/D→yaw, I/K→pitch, J/L→roll; стрелки и Q/E не влияют на стики.
- Закрыть пробел покрытия: `EmulatorHid::poll` через `IHid*` (не только чистая `emulator_targets`).
- Сборка + ctest, отчёт, PR.

### [PROGRESS]
- `git fetch origin` упал по TLS (`unexpected eof while reading`), но локальный `origin/main` уже был `c607eb5` (тот же main, что в задании) — ветка создана от него.
- Путь ввода прослежен, второй путь не найден (цитаты ниже).
- Добавлены poll-тесты в `tests/test_input.cpp`; доказана их чувствительность мутацией старого маппинга.
- `HANDOFF.md`: исправлено устаревшее описание управления (там всё ещё был старый маппинг) и добавлено предупреждение о старых артефактах.

### Вердикт: маппинг корректен, второго пути нет

Единственный путь ввода в рантайме:

1. `src/sim/loop.cpp:238` — `g_hid = hid_create_emulator();` (другие бэкенды в цикле не создаются).
2. `src/sim/loop.cpp:124` — `if (g_hid) g_hid->poll(g_sample);` на каждом шаге физики.
3. `src/platform/input_emulator.cpp:39-62` — `EmulatorHid::poll`: `emulator_targets(keys, target)`
   (строка 50) → рамп `cur_` → `out.ch[i] = cur_[i]` (строки 51-56), `out.ch[4..7] = 1500` (строка 57).
4. `src/platform/input_emulator.cpp:11-26` — `emulator_targets`, новый маппинг A4-12:
   `W/S → t[2]` (газ), `A/D → t[3]` (yaw), `I/K → t[1]` (pitch), `J/L → t[0]` (roll).
5. `src/sim/loop.cpp:59-62` — `make_fc_input`: `rc[0]=ch[2]` throttle, `rc[1]=ch[0]` roll,
   `rc[2]=ch[1]` pitch, `rc[3]=ch[3]` yaw (Mode 2, как CRSF/EdgeTX).
6. `src/fc/fc_bridge.cpp:84-87` — throttle = `rc[0]`, оси = `rc[a+1]` → PID/миксер.

Прочие места, где читаются клавиши, стики не пишут:
- `src/sim/loop.cpp:82-119` — только R (reset), Space (arm), F4 (autotune), F1 (HUD) и стрелки
  (FOV/tilt камеры, A3-14). `g_sample` здесь не трогается.
- `src/platform/window_sdl.cpp:43-67` — только ESC (выход) и мышь; клавиш стиков нет.
- `src/render/hud.cpp:160-163` — HUD только читает `g_sample` для крестиков (дисплей, не ввод).
- `src/platform/hid_fallback.cpp` (SDL Gamepad), `src/platform/hid_win.cpp` (raw HID) и
  `src/platform/hid_crsf.cpp` существуют, но в `loop.cpp` не инстанцируются; порядок каналов у них
  тот же CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw (комментарии `hid_fallback.cpp:50-51`, `hid.h:32`).

`grep SDL_SCANCODE_` по `src/` даёт только `loop.cpp:82-108` и `input_emulator.cpp:17-24` — второго
источника стиков нет. `g_sample` пишется только в `loop.cpp:124`, читается в `loop.cpp:59-62,162`.

### Почему пользователь видит старое управление
- В этом worktree `build/ace.exe` (13.12 16:09:56) и `web/ace.wasm` (13.12 16:10:33) собраны
  ДО коммита ремапа `8e400cb` (13.12 16:22:04) — это готовые артефакты со старым маппингом.
  Браузерная страница грузит именно `web/ace.wasm`, поэтому в WASM старое управление ожидаемо.
- `HANDOFF.md` (строка 34) до этой задачи всё ещё описывал старый маппинг — исправлено.
- В исходниках `c607eb5` старого маппинга нет; после пересборки native/WASM управление новое.

### Добавленные тесты (`tests/test_input.cpp`)
- `test_poll_mapping()`: через `IHid*` (`hid_create_emulator()` → `open()` → `poll()`) для каждой
  клавиши проверяется: новый канал уезжает от нейтрали, канал старого маппинга заморожен
  (W — pitch, A/D — roll, I/K — throttle, J/L — yaw), стрелки ↑/↓ и Q/E не двигают ни один стик,
  `ch[4..7] == 1500`, диапазон 1000..2000, `seq` инкрементируется.
- `test_poll_throttle_down()`: W поднимает газ, затем S обязан опустить CH3 (и не тронуть pitch).
- Клавиши «нажимаются» через `SDL_GetKeyboardState` (внутренний массив не const) после
  `SDL_Init(SDL_INIT_VIDEO)` с dummy-видеодрайвером (headless ctest). Продуктовый код не менялся.

### Доказательство чувствительности (мутация, не закоммичена)
Временно возвращён старый маппинг в `emulator_targets` → `test_input` падает (31 fail), в т.ч. новые
poll-проверки: `tests/test_input.cpp:97 frozen_ok`, `:99 moved`, `:122 up > 1000`,
`:126 s.ch[2] < up`, `:127 s.ch[1] == 1500`. После `git checkout` файла — `test_input: PASS`.

### [DONE]
- Изменённые файлы: `tests/test_input.cpp`, `HANDOFF.md`, `agents/reports/agent6-qa.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0; ctest **22/22 passed** (`test_input` 0.40 s).
- Остаточный пробел: `make_fc_input` (ch→rc) живёт в анонимном namespace `loop.cpp` и юнит-тестом
  недоступен без правки продуктового кода; проверено инспекцией `loop.cpp:59-62` + `fc_bridge.cpp:84-87`.
- Follow-up владельцам: `.opencode/agents/agent9-verifier.md:23` и `FPV_SIM_TECH_SPEC.md:1283`
  всё ещё описывают старый маппинг; `web/ace.wasm` пересобрать перед проверкой в браузере.
- Ветка: `agent/agent6-qa/A6-16-input-path-verify`; PR — см. ниже.
