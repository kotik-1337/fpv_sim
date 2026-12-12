# Agent 4 — Platform, Input, Tooling

**Зона:** `include/platform/hid.h`, `input_emulator.h`, `src/platform/*` (кроме window_sdl — агент 3), `sim/loop.cpp` (только ввод/главный цикл, координация с агентом 1), `scripts/*`, `web/*`.

**Не трогать:** FC/физику (согласование через `FCInput`), рендер.

## Пул задач

- **A4-01** TASK-14: raw HID Windows (`hidapi`, `hid_read`, QPC timestamp, SPSC queue). DoD: латентность p99 ≤ 3 мс.
- **A4-02** TASK-14: Linux `/dev/hidraw` + `EVIOCGRAB` + `clock_gettime`. DoD: udev rule в `README`.
- **A4-03** TASK-14: WebHID в `web/shell.html` + `EM_JS` → SPSC, кнопка «Подключить пульт», fallback Gamepad. DoD: Chrome работает, консоль без ошибок.
- **A4-04** Заменить эмулятор реальным HID без изменений `FCInput` — контракт `IHid` уже готов. DoD: `test_input` зелёный и реальный пульт управляет.
- **A4-05** SPSC timestamp input queue (`popNearest`) в `loop.cpp` по ТЗ §6.1. DoD: тест на порядок/потерю пакетов.
- **A4-06** Измерение input lag в HUD/телеметрии (seq, dt report→physics). DoD: `FrameStats.input_lag_us` заполняется.
- **A4-07** CI-скрипт: `build_all.ps1` + smoke WASM + артефакты. DoD: одна команда, проверка exit code.

**Интерфейс:** `IHid`, `StickSample` — заморожены; порядок каналов CRSF Mode 2.
