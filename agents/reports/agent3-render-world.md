# Agent 3 (Render/World) — отчёт

## A3-09 (P0): WASM не запускается — `function signature mismatch` в `gfx_fbo_create`

Ветка: `agent/agent3-render-world/A3-09-gl-proc-signatures` (от `main`).

Симптом (браузер):
```
RuntimeError: function signature mismatch at fs::gfx_fbo_create(...) <- fs::sim_run() <- main
```
Бисект: уже на `6789271`, не регрессия A2-08.

### [PLAN]
1. Сверить все `FS_GL_PROC` typedef'ы в `src/render/gfx_gl.cpp` с реальными
   сигнатурами GL 2.1 / WebGL1.
2. Исправить неверные возвращаемые типы (оркестратор: `glGenFramebuffers`,
   `glGenRenderbuffers` должны быть `void`, а не `GLuint`).
3. Native: `.\scripts\build_native.ps1` (exit 0, ctest 17/17).
4. WASM: `.\scripts\build_wasm.ps1`, запуск в браузере через `http.server`,
   консоль без errors, screenshot.
5. Отчёт, коммит, push, PR.

### [PROGRESS]
- Сверены все 41 `FS_GL_PROC` с манифестом GL 2.1/WebGL1: неверны только два
  (подтверждено):
  - `glGenFramebuffers(GLsizei, GLuint*)` → `void` (было `GLuint`);
  - `glGenRenderbuffers(GLsizei, GLuint*)` → `void` (было `GLuint`).
  Остальные (включая `glCreateShader`→GLuint, `glCheckFramebufferStatus`→GLenum,
  `glGetUniformLocation`→GLint) корректны. Возвращаемые значения этих двух
  нигде не используются (вызовы в `gfx_fbo_create`: `glGenFramebuffers(1, &fbo)`,
  `glGenRenderbuffers(1, &rbo)`), поэтому на x64 баг был невидим, а в WASM
  строгая проверка сигнатуры таблицы функций давала trap.
- Исправление в `src/render/gfx_gl.cpp` (2 строки + комментарий).

Native: `.\scripts\build_native.ps1` → exit 0, ctest **17/17 passed**
(первая попытка упала на линковке `ace.exe: Permission denied` — два зависших
процесса `ace.exe` держали файл; процессы остановлены, пересборка зелёная).

WASM: `.\scripts\build_wasm.ps1` → exit 0, `web/index.html`, `ace.wasm` 490.3 КБ.

Браузер (`python -m http.server 8768 --directory web` + встроенный браузер,
`http://127.0.0.1:8768/index.html`):

Консоль ДО (из задачи, коммит `6789271`):
```
RuntimeError: function signature mismatch at fs::gfx_fbo_create(...) <- fs::sim_run() <- main
```

Консоль ПОСЛЕ:
```
[warning] The ScriptProcessorNode is deprecated. Use AudioWorkletNode instead.
```
Ошибок (`level:"error"`) нет. Canvas 1280×720, HUD: `Running (60 Гц, vsync)`.
Screenshot снят (сцена с трассой рендерится). Сервер остановлен.

### [DONE]
- Файлы: `src/render/gfx_gl.cpp`, `agents/reports/agent3-render-world.md`.
- Ветка: `agent/agent3-render-world/A3-09-gl-proc-signatures`.
- Коммит: `A3-09: render: fix GL proc signatures (void glGenFramebuffers/glGenRenderbuffers)`.
- PR: создан через `gh`.

## A3-10 (P0, native): чёрный экран и наслоение HUD в native `ace.exe`

Ветка: `agent/agent3-render-world/A3-10-native-postpass-fix` (от `main` после мержа A3-09).

Симптом: вместо 3D-сцены чёрный экран; HUD-текст наслаивается/перерисовывается поверх старых кадров
(«ARMED» и «SPACE DISARM» наложены, метки стика газа оставляют столб).

