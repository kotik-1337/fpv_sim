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

---

## A8-13: docs-overhaul по A7-10 (2026-12-13)

Ветка: `agent/agent8-features/A8-13-docs-overhaul` (worktree `fa97b6/docs-ui`, от origin/main `85916a6`).
PR: [#14](https://github.com/kotik-1337/fpv_sim/pull/14) (OPEN, не мержится мной).

### [PLAN]

1. Прочитать A7-10 (`audit/2026-12-13_13-41-21/report.md`): 40 находок (3 P0, 13 P1, 17 P2, 7 P3).
2. Закрыть P0/P1: единая стадия проекта, FC 1 кГц, DroneProfile-отклонение, HANDOFF, IMPLEMENTATION_LOG, статусы бэклога и спек.
3. Реструктурировать `FEATURE_BACKLOG.md` по схеме A7 (единый словарь статусов, реестр гейтов, правило ID), сохранив все существующие ID.
4. Вписать `.kkrieger`-style генерацию мира в ТЗ §6.7/§6.8 и `docs/features/world-generation.md` до реализации; завести эпик A9-07.

### [PROGRESS]

- P0/P1: A7-100…A7-115 закрыты. Стадия зафиксирована одной формулировкой в README/HANDOFF/бэклоге/ТЗ; §2.1 приведён к `FC_DT=0.001`/`FC_RATIO=1` с историей (4 подшага → 4× скачки D/FF); `DroneProfile` = одобренное отклонение (запреты убраны); HANDOFF: 21/21, актуальный состав ролей (12 ролей/подролей, включая 3a/3b/3c), актуальные остатки; IMPLEMENTATION_LOG догнан таблицей post-log задач (TASK-07a/07b, 14a, A2-01/08/11, A3-09..13, A4-08..10, A5-08, A6-09, A7-10, A8-11/12).
- Бэклог: 145 существующих ID сохранены (сравнение grep со старой версией), дублей нет. Добавлены: A1-08 (Linux SDL2 → A7-122), A7-10 (docs audit alias), A8-13 (эта задача), A9-07 + A3-16…A3-19, A6-15, A9-07a (мир).
- Мир: ТЗ §6.7/§6.8 объединены в «Процедурная генерация мира (.kkrieger-style)»: 6 слоёв (макро-грамматика → heightfield → структуры/ворота → декорации → atlas → bake), палитра по секторам, shape grammar, явный запрет «простого шума без структуры», детерминизм по seed, бюджеты (500 мс потолок; к первому кадру §8.3 < 300 мс — [1]+[5]+[6]), изменения `Track`/`IWorldQuery`/`gfx.h` описаны явно, приёмка через `test_track` + скриншоты native/WASM + FPS.
- P2/P3: A7-116..121, 123..128, 130..132, 134..139 закрыты; A7-122 (код CMake) переведён в A1-08, A7-129 и A7-133 закрыты частично (примечание об источниках ролей; редактура примеров).
- После мержа A7-аудита (PR #13) и разделения мира на 3a/3b/3c (`8693433`) origin/main влит в ветку; владельцы подзадач A9-07 распределены: A3-16 → A3a, A3-17/A3-18 → A3b, A3-19 → A3c/A1.

### [DONE]

- Изменённые файлы: `FPV_SIM_TECH_SPEC.md`, `HANDOFF.md`, `README.md`, `IMPLEMENTATION_LOG.md`, `FEATURE_BACKLOG.md`, `docs/features/*` (7 обновлено + `world-generation.md` новый), `agents/*` (обновлены README/ASSIGNMENTS и пулы; добавлен `agent9_verifier.md`), `BLOCKED.md`, `PROPOSALS.md`, `audit/2026-12-13_01-18-10/report.md` (маркер «исторический снимок»).
- Находки A7: 37 закрыто полностью, 3 частично (122, 129, 133) из 40.
- Только `.md`; C++/CMake не тронуты. PR #14.

---

## A8-14: parity рейтов и BF-style Rates UI в бэклог (2026-12-13)

Ветка: `agent/agent8-features/A8-14-rates-ui-backlog` (worktree `fa97b6/agent3e`, от origin/main `17ddd42`).

### [PLAN]

1. Перечитать после A8-13: `FEATURE_BACKLOG.md`, `docs/features/pid-rates-tuning.md`, `docs/features/ui-mouse.md`, ТЗ §2.2/§6.6/§6.12, `src/fc/rc_curves.cpp`, `include/fc/rc_curves.h`, `src/fc/fc_config.cpp`, `tests/test_fc.cpp`.
2. Проверить свободность ID grep'ом по всему репозиторию.
3. Расширить A5-13 ссылками, добавить в A9-04 строки A2-13, A2-14, A5-18, A5-19, A6-17 с DoD/владельцами/приоритетами.
4. Обновить спеку `docs/features/pid-rates-tuning.md` (объём, DoD, метрики, зависимости) и историю изменений бэклога.

### [PROGRESS]

- Занятые ID: A6-16 уже используется проверкой рантайм-пути ввода (A4-12) в `tests/test_input.cpp` и отчёте A6, поэтому по правилу A7-124 выдан новый A6-17; A2-13, A2-14, A5-18, A5-19 свободны (grep: 0 совпадений).
- Наблюдение для A2-13: при expo=0 текущая `fc_actual_rate_dps()` линейна от 0 до max (в `test_fc` проверено только 3 точки); точные BF golden-значения на сетке и единицы expo (BF 0…100 против нашего 0…1) должен подтвердить A2 численно.
- `FEATURE_BACKLOG.md`: A9-04 поднят до P1 parity / P2 UI, добавлена очередность; A5-13 дополнен ссылками на A5-18/A5-19; новые ID A2-13 (P1), A2-14, A5-18, A5-19, A6-17 (P2) с DoD, владельцами и зависимостями; строка истории A8-14; стадия проекта обновлена на main `17ddd42`.
- `docs/features/pid-rates-tuning.md`: обновлены статус, список ID, объём, DoD, метрики (отклонение от BF < 1%) и порядок зависимостей (A5-15 → A5-18 → A5-19/A6-17; A2-13/A2-14 параллельно).

### [DONE]

- Добавленные ID: A2-13 (A2, P1) · A2-14 (A2, P2) · A5-18 (A5, P2) · A5-19 (A5, P2) · A6-17 (A6, P2); A5-13 расширен, новых дублей нет.
- Изменённые файлы: `FEATURE_BACKLOG.md`, `docs/features/pid-rates-tuning.md`, `agents/reports/agent8-features.md`.
- Ветка: `agent/agent8-features/A8-14-rates-ui-backlog`; PR: см. ниже.
- PR: [#28](https://github.com/kotik-1337/fpv_sim/pull/28) (OPEN, не мержится мной).

---

## A8-15: пул задач «Локации и трассы 2.0» (2026-12-13)

Ветка: `agent/agent8-features/A8-15-world-locations` (worktree `fa97b6/agent3f`, от origin/main `df16ad6`, ресерч A7-11 уже слит).

### [PLAN]

1. Прочитать источники: `.opencode/agents/agent8-features.md`, ресерч `audit/2026-12-13_19-16-46/track-design-research.md` (934 строки) + `report.md`, `FEATURE_BACKLOG.md`, `docs/features/world-generation.md`, ТЗ §6.7, `HANDOFF.md`, роли 3a–3f.
2. Проверить занятость ID grep'ом по всему репо: ресерч уже слит, поэтому все предложенные в нём ID (`A9-08`, `A9-08a`, `A3-22…A3-29`, `A4-12`, `A6-16`, `A8-14`, `A8-15`) считаются занятыми по правилу A7-124. Свободные диапазоны: A3-30+, A4-13+, A5-23+, A6-19+, A8-16+, A9-09+.
3. Завести эпик `A9-09` «Локации и трассы 2.0» в `FEATURE_BACKLOG.md` с пулом подзадач (DoD, владелец, приоритет, зависимости, волны).
4. Написать спеку `docs/features/world-locations.md`: DSL `.loc`, 3 мира, таксономия ворот v2, детекция/индикация, правила красоты, метрики, владельцы, распределение по агентам, таблица ID ресерча → новые ID.
5. Обновить сводку бэклога и реестр гейтов (`G-LOCATIONS`), историю изменений.
6. Добавить Приложение K в `FPV_SIM_TECH_SPEC.md` (моя зона владения) со ссылкой на эпик и ключевыми инвариантами.
7. Только `.md`; коммит `A8-15: docs: world locations 2.0 epic and task pool`, push, PR через `gh.exe`, не мержить.

### [PROGRESS]

- Прочитаны ресерч (934 строки), `report.md`, бэклог, `world-generation.md`, ТЗ §6.7, HANDOFF, роли 3a–3f и подролей.
- Занятые ID подтверждены grep'ом: `A9-08`/`A9-08a` уже встречаются в слитом ресерче; `A3-22…A3-29`, `A4-12`, `A6-16`, `A8-14` заняты им же; `A6-16`/`A6-17` уже в бэклоге, `A4-12` = рантайм-путь ввода. Эпик получает `A9-09`, приёмка `A9-09a`.
- `gh` авторизован (аккаунт `kotik-1337`).
- `FEATURE_BACKLOG.md`: добавлен раздел `A9-09` (35 строк с эпиком и приёмкой), гейт `G-LOCATIONS`, отклонение L-17, строка истории; все ID уникальны (grep: 35 строк, 0 дублей; коллизий с существующими файлами нет).
- `docs/features/world-locations.md`: создан (DSL, 3 мира, таксономия ворот v2, детекция/индикация, правила красоты, метрики, распределение по агентам, таблица ID ресерча → новые ID).
- `FPV_SIM_TECH_SPEC.md`: ПРИЛОЖЕНИЕ K со ссылкой на эпик и инвариантами.

### [DONE]

- Добавленные ID (35): эпик `A9-09`; DSL `A3-30`, `A3-31`, `A4-13`, `A4-14`, `A8-16`; ворота `A3-32..A3-34`; детекция/индикация `A3-35..A3-37`, `A5-23`, `A5-24`, `A6-19`; размещение `A3-38`, `A3-39`; миры `A3-40..A3-51`; интеграция/атлас/бюджеты `A3-52..A3-54`; тесты/доки/приёмка `A6-20`, `A8-17`, `A9-09a`.
- Изменённые файлы: `FEATURE_BACKLOG.md`, `docs/features/world-locations.md` (новый), `FPV_SIM_TECH_SPEC.md` (Приложение K), `agents/reports/agent8-features.md`.
- Только `.md`; C++/CMake не тронуты.
- Ветка: `agent/agent8-features/A8-15-world-locations`; PR: см. ниже.
- PR: [#42](https://github.com/kotik-1337/fpv_sim/pull/42) (OPEN, не мержится мной).
