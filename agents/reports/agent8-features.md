# Agent 8 (Features Owner) — отчёт

Ветка: `orchestration/docs-backlog` (worktree `fa97b6/docs-backlog`). PR не создаётся: `gh` не авторизован.

## [PLAN]

1. Прочитать источники: `HANDOFF.md`, `IMPLEMENTATION_LOG.md`, `FPV_SIM_TECH_SPEC.md` §11, аудит `audit/2026-12-13_01-18-10/report.md`, `agents/ASSIGNMENTS.md`, пулы задач агентов 1–8.
2. Сверить факты с git-историей (TASK-12 `fad0b3d`, TASK-13 `af0435a`, фиксы аудита `6b1ffc7`), не доверять устаревшим строкам HANDOFF.
3. `FEATURE_BACKLOG.md`: DONE / PARTIAL / IN PROGRESS / NEXT / LATER, все ID A9-01..04 (с шагами), остатки TASK-12/13/14/15/16/17+, BUG-11, ground effect, TPA/anti-gravity, I-term rotation, RPM-телеметрия, A1-01..07, A2-01..07, A3-03..07, A4-01..07, A5-01..07, P0/P1 аудита.
4. `docs/features/` — 10 кратких спек эпиков (цель, DoD, метрики, владелец, зависимости, ссылки на ТЗ).
5. `FPV_SIM_TECH_SPEC.md` §11: матрица статусов в начале + статус у каждой задачи; ничего не менять в §0–§10.
6. Проверить консистентность DONE/TODO, закоммитить, запушить.

## [PROGRESS]

- Прочитаны все источники; подтверждено: TASK-12 закрыт частично (`fad0b3d`: blob shadow, feedback motion blur, post-pass; decals/AO/radial/dynamic resolution отсутствуют), TASK-13 закрыт (`af0435a`, остались WebAudio-жест и замер CPU), реальный HID не реализован (только эмулятор TASK-08a), BUG-11 частично (glViewport динамический, projection/HUD 1280×720).
- `FEATURE_BACKLOG.md` создан.
- `docs/features/` — 10 спек созданы.
- §11 ТЗ — матрица статусов и статусы задач добавлены.

## [DONE]

- Изменённые файлы: `FEATURE_BACKLOG.md` (новый), `docs/features/*` (10 файлов), `FPV_SIM_TECH_SPEC.md` (§11), `agents/reports/agent8-features.md`.
- Ветка: `orchestration/docs-backlog`; запушена в origin.
- PR: не создан (`gh` не авторизован) — решение за оркестратором.
- Итог: DONE — TASK-00…11a, 13, 14a, HUD, autotune, P0/P1 аудита (кроме BUG-11); IN PROGRESS — A9-01; NEXT — A9-02, A9-03, A9-04, остатки TASK-12/15/16, ground effect, TPA/anti-gravity, I-term rotation, RPM-телеметрия; LATER/BLOCKED — TASK-17…20.

---

## A8-12: камера FOV/tilt в бэклог

Ветка: `agent/agent8-features/A8-12-camera-fov` (worktree `fa97b6/docs-ui`, от origin/main).

### [PLAN]

1. Прочитать `FEATURE_BACKLOG.md`, `docs/features/*`, ТЗ §2.7/§6.10/§11, `src/render/scene.cpp`, `src/sim/loop.cpp`, `include/config/drone_profile.h`.
2. Зафиксировать хардкод камеры: `scene.cpp:152` — `mat4_perspective(95°, 1280/720, 0.04, 400)`; aspect не зависит от окна (BUG-11).
3. Проверить свободность ID: A3-14, A5-17, A2-12, A4-11, A6-14, A8-12, A9-06, A9-06a.
4. Добавить эпик A9-06 в `FEATURE_BACKLOG.md` (раздел 4.13) с DoD/владельцами/приоритетами и подзадачами по зонам.
5. Написать спеку `docs/features/camera-fov.md`: диапазоны, дефолты, пресеты, метрики приёмки, зависимости, владельцы.
6. Обновить сводку бэклога («Следующее») и перекрёстные ссылки BUG-11/A3-04; §11 ТЗ не трогать.

### [PROGRESS]

- Прочитаны бэклог, все спеки эпиков, §2.7/§6.10/§11 ТЗ, `scene.cpp`, `loop.cpp`, `drone_profile.h`, HANDOFF.
- Занятые ID подтверждены: последние — A3-12, A5-16, A2-10, A4-10, A6-13, A8-11, A9-05; A3-13/A5-17/A2-11/A2-12/A4-11/A6-14/A9-06 свободны.
- `FEATURE_BACKLOG.md`: раздел 4.13 (A9-06) с A3-14, A5-17, A2-12, A4-11, A6-14, A9-06a; DONE-строки A8-11/A8-12; BUG-11 и A3-04 ссылаются на A3-14.
- `docs/features/camera-fov.md` создан.

### [DONE]

- Изменённые файлы: `FEATURE_BACKLOG.md`, `docs/features/camera-fov.md` (новый), `agents/reports/agent8-features.md`.
- Добавленные ID: A9-06 (эпик), A3-14, A5-17, A2-12, A4-11, A6-14, A9-06a; A8-12 — эта задача.
- Ветка: `agent/agent8-features/A8-12-camera-fov` (запушена).
- PR: #8 — https://github.com/kotik-1337/fpv_sim/pull/8 (OPEN, не мержится мной).
