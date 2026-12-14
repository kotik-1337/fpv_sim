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

## A4-13 (P1) / A4-14 (P3) — CLI превью локаций и hot reload

Ветка: `agent/agent4-platform-input/A4-13-loc-preview` (worktree `agent3d`, от origin/main `6cfadd3`,
DSL уже слит). Задача: CLI `.loc` без окна, hot reload в запущенном приложении, чистый разбор аргументов.

### [PLAN]

- **Новые файлы:** `include/sim/loc_cli.h` + `src/sim/loc_cli.cpp` — чистый разбор argv (`loc_cli_parse`),
  headless-исполнение (`loc_cli_run`: сводка/таблица/экспорт), печать сводки и нормализованный экспорт.
  `main.cpp` остаётся тонким: loc-опции → `loc_cli_*`, остальные (`--bench/--hud/--record/--replay/--no-vsync`)
  обрабатываются как раньше.
- **CLI:** `--loc=<file>` (разбор + сводка + валидация; exit 1 и `файл:строка: причина` при ошибке),
  `--loc-check=<dir|file>` (таблица по всем `.loc`, exit 1 при любой ошибке),
  `--loc-export=<file> --loc-export-out=<txt>` (нормализованный дамп), `--loc-watch` (A4-14).
- **Hot reload (A4-14):** `--loc-watch` вместе с `--loc` запускает приложение; mtime+size файла
  проверяются раз в 250 мс; при изменении — повторный разбор, при ошибке старый мир сохраняется,
  при успехе мир перегенерируется и GL-ресурсы пересоздаются через существующий путь
  `render_shutdown()` (`gfx_shutdown`) → `gfx_init()` → `render_init()` + пересоздание FBO/поста/HUD.
- **Тест:** `tests/test_loc_cli.cpp` — флаги, дефолты, ошибки, конфликты, сосуществование с общими
  опциями, exit code'ы headless-режимов на временных файлах.

### [PROGRESS]

- **CLI (A4-13).** `include/sim/loc_cli.h` + `src/sim/loc_cli.cpp`:
  `loc_cli_parse` разбирает только `--loc*`-опции (общие флаги не трогает), `loc_cli_run` выполняет
  headless-режимы, `loc_cli_summary_file`/`loc_cli_print_summary` печатают сводку, `loc_cli_export_txt`
  пишет нормализованный дамп. `src/sim/main.cpp` вызывает их до `sim_run()`; при `--loc-watch`
  файл сначала валидируется, потом приложение запускается с этим миром.
- **Семантика:** `--loc=<file>` без `--loc-watch` — headless (сводка, exit 0/1, окно не открывается);
  `--loc=<file> --loc-watch` — запуск приложения + hot reload; `--loc-check` и `--loc-export` — headless.
- **Hot reload (A4-14).** `sim/loop.cpp`: `sim_set_location(path, watch)`; mtime+size проверяются раз в
  250 мс; при изменении файл перечитывается. Ошибка печатает `файл:строка` и сохраняет старый мир;
  успех — `world_generate(loc, …)` + пересоздание GL через существующий путь
  `render_shutdown()` (`gfx_shutdown`) → `gfx_init` → `render_init` → `create_frame_gl`/`hud_init`,
  затем `phys_init`/`phys_reset`/`fc_reset`. Статус «loc reloaded N ms» виден в заголовке окна.
- **Тест.** `tests/test_loc_cli.cpp`: дефолты, каждый флаг, 9 ошибочных комбинаций, сосуществование
  с `--bench/--hud/--record/--replay`, exit code'ы (`--loc-check` файла/каталога, `--loc`, экспорт)
  на временных файлах.

Примеры вывода:

```
ace --loc=locations/open_dune.loc
location "Dune Basin"
  file:       locations/open_dune.loc
  schema:     1
  seed:       0x00C0FFEE (12648430)
  archetype:  open
  hash:       0xFDC527C62CE8CB4A
  terrain:    heightfield (cell 2, height_max 25)
  lighting:   outdoor_day
  kit:        open_rocks_v1
  counts:     zones 2  rules 3  anchors 1  sectors 4  gates 4  pins 0
  route:      start (0, 0, 0.5) heading 0
```

```
ace --loc-check=locations
OK    locations/minimal.loc            hash 0x9547600EC3961792  Minimal          open/heightfield
OK    locations/open_dune.loc          hash 0xFDC527C62CE8CB4A  Dune Basin       open/heightfield
OK    locations/parking.loc            hash 0xB2FCB6147EAF3BD3  Sublevel B       garage/levels
OK    locations/stadium.loc            hash 0xFE2B122DDFAC9580  Night Bowl       stadium/bowl

4 файлов, 0 ошибок
```

```
ace --loc=<bad>.loc   →  <bad>.loc:3: неизвестное объявление 'bogus' (…); exit 1
```

Hot reload, проверенный прогоном `--loc=watch.loc --loc-watch --bench=60 --no-vsync`
(файл touch → битый schema → исправление):

```
[world] location=Dune Basin seed=0x00C0FFEE schema=1 hash=0xFDC527C62CE8CB4A
[loc] reloaded "Dune Basin" hash=0xFDC527C62CE8CB4A in 200 ms
[loc] reload failed, старый мир сохранён: watch.loc:4: неподдерживаемая версия схемы 2 (поддерживается 1)
[loc] reloaded "Dune Basin" hash=0xFDC527C62CE8CB4A in 144 ms
```

