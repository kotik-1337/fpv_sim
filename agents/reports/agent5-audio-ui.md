# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-08-ui-core`
Задача: **A5-08** (P1 A9-02) — ядро immediate-mode UI с draw list.

## [PLAN]

- `include/ui/ui.h` + `src/ui/ui.cpp`:
  - `UiInput { mx, my, down, clicked, wheel }`, `ui_begin(in, w, h)`, `ui_end()`.
  - Виджеты: `ui_panel`, `ui_button`, `ui_slider`, `ui_toggle`.
  - Hit-testing: hover/click, один активный виджет, захват слайдера (тянется и за
    пределами прямоугольника), отпускание вне элемента отменяет нажатие кнопки и
    снимает захват слайдера без скачка значения; clamp и шаг слайдера.
  - Draw list без знания об OpenGL: `UiDrawItem { kind=rect|text, rgba, x,y,w,h, text }`,
    `ui_draw_list()` / `ui_draw_count()`; текст хранится в арене до следующего `ui_begin`.
  - `ui_id(const char*)` — FNV-1a хеш стабильного id.
- `tests/test_ui.cpp` — минимальный standalone-тест логики без рендера:
  hit-test кнопки, клик, клик вне виджета, отпускание вне кнопки, slider clamp/шаг,
  захват и отпускание слайдера вне элемента, toggle, draw list.
- Сборка: `scripts/build_native.ps1`, ctest (18 тестов с test_ui).
- Интеграция в `sim/loop.cpp` и `hud.cpp` не входит в эту волну (A5-09/A3-08).

## [PROGRESS]

- `include/ui/ui.h`, `src/ui/ui.cpp` созданы: состояние кадра (`hot`/`active`),
  click-on-release для кнопки/тумблера, capture для слайдера с clamp/шагом,
  draw list (rect + text ref) и текстовая арена кадра.
- `tests/test_ui.cpp`: 4 группы проверок (button, slider, toggle, draw list/ids), без SDL/GL.

## [DONE]

- Изменённые файлы: `include/ui/ui.h`, `src/ui/ui.cpp`, `tests/test_ui.cpp`,
  `agents/reports/agent5-audio-ui.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0.
- Тесты: **18/18 passed** (ctest, включая `test_ui`; `test_bounce`, `test_dynamic`,
  `test_integration`, `test_yaw_inertia` зелёные).
- WASM не проверялся: UI в этой волне не подключён к циклу/рендеру (A5-09/A3-08).
- Коммит: `A5-08: ui: immediate-mode UI core with draw list`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/5 (не мержить, решение за оркестратором).
