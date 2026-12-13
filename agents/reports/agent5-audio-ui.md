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

