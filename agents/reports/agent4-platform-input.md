# Agent 4 — Platform/Input/Tooling: отчёт

Ветка: `agent/agent4-platform-input/A4-08-A4-10-hid-mouse` (worktree `agent4-hid`, от origin/main).
Волна: A4-08 (mouse), A4-09 (real HID), A4-10 (input queue). `sim/loop.cpp` не интегрируем — следующая волна.

## [PLAN]

- **A4-08**: `include/platform/mouse.h` (`MouseState`, `platform_mouse_poll()` + фидеры событий);
  `src/platform/mouse_sdl.cpp`; в `src/platform/window_sdl.cpp` — только mouse plumbing в `platform_window_poll_quit()`
  (`SDL_MOUSEMOTION`, `SDL_MOUSEBUTTONDOWN/UP`, `SDL_MOUSEWHEEL`), координаты в экранных px.
- **A4-09**: `src/platform/hid_win.cpp` — Win32 HID (hid.dll + SetupAPI), VID 0x1209 / PID 0x4F54,
  64-байтный input report, QPC timestamp (`timer_now_us`), неблокирующий overlapped `poll()`.
  Разбор отчёта `hid_parse_crsf_report()` вынесен в `src/platform/hid_crsf.cpp` (тестируется без устройства).
  `src/platform/hid_fallback.cpp` — SDL Gamepad fallback. Существующий эмулятор не меняется.
- **A4-10**: `include/platform/input_queue.h` поверх `core/ringbuf.h` (`Spsc`): `popNearest(t_us)` —
  выбрать ближайший по timestamp образец, отбросить устаревшие; `push` = SPSC push (при переполнении дропаем новый).
- **Тест**: `tests/test_hid.cpp` — парсинг синтетического 64-байтного CRSF-репорта, порядок/потеря в SPSC,
  выбор ближайшего по времени. Реальный пульт не нужен.
- **CMake**: минимальная правка — линковка `hid setupapi` для native-таргета и тестов (нужно для Win32 HID API).

## [PROGRESS]

- Базовая линия до изменений: `.\scripts\build_native.ps1` → 17/17 тестов зелёные.
- **A4-08**: `include/platform/mouse.h`, `src/platform/mouse_sdl.cpp`; в `window_sdl.cpp` добавлен
  только mouse plumbing в `platform_window_poll_quit()` (MOUSEMOTION/BUTTONDOWN/UP/WHEEL).
  Edge-флаги (`clicked`, `wheel`) копятся между кадрами и сбрасываются в `platform_mouse_poll()`.
- **A4-09**: `src/platform/hid_win.cpp` (Win32 HID, hid.dll + SetupAPI, overlapped non-blocking
  `ReadFile`, QPC timestamp), `src/platform/hid_crsf.cpp` (разбор отчёта, экспорт для тестов),
  `src/platform/hid_fallback.cpp` (SDL Gamepad). `CMakeLists.txt`: `hid setupapi` для native-таргета
  и тестов (единственная правка чужой зоны — без неё Win32 HID API не слинкуется; CMakeLists у Agent 1).
- **A4-10**: `include/platform/input_queue.h` — `InputQueue<N>` поверх `Spsc` из `core/ringbuf.h`
  (без изменения ringbuf): `popNearest` держит один отложенный образец (stash), поэтому peek не нужен;
  при переполнении `Spsc::push` дропает новый образец.
- `tests/test_hid.cpp`: 7 сценариев (CRSF-парсинг и клампы, FIFO-порядок/потеря в `Spsc`,
  ближайший образец, tie → новый, устаревшие, монотонность выдачи без дублей, переполнение `InputQueue`).

## [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0; `ctest` **18/18 passed** (добавлен `test_hid`),
  существующие тесты не менялись. `.\scripts\build_wasm.ps1` → exit 0, `web/index.html`, ace.wasm 490.3 KB.
- **Файлы:** `include/platform/mouse.h` (новый), `include/platform/input_queue.h` (новый),
  `include/platform/hid.h` (+`hid_parse_crsf_report`), `src/platform/mouse_sdl.cpp` (новый),
  `src/platform/hid_crsf.cpp` (новый), `src/platform/hid_win.cpp` (новый),
  `src/platform/hid_fallback.cpp` (новый), `src/platform/window_sdl.cpp` (только mouse plumbing),
  `tests/test_hid.cpp` (новый), `CMakeLists.txt` (+hid/setupapi на WIN32).
- **Не сделано (следующая волна):** интеграция `InputQueue`/`hid_create_native` в `sim/loop.cpp`
  (чтобы не конфликтовать с Agent 3/5), `platform_mouse_poll()` в UI (Agent 5), Linux hidraw (A4-02), WebHID (A4-03).
