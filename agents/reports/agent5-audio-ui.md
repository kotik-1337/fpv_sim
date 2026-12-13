# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-12-live-pid-tune`
Задача: **A5-12** (P3, эпик A9-04) — UI «PID Tuning»: P/I/D/FF по R/P/Y слайдерами,
Apply / Reset / Autotune.

## [PLAN]

- `src/ui/ui.cpp`, экран PID Tuning:
  - сетка 3×4 слайдеров (P/I/D/FF × ROL/PIT/YAW), значения в конфигураторских
    единицах Betaflight; диапазоны A8-10: P/I 0..150, D 0..100, FF 0..200;
  - состояние правки живёт между кадрами; пока нет правок — слайдеры следуют
    за `fc_get_config()` (обратная связь после Apply/Autotune/F4);
  - APPLY пишет изменённые термы через `fc_set_pid()` (в живой конфиг, не в
    кадровый снимок; без изменений — no-op), RESET грузит дефолты
    `fc_config_default()` в слайдеры, AUTOTUNE вызывает тот же
    `autotune_run()`, что и F4;
  - сессия правки сбрасывается при входе/выходе с экрана (`ui_push_screen`/
    `ui_pop_screen`/`ui_clear_screens`).
- Использовать `ui/theme` (`ui_metrics_for`, `UiRect`, `ui_grid_cell`) и
  `ui/text` (`text_format`); убрать дублирующий локальный `UiRect`.
- Экран Rates (A5-13) не трогать (заглушка до A5-18).
- `tests/test_ui.cpp`: правка слайдера мышью и клавиатурой, clamp, Reset,
  Apply в FC.
- Сборка: `.\scripts\build_native.ps1` → exit 0, все ctest зелёные;
  `.\scripts\build_wasm.ps1` → exit 0, браузер (8765) без ошибок консоли,
  screenshot экрана PID.

## [PROGRESS]

- Старт: ветка от `origin/main` `57f6943`, дерево чистое.
- `src/ui/ui.cpp`: экран PID Tuning переписан на реальные слайдеры + Apply/
  Reset/Autotune, состояние правки, конвертация единиц BF ↔ FCConfig
  (`BF_*_SCALE` из `core/constants.h`; FF дополнительно `BF_FF_CONFIG_SCALE`
  = 0.01 из `fc_config.cpp`). `TEXT_LEN` арены увеличен 32 → 64 под строку
  LIVE. Локальный `UiRect` заменён на `fs::UiRect` из `ui/theme.h`.
- `tests/test_ui.cpp`: новый `test_pid_tuning` (клавиатура RIGHT/LEFT, протяжка
  мыши 70% → 105, clamp за границей → 150, Reset не пишет в FC, Apply после
  Reset возвращает дефолты). `build_native.ps1`: 27/27 ctest зелёные.
- Замечание A2-10: `fc_set_pid()` → `apply_config()` → `PidAxis::init()` →
  `reset()` обнуляет I-term и фильтры, поэтому APPLY на лету даёт скачок.
  Плавное применение без разрыва continuous state — это A2-10 (ещё не готово);
  UI-часть к нему готова (один вызов `fc_set_pid` с полным конфигом).

## [DONE]

- Изменённые файлы: `src/ui/ui.cpp`, `tests/test_ui.cpp`,
  `agents/verification/A5-12_pid_wasm.jpeg`, `agents/reports/agent5-audio-ui.md`.
- Экран PID Tuning: сетка 3×4 слайдеров P/I/D/FF × ROL/PIT/YAW в единицах
  конфигуратора BF (P/I 0..150, D 0..100, FF 0..200), строка LIVE применённых
  значений, APPLY / RESET / AUTOTUNE, статус и BACK.
  - APPLY читает живой конфиг `fc_get_config()`, меняет только отличающиеся
    термы и вызывает `fc_set_pid()`; без изменений — no-op («NO CHANGE»).
  - RESET грузит дефолты (`fc_config_default()`, P40/I40/D30/FF120) только
    в слайдеры; в FC пишет APPLY.
  - AUTOTUNE вызывает тот же `autotune_run()`, что F4 (результат применяется
    им же, слайдеры перечитываются из FC).
  - Сессия правки сбрасывается при входе/выходе с экрана.
- Rates (A5-13) не тронут — заглушка до A5-18.
- Тесты: `test_ui::test_pid_tuning` — RIGHT/LEFT по фокусу, протяжка мыши
  70% → 105, clamp за границей → 150, RESET не пишет в FC, APPLY после RESET
  возвращает дефолты. `build_native.ps1` → exit 0, **27/27 ctest** зелёные
  (включая `test_bounce`, `test_dynamic`, `test_integration`, `test_rates`).
- WASM: `build_wasm.ps1` → exit 0; браузер (8765): экран PID открыт
  клавиатурой (Esc → ↓↓ → Enter), правка P ROL → «EDITED - PRESS APPLY»;
  консоль без ошибок JS/WebGL (только штатный stderr-лог `[world]`/`[sim]`
  и предупреждение SDL о deprecated ScriptProcessorNode). Скриншот:
  `agents/verification/A5-12_pid_wasm.jpeg`. Навигация проверена в WASM
  канарейкой: PID → BACK (15×↓ + Enter) → Main → QUIT завершает приложение.
- A2-10: `fc_set_pid()` → `apply_config()` → `PidAxis::init()` → `reset()`,
  поэтому APPLY обнуляет I-term и фильтры PID — на лету это скачок. UI готов
  к плавному применению: достаточно, чтобы A2-10 перестал реинициализировать
  continuous state в `fc_set_pid`. Рекомендация: A5-12 считать принятой
  вместе с A2-10 (DoD «применяются на лету без скачка»).
- Коммиты: `A5-12: ui: live PID tuning screen`, `A5-12: ui: verify PID screen in WASM, report`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/40 (не мержить, решение за оркестратором).
