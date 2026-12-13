# Agent 5a (UI: Theme & Metrics) — отчёт

Ветка: `agent/agent5a-ui-theme/A5-20-theme`
Задача: **A5-20** (эпик A9-05) — палитра, метрики, масштабирование, измерение
текста и layout-хелперы UI.

## [PLAN]

- Новые файлы `include/ui/theme.h` + `src/ui/theme.cpp` (без состояния виджетов,
  чистые функции и константы; Agent 5 интегрирует в `ui.cpp`, A5-14).
- Палитра HUD-стиля: панель/заголовок/рамки/текст/dim/disabled/hover/active,
  success/warn/danger, focus, overlay.
- Метрики в единицах HUD-canvas 512×256: отступы, зазоры, высоты строки, кнопки,
  слайдера (с подписью и трек), тумблера, ширина панели, толщина рамки, радиус.
  Шрифт: глиф 5×7, шаг 6 px, строка 9 px.
- Масштаб: `ui_scale_for(w,h)` = равномерный min(w/512, h/256), clamp [0.5, 4];
  на 1280×720 → 2.5 (точное горизонтальное растяжение HUD-canvas), на 512×256 → 1.
- Text measure: ширина, выравнивание left/center/right, обрезка с `"..."`.
- Layout: строка/колонка/сетка, вертикальный список с прокруткой (offset хранит
  вызывающий), видимость, hit-test строки.
- Сборка `scripts/build_native.ps1`, ctest; тесты не трогаю (зона QA).

## [PROGRESS]

- `include/ui/theme.h`: полностью документированный API (комментарии на русском),
  константы шрифта/canvas/эталонного окна, `UiColor`/`UiPalette`/`UiMetrics`/`UiRect`.
- `src/ui/theme.cpp`: палитра и базовые метрики (значения согласованы с
  `render/hud.cpp` и `ui.cpp`), масштабирование, измерение/обрезка текста,
  раскладка и прокрутка списка.
- Проверка арифметики хелперов — одноразовой программой вне репозитория
  (в `tests/` не пишу): scale, text fit/ellipsis, row/col/grid, scroll clamp/
  wheel/ensure, list item/hit/visible — всё сходится.

## [DONE]

API (`namespace fs`):

- Цвета: `UiColor`, `UiPalette`, `ui_palette()`.
- Шрифт: `UI_GLYPH_W/H`, `UI_FONT_STEP` (6), `UI_LINE_H`, `UI_CANVAS_W/H`,
  `UI_REF_W/H`, `UI_SCALE_MIN/MAX`.
- Масштаб: `ui_scale_for(w, h)`.
- Метрики: `UiMetrics`, `ui_metrics()`, `ui_metrics_scaled(s)`, `ui_metrics_for(w, h)`.
- Текст: `ui_text_width`, `UiAlign`, `ui_align_x`, `ui_text_fit`,
  `ui_text_ellipsis`.
- Раскладка: `UiRect`, `ui_rect_inset`, `ui_rect_contains`, `ui_row_cell`,
  `ui_col_cell`, `ui_grid_cell`.
- Прокрутка: `ui_list_content_h`, `ui_scroll_max`, `ui_scroll_clamp`,
  `ui_scroll_wheel`, `ui_scroll_ensure`, `ui_list_first`, `ui_list_visible`,
  `ui_list_item`, `ui_list_hit`.

- Изменённые файлы: `include/ui/theme.h`, `src/ui/theme.cpp`,
  `agents/reports/agent5a-ui-theme.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0.
- Тесты: **23/23 passed** (ctest; регрессий нет).
- WASM не проверялся: новые файлы подхватываются общим glob, но UI в этой волне
  не подключён к циклу/рендеру (A5-14/A3-12).
- Коммит: `A5-20: ui: theme metrics and layout helpers`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/29 (не мержить без решения оркестратора).
