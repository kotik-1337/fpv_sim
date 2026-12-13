# Agent 6 (QA) — отчёт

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
