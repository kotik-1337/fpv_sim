# Agent 3 — Render & World

**Зона:** `include/render/*`, `src/render/*`, `include/world/*`, `src/world/*`, `src/platform/window_sdl.cpp` (окно/контекст).

**Не трогать:** физику, FC, `sim/loop.cpp`. Изменение формата вершин/шейдеров — уведомить агента 1 и 6.

## Пул задач

- **A3-01** TASK-12: blob shadows + projected decals + baked AO. DoD: ≤ 3 draw call'а, FPS не падает.
- **A3-02** TASK-12: feedback motion blur + radial blur + vignette/CA в одном post-pass. DoD: WASM/page screenshot, 60 FPS.
- **A3-03** Динамическое разрешение: рендер в FBO с scale 0.7…1.0 по frame time. DoD: тест на искусственной нагрузке.
- **A3-04** Resize-aware projection aspect (BUG-11): `render_draw` принимает actual w/h вместо 1280/720. DoD: нет растяжения при изменении окна.
- **A3-05** Упаковка вершин (совместно с A1-02): int16 pos/uv + uint8 color, 16 байт. DoD: картинка бит-в-бит.
- **A3-06** Трасса: ground effect визуально ( ripple/decal ), ворота-триггеры для lap timer. DoD: тест `test_track`.
- **A3-07** Процедурные текстуры: atlas 1024² вместо одного тайла, mipmap вручную, < 100 мс. DoD: замер времени старта.

**Интерфейсы:** `gfx.h`, `scene.h`, `hud.h` — заморожены.
