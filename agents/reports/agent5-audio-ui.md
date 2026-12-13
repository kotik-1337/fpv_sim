# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-14-ui-shell`
Задача: **A5-14** (P1, эпик A9-05) — оболочка UI: стек экранов, навигация, HUD-интеграция.

## [PLAN]

- `include/ui/ui.h` + `src/ui/ui.cpp`:
  - `UiInput.key` (edge-события UI_KEY_UP/DOWN/LEFT/RIGHT/ENTER/ESC/TAB),
    стек экранов (`ui_push_screen`/`ui_pop_screen`/`ui_clear_screens`/`ui_top_screen`),
    фокус-порядок (↑/↓, hover мышью, Enter-активация), disabled-состояния
    (`ui_button_ex`/`ui_slider_ex`), масштабирование координат окно → UI-пространство
    (`ui_scale_input`, UI живёт в координатах HUD-canvas 512×256).
  - Экраны-каркасы: Main (CONTINUE/RADIO/PID TUNING/RATES/QUIT), Radio
    (статус подключения + live-бары из `g_sample`), PID Tuning (значения из
    `fc_get_config`, без Apply до A5-12), Rates (заглушка A5-13).
- Интеграция: `src/sim/loop.cpp` читает `platform_mouse_poll()`, клавиши Esc/Tab/стрелки/
  Enter, рисует UI между `ui_begin`/`ui_end`; `src/render/hud.cpp` отрисовывает
  `ui_draw_list()` в существующую HUD-текстуру (без новых draw call'ов).
  Стрелки при открытом UI не меняют камеру; стики (WASD/IJKL) работают всегда.
- `tests/test_ui.cpp`: стек, фокус, активация Enter, клик мышью, Esc, disabled, масштаб.
- Сборка: `.\scripts\build_native.ps1` → exit 0, ctest зелёный; `.\scripts\build_wasm.ps1`
  + браузер (8765): UI открывается, консоль чистая, screenshot.

## [PROGRESS]

- Старт: ветка от `origin/main` `17ddd42`, рабочее дерево чистое; baseline
  `build_native.ps1` → 23/23 ctest зелёные.
- `include/ui/ui.h`, `src/ui/ui.cpp`: `UiInput.key` (edge-события), стек экранов
  (`UiScreen`, push/pop/clear/top), фокус-порядок с отложенной навигацией на первом
  кадре, hover мышью задаёт фокус, Enter/клик активируют, Esc снимает экран,
  `ui_button_ex`/`ui_slider_ex` с disabled, `ui_scale_input` окно → UI-пространство.
  Экраны-каркасы Main/Radio/PID/Rates (`ui_draw_screens`).
- `src/render/hud.cpp`, `include/render/hud.h`: отрисовка `ui_draw_list()` в
  существующую HUD-текстуру (alpha-blend rect + текст), `HUD_CANVAS_W/H` = 512×256.
- `src/sim/loop.cpp`: чтение `platform_mouse_poll()`, Esc/Tab/стрелки/Enter,
  отрисовка UI между `ui_begin`/`ui_end`, передача `fc_get_config()` и `g_sample`
  в экраны, QUIT завершает цикл; стрелки при открытом UI не трогают камеру.
- `src/platform/window_sdl.cpp`: Esc больше не закрывает приложение (открывает
  меню; выход через QUIT/закрытие окна) — координация с Agent 3/4.
- `tests/test_ui.cpp`: стек, фокус/навигация, Enter, Esc, QUIT, клик мышью,
  disabled, масштаб координат. `build_native.ps1` → exit 0, **23/23 ctest**.
- `README.md`: управление меню (Esc/Tab, стрелки/мышь, Enter) и выход через QUIT.
- Проверка в браузере (WASM): клавиатурный ввод в in-app браузере автоматизировать
  нельзя (CDP-нажатие слишком короткое для покадрового edge-детекта, синтетические
  KeyboardEvent до SDL не доходят). Рендер экранов проверен в WASM-сборке со
  временно открытым меню: Main/Radio/PID/RATES отрисованы в браузере, затем
  временный код убран и WASM пересобран. Навигацию клавишами проверил на native
  `ace.exe` через `PostMessage` (меню, фокус, Radio, PID) по скриншотам.

## [DONE]

- Изменённые файлы: `include/ui/ui.h`, `src/ui/ui.cpp`, `include/render/hud.h`,
  `src/render/hud.cpp`, `src/sim/loop.cpp`, `src/platform/window_sdl.cpp`
  (Esc больше не закрывает приложение), `tests/test_ui.cpp`, `README.md`,
  `agents/reports/agent5-audio-ui.md`.
- Экраны: **Main** (CONTINUE / RADIO / PID TUNING / RATES / QUIT),
  **Radio** (статус подключения, VBAT/ARMED, live-бары THR/ROL/PIT/YAW из
  `g_sample`, CONNECT-заглушка, BACK), **PID Tuning** (P/I/D/FF R/P/Y из
  `fc_get_config`, read-only P-слайдеры до A5-12, RATES, LPF, BACK),
  **Rates** (заглушка A5-13: RATE/CURVE/CENTER, BACK).
- Управление: Esc/Tab открывают меню; ↑/↓ или мышь — фокус; Enter или клик —
  активация; Esc — назад. Клики мыши не влияют на полёт, стики работают всегда;
  стрелки при открытом UI не меняют камеру.
- Сборка: `.\scripts\build_native.ps1` → exit 0; `.\scripts\build_wasm.ps1` → OK.
- Тесты: **23/23 ctest** (включая `test_ui`, `test_bounce`, `test_dynamic`,
  `test_integration`, `test_yaw_inertia`).
- WASM-консоль: только штатный stderr-лог запуска (`[world] ...`, `[sim] spawn ...`),
  реальных ошибок JS/WebGL нет.
- Координация: `window_sdl.cpp` (зона Agent 3/4) изменён минимально; подсказка в
  `web/shell.html` («ESC — выход из цикла») устарела — обновить Agent 4.
- Коммит: `A5-14: ui: screen stack, navigation and HUD integration`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/35 (не мержить, решение за оркестратором).

