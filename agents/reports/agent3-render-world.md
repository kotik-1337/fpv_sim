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