### [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0; ctest **33/33 passed** (добавлен `test_loc_cli`).
  `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 642.3 KB).
- **Файлы:** `include/sim/loc_cli.h` (новый), `src/sim/loc_cli.cpp` (новый),
  `tests/test_loc_cli.cpp` (новый), `src/sim/main.cpp`, `src/sim/loop.cpp`, `include/sim/loop.h`,
  этот отчёт.
- **Ручная проверка:** `--loc`, `--loc-check` (каталог и файл, exit 0/1), `--loc-export`,
  обычный запуск без опций, hot reload (лог выше). Визуальную приёмку сцены после reload
  (GL-ресурсы) должен подтвердить Agent 9 — я проверял работоспособность по логу и отсутствию падения.
- **Ветка:** `agent/agent4-platform-input/A4-13-loc-preview`.
- **PR:** #46 — https://github.com/kotik-1337/fpv_sim/pull/46 (не мержить: решение оркестратора).

## A4-15 (P1) / A4-16 (P2) — hot plug и список устройств пульта

Ветка: `agent/agent4-platform-input/A4-15-hotplug-devices` (worktree `agent3d`, от origin/main `77ffda9`).
Сценарий пользователя: RadioMaster Pocket `1209:4F54` виден только при запуске «на холодную»;
нужно подхватывать пульт на ходу и показывать список устройств.

### [PLAN]

- **A4-16 (список и выбор).** Аддитивно в `include/platform/hid.h`:
  `struct HidDeviceInfo { u16 vid, pid; char product[64], manufacturer[32], serial[32]; u8 index; }`,
  `u32 hid_enumerate(HidDeviceInfo* out, u32 max)`, `bool hid_select_device(u8 index)`.
  Нейтральный слой `include/platform/hid_hotplug.h` + `src/platform/hid_hotplug.cpp`:
  `IHidBackend` (enumerate/open/rescan_requested/shutdown), `HidHotplug` (стабильная сортировка
  по vid/pid/manufacturer/product/serial, index = позиция, выбор устройства, состояние hot plug),
  глобальный менеджер для API `hid.h`.
- **Платформенные бэкенды.** Windows `hid_win.cpp`: SetupAPI-перечисление интерфейсов
  `1209:4F54` (сначала joystick/gamepad usage page 1, иначе любой), строки product/manufacturer/serial
  через `HidD_Get*String`, дедуп по серийнику, открытие по index. Linux `hid_linux.cpp`: скан
  `/dev/hidraw*` c `HIDIOCGRAWINFO`/`HIDIOCGRAWNAME`/`HIDIOCGRAWUNIQ`. Web `hid_web.cpp`:
  таблица устройств из JS (`navigator.hid.getDevices`).
- **A4-15 (hot plug).** `enum HidEventType { HID_EVT_CONNECTED = 1, HID_EVT_DISCONNECTED = 2 }`
  (0 зарезервирован под «нет события») и `u32 hid_poll_events(HidDeviceInfo* info)`.
  Windows: `WM_DEVICECHANGE` (message-only окно HID-слоя, сообщения разбирает SDL-насос) +
  резервное пересканирование раз в 500 мс. Linux: периодический скан раз в 500 мс.
  WebHID: `navigator.hid.addEventListener('connect'/'disconnect')` → синхронизация таблицы в C →
  флаг «пересканировать». Менеджер владеет открытым `IHid` пульта: connect → open,
  disconnect → close/delete, замена устройства → disconnect+connect.
- **Интеграция `sim/loop.cpp` (минимальная).** `init_input()`: пульт из менеджера, иначе
  fallback (SDL Gamepad → клавиатура). `update_input_hotplug()` раз в кадр: disconnect → очистка
  `InputPipeline`, нейтраль и fallback; connect → открытый пульт. Статус в заголовке окна и
  `hid_connected()`/`hid_device_name()` для UI. `InputPipeline`/replay не меняются.
- **Тесты `tests/test_hid.cpp`.** Фейковый бэкенд: enumerate/sort/index, выбор устройства,
  state machine connect/disconnect/reconnect, 500 мс-гейт и hint «пересканировать»,
  замена устройства, отсутствие утечек (open/close/live) на 10 циклах.
- **Проверка.** `.\scripts\build_native.ps1` (exit 0, все ctest), `.\scripts\build_wasm.ps1`
  (exit 0) + браузерная консоль без JS-ошибок.

### [PROGRESS]

- **A4-16 (commit `A4-16: hid: ...`)**: `hid.h` — `HidDeviceInfo` + `hid_enumerate`/`hid_select_device`;
  `hid_hotplug.h/.cpp` — `IHidBackend`, `HidHotplug` (стабильная сортировка вставками, index = позиция,
  выбор устройства), глобальный менеджер. Windows: SetupAPI-перечисление с фильтром по пути
  `vid_/pid_` (чужие интерфейсы не открываются), приоритет joystick/gamepad, строки через
  `HidD_Get*String`, дедуп по серийнику, `open_index` для `WinHid(index)`. Linux: скан `/dev/hidraw*`.
  Web: таблица устройств из JS (`fs_hid_devices_clear/fs_hid_device/fs_hid_rescan/fs_hid_scratch`),
  `web/shell.html` синхронизирует список после `getDevices`/`requestDevice`/`disconnect`.
  `tests/test_hid.cpp`: сортировка/index/лимит max, стабильность равных ключей, выбор устройства.
  `.\scripts\build_native.ps1` → 34/34, `.\scripts\build_wasm.ps1` → exit 0.
- **A4-15 (commit `A4-15: hid: ...`)**: API `HidEventType` (`HID_EVT_CONNECTED = 1`,
  `HID_EVT_DISCONNECTED = 2`: 0 зарезервирован под «нет события»), `hid_poll_events`,
  `hid_connected`, `hid_device_name`. `HidHotplug` владеет открытым `IHid` пульта: connect → open,
  disconnect → close/delete, замена устройства → DISCONNECTED+CONNECTED в очереди; резервный скан
  раз в 500 мс (`HID_HOTPLUG_SCAN_US`), событие ОС (`IHidBackend::rescan_requested`) обходит интервал.
  Windows: `WM_DEVICECHANGE` ловит message-only окно внутри HID-слоя (`RegisterDeviceNotificationW`),
  а не `window_sdl.cpp`: файл окна принадлежит Agent 3 (зона), а SDL-насос и так диспетчеризует чужие
  окна в их WndProc; плюс 500 мс-скан как гарантия. WebHID: `navigator.hid` connect/disconnect →
  синхронизация таблицы → `fs_hid_rescan`. Linux: периодический скан (задание разрешает вместо inotify).
  `sim/loop.cpp`: `init_input()` (пульт из менеджера, иначе fallback gamepad → эмулятор),
  `update_input_hotplug()` раз в кадр (disconnect: `g_input.clear()` + нейтраль + fallback;
  connect: открытый пульт), статус в заголовке окна; `InputPipeline`/replay не менялись.
  `tests/test_hid.cpp`: state machine connect/disconnect/reconnect, 500 мс-гейт и hint,
  замена устройства (2 события), 10 циклов без утечек (live 0, opens = closes = 10).

### [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **34/34 passed** (включая `test_hid` с
  6 новыми сценариями); `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 672.7 KB).
