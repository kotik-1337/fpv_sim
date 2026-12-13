# FEATURE_BACKLOG.md

**Проект:** ACE FPV Simulator · **Дата:** 2026-12-13 · **Владелец:** Agent 8 (Features)
**Живой реестр статусов, приоритетов и гейтов.** Иерархия источников: код + тесты → этот файл → `FPV_SIM_TECH_SPEC.md` → `HANDOFF.md` → `agents/reports/*` / `audit/*`.

## Стадия проекта (на 2026-12-13, main `17ddd42`)

**Поздний PHASE 0 (MVP формально не принят) + параллельно разрешённые пользователем пост-MVP эпики A9-xx; гейт L-17 остаётся для TASK-17…20 и требует явного подтверждения пользователя.**

- Тесты: **21/21 ctest** (native, 2026-12-13). WASM собирается, артефакты не в git.
- Отклонения от L-17 (одобрены): `TASK-14a` (`DroneProfile`), `A9-04`/`A9-05`/`A9-06` (настройки до MVP), `A9-07` (новая генерация мира).

---

## 0. Как читать реестр

**Схема строки:**

`| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |`

| Поле | Значения |
|---|---|
| `ID` | неизменяемый; выдаёт только Agent 8 (см. правило ID) |
| `Parent` | ID зонтика (`TASK-14`, `A9-07`, …) или `—` |
| `Type` | `TASK` (задача DAG ТЗ) · `EPIC` (зонтик) · `FEAT` (фича/подзадача) · `BUG` · `TEST` · `DOC` · `GATE` |
| `Phase` | `P0-MVP` (PHASE 0/1) · `P9-postMVP` (эпики `A9-xx`) · `P2-config` (TASK-17+, гейт L-17) |
| `Status` | `DONE` · `PARTIAL` · `IN PROGRESS` · `NEXT` · `LATER` · `BLOCKED` · `DROPPED` |
| `Prio` | `P0` (блокирует всё) · `P1` · `P2` · `P3` |
| `Owner` | агент-владелец (A1…A9) |
| `DoD` | проверяемый критерий готовности (без счётчиков «15+») |
| `Evidence` | commit/PR, имя теста, файл или метрика; для `PARTIAL` — ссылка на остаток |
| `Blocked by` | ID или внешняя причина |

**Регистры, которые обязательны для каждой новой строки:** `DoD`, `Owner`, `Prio`. Без них в работу не берётся.

**Правило ID (A7-124):** ID неизменяем и **никогда не переиспользуется**. Переименование = новая строка + старая строка `DROPPED (alias → NEW)`. Один deliverable = один ID. Дубли ID запрещены (проверяется grep по репозиторию).

**Правило DoD без счётчиков:** «новый тест `test_<name>` зелёный» + «все зарегистрированные тесты зелёные» вместо «15+ тестов»; для прикладных фич — метрика из `docs/features/*`.