- **Ветка:** `agent/agent4-platform-input/A4-08-A4-10-hid-mouse`.
- **PR:** #6 — https://github.com/kotik-1337/fpv_sim/pull/6 (не мержить: решение оркестратора).

## A4-12 (P1) — раскладка WASD/IJKL, стрелки свободны

Ветка: `agent/agent4-platform-input/A4-12-key-remap` (worktree `docs-ui`, от origin/main `e15978a`).

### [PLAN]

- `src/platform/input_emulator.cpp`: WASD → левый стик Mode 2 (W/S газ, A/D yaw), IJKL → правый (I/K pitch, J/L roll);
  стрелки и Q/E освободить (стрелки уходят камере FOV/tilt — Agent 3).
- `tests/test_input.cpp`: каждая новая клавиша (канал + направление + остальные каналы в покое), отпускание,
  отсутствие roll от A/D, отсутствие реакции на стрелки и Q/E.
- `README.md`: таблица управления.
- Контракт CRSF Mode 2 не меняется: CH1=Roll, CH2=Pitch, CH3=Throttle (покой 1000), CH4=Yaw (центр 1500).

### [PROGRESS]

- `emulator_targets` переписан на новую раскладку; Space/R/F1/F4 в `sim/loop.cpp` не тронуты.
- `test_input` переписан на табличный прогон клавиш + проверки отпускания и «мёртвых» клавиш.
- `README.md`: вместо старых буллетов — таблица клавиш, стрелки помечены как зарезервированные камере.

### [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0; ctest **21/21 passed** (включая `test_input`).
  `.\scripts\build_wasm.ps1` → exit 0, `web/index.html`, ace.wasm 492.7 KB.
- **Файлы:** `src/platform/input_emulator.cpp`, `tests/test_input.cpp`, `README.md`,
  `agents/reports/agent4-platform-input.md`.
- **Ветка:** `agent/agent4-platform-input/A4-12-key-remap`.
- **PR:** #18 — https://github.com/kotik-1337/fpv_sim/pull/18 (не мержить: решение оркестратора).
- **Вне моей зоны:** `HANDOFF.md` (Agent 6) и `FPV_SIM_TECH_SPEC.md` §6.1 всё ещё описывают старую
  раскладку (W/S pitch, A/D roll, Q/E yaw, ↑/↓ газ) — нужна правка владельцами.

## TASK-14 завершение: A4-05 → A4-04 → A4-03 → A4-02

Ветка: `agent/agent4-platform-input/A4-04-real-hid-integration` (worktree `agent3a`, от origin/main `57f6943`).
Порядок работ задан оркестратором; каждый пункт — отдельный коммит.

### [PLAN]

1. **A4-05**: `InputPipeline<N>` в `include/platform/input_queue.h` (HID → SPSC с timestamp → `popNearest`),
   в `sim/loop.cpp` выборка на каждом физическом шаге берёт ближайшую к времени шага; клавиатурный
   эмулятор продолжает работать (его образцы тоже идут через очередь). `tests/test_hid.cpp`:
   фейковый `IHid` + реальные функции конвейера (порядок, потеря при переполнении, ближайший образец).
2. **A4-04**: в `sim/loop.cpp` вместо безусловного эмулятора — цепочка
   `hid_create_native()` → `hid_create_fallback()` → `hid_create_emulator()`; `FCInput`/`make_fc_input`
   не меняются, `IHid`/`StickSample` заморожены. `radio_connected` в UI — только для не-эмулятора.
3. **A4-03**: `src/platform/hid_web.cpp` (`#ifdef __EMSCRIPTEN__`): `fs_hid_push` (KEEPALIVE) →
   `InputQueue`; `web/shell.html` — кнопка «Подключить пульт» (`navigator.hid.requestDevice` по жесту,
   фильтр 1209:4F54), `inputreport` → wasm-очередь, fallback Gamepad внутри `WebHid::poll`.
   Проверка: `build_wasm.ps1` + консоль Chrome на localhost:8765 без ошибок.
4. **A4-02**: `src/platform/hid_linux.cpp` (`#ifdef __linux__`): `/dev/hidraw*` по uevent VID/PID,
   O_NONBLOCK, `EVIOCGRAB`, `clock_gettime(CLOCK_MONOTONIC)`; udev-правило в `README.md`.
   Native-сборка Windows не меняется; Linux-файл проверяется кросс-компиляцией/синтаксисом, если доступен.

Проверка после каждого пункта: `.\scripts\build_native.ps1` (exit 0, все ctest); для A4-03/A4-02 —
`.\scripts\build_wasm.ps1` (exit 0) и консоль браузера.

### [PROGRESS]

