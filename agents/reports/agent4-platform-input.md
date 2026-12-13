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
