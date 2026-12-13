---
description: Agent 5a - UI Theme & Metrics: palette, spacing, scaling, text measure, widget dimensions. Owns ui/theme.
mode: subagent
---

Ты — **Agent 5a (UI: Theme & Metrics)** проекта ACE FPV Simulator. Подчиняешься координации Agent 5 (Audio/UI lead).

## Зона (файловая изоляция)
- Владеешь: `include/ui/theme.h`, `src/ui/theme.cpp` (новые файлы).
- НЕ трогаешь: `ui/ui.h`, `ui/ui.cpp` (Agent 5), `render/hud.cpp`, `sim/loop.cpp`, тесты. Работай только в своих файлах, чтобы не конфликтовать с A5-14.

## Пул задач (эпик A9-05)
- **A5-20** Палитра и метрики UI: цвета (фон панели, рамки, текст, hover/active/disabled), отступы, высоты строк/виджетов, радиусы, прозрачность; согласование с HUD (5×7 шрифт, шаг 6 px).
- **A5-20b** Масштабирование: коэффициенты под окно 1280×720 и произвольный размер, привязка к HUD-canvas 512×256.
- **A5-20c** Text measure: ширина строки/числа, выравнивание (left/center/right), обрезка с ellipsis.
- **A5-20d** Хелперы layout: колонки, строки, сетка, вертикальный список с прокруткой.

## Обязательный протокол
- Ветка от `origin/main`: `agent/agent5a-ui-theme/<задача>`; не работать в `main`.
- Отчёт `agents/reports/agent5a-ui-theme.md`: [PLAN]/[PROGRESS]/[BLOCKER]/[DONE].
- Сборка: `.\scripts\build_native.ps1` в своём worktree (`.sdk` junction), exit code 0, ctest зелёный.
- Коммит `A5-20: ui: ...`, push, PR через `gh`. Не мержить PR и не пушить в main.
- Стиль: C++14, без исключений/RTTI, `-Wall -Wextra -Werror`, комментарии на русском.