- **Браузер:** страница `http://127.0.0.1:8766/index.html` (порт 8765 был занят чужим старым
  сервером) — приложение крутится, JS-исключений нет; экспорты `_fs_hid_devices_clear/_fs_hid_device/
  _fs_hid_rescan/_fs_hid_scratch` доступны, синтетический вызов таблицы устройств прошёл без ошибок.
- **Ручной smoke:** `build\ace.exe --bench=1 --no-vsync` без пульта → `[sim] input: keyboard-emulator`,
  BENCH-строка напечатана, падения нет (hot plug-скан каждые 500 мс работает).
- **Файлы:** `include/platform/hid.h`, `include/platform/hid_hotplug.h` (новый),
  `src/platform/hid_hotplug.cpp` (новый), `src/platform/hid_win.cpp`, `src/platform/hid_linux.cpp`,
  `src/platform/hid_web.cpp`, `src/sim/loop.cpp`, `web/shell.html`, `tests/test_hid.cpp`, этот отчёт.
- **Ветка:** `agent/agent4-platform-input/A4-15-hotplug-devices`.
- **PR:** #54 — https://github.com/kotik-1337/fpv_sim/pull/54 (не мержить: решение оркестратора).

## A4-17 (P1) — исправления QA findings A6-21 (hot plug пульта)

Ветка: `agent/agent4-platform-input/A4-17-hotplug-fixes` (worktree `agent3d`, от origin/main `6b9ce49`,
включает `tests/test_radio_qa.cpp` из A6-21). Источник: findings A6-21-1..4 в отчёте Agent 6.

### [PLAN]

- **A6-21-1 (BUG):** при `rescan()` клампить `selected_` к заполненному срезу (`filled ? filled - 1 : 0`):
  устаревший index уходил в `backend_->open()`, пульт молча не переоткрывался. Регрессия: в repro
  `test_hotplug_selected_index_stale` проверять `selected()==0`, `last_open_index==0`, `connected()`.
- **A6-21-2 (low):** `select()` отклоняет `index >= min(n, HID_DEVICES_MAX)` — открыть можно только
  index из заполненного среза `enumerate`.
- **A6-21-3 (low):** `ensure_open()` возвращает bool; `HID_EVT_CONNECTED` порождается только после
  успешного open, успешный повторный open тоже порождает событие (по нему цикл обновляет
  `g_radio_connected`).
- **A6-21-4 (наблюдение):** правка была бы в `src/ui/radio.cpp` (зона Agent 5) — не трогаю,
  зафиксировать отдельной задачей A5.
- Проверка: `.\scripts\build_native.ps1` (exit 0, все ctest), `.\scripts\build_wasm.ps1` (input затронут).

### [PROGRESS]

- `HidHotplug::rescan()`: после сортировки `if (selected_ >= filled) selected_ = filled ? filled - 1 : 0;`
  `info` берётся как `list[selected_]` (кламп уже гарантирует диапазон).
- `HidHotplug::select()`: `if (index >= n || index >= HID_DEVICES_MAX) return false;` — `selected_`
  при отказе не меняется.
- `HidHotplug::ensure_open()` → `bool` (true только когда устройство открыто этим вызовом);
  защита `selected_ >= HID_DEVICES_MAX` перед `open`. Во всех ветках `rescan()` событие CONNECTED
  отправляется только при `ensure_open() == true`.
- `tests/test_radio_qa.cpp` (файл Agent 6, координированная правка по заданию): диагностические repro
  превращены в регрессионные ассерты: stale index (`selected()==0`, `last_open_index==0`, `connected()`),
  overflow (`!select(9)`, `selected()==0`), отказ open (события нет; после успешного повтора —
  CONNECTED; повторный скан без устройства не шумит).
- В worktree были чужие незакоммиченные изменения (world/terrain от Agent 3d) — не трогал и не коммитил.

### [DONE]

- **A6-21-1** → кламп `selected_` в `rescan()` → `test_hotplug_selected_index_stale`:
  `selected=0 devices=1 connected=1 last_open=0` (было `selected=1 ... connected=0 last_open=1`).
- **A6-21-2** → проверка среза в `select()` → `test_hotplug_device_list_overflow`:
  `select(9)=0 selected=0` (было `select(9)=1 selected=9`).
- **A6-21-3** → CONNECTED после успешного open + событие на повторный успех →
  `test_hotplug_open_failure_retry`: при отказе события нет; повтор даёт `CONNECTED connected=1 opens=1`.
- **A6-21-4** → не моя зона: отдельная задача **A5**: при отключении пульта в середине калибровки
  `radio_cal_feed()` (в `src/ui/radio.cpp`) продолжает принимать семплы fallback-источника;
  пользователь может сохранить калибровку с эмулятора, думая, что это пульт. Вариант решения:
  отменять/приостанавливать мастер по `HID_EVT_DISCONNECTED`.
- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **36/36 passed** (`test_radio_qa`, `test_hid`
  зелёные). `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 681.8 KB).
- **Файлы:** `include/platform/hid_hotplug.h`, `src/platform/hid_hotplug.cpp`,
  `tests/test_radio_qa.cpp`, этот отчёт.
- **Ветка:** `agent/agent4-platform-input/A4-17-hotplug-fixes`; коммит
  `A4-17: hid: fix stale selection and connected events`.
- **PR:** #58 — https://github.com/kotik-1337/fpv_sim/pull/58 (не мержить: решение оркестратора).

## A4-18 (P2) — round-trip `--loc-export` → `loc_parse` → тот же `loc_hash`

Ветка: `agent/agent4-platform-input/A4-18-loc-export-roundtrip` (worktree `agent3e`, от origin/main `8cdaf79`).
Источник: finding A6-20-1 (Agent 6). XFAIL-тест `tests/test_loc_golden.cpp` не редактировался.

### [PLAN]

- Причины из A6-20-1: у `location` нет `{}`; у `circle` печатались 4 числа; пустые имена писались как `-`;
  пустой `style`; потерян `track_length`; финальный `hash` без `#`.
- Сериализатор: полный документ схемы 1 (все хэшируемые поля явно), имена всегда в кавычках с
  экранированием `"` и `\`, f32 через `%.9g` (9 значащих цифр достаточно для побитового round-trip
  binary32), детерминированный порядок секций; хэш в конце — только `#`-комментарий.
- Проверка: `.\scripts\build_native.ps1` → exit 0, все ctest; вручную export→parse→hash для
  `locations/*.loc` и стресс-файла со спецсимволами.

