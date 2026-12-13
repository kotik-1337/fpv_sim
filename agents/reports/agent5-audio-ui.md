# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-23-24-gate-feedback` (worktree docs-ui, от origin/main `628f531`).

## [PLAN] A5-23 + A5-24

### A5-23 Звук ворот
- `include/audio/synth.h`: режим `GATE_SFX_NONE/SWOOSH/PING` (дефолт PING = вкл.),
  `audio_set_gate_sfx`/`audio_gate_sfx`/`audio_gate_sfx_name`, события
  `audio_gate_pass()`/`audio_gate_wrong()`, очередь `audio_gate_pending()`,
  офлайн-рендер `audio_render()` для тестов без устройства.
- `src/audio/synth.cpp`: маленькая очередь событий (лимит, WRONG вытесняет
  ожидающие PASS), один голос в callback: PING — чистый тон с затуханием,
  SWOOSH — шумовой свист, BUZZ при WRONG — низкий дребезг. Без wav-файлов.
- `src/sim/loop.cpp`: фронт вспышки lap-индикации → событие ворот.
- `src/ui/ui.cpp`: пункт главного меню `GATE SOUND: NONE/SWOOSH/PING`.
- `tests/test_audio.cpp`: режимы, приоритет WRONG, лимит очереди, ненулевой
  рендер ping/buzz и затухание.

### A5-24 HUD индикация
- `src/render/hud.cpp`: номер следующего ворот + ASCII-стрелка направления
  (глифы `^ < >` в том же шрифте 5×7), сплит и дельта зелёный/красный,
  `WRONG WAY` (мигание), время круга, последний круг.
- Только canvas HUD-текстуры: 0 дополнительных draw call'ов. HUD рисуется
  после post (не размывается motion blur), canvas очищается каждый кадр.
- Хит-зону в HUD не дублируем (подсветка A3-37 уже в 3D).

### Проверка
- `.\scripts\build_native.ps1` → exit 0, все ctest зелёные.
- `.\scripts\build_wasm.ps1` → exit 0; страница 8765 без JS-ошибок; скриншот HUD.

## [PROGRESS] A5-23

- Базовая сборка до правок: 38/38 ctest зелёные.
- `include/audio/synth.h`: режимы `NONE/SWOOSH/PING` (дефолт PING), лимит
  очереди `AUDIO_GATE_EVENTS_MAX = 3`, события PASS/WRONG, `audio_render()`
  для офлайн-тестов.
- `src/audio/synth.cpp`: очередь событий под `SDL_LockAudioDevice`, один голос
  в callback: PING (две гармоники, затухание 70 мс), SWOOSH (шумовой свист),
  BUZZ при WRONG (низкий прямоугольник + шум, AM 27 Гц). WRONG вытесняет
  ожидающие PASS. 0 аудиофайлов.
- `src/sim/loop.cpp`: фронт lap-вспышки → `audio_gate_pass/wrong`.
- `src/ui/ui.cpp`: пункт меню `GATE SOUND: NONE/SWOOSH/PING` (циклический).
- `tests/test_audio.cpp`: режимы, clamp, NONE-тишина, энергия PING/SWOOSH/BUZZ,
  приоритет WRONG, лимит очереди. `tests/test_ui.cpp`: индексы фокуса меню
  сдвинуты на новый пункт.
- `test_audio` PASS, `test_ui` PASS.

## [PROGRESS] A5-24

- `src/render/hud.cpp`: в шрифт 5×7 добавлены ASCII-стрелки `^ < >`;
  `gate_arrow()` считает азимут следующего ворот в горизонтальной плоскости
  корпуса. HUD-блок гонки: время круга + лучший, `GATE n/N STATE ^ 24M`
  цветом FSM, дельта (`D +0.42 S`, зелёный/красный), сплит сектора цветом к
  лучшему сплиту, последний круг, мигающий `WRONG WAY` (вспышка WRONG или
  подлёт не с той стороны), `RES` перенесён на строку 78.
- Всё рисуется в ту же canvas HUD-текстуру: 0 дополнительных draw call'ов;
  canvas чистится `memset` каждый кадр; HUD рисуется после post-pass.
- Полная native-сборка: 38/38 ctest зелёные.