**Правило P0-гейта:** P0-гейт `A9-01` по yaw **снят 2026-12-13** (`test_yaw_inertia` зелёный, A2-08/PR #2). Следующий гейт: `A2-09` (roll/pitch) до объявления MVP-приёмки.

---

## 1. Реестр гейтов

| Gate | Condition | Status | Evidence |
|---|---|---|---|
| `G-MVP` | все чекбоксы §8.3 ТЗ закрыты | OPEN | TASK-16a; остатки TASK-12/14/15 |
| `G-L17` | явное подтверждение MVP пользователем для TASK-17…20 | OPEN | TASK-17…20 = BLOCKED |
| `G-A9-01-yaw` | `test_yaw_inertia` зелёный | **PASSED** (2026-12-13) | A2-08, PR #2; `w.z=+0.021` на +0.3 с |
| `G-A2-09-rp` | roll/pitch без «доедания» | OPEN | A2-09 |
| `G-DroneProfile` | `DroneProfile` существует раньше L-17 по одобренному отклонению | **APPROVED** (2026-12-13) | TASK-14a, см. ТЗ §5.13 |
| `G-WORLD-GEN` | A9-07 принят: `test_track`, скриншоты native+WASM, FPS ≥ 60 | OPEN | A9-07a |

---

## 2. Реестр статусов

### 2.1. DONE

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| TASK-00 | — | TASK | P0-MVP | DONE | P0 | A1 | configure+build пустого `main.cpp` | IMPLEMENTATION_LOG TASK-00 | — |
| TASK-01 | — | TASK | P0-MVP | DONE | P0 | A1 | `test_core`; golden-вектора PCG32 | `tests/vectors.h`, IMPLEMENTATION_LOG | TASK-00 |
| TASK-02 | — | TASK | P0-MVP | DONE | P0 | A1/A4 | 10000 тиков ±2; 60 FPS vsync | IMPLEMENTATION_LOG TASK-02/02a | TASK-01 |
| TASK-02b | — | TASK | P0-MVP | DONE | P0 | A4 | WASM-страница в браузере, 0 ошибок консоли | IMPLEMENTATION_LOG TASK-02b | TASK-02 |
| TASK-03 | — | TASK | P0-MVP | DONE | P0 | A2 | free fall ±1 см за 1 с (отклонение от ±1 мм зафиксировано) | IMPLEMENTATION_LOG | TASK-02 |
| TASK-04 | — | TASK | P0-MVP | DONE | P0 | A2 | `motor_tau`, SOC 0.8718, hover 0.40 | `test_battery_motor` | TASK-03 |
| TASK-05 | — | TASK | P0-MVP | DONE | P0 | A2 | hover, Ct(J), VRS, drag | `test_aero` | TASK-04 |
| TASK-06 | — | TASK | P0-MVP | DONE | P0 | A2 | `no_tunnel`, 4 удара без NaN | `test_collision` | TASK-03, TASK-05 |
| TASK-07 | — | TASK | P0-MVP | DONE | P0 | A2 | `test_fc` 7/7, C ABI `fc_api.h` | IMPLEMENTATION_LOG | TASK-01, TASK-04 |
| TASK-07a | — | TASK | P0-MVP | DONE | P0 | A2 | BF 4.5: Actual rates 70→670, stock PID, RPM notch, ARM/idle; 11/11 | `b51867a`, IMPLEMENTATION_LOG | TASK-07 |
| TASK-07b | — | TASK | P0-MVP | DONE | P0 | A2 | `test_autotune` ok=1; P40/I40/D30, bounce 0 | `1849158`, `test_autotune` | TASK-07a |
| TASK-08 | — | TASK | P0-MVP | DONE | P0 | A1/A2 | determinism-хэш 10000 тиков | `test_integration` | TASK-05, TASK-06, TASK-07 |
| TASK-08a | — | TASK | P0-MVP | DONE | P0 | A4 | `test_input`; дрон управляется с клавиатуры | `test_input` | TASK-08 |
| TASK-09 | — | TASK | P0-MVP | DONE | P0 | A3 | `test_track`; 100 ворот, 400 препятствий | `test_track` | TASK-06 |
| TASK-10 | TASK-10 | TASK | P0-MVP | DONE | P2 | A3 | MVP: один тайл 256², < 100 мс; atlas/мипмапы → A3-18/A3-07 | IMPLEMENTATION_LOG TASK-09/10/11 | TASK-09 |
| TASK-11 | — | TASK | P0-MVP | DONE | P0 | A3 | GL 2.1 Gouraud, 2 draw call'а; вершина 44 байта → A1-02/A3-05 | `1041ccc` | TASK-09, TASK-10 |
| TASK-11a | TASK-11 | TASK | P0-MVP | DONE | P0 | A3/A5 | HUD F1, стики, телеметрия, углы | IMPLEMENTATION_LOG TASK-11a | TASK-11 |
| TASK-13 | TASK-13 | TASK | P0-MVP | DONE | P2 | A5 | `test_audio`; 0 аудио-файлов; WebAudio/CPU → A5-04/05 | `af0435a` | TASK-08 |
| A5-01 | TASK-13 | FEAT | P0-MVP | DONE | P2 | A5 | wavetable по RPM | `af0435a`, `test_audio` | TASK-13 |
| A5-02 | TASK-13 | FEAT | P0-MVP | DONE | P2 | A5 | turbulence/wind/prop chop | `af0435a`, `test_audio` | TASK-13 |
| A5-03 | TASK-13 | FEAT | P0-MVP | DONE | P2 | A5 | impact ADSR | `af0435a`, `test_audio` | TASK-13 |
| TASK-14a | G-DroneProfile | TASK | P9-postMVP | DONE | P1 | A2 | `drone_profile_apply()`; база для whoop/7"/15" | `1849158`, `include/config/drone_profile.h` | TASK-04 |
| BUG-01…10, 12…14, 17…18 | G-MVP | BUG | P0-MVP | DONE | P0/P2 | A1/A2/A3 | исправлены, сборка и тесты зелёные | `6b1ffc7`, §3 | — |
| BUG-16 | G-MVP | BUG | P0-MVP | DONE | P3 | A5 | `src/audio/*` существует | TASK-13 (`af0435a`) | TASK-13 |
| A2-01 | A9-01 | FEAT | P9-postMVP | DONE | P1 | A2 | `test_ground_effect`: curve, thrust order, no oscillation, roll symmetry | PR #11, `06c5078` | A9-01 |
| A2-08 | A9-01 | FEAT | P9-postMVP | DONE | P0 | A2 | `w.z` ≤ 0.1 рад/с через 0.3 с после центра (факт +0.021) | PR #2, `4d1c5b8`; ctest 17/17 | A6-09 |
| A2-11 | G-MVP | FEAT | P9-postMVP | DONE | P0 | A2 | `test_ground_penetration` PASS; однокадровый скачок 29.3 → 4.3 мм | PR #9, `85a4c38`; ctest 20/20 | — |
| A3-09 | G-MVP | FEAT | P9-postMVP | DONE | P0 | A3 | WASM запускается: GL-proc сигнатуры исправлены | PR #3, `afeb149`; WASM 490.3 КБ | — |
| A3-10 | G-MVP | FEAT | P9-postMVP | DONE | P0 | A3 | native post-pass depth state, HUD без наслоения | PR #4, `7cb172b`; WASM 490.8 КБ | A3-09 |
| A3-11 | G-MVP | FEAT | P9-postMVP | DONE | P1 | A3 | мерцание: первопричина A2-11; плавный ramp MB | PR #10, `03bb8e3`; ctest 19/19 | A2-11 |
| A3-13 | A9-02 | FEAT | P9-postMVP | DONE | P2 | A3 | MB по реальному движению камеры, нормированные taps; +0.073 мс | PR #12, `85916a6` | A3-11 |
| A4-08 | A9-02 | FEAT | P9-postMVP | DONE | P1 | A4 | `platform_mouse_poll()` + edge-флаги | PR #6, `5698b6b` | — |
| A5-08 | A9-02 | FEAT | P9-postMVP | DONE | P1 | A5 | ядро UI + draw list + `test_ui` | PR #5, `6eee7cd`; ctest 18/18 | — |
| A6-09 | A9-01 | TEST | P9-postMVP | DONE | P0 | A6 | `test_yaw_inertia` красный до фикса (0.212 на +0.3 с), зелёный после | `e8257cc`; `tests/test_yaw_inertia.cpp` | — |
| A8-01 | A8 | DOC | P9-postMVP | DONE | P1 | A8 | этот документ | PR #1, `4a04b29` | — |
| A8-02 | A8 | DOC | P9-postMVP | DONE | P2 | A8 | `docs/features/render-polish.md` | PR #1 | — |
| A8-03 | A8 | DOC | P9-postMVP | DONE | P2 | A8 | `docs/features/audio.md` | PR #1 | — |
| A8-04 | A8 | DOC | P9-postMVP | DONE | P2 | A8 | `docs/features/real-radio.md` | PR #1 | — |
| A8-05 | A8 | DOC | P9-postMVP | DONE | P3 | A8 | `docs/features/drone-profiles.md` | PR #1 | — |
| A8-08 | A8 | DOC | P9-postMVP | DONE | P1 | A8 | триаж P0/P1 аудита → §3 | PR #1 | — |
| A8-09 | A9-01 | DOC | P9-postMVP | DONE | P0 | A8 | строка A9-01 с DoD и владельцем | PR #1 | — |
| A8-11 | A9-05 | DOC | P9-postMVP | DONE | P1 | A8 | эпик A9-05 в бэклоге с DoD и владельцами | PR #7, `d4111c8` | — |
| A8-12 | A9-06 | DOC | P9-postMVP | DONE | P2 | A8 | `docs/features/camera-fov.md` + подзадачи A9-06 | PR #8, `682607a` | — |
| A7-10 | A7 | DOC | P9-postMVP | DONE | P2 | A7 | документационный аудит опубликован (40 находок A7-100+) | `audit/2026-12-13_13-41-21/report.md`, PR #13 (`2e1fa19`); в истории PR подписан A7-09 | — |
| A8-13 | A8 | DOC | P9-postMVP | DONE | P1 | A8 | Docs-overhaul по A7-10: 37 находок закрыто полностью, 3 частично (A7-122 → A1-08, A7-129, A7-133); бэклог реструктурирован; A9-07 вписан в ТЗ §6.7 | PR #14, `4b1db70` | — |

> **A7-10 — alias-строка (A7-124):** документационный аудит был влит в main как PR #13 с заголовком «A7-09». ID `A7-09` остаётся за yaw-аудитом (см. §2.4), а документационные аудиты впредь ведутся как `A7-10`; старый ID не переиспользуется.

### 2.2. PARTIAL

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD / остаток | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| TASK-12 | TASK-12 | TASK | P0-MVP | PARTIAL | P2 | A3 | Сделано: blob shadow, feedback MB, post-pass. Остаток: A3-01 decals/AO, A3-02 radial/vignette/CA, A3-03 dynamic resolution | `fad0b3d`, `docs/features/render-polish.md` | TASK-11 |
| TASK-14 | A9-03 | TASK | P0-MVP | PARTIAL | P2 | A4 | Сделано: Windows HID/CRSF/fallback/queue (A4-09/A4-10). Остаток: Linux (A4-02), WebHID (A4-03), интеграция очереди (A4-05), калибровка (A5-10/11) | PR #6, `5698b6b` | TASK-02 |
| TASK-15 | TASK-15 | TASK | P0-MVP | PARTIAL | P2 | A1/A5/A6 | Сделано: HUD и телеметрия. Остаток: replay (TASK-15r), live PID-tune (A5-12), lap timer (A3-06) | TASK-11a | TASK-08, TASK-13, TASK-14 |
| TASK-16 | TASK-16 | TASK | P0-MVP | PARTIAL | P1 | A6/A8 | WASM работает. Остаток: все чекбоксы §8.3 → TASK-16a | §8.3 ТЗ | TASK-12/14/15 |
| BUG-11 | G-MVP | BUG | P0-MVP | PARTIAL | P1 | A3 | `glViewport` динамический; projection/HUD-ortho жёстко 1280×720 → A3-04/A3-14 | `src/render/scene.cpp` | TASK-11 |
| A4-09 | TASK-14 | FEAT | P9-postMVP | PARTIAL | P2 | A4 | Windows Win32 HID + CRSF + fallback готовы; Linux/WebHID → A4-02/A4-03 | PR #6, `tests/test_hid.cpp` | TASK-14 |
| A4-10 | TASK-14 | FEAT | P9-postMVP | PARTIAL | P2 | A4 | `InputQueue` + `test_hid` готовы; интеграция в `sim/loop.cpp` → A4-05 | PR #6 | TASK-14 |
| A9-01 | A9 | EPIC | P9-postMVP | PARTIAL | P0 | A2 | yaw DONE (A2-08); roll/pitch (A2-09) и независимый аудит (A7-09) NEXT | PR #2; `test_yaw_inertia` зелёный | A6-09 |

### 2.3. IN PROGRESS

Нет активных строк.

WIP-лимит: ≤ 4 строк одновременно.

### 2.4. NEXT

#### A9-02 (P1) — UI с мышью, основа остальных экранов

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A5-09 | A9-02 | FEAT | P9-postMVP | NEXT | P1 | A5 | клики ARM/DISARM, HUD on/off, autotune = Space/F1/F4 | — | A5-08 |
| A3-08 | A9-02 | FEAT | P9-postMVP | NEXT | P1 | A3 | виджеты в HUD-текстуре, 0 доп. draw call | — | A5-08 |
| A6-10 | A9-02 | TEST | P9-postMVP | NEXT | P1 | A6 | hit-test слайдера, clamp (часть уже в `test_ui`) | `tests/test_ui.cpp` | A5-08 |

#### A9-03 (P2) — реальная аппаратура и калибровка

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A4-01 | TASK-14 | FEAT | P9-postMVP | NEXT | P2 | A4 | raw HID Windows (входит в A4-09) | — | A4-09 |
| A4-02 | TASK-14 | FEAT | P9-postMVP | NEXT | P3 | A4 | Linux `/dev/hidraw` + `EVIOCGRAB`, udev rule в README | — | A4-09 |
| A4-03 | TASK-14 | FEAT | P9-postMVP | NEXT | P2 | A4 | WebHID + кнопка «Подключить пульт» + Gamepad fallback; Chrome, 0 ошибок | — | A4-09 |
| A4-04 | TASK-14 | FEAT | P9-postMVP | NEXT | P2 | A4 | заменить эмулятор реальным HID без изменений `FCInput` | — | A4-03, A4-05 |
| A4-05 | TASK-14 | FEAT | P9-postMVP | NEXT | P2 | A4 | SPSC `popNearest` в `loop.cpp`; тест порядка/потерь | — | A4-10 |
| A4-06 | TASK-14 | FEAT | P9-postMVP | NEXT | P3 | A4 | input lag в HUD (`FrameStats.input_lag_us`) | — | A4-05 |
| A4-07 | TASK-14 | FEAT | P9-postMVP | NEXT | P2 | A4 | CI: `build_all.ps1` + WASM smoke, проверка exit code | — | — |
| A5-10 | A9-03 | FEAT | P9-postMVP | NEXT | P2 | A5 | UI «Radio»: Connect, устройства, live-бары, endpoints/trim, калибровка, реверс | — | A5-14, A4-09 |
| A5-11 | A9-03 | FEAT | P9-postMVP | NEXT | P2 | A5 | калибровка в профиль `include/config/drone_profile.h` | — | A5-10 |
| A6-11 | A9-03 | TEST | P9-postMVP | NEXT | P2 | A6 | `test_hid_latency` p99 ≤ 3 мс задокументирован; WebHID fallback | — | A4-05 |

#### A9-04 (P1 parity / P2 UI) — рейты и PID через UI

> **Очередность:** калибровка пульта (A5-15) → BF-style экран Rates (A5-18) → persistence и тесты (A5-19, A6-17). Parity рейтов (A2-13) и API применения (A2-14) идут параллельно и от UI не зависят. A6-16 занят проверкой рантайм-пути ввода (A4-12), поэтому тесты рейтов = A6-17 (правило A7-124: ID не переиспользуется).

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A2-13 | A9-04 | TEST | P9-postMVP | NEXT | P1 | A2 | parity `fc_actual_rate_dps()` с BF 4.5 `applyActualRates()` (Actual: center 70°/с, max 670°/с при rcRate=7/rate=67/expo=0) и дефолтами типов Betaflight/Quick, если реализованы; сетка −1…+1 (21 точка × 3 оси), допуск < 1% (< 0.5°/с в центре); golden-значения в `test_fc`/`test_rates`; расхождение > допуска → фикс `src/fc/rc_curves.cpp` + README/HANDOFF, совпадение → цифры в IMPLEMENTATION_LOG | — (`tests/test_fc.cpp::test_rc_curves`) | — (очередь A2: после A2-09) |
| A2-14 | A9-04 | FEAT | P9-postMVP | NEXT | P2 | A2 | безопасное применение рейтов на лету (`fc_set_rates()` или расширение `fc_set_pid`): фильтры/I-term не реинициализируются, скачок угловой скорости ≤ 5%, тест | `test_rates` | — (по аналогии с A2-10) |
| A5-12 | A9-04 | FEAT | P9-postMVP | NEXT | P3 | A5 | UI «PID Tuning» P/I/D/FF R/P/Y, Apply/Reset/Autotune; применяется на лету | — | A5-14 |
| A5-13 | A9-04 | FEAT | P9-postMVP | NEXT | P3 | A5 | UI «Rates»: type, center/max °/с, expo, transition; кривая перестраивается. Базовая версия; BF-style экран → A5-18, persistence/сброс → A5-19 | — | A5-14 |
| A5-18 | A9-04 | FEAT | P9-postMVP | NEXT | P2 | A5 | экран «Rates» как в BF Configurator: Rates type (Actual/Betaflight/Quick), RC Rate, Super Rate, Expo R/P/Y, Throttle MID/EXPO, live °/с и график кривой (draw list), Apply/Reset; курсор/фокус/clamp; значения меняют поведение дрона сразу | скриншот native+WASM | A5-14, A5-15 |
| A5-19 | A9-04 | FEAT | P9-postMVP | NEXT | P2 | A5 | persistence рейтов (вместе с A5-11) + «сброс к BF-дефолтам»; применение через `fc_set_pid`/`fc_set_rates` | скриншот native+WASM | A5-18, A5-11, A2-14 |
| A2-10 | A9-04 | FEAT | P9-postMVP | NEXT | P3 | A2 | плавное применение конфига без разрыва continuous state | — | A5-12 |
| A6-12 | A9-04 | TEST | P9-postMVP | NEXT | P3 | A6 | регрессия `test_bounce`/`test_dynamic`/`test_yaw_inertia` после Apply | — | A2-10 |
| A6-17 | A9-04 | TEST | P9-postMVP | NEXT | P2 | A6 | тесты UI-логики рейтов: редактирование, clamp, round-trip после сохранения, регрессия `test_bounce`/`test_dynamic`/`test_yaw_inertia` после Apply | зелёные ctest | A5-18, A5-19 |
| A8-10 | A9-04 | DOC | P9-postMVP | NEXT | P3 | A8 | default values и acceptable ranges в бэклоге | — | A5-12 |

#### A9-05 (P1/P2) — полноценный UI и калибровка пульта

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A5-14 | A9-05 | FEAT | P9-postMVP | NEXT | P1 | A5 | оболочка UI: стек экранов, фокус, мышь+клавиатура, масштабирование | — | A5-08 |
| A5-15 | A9-05 | FEAT | P9-postMVP | NEXT | P2 | A5 | экран «Radio Calibration»: min/max/center, deadband, trim, endpoints, reverse, Reset | — | A5-14, A4-09 |
| A5-16 | A9-05 | FEAT | P9-postMVP | NEXT | P2 | A5 | полировка UI: единицы, tooltips, disabled, Apply, горячие клавиши | — | A5-14 |
| A3-12 | A9-05 | FEAT | P9-postMVP | NEXT | P1 | A3 | отрисовка UI draw list в HUD-текстуре, FPS не падает | — | A3-08 |
| A6-13 | A9-05 | TEST | P9-postMVP | NEXT | P2 | A6 | тесты навигации и калибровки без рендера | — | A5-15 |

#### A9-06 (P2; aspect-часть P1) — камера: FOV и tilt

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A3-14 | A9-06 | FEAT | P9-postMVP | NEXT | P1 | A3 | FOV 60…120° (95°), aspect = окно, tilt 0…45°, near/far; закрывает BUG-11 | — | — |
| A5-17 | A9-06 | FEAT | P9-postMVP | NEXT | P2 | A5 | экран «Camera»: слайдеры, пресеты, Reset, live-предпросмотр | — | A5-14, A3-14 |
| A2-12 | A9-06 | FEAT | P9-postMVP | NEXT | P2 | A2 | хранение/валидация FOV/tilt/offset, переживает перезапуск | — | A5-11 |
| A4-11 | A9-06 | FEAT | P9-postMVP | NEXT | P3 | A4 | горячие клавиши FOV/tilt + колесо в экране «Camera» | — | A5-17 |
| A6-14 | A9-06 | TEST | P9-postMVP | NEXT | P2 | A6 | проекция, clamp, round-trip, нет регрессии `test_track`/`test_integration` | — | A3-14, A2-12 |
| A9-06a | A9-06 | TEST | P9-postMVP | NEXT | P2 | A9 | ручная приёмка скриншотами native+WASM (FOV/tilt/resize) | — | A3-14, A5-17, A2-12 |

#### A9-07 (P2) — процедурная генерация мира `.kkrieger`-style

> **Спека эпика:** `docs/features/world-generation.md`. **Требования:** ТЗ §6.7. Все ID свободны (проверено grep 2026-12-13).
> Владелец: A3 (world/render). Со-владельцы: A1 (упаковка/бюджеты), A6 (тесты), A9 (приёмка), A8 (DoD).

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A9-07 | A9 | EPIC | P9-postMVP | NEXT | P2 | A3 | мир целиком из кода+seed; пайплайн §6.7; бюджеты и приёмка A9-07a | `docs/features/world-generation.md` | A8-13 (спека) |
| A3-16 | A9-07 | FEAT | P9-postMVP | NEXT | P2 | A3a | [1]+[2]: макро-грамматика трассы (сплайн, 4 сектора) и heightfield (fbm + domain warp + сглаживание); `world_height_at`; детерминизм по seed | `test_track` (хэш двух вызовов), лог времени | A9-07 |
| A3-17 | A9-07 | FEAT | P9-postMVP | NEXT | P2 | A3b | [3]+[4]: архетипы ворот (4) и препятствий (8) по правилам, Poisson 2.5 м, посадка на террейн, декорации по палитре сектора | `test_track` (gate_count/obs_count), скриншоты | A3-16 |
| A3-18 | A9-07 | FEAT | P9-postMVP | NEXT | P2 | A3b | [5]: atlas 1024², 16 тайлов-материалов, палитра секторов, мипмапы, < 100 мс, без bleeding | лог времени, визуальная приёмка | A3-16 |
| A3-19 | A9-07 | FEAT | P9-postMVP | NEXT | P2 | A3c/A1 | [6]: merged static VBO ≤ 40 draw calls; collision bake террейна и структур; профилирование | `test_track` (коллизии), профайлер | A3-16, A3-17 |
| A6-15 | A9-07 | TEST | P9-postMVP | NEXT | P2 | A6 | обновить `test_track`: детерминизм, число ворот, коллизии, нет NaN/Inf; тест `world_height_at` | зелёные ctest | A3-16…A3-19 |
| A9-07a | A9-07 | TEST | P9-postMVP | NEXT | P2 | A9 | приёмка: скриншоты native+WASM, FPS ≥ 60 (scale 0.75), отчёт в IMPLEMENTATION_LOG | приложено к PR | A3-16…A3-19, A6-15 |

#### Остатки TASK-12/15/16, BUG-11 и звука

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A3-01 | TASK-12 | FEAT | P0-MVP | NEXT | P2 | A3 | projected decals + baked AO; ≤ 3 draw call'а, FPS не падает | — | TASK-12 |
| A3-02 | TASK-12 | FEAT | P0-MVP | NEXT | P2 | A3 | 8 radial taps + vignette/CA в одном pass; скриншот WASM, 60 FPS | — | TASK-12 |
| A3-03 | TASK-12 | FEAT | P0-MVP | NEXT | P2 | A3 | dynamic resolution 0.7…1.0 по frame time, floor 0.70 | — | TASK-12 |
| A3-04 | BUG-11 | FEAT | P0-MVP | NEXT | P1 | A3 | resize-aware projection aspect (войдёт в A3-14) | — | TASK-11 |
| A5-05 | TASK-13 | FEAT | P9-postMVP | NEXT | P2 | A5 | WebAudio fallback в WASM по user gesture; Chrome без ошибок | — | TASK-13 |
| A5-04 | TASK-13 | FEAT | P9-postMVP | NEXT | P2 | A5 | CPU аудио < 2%, `audio_underruns()==0`; цифры в IMPLEMENTATION_LOG | — | TASK-13 |
| TASK-15r | TASK-15 | FEAT | P0-MVP | NEXT | P2 | A1/A6 | replay: `seed + timeline` → детерминированный прогон, хэш = оригинал | — | TASK-15 |
| TASK-16a | TASK-16 | TEST | P0-MVP | NEXT | P1 | A6/A8 | приёмка §8.3: FPS 60, RAM < 80 МБ, WASM gzip < 3 МБ, p99 ≤ 3 мс, ctest 100% | — | TASK-12/14/15 |

#### Физика и FC

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A2-09 | A9-01 | FEAT | P9-postMVP | NEXT | P0 | A2 | повторить `test_yaw_inertia` для roll/pitch; все три оси зелёные | — | A2-08 |
| A2-02 | A9-01 | FEAT | P9-postMVP | NEXT | P2 | A2 | TPA + anti-gravity как в BF 4.5; `test_dynamic` gas 0.9, overshoot ≤ 15% | — | A2-08 |
| A2-03 | A9-01 | FEAT | P9-postMVP | NEXT | P2 | A2 | I-term rotation; тест FUNNEL-маневра | — | A2-08 |
| A2-04 | A9-01 | FEAT | P9-postMVP | NEXT | P2 | A2 | RPM-телеметрия: фильтр/валидация + fallback; контур по RPM | — | A2-08 |

#### Core / инфраструктура

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A1-01 | A1 | FEAT | P0-MVP | NEXT | P2 | A1 | SIMD-математика (SSE2/WASM SIMD) с fallback; результаты = scalar | — | — |
| A1-02 | A1 | FEAT | P0-MVP | NEXT | P2 | A1 | вершины 16 байт; RAM < 200 МБ, картинка та же | — | TASK-11 |
| A1-03 | A1 | FEAT | P0-MVP | NEXT | P2 | A1 | `constants.h` single source; grep дублей = 0 | — | — |
| A1-04 | A1 | FEAT | P0-MVP | NEXT | P3 | A1 | `FS_LOG` level filtering + `--log=debug\|info\|warn` | — | — |
| A1-05 | A1 | FEAT | P0-MVP | NEXT | P3 | A1 | FixedStepper: журнал дропов + `dropped_steps`; тест с лагом 200 мс | BUG-12 (DONE) | — |
| A1-06 | A1 | FEAT | P0-MVP | NEXT | P2 | A1 | `FS_ASSERT` policy + NaN quarantine; тест | BUG-03 (DONE) | — |
| A1-07 | A1 | FEAT | P0-MVP | NEXT | P3 | A1 | CMake target `check` (build + ctest + WASM smoke) | — | — |
| A1-08 | A7 | FEAT | P0-MVP | NEXT | P2 | A1 | CMake: fallback поиска системного SDL2 (`find_package(Q)`) для Linux; README без ограничения | A7-122 | — |

#### Рендер / мир (остальное)

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A3-05 | A3 | FEAT | P0-MVP | NEXT | P2 | A3 | упаковка вершин (с A1-02); картинка бит-в-бит | — | TASK-11 |
| A3-06 | A3 | FEAT | P0-MVP | NEXT | P3 | A3 | ворота-триггеры lap timer (ground effect визуально уже A2-01); `test_track` | — | TASK-09 |
| A3-07 | A3 | FEAT | P0-MVP | NEXT | P3 | A3 | atlas 1024² + ручные мипмапы; < 100 мс старт (поглощается A3-18) | — | TASK-10 |
| A3-15 | A3 | FEAT | P0-MVP | NEXT | P2 | A3 | FPV-камера у земли: near 0.04 срезает землю при тангаже ~10°; clamp eye z / near | — | A3-10 |

#### Аудио / UI (остальное)

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A5-06 | A5 | FEAT | P0-MVP | NEXT | P2 | A5 | OSD-меню: PID, профиль, калибровка (пересекается с A5-10/12) | — | A5-14 |
| A5-07 | A5 | FEAT | P0-MVP | NEXT | P3 | A5 | autotune-статус в HUD; скриншот | — | TASK-11a |

#### QA / регрессия

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A6-01 | A6 | TEST | P0-MVP | IN PROGRESS | P1 | A6 | все зарегистрированные тесты зелёные (21 на 2026-12-13) + обязательные регрессии `test_bounce`/`test_dynamic`/`test_integration`/`test_physics`/`test_yaw_inertia` | ctest 21/21 | — |
| A6-02 | A6 | TEST | P0-MVP | NEXT | P1 | A6 | 20 аудит-тестов в регулярный ctest | `audit/2026-12-13_01-18-10/` | A6-01 |
| A6-03 | A6 | TEST | P0-MVP | NEXT | P2 | A6 | тест NaN/Inf quarantine | — | A1-06 |
| A6-04 | A6 | TEST | P0-MVP | NEXT | P2 | A6 | тест profile-switch (BUG-01) | — | TASK-14a |
| A6-05 | A6 | TEST | P0-MVP | NEXT | P2 | A6 | тест displaced impulse (BUG-02) | — | TASK-06 |
| A6-06 | A6 | TEST | P0-MVP | NEXT | P1 | A6 | FPS и input lag native+WASM; цифры в IMPLEMENTATION_LOG | — | TASK-16 |
| A6-07 | A6 | TEST | P0-MVP | NEXT | P1 | A6 | `-Werror` + чек-лист exit code в HANDOFF | — | — |
| A6-08 | A6 | DOC | P0-MVP | IN PROGRESS | P1 | A6 | HANDOFF актуален после крупных задач | этот overhaul | A8-13 |

#### Аудитор

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A7-01 | A7 | FEAT | P9-postMVP | NEXT | P1 | A7 | STATIC SWEEP `-Wall -Wextra -Werror` native+WASM | — | — |
| A7-02 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | DYNAMIC AUDIT: повторить 20 тестов на текущем коде | — | — |
| A7-03 | A7 | FEAT | P9-postMVP | NEXT | P1 | A7 | SPEC COMPLIANCE: «требование / факт / статус» (1 кГц, rates, draw calls, HID) | — | A9-03 |
| A7-04 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | RESOURCE AUDIT: VBO/текстуры, аллокации | BUG-04 (DONE) | — |
| A7-05 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | PHYSICS SANITY: ховер, τ, OCV, yaw-момент; > 10% = finding | — | A2-09 |
| A7-06 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | LOW-HARDWARE RISK: 8600 GT fill rate, WebGL1 | — | — |
| A7-07 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | POST-MORTEM BUG-01..06 и FF-отскока | BUG-01..06 (DONE) | — |
| A7-08 | A7 | FEAT | P9-postMVP | NEXT | P2 | A7 | PUBLIC REPORT `audit/<ts>/report.md` P0–P3 | — | A7-01..07 |
| A7-09 | A9-01 | FEAT | P9-postMVP | NEXT | P0 | A7 | независимый прогон yaw + почему `test_dynamic` не ловил (мерил motor delta) | — | A2-08 |

#### Features

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| A8-06 | A8 | DOC | P9-postMVP | NEXT | P2 | A8 | acceptance-test каждой фичи передан A6 (метрики из `docs/features/*`) | — | A8-13 |
| A8-07 | A8 | DOC | P9-postMVP | LATER | P3 | A8 | feature freeze: версия, known issues, HANDOFF/ТЗ обновлены | — | G-MVP |

### 2.5. LATER / BLOCKED

| ID | Parent | Type | Phase | Status | Prio | Owner | DoD | Evidence | Blocked by |
|---|---|---|---|---|---|---|---|---|---|
| TASK-17 | G-L17 | TASK | P2-config | BLOCKED | P3 | A2 | 8 классов, `validate/derive/hash`; 75-мм вуп и 15" летают; KT ∝ R⁴ | `DroneProfile` база: TASK-14a | G-L17 |
| TASK-18 | G-L17 | TASK | P2-config | BLOCKED | P3 | A2 | payload/CG; +0.5 кг → ховер-газ +20–35%; нет NaN | — | TASK-17 |
| TASK-19 | G-L17 | TASK | P2-config | BLOCKED | P3 | A5 | UI-редактор профиля; предупреждения T/W и hover-gas | — | TASK-18 |
| TASK-20 | G-L17 | TASK | P2-config | BLOCKED | P3 | A2 | blackbox-валидация; расхождение < 10% на класс | — | TASK-19 |
| A2-05 | TASK-17 | FEAT | P2-config | LATER | P3 | A2 | профили whoop/7"/10" | — | G-L17 |
| A2-06 | TASK-18 | FEAT | P2-config | LATER | P3 | A2 | payload/CG | — | G-L17 |
| A2-07 | TASK-20 | FEAT | P2-config | LATER | P3 | A2 | blackbox-валидация | — | G-L17 |

### 2.6. DROPPED

| ID | Alias | Причина |
|---|---|---|
| `test_profile::phase0` | → `test_profile::single_profile` | OBSOLETE с TASK-14a: `DroneProfile` существует по одобренному отклонению (ТЗ §5.13) |

---

## 3. Триаж аудита (A8-08 + A7-10)

| Finding | Приоритет аудита | Статус | Задача бэклога |
|---|---|---|---|
| BUG-01 collision runtime params | P0 | DONE (`6b1ffc7`) | A6-04 |
| BUG-02 angular impulse | P0 | DONE (`6b1ffc7`) | A6-05 |
| BUG-03 NaN quarantine | P0 | DONE (`6b1ffc7`) | A6-03 |
| BUG-04 GL leaks | P0 | DONE (`6b1ffc7`) | A7-04 |
| BUG-05 input per physics step | P0 | DONE (`6b1ffc7`) | A4-05 |
| BUG-06 parallel notches | P0 (переклассифицирован) | DONE (`6b1ffc7`) | A7-02 |
| BUG-07 `aero_wash_at` skip | P2 | DONE | A7-02 |
| BUG-08 dt guard | P2 | DONE | A6-03 |
| BUG-09 exact float в тесте | P2 | DONE | A6-01 |
| BUG-10 null в `fc_step` | P2 | DONE | A7-01 |
| BUG-11 resize aspect | P1 | PARTIAL | A3-04 → A3-14 |
| BUG-12 stepper drop log | P2 | DONE | A1-05 |
| BUG-13 sentinel | P3 | DONE | A7-01 |
| BUG-14 penetration depth | P3 | DONE | A7-02 |
| BUG-15 battery reset pattern | P3 | N/A (не баг) | — |
| BUG-16 audio отсутствует | P3 | DONE (TASK-13) | A5-05 |
| BUG-17 duplicate include | P3 | DONE | A7-01 |
| BUG-18 HUD buffer | P3 | DONE | A7-01 |
| P1 #6 input lag | P1 | DONE (BUG-05) | A4-05 |
| P1 #7 ground effect | P1 | DONE (A2-01, PR #11) | A2-01 |
| P1 #9 glViewport | P1 | PARTIAL | A3-04 → A3-14 |
| A7-100…A7-139 (docs audit) | P0…P3 | ЗАКРЫВАЮТСЯ в A8-13 | этот overhaul; см. отчёт |

---

## 4. История изменений реестра

| Дата | Событие |
|---|---|
| 2026-12-13 | Создан реестр (A8-01, PR #1); занесены A9-01, P0/P1 аудита. |
| 2026-12-13 | A8-11 (PR #7): добавлен эпик A9-05 (полный UI + калибровка). |
| 2026-12-13 | A8-12 (PR #8): добавлен эпик A9-06 (камера FOV/tilt). |
| 2026-12-13 | A8-13: реструктуризация по A7-100…A7-135; A2-01/A2-08/A2-11/A3-09…A3-13/A4-08/A5-08/A6-09 → DONE; A9-01 → PARTIAL; добавлен эпик A9-07 (генерация мира). |
| 2026-12-13 | A8-14: A9-04 расширен и поднят до P1/P2 — parity рейтов (A2-13), безопасное применение (A2-14), BF-style экран Rates (A5-18), persistence/сброс (A5-19), тесты UI-логики (A6-17); A5-13 дополнен ссылками на A5-18/A5-19; A6-16 занят (A4-12) → A6-17. |

---

## 5. Правила ведения реестра

1. Любая новая строка: `ID`, `DoD` (проверяемый), `Owner`, `Prio`. Без этого в работу не берётся.
2. `DONE` ставится только при зелёном тесте/метрике из DoD и заполненном `Evidence`; `PARTIAL` — остаток обязан быть отдельной строкой.
3. P0-гейт: см. §0 (сейчас снят по yaw; следующий — A2-09).
4. Findings аудитора получают ID `A7-NN`; P0/P1 превращаются в строки бэклога в течение одного цикла (A8-08).
5. При конфликте источников: код+тесты > этот файл > ТЗ > HANDOFF > устные заметки. Устаревшие записи HANDOFF исправляет A6 (A6-08).
6. `PHASE 2` (TASK-17+) не начинается без явного подтверждения MVP пользователя (L-17). Эпики `A9-xx` разрешены пользователем отдельно (см. стадию проекта).
7. Счётчики тестов в DoD запрещены; вместо них — имя теста или инвариант.