### [PLAN]
1. Воспроизвести: запуск `build\ace.exe`, захват окна в `agents/verification/`.
2. Проверить анализ: depth/blend состояние в `gfx_post_draw`, молчаливые отказы post-программы и FBO.
3. Исправить первопричину в рендере (без костылей в HUD).
4. Native: сборка + ctest + повторный запуск и скриншот.
5. WASM: сборка + браузер (консоль, скриншот).

### [PROGRESS]
**Воспроизведение.** В этой среде `PrintWindow` для GL-окна отдаёт чёрный кадр (даже title bar),
поэтому использовался захват экрана `CopyFromScreen` (`agents/verification/capture_window.ps1`).
До фикса: область сцены в окне — чистый чёрный `R0 G0 B0` в нескольких точках, HUD-строки
рисуются и накапливаются (экран не перерисовывается). Файл: `A3-10_fullscreen.png`,
HUD-кроп: `A3-10_before_hud_crop.png`.

**Разбор причин (анализ оркестратора подтверждён и расширен).**
- `gfx_post_draw()` не выставлял depth/blend. У экранного framebuffer depth-буфер нигде не
  очищается (`gfx_clear()` вызывается только для FBO в `render_draw`), а post-квад рисуется с z=0
  и пишет глубину: при включённом depth-test второй кадр не проходил `GL_LESS` (0 против 0) →
  post замирал, HUD каждый кадр блендился поверх старого → наслоение и «замёрзший» экран.
- Дополнительно: при ошибке линковки post-программы `g_post_prog` молча обнулялся без лога, а
  `gfx_fbo_create` молча возвращал 0 при неполном FBO. Без диагностики чёрный экран было не отличить
  от «drawn, но depth rejected».
- Проверено, что FBO создаётся (после фикса stderr пуст, и сцена в итоговом скриншоте приходит
  ИМЕННО из FBO-текстуры через post-шейдер) и uv не перевёрнуты (небо сверху, земля снизу).

**Исправление (`src/render/gfx_gl.cpp`).**
- `gfx_post_draw()`: для fullscreen-прохода явно отключаются depth-test и blend
  (`glIsEnabled` запоминает состояние, после draw восстанавливается). Комментарий на русском.
- При отсутствии post-программы/VBO: однократный лог в stderr и `gfx_clear()` экрана, чтобы HUD не
  рисовался поверх мусора.
- `gfx_init()`: ошибка линковки post-программы логируется с info log (и программа удаляется);
  ошибка компиляции post-шейдеров логируется.
- `gfx_fbo_create()`: неполный FBO логируется (`status=0x....`) перед возвратом 0.

Native: `.\scripts\build_native.ps1` → exit 0, ctest **17/17 passed**.
Зависших `ace.exe` перед сборкой не было.

**После фикса (native).** `A3-10_after_fullscreen.png`: сцена цветная (небо `R69 G96 B131`,
земля `R86 G124 B69` и т.д.), HUD читается. Armed-состояние (Space через `PostMessage`):
`A3-10_after_armed_fullscreen.png` / `A3-10_after_armed_window.png` — HUD обновился на ARMED,
экран не заморожен. Наслоение теперь невозможно по построению: пост-квад каждый кадр непрозрачно
перекрывает весь экран (blend off), а при отказе post-программы экран очищается `gfx_clear()`.

WASM: `.\scripts\build_wasm.ps1` → exit 0 (`ace.wasm` 490.8 КБ).

Браузер (`http.server 8768` + встроенный браузер, `http://127.0.0.1:8768/index.html`):
```
[warning] The ScriptProcessorNode is deprecated. Use AudioWorkletNode instead. (https://bit.ly/audio-worklet)
```
Ошибок (`level:"error"`) нет, статус `Running (60 Гц, vsync)`, сцена с трассой рендерится,
screenshot снят. Сервер остановлен.

### [DONE]
- Файлы: `src/render/gfx_gl.cpp`, `agents/verification/capture_window.ps1`,
  `agents/verification/A3-10_*` (скриншоты/логи до/после), `agents/reports/agent3-render-world.md`.
- Ветка: `agent/agent3-render-world/A3-10-native-postpass-fix`.
- Коммит: `A3-10: render: fix native post-pass depth state and HUD ghosting`.
- PR: создан через `gh`.

