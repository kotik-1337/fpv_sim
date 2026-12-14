# Agent 7 (Independent Auditor) — отчёт

## A7-09 (docs): глубочайший аудит документации

Ветка: `agent/agent7-auditor/A7-docs-deep-audit` (worktree `fa97b6/docs-ui`, от `origin/main` = `85916a6`).
Отчёт: `audit/2026-12-13_13-41-21/report.md`.

### [PLAN]
- Прочитать весь корпус документации: ТЗ, HANDOFF, IMPLEMENTATION_LOG, README, PROPOSALS, BLOCKED, FEATURE_BACKLOG, `docs/features/*`, `agents/*.md`, `.opencode/agents/*.md`, отчёты субагентов, прошлый аудит.
- Сверить каждый документ с фактом: код (`include/`, `src/`, `tests/`, `CMakeLists.txt`), git-история, фактический прогон сборки/тестов.
- Проверить: устаревшие требования/статусы/ссылки, противоречия между §0–§12 ТЗ и кодом, дубли, неоднозначные формулировки, команды сборки, PHASE-гейты, имена файлов/API.
- Проверить реестры: FEATURE_BACKLOG, docs/features, HANDOFF, ASSIGNMENTS, пулы агентов (дубли ID, строки без DoD/владельца, неверные статусы).
- Ничего не править в ТЗ/бэклоге: только `audit/**` и этот отчёт.

### [PROGRESS]
- Прочитаны 13 крупных документов + 9 конфигов агентов + 6 отчётов субагентов.
- Сборка в worktree: `.\scripts\build_native.ps1` → exit 0; `ctest` → **21/21 passed** (включая `test_yaw_inertia`, `test_ground_effect`, `test_ui`, `test_hid`).
- Подтверждено кодом: `FC_DT=0.001/FC_RATIO=1`; `DroneProfile` существует (TASK-14a); ground effect реализован (A2-01); UI/audio/HID-Windows есть; aspect в `scene.cpp:162` всё ещё 1280/720; `web/` содержит только `shell.html`.
- Найдено 40 находок: **3×P0, 13×P1, 17×P2, 7×P3** (ID `A7-100…A7-139`, чтобы не конфликтовать с пулом `A7-01…A7-09`).

### [DONE]
- Отчёт: `audit/2026-12-13_13-41-21/report.md` (находки по файлам + разделы «Текущий этап разработки» и «Структура бэклога: проблемы и предложение»).
- Топ P0:
  1. `A7-100` — текущий этап/гейт L-17 не определён однозначно (README/HANDOFF/бэклог/ТЗ описывают 4 разных состояния).
  2. `A7-101` — ТЗ §2.1 `FC_DT=0.00025/FC_RATIO=4` и `fc_step_x4` противоречат L-05 и коду (1 кГц, ratio 1).
  3. `A7-102` — ТЗ запрещает `DroneProfile` в PHASE 0, но модуль существует и используется (TASK-14a).