### [PROGRESS]

- `src/sim/loc_cli.cpp`: `loc_cli_export_txt` переписан: `location "<имя>" { … }` и все секции
  (`schema`, `seed`, `archetype`, `terrain`, `palette`, `lighting`, `kit`, `zone`, `rule`, `anchor`,
  `route`, `pin`, `constraints`); `track_length` добавлен в `constraints`; `hash` → `# hash 0x…`.
- Помощники `write_num` (`%.9g`) и `write_str` (кавычки + экранирование); формы зон по `shape`:
  rect 4 числа, circle 3, ring 2.
- Пустые имена (`rule zone/material`, `sector style`, `gate anchor`, `zone theme/tag`) пишутся
  как `""`, а не `-`.
- `docs/locations/loc-dsl-guide.md` §11.2: актуальные флаги CLI вместо «ещё не реализован» +
  контракт round-trip выгрузки.

### [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **39/39 passed**.
- **Round-trip (hash исходного файла → hash повторного разбора выгрузки):**

  | локация | исходный hash | после export→parse | результат |
  |---|---|---|---|
  | `minimal.loc` | `0x77D5FE8CEE8C91B2` | `0x77D5FE8CEE8C91B2` | совпал |
  | `open_dune.loc` | `0x17784D515109029C` | `0x17784D515109029C` | совпал |
  | `parking.loc` | `0xD67CDFF8C07D2531` | `0xD67CDFF8C07D2531` | совпал |
  | `stadium.loc` | `0x5E84251A49C9916A` | `0x5E84251A49C9916A` | совпал |

- **До фикса:** разбор выгрузки падал: `build\loc_rt\open_dune.txt:3: ожидалось '{' после имени
  локации` (та же ошибка, что в A6-20-1).
- **Идемпотентность текста:** `export(parse(export(desc)))` побайтно равен первому экспорту для
  4 локаций и стресс-файла (кавычки/слэш в имени, пустые строки, circle/ring, pin, пустой style,
  palette -1).
- **Файлы:** `src/sim/loc_cli.cpp`, `docs/locations/loc-dsl-guide.md`, этот отчёт.
- **Ветка:** `agent/agent4-platform-input/A4-18-loc-export-roundtrip`; коммит
  `A4-18: tool: loc-export round-trip`.
- **PR:** #64 — https://github.com/kotik-1337/fpv_sim/pull/64 (не мержить: решение оркестратора).

## A4-21 (P0) — StickSample v2: 16 каналов, 24+ кнопки, layout, axis mapping

Ветка: `agent/agent4-platform-input/A4-21-sticksample-v2` (worktree `agent3a`, от origin/main `c7c8375`).
Major change `StickSample` согласован оркестратором (пользователь RadioMaster Pocket: «левый стик
совсем не видит», кнопки на CH9–10, нужно 16 каналов).

### [PLAN]

- `StickSample` v2: `ch[16]`, `axis_count`, `buttons u32` (24 бита classic / до 32 advanced),
  `layout` (classic/advanced), `t_us`, `seq`; обновить всех потребителей (loop, эмулятор,
  fallback, web, replay).
- Разбор: classic 19 байт = 3 байта кнопок + 8×u16; advanced = N×u16 + кнопки по смещению `N*2`.
  Layout определять по HID report descriptor (Windows `IOCTL_HID_GET_REPORT_DESCRIPTOR`,
  Linux `HIDIOCGRDESC`, WebHID `collections`), а не только по длине.
- Левый стик: проследить путь Z/Rx → `ch[]` → `make_fc_input`; дамп `hid_dump_channels()`;
  `source_ch[4]` mapping как API для A5c.
- Replay: формат v2 (ch[16], buttons u32, layout, axis_count), чтение v1 сохранить.
- Тесты на оба layout, 16 каналов, кнопки, левый/правый стик, replay v1/v2, эмулятор.

### [PROGRESS]

**ABI v2** (`include/platform/hid.h`):

```cpp
struct StickSample {
    u64 t_us;        // монотонная метка времени, мкс
    i16 ch[16];      // каналы 1000..2000; индекс = позиция в отчёте
    u32 buttons;     // bit0 = CH9, bit1 = CH10, ... bit23 = CH32
    u8  axis_count;  // сколько осей реально в отчёте (classic 8, advanced N)
    u8  layout;      // HidLayout: UNKNOWN/CLASSIC/ADVANCED
    u8  seq;
};
```

`sizeof(StickSample) == 48` (закреплено `static_assert` в `tests/test_hid.cpp`), POD, копируется
очередью ввода и replay побайтно. Поля `ch[8..15]` и `axis_count/layout/buttons` аддитивны:
старые потребители, читавшие `ch[0..3]`, работают без изменений.

**Раскладки и кнопки** (`src/platform/hid_crsf.cpp`, `hid_parse_report()`):

| layout | поля отчёта | оси | кнопки |
|---|---|---|---|
| classic (EdgeTX USB Joystick по умолчанию) | 3 байта кнопок, затем оси | `[3..18]` 8×u16 LE X,Y,Z,Rx,Ry,Rz,S1,S2 | 24 бита `[0..2]` |
| advanced | N×u16 осей, затем кнопки, батарея, D-pad | `[0..N*2-1]` | 3 байта с `N*2` (EdgeTX 2.11: до 4 байт/32) |

- `axis_count` = N из дескриптора (classic всегда 8).
- Логические **CH9..CH16 = младшие 8 бит `buttons`**: CH9 = bit0 (кнопка 1 EdgeTX),
  CH10 = bit1, … CH16 = bit7; далее CH17..CH32 = bit8..bit23. Это ровно EdgeTX
  (`channelOutputs[i+8] > 0` → кнопка i), поэтому классификатор каналов и UI видят
  CH9/CH10 на тех же битах.
- `prefix_bytes`: Windows/Linux `read()` отдают report ID первым байтом, если он есть в
  дескрипторе; WebHID передаёт `reportId` отдельно, поэтому у web префикс всегда 0.
- AUTO без дескриптора сохраняет прежнюю трактовку: 19 байт = classic, ≥18 = advanced §6.11
  (8 осей, кнопки с 16). 19-байтный отчёт **неоднозначен** (classic 3+16 или advanced
  8 осей + 3 кнопки без батареи) и разрешается только дескриптором.