- **A4-05 (коммит `A4-05: sim: ...`)**: `InputPipeline<N>` в `include/platform/input_queue.h`:
  `pump(IHid*, max_polls)` опрашивает HID и кладёт образцы в `InputQueue` (переполнение = дроп нового),
  `pop(t_us, out)` = `popNearest`. В `sim/loop.cpp` на каждом физическом шаге: `pump` (до 4 опросов) →
  шаг получает образец, ближайший к своему времени `now - (steps-1-s)·1 мс`; эмулятор клавиатуры идёт
  через тот же конвейер, `make_fc_input`/`FCInput` не тронуты. `tests/test_hid.cpp` +3 сценария на
  фейковом `IHid` через реальные `pump/pop`: порядок без дублей, переполнение (4 из 6), ближайший образец.
  `.\scripts\build_native.ps1` → exit 0, ctest **27/27 passed**.
- **A4-04 (коммит `A4-04: platform: ...`)**: `sim/loop.cpp` — `create_input()`: приоритет
  `hid_create_native()` → `hid_create_fallback()` → `hid_create_emulator()`; если пульт не найден,
  клавиатура работает как раньше. `make_fc_input`/`FCInput`/`IHid`/`StickSample` не менялись.
  `radio_connected` для UI теперь true только для не-эмулятора. `.\scripts\build_native.ps1` → exit 0,
  ctest **27/27 passed** (`test_input`, `test_loop`, `test_hid` в том числе).
- **A4-03 (коммит `A4-03: web: ...`)**: `src/platform/hid_web.cpp` (`#ifdef __EMSCRIPTEN__`) —
  `fs_hid_buffer()`/`fs_hid_push()` через `EMSCRIPTEN_KEEPALIVE` (направление JS → C; `EM_JS` умеет
  только C → JS) пишут разобранный отчёт в `InputQueue<64>`, откуда `popNearest` берёт главный цикл.
  `WebHid` внутри держит цепочку WebHID → SDL Gamepad → клавиатурный эмулятор. `web/shell.html`:
  кнопка «Подключить пульт», `navigator.hid.requestDevice({filters:[{vendorId:0x1209,productId:0x4F54}]})`
  только по жесту, авто-подключение ранее разрешённых через `getDevices()`, `inputreport` →
  `HEAPU8` → `fs_hid_push`, обработка `disconnect`, кнопка disabled без `navigator.hid`.
  `sim/loop.cpp`: в WASM первым идёт `hid_create_web()`. `.\scripts\build_wasm.ps1` → exit 0
  (ace.wasm 586.9 KB). Браузер на `http://127.0.0.1:8765/index.html`: страница крутится,
  JS-исключений нет; мост проверен вручную (`_fs_hid_push`/`_fs_hid_buffer`/`HEAPU8` доступны,
  синтетический отчёт прошёл без исключения). Error-level записи консоли — это диагностика самого
  приложения в stderr (мир/спавн/input) через `printErr` (так было и до задачи) плюс warning
  `ScriptProcessorNode` из SDL-аудио; ошибок JS нет.
- **A4-02 (коммит `A4-02: platform: ...`)**: `src/platform/hid_linux.cpp` (`#if defined(__linux__) && !defined(__EMSCRIPTEN__)`) —
  перебор `/dev/hidraw*`, `HIDIOCGRAWINFO` по VID/PID `1209:4F54`, `O_RDONLY|O_NONBLOCK|O_CLOEXEC`,
  неблокирующий `read(64)` → общий `hid_parse_crsf_report`, timestamp `clock_gettime(CLOCK_MONOTONIC)`,
  попытка `EVIOCGRAB` (на hidraw может вернуть `ENOTTY` — игнорируется). `src/platform/timer_linux.cpp`
  (`clock_gettime`) и guard `timer_win.cpp` (`_WIN32`) — иначе Linux-таргет не компилировался вовсе.
  `README.md`: udev-правило `99-ace-fpv.rules` для `hidraw` + строка о приоритете источников ввода.
  `.\scripts\build_native.ps1` → exit 0, ctest **27/27 passed** (Windows-ветка не сломана),
  `.\scripts\build_wasm.ps1` → exit 0. Linux-файлы на этой машине не скомпилировать (нет WSL-дистрибутива
  и Linux-sysroot) — код под `#ifdef`, Windows/WASM сборки его не видят; нужна проверка на Linux-хосте.

### [DONE]

- **Ветка:** `agent/agent4-platform-input/A4-04-real-hid-integration`, 4 коммита:
  `ecbb363` A4-05, `ef173a0` A4-04, `d57dfe8` A4-03, `a153095` A4-02 (+ этот отчёт).
- **PR:** #37 — https://github.com/kotik-1337/fpv_sim/pull/37 (не мержить: решение оркестратора).
- **Итоговая проверка:** `.\scripts\build_native.ps1` → exit 0, ctest **27/27 passed**;
  `.\scripts\build_wasm.ps1` → exit 0; браузер на `127.0.0.1:8765` — сцена ~22 FPS, JS-ошибок нет,
  мост WebHID проверен синтетическим отчётом.