- Ключевые P1: HANDOFF «15/15 тестов» (факт 21/21), «8 агентов» (факт 9), IMPLEMENTATION_LOG не обновлялся после TASK-11a, бэклог держит `test_yaw_inertia` красным (факт зелёный), A2-01 ground effect в NEXT (факт DONE), `docs/features/*` статусы расходятся с git.
- Изменённые файлы: `audit/2026-12-13_13-41-21/report.md`, `agents/reports/agent7-auditor.md`.
- Коммит: `A7-09: audit: deep documentation audit`.
- PR: [#13](https://github.com/kotik-1337/fpv_sim/pull/13); не мержить.

## A7-11 (research): дизайн локаций и трасс

Ветка: `agent/agent7-auditor/A7-11-track-design-research` (worktree `fa97b6/docs-ui`, от `origin/main` = `6f8351d`).
Отчёт: `audit/2026-12-13_19-16-46/track-design-research.md` (+ краткий `report.md`).

### [PLAN]
- Изучить, как строят трассы FPV-симуляторы (VelociDrone, Liftoff, DRL, Tryp, Uncrashed, DCL, Rotor Rush, Freerider, FPV Air) и нормы MultiGP/DRL.
- Собрать принципы дизайна окружений: композиция, лендмарки, негативное пространство, цветовой сценарий, свет, модульные киты, правила размещения.
- Разобрать процедурную генерацию связных миров (.kkrieger, shape grammar/CGA, WFC, SDF, terrain-aware placement, rejection, палитры) и применимость в C++14 без внешних ассетов.
- Спроектировать 3 архетипа локаций (open space, parking, stadium), таксономию ворот, hit-детекцию/индикацию и DSL для разработчиков и ИИ-агентов.
- Выход: отчёт + черновое разбиение задач для Agent 8. Продуктовый код не писать.

### [PROGRESS]
- Прочитаны внутренние документы и код: `HANDOFF.md`, `agents/agent7_auditor.md`, ТЗ §6.7, `docs/features/world-generation.md`, `FEATURE_BACKLOG.md`, `include/world/*.h`, `src/world/track_layout.cpp`, `structures.cpp`, `terrain_gen.cpp`, `texture_gen.*`, `world_bake.cpp`, `core/constants.h`.
- Зафиксированы факты кода: 4 архетипа ворот (`GateSpec` square 2.6×2.2 полупроём), 100 ворот, 400 препятствий, 4 сектора, 16 материалов атласа, террейн 128×128 клеток по 2 м, бюджет мира 500 мс.
- Веб-ресерч: нормы MultiGP (5×5, 7×6, whoop 19″, micro, mega; поле 200×100 ft; 20–30 препятствий), редакторы и карты симуляторов, принципы level design, WFC/CGA/SDF/kkrieger, plane-crossing detection для чекпоинтов.

### [DONE]
- Отчёт: `audit/2026-12-13_19-16-46/track-design-research.md` (934 строки, 82 КБ, 11 разделов + 3 приложения).
- Краткое резюме: `audit/2026-12-13_19-16-46/report.md`.
- Итоги: 3 архетипа локаций с обязательными элементами/правилами/запретами; 13 типов ворот; алгоритм hit-детекции с таблицей краевых случаев; машина состояний индикации; DSL `.loc` с EBNF, валидацией, детерминизмом, hot reload и 3 примерами; 16 рекомендаций `A7-11-R01..R16`; эпик `A9-08` с 13 подзадачами и DoD.
- Новых дефектных ID не заводилось; наблюдения G1–G8 привязаны к существующему бэклогу.
- Коммит: `A7-11: research: track and location design`.
## A7-12 (research): RadioMaster Pocket/EdgeTX — автодетект осей, классификация каналов, захват центра

Ветка: `agent/agent7-auditor/A7-12-radio-channels-research` (worktree `fa97b6/agent3d`, от `origin/main` = `064becb`).
Отчёт: `audit/2026-12-14_08-34-32/radio-calibration-research.md` (+ краткий `report.md`).

### [PLAN]
- Прочитать HID/CRSF-код (`hid.h`, `hid_crsf.cpp`), логику калибровки (`ui/calibration.*`, `ui/radio.cpp`), ТЗ §2.8/§6.11, `docs/features/real-radio.md`.
- Веб-ресерч: EdgeTX `usb_joystick.cpp` + user manual, CRSF/Betaflight, RadioMaster Pocket, гайды калибровки Liftoff/Velocidrone/fpv0.
- Ответить: почему «CH5», почему «2000→1500», почему центр не успевает; предложить алгоритм автодетекта, классификацию, краевые случаи и задачи с DoD для A4/A5c/A5/A6.

### [PROGRESS]
- EdgeTX Classic report = 19 байт: 3 байта кнопок + 8×u16 осей (X,Y,Z,Rx,Ry,Rz,Slider,Dial); оси 11-битные, центр 1024 (`channelOutputs + 1024`); Advanced = N осей + кнопки, лимит 2048.
- Код: `raw_to_us()` = `2048 - raw` → центр 1024 отображается как 2000, максимум как 1500.
- Код: парсер читает оси с байта 0 → в Classic оси сдвинуты на 3 байта; CH5 = `Z_hi|Rx_lo<<8` → реагирует на газ/roll.
- Код: `CAL_*` = `ch[0..3]` без mapping; окна 64/256 семплов; частичная калибровка принимается; `buttons` u16 при 24 кнопках EdgeTX.
- Тесты `test_hid`/`test_radio_qa` закрепляют центр 2048.

### [DONE]
- Отчёт: `audit/2026-12-14_08-34-32/radio-calibration-research.md` (453 строки): таблица фактов F1-F24 с источниками, 12 находок `A7-12-F01..F12` (2×P0, 4×P1, 5×P2, 1×P3), псевдокод мастера, классификация каналов, стратегия центра, 17 краевых случаев, задачи A4-17..21 / A5-26..34 / A6-23..27 с DoD.
- Коммит: `A7-12: research: radio channel detection and calibration`.- PR: [#71](https://github.com/kotik-1337/fpv_sim/pull/71); не мержить.