**Descriptor-driven путь:** `hid_parse_report_descriptor()` разбирает сырой HID report
descriptor (Global/Local/Main items): порядок Input-полей (кнопки первыми = classic,
оси первыми = advanced), число осей, ширину кнопок и наличие Report ID. Windows получает
дескриптор через `IOCTL_HID_GET_REPORT_DESCRIPTOR` (0x000B0007) в `WinHid::open()`,
Linux — через `HIDIOCGRDESC`, web — через `device.collections` в `shell.html`
(`fs_hid_push(t_us, len, layout, axis_count, button_bytes)`). В лог при открытии:
`[hid] descriptor: layout=classic axes=8 buttons=3B prefix=0`.

**Почему не виден левый стик.** Путь осей в classic-отчёте (EdgeTX source `usb_joystick.cpp`):
X=CH1 (правый H), Y=CH2 (правый V), Z=CH3 (левый V, газ), Rx=CH4 (левый H, yaw) →
`ch[0..3]` → `make_fc_input`. Тест `test_v2_sticks_path` доказывает, что при корректном
разборе левый стик реально доходит до `ch[2]/ch[3]`, правый — до `ch[0]/ch[1]`.
Найденные причины «не виден» (по убыванию уверенности):

1. **Нет mapping канал → логическая ось**: `make_fc_input` жёстко считает `ch[0..3]`
   за AETR. При TAER (частый порядок RadioMaster/Betaflight) CH1=Throttle: левый стик
   управляет roll, а «газ»/«yaw» сидят на правом стике. A7-12-F04.
2. **Advanced с N ≠ 8**: парсер брал ровно 8 осей и кнопки с байта 16; при N<8 оси
   читались с мусора, при N>8 старшие оси и кнопки терялись (A7-12-F03).
3. **buttons u16**: третий байт кнопок (CH17..CH24) отбрасывался.
4. **Report ID**: если дескриптор объявляет Report ID, отчёт сдвинут на байт — все пары
   осей «переезжают»; теперь префикс учитывается.
5. Калибровочный гейт и окна захвата (центр включает газ, 4.3 с на все оси) — зона A5c
   (A7-12-F05/F06/F10), в этом PR не менялись.

Пары байт левого стика: при buttons-first **Z = байты 7-8, Rx = 9-10**; при axes-first
**Z = 4-5, Rx = 6-7**. Замечание: в отчёте A4-20 пример лога с «axes-first» помечен как
синтетический (`tests/test_radio_probe.cpp` подаёт raw-пары 0-1/2-3/4-5/6-7), поэтому это
не доказательство от реального устройства. Ground truth даёт строка `descriptor:` в
probe-логе и F3-дамп на самом пульте.

**Mapping API для A5c** (`hid.h`): `HidAxisMap { u8 source_ch[4] }` (0=Roll, 1=Pitch,
2=Throttle, 3=Yaw → индекс `StickSample.ch`), `hid_axis_map_default()` = `{0,1,2,3}`,
`hid_axis_map_valid/apply`, `hid_set_axis_map/hid_axis_map`. `sim/loop.cpp` применяет
mapping к отчётам пульта (layout CLASSIC/ADVANCED) до калибровки и отдаёт его же UI/HUD,
поэтому мастер захватывает оси уже в логическом порядке. Эмулятор/геймпад (layout
UNKNOWN) не переставляются. A5c остаётся: хранить `source_ch` в `StickCalibration`
(CAL_VERSION=2), вызывать `hid_set_axis_map()` при загрузке/сохранении профиля.

**Диагностика:** `hid_dump_channels()` печатает последний отчёт (layout, axes, buttons,
сырые ch, логические оси) и таблицу 16 каналов с типом/нажатием; в игре вызывается по
**F3** (edge), в тестах — smoke.

**Replay** (`include/sim/replay.h`, `src/sim/replay.cpp`): версия 2, кадр 56 байт
`t_us u64 | ch[16] i16 | tick u32 | buttons u32 | seq | layout | axis_count | flags | reserved[4]`.
Чтение v1 (кадр 40 байт) сохранено: `ch[8..15] = 1500`, `buttons` из u16,
`layout = UNKNOWN`, `axis_count = 8`. Детерминизм не изменился: физика использует
`ch[0..3]`, хэш состояния в тестах совпадает.

### [DONE]

- **API:** `StickSample` v2; `HidLayout`; `HidReportDesc`; `hid_parse_report()`;
  `hid_parse_report_descriptor()`; `HidAxisMap`; `hid_dump_channels()`.
- **Файлы:** `include/platform/hid.h`, `src/platform/hid_crsf.cpp`, `hid_win.cpp`,
  `hid_linux.cpp`, `hid_web.cpp`, `hid_fallback.cpp`, `input_emulator.cpp`,
  `src/sim/loop.cpp`, `include/sim/replay.h`, `src/sim/replay.cpp`,
  `include/sim/radio_probe.h`, `src/sim/radio_probe.cpp`, `web/shell.html`.
- **Тесты:** `tests/test_hid.cpp` (+6: кнопки 24 бита и CH9/CH10, advanced N+prefix,
  classic с prefix, левый/правый стик по парам байт, axis map, descriptor classic/advanced/report ID),
  `tests/test_input.cpp` (v2-поля эмулятора), `tests/test_replay.cpp` (v2 round-trip старших
  каналов/кнопок и чтение v1-фикстуры), `tests/test_radio_qa.cpp` (mapping в гейте
  `make_fc_input` до калибровки).
- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **44/44 passed**
  (`test_bounce`, `test_dynamic`, `test_integration`, `test_hid`, `test_replay`,
  `test_radio_qa` зелёные); `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 750.8 KB).
- **Ветка:** `agent/agent4-platform-input/A4-21-sticksample-v2`; коммит
  `A4-21: hid: StickSample v2 (16 channels, buttons, axis mapping)`.
- **PR:** #78 — https://github.com/kotik-1337/fpv_sim/pull/78 (не мержить: решение оркестратора).

## A4-20 (P1) — интерактивная проверка пульта `--radio-probe`

Ветка: `agent/agent4-platform-input/A4-20-radio-probe` (worktree `agent3c`, от origin/main `064becb`).
Дизайн: `docs/features/radio-probe.md` + дополнение по ресерчу A7-12 (диагностика сырых байт).
A4-19 (`HidChannelInfo`) не слит — используем `StickSample.ch[0..7]` (CH1..CH8 + buttons bitmask).

### [PLAN]

- CLI `ace.exe --radio-probe [--probe-out=FILE] [--probe-sec=2]`; разбор флагов — чистая функция.
- Открытие реального HID: `hid_create_native()` → `hid_create_fallback()`; без клавиатурного
  эмулятора и без записи на пульт. Нет устройства → exit 2.
- 8 шагов из дока (центр; левый H/V; правый H/V; тумблеры; кнопка; покой) с русскими подсказками,
  захват `--probe-sec` секунд на шаг, Enter = пропустить шаг / закончить захват раньше.
- Анализ: ось = канал с максимальным ходом среди «аналоговых» (>= 4 значений), инверсия по первому
  отклонению, конфликт «один канал на две оси», no movement, тумблеры 2–3 значения, momentary,
  кнопки, deadband по шуму шага «покой», рекомендованный Mode 2 маппинг.
- Дополнение A7-12: sink сырых отчётов в HID-слое; в лог — объявленная и фактическая длина отчёта,
  hex последнего raw-отчёта, `raw16` (u16 до масштабирования), per-byte diff по шагам, гипотезы
  center=1024/2048, layout 19-byte classic vs 64-byte, карта канал → байты.
- Тест `tests/test_radio_probe.cpp` на синтетическом потоке, реальное устройство не нужно.

### [PROGRESS]

- `include/platform/hid.h` + `src/platform/hid_crsf.cpp`: аддитивный перехват сырых отчётов
  (`hid_set_raw_sink`, `hid_emit_raw_report`) и объявленная длина input-отчёта
  (`hid_input_report_length`/`hid_set_input_report_length`); замороженные `IHid`/`StickSample`
  не менялись. `hid_win.cpp` (overlapped read + HIDP_CAPS), `hid_linux.cpp` (hidraw read) и
  `hid_web.cpp` (fs_hid_push) отдают сырой отчёт до разбора; в игре sink не задан.
- `include/sim/radio_probe.h` + `src/sim/radio_probe.cpp`: чистый разбор флагов,
  статистика шага (`probe_step_feed`, `probe_step_feed_raw`), анализ (`probe_analyze`),
  Markdown-лог (`probe_write_log`) и запуск (`radio_probe_run`). `src/sim/main.cpp`
  диспетчеризует `--radio-probe` до loc-опций.
- `tests/test_radio_probe.cpp`: разбор флагов и 9 ошибок; ось на неожиданном канале; тумблер CH5
  отвергнут как ось; инверсия; нет движения; шум/deadband и дрейф; конфликт; тумблер/momentary/
  кнопки; unipolar газа; raw-диагностика (center 1024, layout 19, `YAW 7-8(raw CH4)`, нечётный
  префикс кнопок) и формат лога.

### [DONE]

- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **42/42 passed** (добавлен `test_radio_probe`);
  `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 744.1 KB).
- **Запуск:** `build\ace.exe --radio-probe [--probe-out=FILE] [--probe-sec=2]`.
  Без пульта → exit 2 (`ace: пульт не найден...`); кривые флаги → exit 1 с usage;
  `--probe-sec` 1..60. Enter во время отсчёта = пропустить шаг, во время захвата = закончить раньше.
- **Файлы:** `include/sim/radio_probe.h` (новый), `src/sim/radio_probe.cpp` (новый),
  `tests/test_radio_probe.cpp` (новый), `include/platform/hid.h`, `src/platform/hid_crsf.cpp`,
  `src/platform/hid_win.cpp`, `src/platform/hid_linux.cpp`, `src/platform/hid_web.cpp`,
  `src/sim/main.cpp`, этот отчёт.
- **Пример итогового блока лога** (синтетический прогон через те же функции):

```
## Итог

axis detection: YAW -> CH4 (min 1500 max 2000 invert no)
                THROTTLE -> CH3 (min 1000 max 2000 invert no, unipolar)
                ROLL -> CH1 (min 1000 max 1500 invert yes)
                PITCH -> CH2 (min 1500 max 2000 invert no)
expected Mode 2: ROLL=CH1 PITCH=CH2 THROTTLE=CH3 YAW=CH4
switches: CH5 = SWITCH_3 (rest 1000, pressed 2000), CH6 = MOMENTARY (rest 1500, pressed 2000)
buttons: mask 0x0004, pressed=1 (high)
deadband: 5 us
warnings: ROLL inverted (expected right -> 2000)
mapping: AETR / Mode 2 -> ROLL=CH1(inv yes) PITCH=CH2(inv no) THROTTLE=CH3(inv no) YAW=CH4(inv no)
center hypothesis: 1024 (11-bit): парсер ждёт центр 2048 и сдвигает ось к 2000 (CH4 и ещё 3 из 4)
layout hypothesis: actual 19..19 -> 19-byte classic (8x u16 + 3 buttons?); оси на чётных u16 от байта 0 (axes-first), менялись байты 1..7, пар чёт/нечёт 3/0
channel bytes: YAW 7-8(raw CH4) THROTTLE 5-6(raw CH3) ROLL 2-2(raw CH1) PITCH 3-4(raw CH2)
```

- **Ветка:** `agent/agent4-platform-input/A4-20-radio-probe` (коммиты `76e9153`, `02b48b8`, `19204de`).
- **PR:** #75 — https://github.com/kotik-1337/fpv_sim/pull/75 (не мержить: решение оркестратора).
## A4-19 (P1) — классификация каналов и нормализация кнопок

