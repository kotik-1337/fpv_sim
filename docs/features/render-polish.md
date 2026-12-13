# Feature: Render polish — тени, motion blur, пост, динамическое разрешение (TASK-12)

**Статус:** PARTIAL (P2) · **Владелец:** Agent 3 (Render/World) · **Со-владелец:** Agent 1 (vertex packing)
**ТЗ:** §4.3–4.5, §6.10, §8.3 · **Бэклог:** TASK-12, A3-01, A3-02, A3-03, A3-04, A1-02, A3-05

## Цель

Довести пост-обработку и тени до спеки: blob shadows + projected decals + baked AO, feedback motion blur + radial taps + vignette/CA в одном post-pass, динамическое разрешение 0.7…1.0, resize-aware aspect (BUG-11). Сохранить 60 FPS на целевом железе.

## Уже сделано (`fad0b3d`)

Blob shadow под дроном, feedback motion blur (FBO), fullscreen post-pass; `glViewport` динамический.

## Остаток

- A3-01: projected decals + baked AO (≤ 3 draw call'а).
- A3-02: 8 radial taps, vignette/CA/grain в одном pass.
- A3-03: FBO scale 0.7…1.0 по frame time, floor 0.70.
- A3-04: `render_draw` принимает actual w/h вместо 1280/720 (projection + HUD ortho).
- A3-05/A1-02: вершины 16 байт вместо 44.

## DoD

- [ ] Motion blur виден при скорости > 12 м/с.
- [ ] `scale` не падает ниже 0.70.
- [ ] Нет растяжения при resize окна.
- [ ] FPS ≥ 60 при 1280×720, scale 0.75 на цели (§8.3).
- [ ] ≤ 3 draw call'а для теней/декалей.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| FPS | ≥ 60 |
| Draw calls (сцена+HUD+пост) | ≤ 40 |
| Vertex stride | 16 байт |
| Dynamic scale | 0.70…1.00 |

## Зависимости

- Зависит от: TASK-11 (сделан).
- Блокирует: TASK-16a (§8.3).
