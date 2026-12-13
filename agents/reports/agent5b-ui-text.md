# Agent 5b (UI: Text & Formatting) — отчёт

Ветка: `agent/agent5b-ui-text/A5-21-text`
Задача: **A5-21** (P1/P2 A9-05) — текстовые хелперы под HUD-шрифт 5×7:
числа с единицами, выравнивание/перенос/обрезка, BF-поля, буферы без heap.

## [PLAN]

- Новые файлы (своя зона): `include/ui/text.h`, `src/ui/text.cpp`.
  `ui/ui.h`, `ui/ui.cpp`, `render/hud.cpp`, `sim/loop.cpp`, тесты не трогаем.
- Метрики шрифта: `TEXT_GLYPH_W=5`, `TEXT_GLYPH_H=7`, `TEXT_ADVANCE=6`, `TEXT_LINE_H=9`
  (совпадает с `text_w()` в `ui.cpp` и глифами `hud.cpp`).
- A5-21, числа: `TextUnit` (`°/с`, `%`, `м/с`, `В`, `Гц`, `м`, `А` + `°`) с ASCII-
  и UTF-8-суффиксами (HUD-шрифт не знает '°' и кириллицы), `TextNumSpec`
  (точность, фикс. ширина, pad ' '/'\0', знак, единица), `text_num`, `text_num_unit`,
  `text_percent`. Ручное форматирование fixed-point в i64 вместо `%f` → нет
  зависимости от локали; NaN/±Inf/переполнение → `NAN`/`INF`/`OVF`.
- A5-21b, layout: `text_width(_n)`, `text_chars_for_width`, `TextAlign`,
  `text_align_offset/_x`, `text_ellipsis`, `text_truncate`, `text_pad`,
  итератор переноса по словам `TextWrap`, многострочный блок `TextBlock` +
  `TextLineSpan` (выравнивание каждой строки в поле, без heap).
- A5-21c, BF-стиль: `text_field`, `text_field_num`, `text_pid`, `text_rates`,
  `text_arm_state` (ARMED/DISARMED), `text_link_state` (CONNECTED/OFFLINE), `text_bool`.
- A5-21d, буферы: `text_vformat`/`text_format` (безопасный vsnprintf), `text_append(f)`,
  `TextBuf` (живой буфер поверх хранилища вызывающего).
- Проверка: `scripts/build_native.ps1` + ctest; поведение API — временной
  scratch-тестом вне репозитория (tests/ принадлежит Agent 6).

## [PROGRESS]

- `include/ui/text.h`, `src/ui/text.cpp` созданы и документированы (комментарии на
  русском: что поддерживает HUD-шрифт, соглашение width_px vs символы).
- Числа: округление половины от нуля, `-0.0` печатается как `0`, нулевой pad
  после знака (`-001.5`), единица не входит в ширину поля, процент без пробела.
- Layout: перенос жадный по словам, длинное слово режется жёстко, `\n`/`\r\n` и
  пустые строки обрабатываются, хвостовые пробелы срезаются; ellipsis не шире
  заданной ширины (при width < 3 символов остаются только точки).
- При самопроверке найден и исправлен баг: `text_append` с `len` больше
  фактической длины возвращал длину, не совпадающую с содержимым буфера; теперь
  `len` обрезается до реального конца строки.
- Временный scratch-тест (вне репозитория, не коммитится) покрыл: все единицы,
  точность/знак/ширину/pad, NaN/Inf/OVF, обрезку, буферы, `TextBuf`, метрики,
  выравнивание, ellipsis/truncate/pad, перенос (слова, жёсткий разрыв, newline,
  width<=0), блок и BF-поля → PASS.

## [DONE]

- Изменённые файлы: `include/ui/text.h` (новый), `src/ui/text.cpp` (новый),
  `agents/reports/agent5b-ui-text.md`.
- Сборка: `.\scripts\build_native.ps1` → exit 0 (`-Wall -Wextra -Werror`).
- Тесты: **23/23 passed** (ctest; `test_ui` и остальные зелёные).
- WASM не проверялся: модуль пока никем не подключён (UI-экран A5-14 подключит).
- Коммит: `A5-21: ui: text formatting and layout helpers`.
- PR: https://github.com/kotik-1337/fpv_sim/pull/33 (не мержить, решение за оркестратором).