Ветка: `agent/agent4-platform-input/A4-19-channel-classification` (worktree `agent3a`, от origin/main `064becb`).
Вход: ресерч A7-12 (`audit/2026-12-14_08-34-32/radio-calibration-research.md`, PR #71).

### [PLAN]

- Проверить разбор отчёта пульта по ТЗ §6.11 и реальному EdgeTX `usb_joystick.cpp`:
  8/16 каналов, 11 бит, 988..2012 → 1000..2000, центр 1500, инверсия `2048 - raw`, порядок CH1..CH16.
- `include/platform/hid.h`: `enum HidChType`, `struct HidChannelInfo`, API
  `hid_channel_count()` / `hid_channel_info(ch)` / `hid_channels_reset()`.
  `StickSample`/`IHid` не менять (заморожены).
- `src/platform/hid_crsf.cpp`: классификация по скользящему окну значений на канал
  (пропорциональный / 2-поз. / 3-поз. / momentary), нормализация `pressed` для обеих
  полярностей momentary; тумблеры не должны попадать в оси стиков.
- `tests/test_hid.cpp`: синтетические 64-байтные отчёты — 16 каналов и порядок,
  2/3-позиционный тумблер, momentary 1000/2000, шум не делает тумблер осью, CH5 = switch.
- `.\scripts\build_native.ps1` → exit 0, все ctest зелёные; `build_wasm.ps1` (общий input-код).

### [PROGRESS]

**Проверка разбора (п. 1):**
- **8/16 каналов.** USB HID «Classic Joystick» EdgeTX = 8 аналоговых осей + 24 кнопки;
  16 каналов по 11 бит — это CRSF по радиоэфиру (`RC_CHANNELS_PACKED`), а не HID-отчёт.
  `StickSample` хранит 8 осей и u16 кнопок, поэтому классификатор отслеживает 16 каналов:
  CH1..CH8 = оси, CH9..CH16 = младшие 8 кнопок (EdgeTX: button 0 → CH9).
- **11 бит.** Да: HID-дескриптор EdgeTX объявляет оси 11-битными (0..2047 classic,
  0..2048 advanced), значение = `channelOutputs + 1024`, центр **1024**, а не 2048.
- **988..2012 → 1000..2000.** 988/1500/2012 мкс и raw 172/992/1811 — шкала CRSF
  (Betaflight `crsf.c`), а не USB HID. HID отдаёт 0..2048; мапим `1000 + raw*1000/2048`:
  0 → 1000, 1024 → 1500, 2048 → 2000 (2047 → 1999).
- **Инверсия `2048 - raw`.** Перепутана как базовое преобразование: это опция Inversion
  advanced-режима EdgeTX (`usb_joystick.cpp`), а не перевод в мкс. Из базового пути убрана
  (реверс остаётся за `reverse_mask` калибровки). Старая формула с центром 2048 давала
  центр → 2000, край → 1500/2000 — это и есть симптом «кнопки 2000→1500».
- **Порядок CH1..CH16.** Classic: оси X,Y,Z,Rx,Ry,Rz,Slider,Dial = CH1..CH8, CH9..CH32 —
  кнопки. Порядок AETR сохраняется (ТЗ §2.8); не-AETR настройка пульта лечится
  калибровкой/mapping (A7-12-F04).
- **Раскладка.** Classic-отчёт EdgeTX — 19 байт: [0..2] кнопки, [3..18] оси. Разбор теперь
  идёт по фактической длине отчёта (19 = classic; иначе advanced/§6.11), а не по жёсткому
  64-байтному layout. Полностью descriptor-driven разбор (N осей из HID-дескриптора) —
  отдельная задача A7-12 §8.1 (A4-17) и требует `StickSample` v2.

**Классификация** (`src/platform/hid_crsf.cpp`, окно 128 значений на канал, корзины 50 мкс):
- устойчивые промежуточные уровни → `HID_CH_PROPORTIONAL`;
- заняты низ + центр + верх → `HID_CH_SWITCH_3`;
- заняты только края → `HID_CH_SWITCH_2`, а если меньший конец < 1/5 окна → `HID_CH_MOMENTARY`
  (A7-12 §5.2: базовый кластер ≥ 80 % времени);
- `pressed`: 3-поз. = на любом крае (центр не нажат), 2-поз. = верхний конец,
  momentary = конец, противоположный покою (обе полярности 1000/2000), кнопки = бит;
- шум ±15 мкс остаётся в корзине и не делает тумблер осью.

### [DONE]

- **API** (`include/platform/hid.h`):
  - `enum HidChType { HID_CH_UNKNOWN, HID_CH_PROPORTIONAL, HID_CH_SWITCH_2, HID_CH_SWITCH_3, HID_CH_MOMENTARY }`;
  - `struct HidChannelInfo { u16 value; u16 min_seen, max_seen; u8 distinct; HidChType type; bool pressed; }`;
  - `u32 hid_channel_count()` (всегда 16), `const HidChannelInfo& hid_channel_info(u32 ch)`
    (за границей — пустая запись), `void hid_channels_reset()`;
  - `constexpr u32 HID_CHANNELS = 16`.
- **Разбор** (`src/platform/hid_crsf.cpp`): 11-битная шкала с центром 1024 для обеих раскладок,
  19-байтный classic по длине отчёта, без инверсии в базовом пути.
- **Тесты** (`tests/test_hid.cpp`, +6 сценариев): 19-байтный classic и изоляция газа от CH5,
  16 каналов и порядок, 3-поз. тумблер CH5, 2-поз. vs momentary в обеих полярностях,
  шум не делает тумблер осью, reset/границы индексов.
- **Сборка:** `.\scripts\build_native.ps1` → exit 0, ctest **41/41 passed**
  (`test_hid`, `test_radio_qa`, `test_bounce`, `test_dynamic`, `test_integration` зелёные);
  `.\scripts\build_wasm.ps1` → exit 0, `web/index.html` (ace.wasm 731.8 KB).
- **Правка чужой зоны (по указанию оркестратора):** `tests/test_radio_qa.cpp` — два CRSF-теста
  обновлены с «центр 2048, инверсия» на реальную шкалу (центр 1024, 0 → 1000, 2048 → 2000,
  2047 → 1999, монотонность не убывает). Старые ожидания закрепляли баг «зелёным» (A7-12-F09).
- **Ветка:** `agent/agent4-platform-input/A4-19-channel-classification`; коммит
  `A4-19: hid: channel classification and button normalization`.
- **PR:** #74 — https://github.com/kotik-1337/fpv_sim/pull/74 (не мержить: решение оркестратора).

**Major change (предложение, не в этой задаче):** `StickSample` v2 — `i16 ch[16]`,
`u8 axis_count`, `u32 buttons` (24 бита), `u8 layout` (CLASSIC/ADVANCED). Причины:
advanced-отчёт EdgeTX содержит N осей и 3 байта кнопок, текущий u16 кнопок теряет CH25..CH32,
а `ch[8]` не хранит число осей; плюс mapping «канал отчёта → логическая ось» в
`StickCalibration` (`source_ch[CAL_AXES]`, CAL_VERSION=2). Требует согласования
через оркестратора: меняет замороженный интерфейс и всех потребителей (loop, queue, replay).

## A4-22 (P0) — descriptor-driven нормализация осей (Logical Min/Max, Report Size)

Ветка: `agent/agent4-platform-input/A4-22-axis-normalization` (worktree `a4-axis-norm`, от origin/main `563bd30`).
Симптом пользователя с реальным пультом: после калибровки оси перепутаны/реверсны, диапазоны и центр
неверны, газ не доходит до 0/100, мастер не определяет каналы, тумблеры классифицируются неверно.
Причина: `axis_to_us()` жёстко трактовал любой u16 как 11-бит EdgeTX `1000 + raw*1000/2048` (clamp 2048),
а `parse_desc()` игнорировал Logical Minimum/Maximum, Report Size и битовую упаковку.

### [PLAN]

- Test-first: синтетические HID report descriptor + отчёт для classic EdgeTX (регрессия), 16-бит
  unsigned 0..65535, 16-бит signed -32768..32767, 12-бит 0..4095, нестепенного 0..1000, знакового
  узкого -100..100, report ID + кнопки после осей, несколько осей с constant padding.
- `HidReportDesc` (только `include/platform/hid.h`): per-axis `HidAxisSpec { min, max, bit_offset,
  bit_size, flags(SIGNED) }`, `axis_specs`, `signed_mask`, `button_bit_offset/bit_size`. Обратная
  совместимость: конструкторы `{}` и `{layout, axis_count, button_bytes, prefix_bytes}`, дефолт = AUTO.
- `parse_desc`: Global Logical Min/Max (знак, item size 0/1/2/4, Logical Max знаковый только при
  отрицательном Min), Report Size/Count/ID, Push/Pop, Local usage list/range, Generic Desktop 0x30..0x37,
  Button page 0x09, constant padding; пер-отчётное накопление (первый отчёт с осями), битовые смещения.
- `hid_parse_report`: при `axis_specs > 0` читать оси по ширине/смещению (LSB-first), two's complement
  для знаковых, `1000 + (v-min)*1000/(max-min)` с clamp [1000,2000]; кнопки — битовым полем по
  смещению; `prefix_bytes` (report ID) учитывается. Без specs — прежний AUTO по длине (11-бит classic).
- Не трогать `src/sim/radio_probe.cpp` (зона A4): поля дескриптора уже доступны через
  `hid_report_desc()`, форматирование в probe — отдельная задача.

### [PROGRESS]

- Тесты добавлены первыми: `tests/test_hid.cpp` +9 функций (`test_a4_22_*`). На текущей реализации
  (структура расширена, парсер ещё старый) прогон красный: **134 failed assertion**, `test_hid: FAILED (134)`.
  Первые строки:
  ```
  FAIL tests/test_hid.cpp:831: d.axis_specs == 8
  FAIL tests/test_hid.cpp:832: d.button_bit_offset == 0 && d.button_bit_size == 24
  FAIL tests/test_hid.cpp:834: d.axis[i].min == 0 && d.axis[i].max == 2047
  FAIL tests/test_hid.cpp:835: d.axis[i].bit_size == 16
  FAIL tests/test_hid.cpp:836: d.axis[i].bit_offset == 24 + i * 16
  ...
  test_hid: FAILED (134)
  ```
- Реализация: `parse_descriptor_report()` (чтение битовых полей, знак, нормализация диапазона),
  `parse_desc()` переписан на Global/Local/Main с Push/Pop и пер-отчётными `DescReport`.
  `hid_parse_report()` выбирает descriptor-driven путь при `axis_specs > 0`, иначе прежний AUTO.
- Классический EdgeTX descriptor (0..2047, 8×16 бит после 24 бит кнопок) разбирается как
  `axis[i].bit_offset = 24 + i*16`; 2047 → 2000 (descriptor max), 2048 → clamp 2000.
  AUTO без дескриптора не изменился: 2047 → 1999 (регрессия закреплена тестом).

### [DONE]

- **Тесты (что доказывают):**
  - `test_a4_22_desc_classic_edgetx` — реальный classic EdgeTX: оси после 3 байт кнопок
    (offset 24), центр 1024 → 1500, min/max 1000/2000, кнопки 0x0005; AUTO-регрессия 19 байт (1999).
  - `test_a4_22_desc_u16_unsigned` — 16-бит unsigned 0..65535 (Logical Max 4-байтным item'ом,
    Logical Min item size 0): 0→1000, 32768→1500, 65535→2000, 16384→1250, кнопки после осей;
    короткий отчёт отвергается без изменения out.
  - `test_a4_22_desc_i16_signed` — signed -32768..32767: знак, 0→1500, края 1000/2000, 16384→1750.
  - `test_a4_22_desc_u12_packed` — 12-бит 0..4095, упаковка со смещениями 0/12/24/36, кнопки на бите 48.
  - `test_a4_22_desc_nonpow2_range` — нестепенной 0..1000 (10 бит, центр 500) → 1500.
  - `test_a4_22_desc_signed_narrow_range` — знаковый узкий -100..100 (1-байтный Logical Min со знаком),
    два's complement: -100→1000, 0→1500, 100→2000, 50→1750.
  - `test_a4_22_desc_prefix_buttons_after` — report ID (prefix_bytes=1), 0..4095, кнопки 0x1234 после осей.
  - `test_a4_22_desc_padding_packed` — constant padding 8 бит между кнопками и осями: смещения
    осей 24+i*16, padding не считается полем, buttons-first → classic.
  - `test_a4_22_default_desc_compat` — дефолт (AUTO) пуст: axis_specs/signed_mask/button_bit_* = 0.
- **Зелёный прогон:** `test_hid: PASS`; `ctest` **44/44 passed** (включая `test_radio_qa`,
  `test_radio_calibration`, `test_replay`, `test_input`, `test_bounce`, `test_dynamic`,
  `test_integration`, `test_physics`, `test_yaw_inertia`), exit 0.
- **WASM:** `.\scripts\build_wasm.ps1` → exit 0 (`web/index.html`, ace.wasm 755.8 KB).
- **Файлы:** `include/platform/hid.h`, `src/platform/hid_crsf.cpp`, `tests/test_hid.cpp`,
  этот отчёт. `src/sim/radio_probe.cpp` и `CMakeLists.txt` не менялись.
- **Ветка/коммиты:** `agent/agent4-platform-input/A4-22-axis-normalization`,
  `803cfc8` `A4-22: hid: descriptor-driven axis normalization` (+ коммит с ссылкой на PR).
- **PR:** #81 — https://github.com/kotik-1337/fpv_sim/pull/81 (не мержить: решение оркестратора).
