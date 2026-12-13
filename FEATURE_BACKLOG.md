# FEATURE_BACKLOG.md

**Проект:** ACE FPV Simulator · **Дата:** 2026-12-13 · **Владелец:** Agent 8 (Features)
**Источники:** `FPV_SIM_TECH_SPEC.md`, `IMPLEMENTATION_LOG.md`, `HANDOFF.md`, `audit/2026-12-13_01-18-10/report.md`, `agents/ASSIGNMENTS.md`, пулы задач `agents/agent1..8_*.md`, git-история.

## Легенда

- **Статусы:** `DONE` — DoD выполнен; `PARTIAL` — база работает, есть остаток; `IN PROGRESS` — в работе сейчас; `NEXT` — следующая очередь; `LATER` — после MVP/гейта; `BLOCKED` — внешняя блокировка.
- **Ценность:** ★★★ — критично для MVP/полёта, ★★ — важно, ★ — полировка.
- **Риск:** H/M/L — риск реализации/регрессии.
- **Приоритет:** P0 (блокирует всё), P1, P2, P3.
- Правило: в код идёт только строка с DoD, владельцем и приоритетом. P0 блокирует остальные фичи, пока `test_yaw_inertia` не зелёный.
- Правило L-17: TASK-17…20 не начинаются без явного подтверждения MVP пользователем.

## Сводка на 2026-12-13

| Категория | Состояние |
|---|---|
| Готово | TASK-00…11a, TASK-13, TASK-14a, HUD/телеметрия, autotune F4, P0/P1 аудита (кроме BUG-11) |
| Частично | TASK-12 (тени/MB/пост), TASK-15 (replay/PID-tune), TASK-16 (§8.3), BUG-11, A3-01/02, A5-04/07 |
| В работе | A9-01 yaw inertia (P0) |
| Следующее | A9-02 UI+мышь → A9-05 полноценный UI + калибровка пульта → A9-06 камера FOV/tilt → A9-03 реальный пульт → A9-04 PID/rates UI; ground effect; тесты аудита |
| Позже / гейт | TASK-17…20 (профили, payload/CG, редактор, blackbox) |
| Тесты | 16/17 `ctest` (native): `tests/test_yaw_inertia.cpp` (A6-09) КРАСНЫЙ до фикса A2-08, остальные 16 зелёные; WASM ~435 КБ |

---

# 1. DONE

| ID | Название | Ценность | Риск | Owner-агент | DoD (выполнен) | Приоритет/статус |
|---|---|---|---|---|---|---|
| TASK-00 | Каркас репозитория, CMake, лог-файлы | ★★ | L | A1 | configure+build пустого `main.cpp` | — / DONE |
| TASK-01 | Core: типы, математика, PRNG, ringbuf, arena, log | ★★★ | L | A1 | `test_core`, golden-вектора PCG32 | — / DONE |
| TASK-02 | Главный цикл, таймеры, SDL2-окно | ★★★ | L | A1/A4 | 10000 тиков ±2; 60 FPS vsync | — / DONE |
| TASK-02b | WASM-сборка и тестовая страница | ★★★ | M | A4 | браузер: 60 FPS, 0 ошибок консоли | — / DONE |
| TASK-03 | Rigid body + semi-implicit Euler | ★★★ | M | A2 | free fall ≤ 1 см за 1 с (отклонение от ±1 мм зафиксировано в логе) | — / DONE |
| TASK-04 | Мотор + батарея (Thevenin) | ★★★ | M | A2 | `motor_tau`, SOC 0.8718, hover 0.40 | — / DONE |
| TASK-05 | Аэродинамика BEMT-lite, propwash, VRS | ★★★ | M | A2 | hover, Ct(J), VRS, drag | — / DONE |
| TASK-06 | Коллизии: swept sphere + spatial hash | ★★★ | H | A2 | `no_tunnel`, 4 удара без NaN | — / DONE |
| TASK-07 | FC: PID, фильтры, миксер, RC-кривые | ★★★ | H | A2 | `test_fc` 7/7, C ABI `fc_api.h` | — / DONE |
| TASK-07a | Ресерч BF 4.5: Actual rates, stock PID, RPM notch, ARM/idle | ★★★ | H | A2 | 11/11; closed-loop roll 5.86 против 6.46 рад/с | — / DONE |
| TASK-07b | I-term relax + autotune F4 | ★★★ | M | A2 | `test_autotune` ok=1; P40/I40/D30, bounce 0 | — / DONE |
| TASK-08 | Интеграция FC + физики | ★★★ | H | A1/A2 | determinism-хэш 10000 тиков | — / DONE |
| TASK-08a | Клавиатурный эмулятор пульта (Mode 2) | ★★★ | L | A4 | `test_input`; дрон управляется | — / DONE |
| TASK-09 | Процедурная трасса | ★★★ | M | A3 | `test_track`; 100 ворот, 400 препятствий | — / DONE |
| TASK-10 | Процедурные текстуры (MVP: один тайл 256²) | ★★ | M | A3 | текстура генерируется < 100 мс; atlas — A3-07 | — / DONE (MVP) |
| TASK-11 | Рендер: GL 2.1, батчинг, FPV-камера | ★★★ | H | A3 | сцена рисуется, 2 draw call'а | — / DONE |
| TASK-11a | Отладочный HUD | ★★★ | M | A3/A5 | HUD F1, стики, телеметрия, углы | — / DONE |
| TASK-13 | Синтез звука моторов (wavetable, wind, impact) | ★★ | M | A5 | `test_audio`; 0 аудио-файлов | — / DONE (WebAudio/CPU → A5-04/05) |
| A5-01, A5-02, A5-03 | Wavetable по RPM, turbulence/wind/prop chop, impact ADSR | ★★ | M | A5 | звук зависит от RPM и скорости; `test_audio` | — / DONE (в составе TASK-13) |
| TASK-14a | Профиль дрона `5in-race-4S` + `physics_params()` | ★★★ | M | A2 | `drone_profile_apply()`; база для whoop/7"/15" | — / DONE (раньше гейта L-17, отклонение зафиксировано) |
| AUDIT-P0/P1 | BUG-01…10, 12…14, 17, 18 (commit `6b1ffc7`) | ★★★ | H | A1/A2/A3 | HANDOFF §5; сборка и тесты зелёные | — / DONE |
| BUG-16 | Нет `audio/` — закрыт TASK-13 | ★ | L | A5 | `src/audio/*` существует | — / DONE |
| A8-01 | Завести `FEATURE_BACKLOG.md` | ★★★ | L | A8 | этот документ | P1 / DONE (ветка `orchestration/docs-backlog`) |
| A8-02 | Спека TASK-12 | ★★ | L | A8 | `docs/features/render-polish.md` | P2 / DONE |
| A8-03 | Спека TASK-13 | ★★ | L | A8 | `docs/features/audio.md` | P2 / DONE |
| A8-04 | Спека TASK-14 | ★★★ | L | A8 | `docs/features/real-radio.md` | P2 / DONE |
| A8-05 | Спека TASK-17+ | ★★ | L | A8 | `docs/features/drone-profiles.md` | P3 / DONE |
| A8-08 | Триаж P0/P1 аудита | ★★★ | L | A8 | раздел 5 этого документа | P1 / DONE |
| A8-09 | Занести A9-01 в бэклог как P0 | ★★★ | L | A8 | строка A9-01 с DoD и владельцем | P0 / DONE |
| A8-11 | Занести A9-05 (полноценный UI + калибровка пульта) в бэклог | ★★★ | L | A8 | раздел 4.12 с DoD и владельцами | P1 / DONE (PR #7) |
| A8-12 | Спека камеры: эпик A9-06 (FOV/tilt) с подзадачами | ★★ | L | A8 | `docs/features/camera-fov.md` + раздел 4.13 | P2 / DONE |

---

# 2. PARTIAL (база сделана, остаток в NEXT)

| ID | Название | Ценность | Риск | Owner-агент | DoD / остаток | Приоритет/статус |
|---|---|---|---|---|---|---|
| TASK-12 | Тени, motion blur, пост, динамическое разрешение | ★★ | M | A3 | Сделано (`fad0b3d`): blob shadow, feedback motion blur, fullscreen post-pass. Осталось: projected decals + baked AO (A3-01), radial taps + vignette/CA (A3-02), динамическое разрешение (A3-03) | P2 / PARTIAL |
| TASK-15 | HUD / телеметрия / replay | ★★★ | M | A1/A5/A6 | Сделано: HUD, телеметрия Vbat/SOC/RPM/скорость/углы. Осталось: replay (`TASK-15r`), live PID-tune через UI (A5-12), lap timer (A3-06) | P2 / PARTIAL |
| TASK-16 | WASM-сборка и финальная оптимизация | ★★★ | H | A6/A8 | WASM собирается и работает. Осталось: все чекбоксы §8.3 (`TASK-16a`) → зависит от TASK-12/14/15 | P1 / PARTIAL |
| BUG-11 | Resize-aware projection aspect | ★★ | M | A3 | `glViewport` уже динамический; projection и HUD-ortho жёстко 1280×720 | P1 / PARTIAL → A3-04 (aspect-часть войдёт в A3-14) |

---

# 3. IN PROGRESS

## A9-01 (P0) — инерция по yaw после возврата стика в центр

**Проблема:** после отпускания yaw-стика дрон продолжает «доежать» по рысканью. **Владелец:** A2. **Со-владелец:** A6 (тест). **Консультант:** A7.
**Файлы:** `src/fc/pid.cpp`, `src/fc/fc_bridge.cpp`, `tests/test_yaw_inertia.cpp`, `HANDOFF.md`.

| Шаг | Задача | Owner | DoD | Статус |
|---|---|---|---|---|
| 1 | A6-09: `tests/test_yaw_inertia.cpp` — газ 0.5, yaw 0→0.5→0 (рамп 2.5/с), замер `w.z`/`att_yaw` через 0.2/0.5/1.0/2.0 с | A6 | тест красный до фикса (\|w.z\| = 0.212 на +0.3 с) | DONE (красный тест запушен) |
| 2 | A2-08: sign yaw, FF-импульс при return-to-center, iterm relax/clamp; yaw FF гасить сильнее R/P (`feedforwardYawHoldLpf`) | A2 | `w.z` ≤ 0.1 рад/с через 0.3 с после центра | IN PROGRESS (ветка `agent/agent2-physics-fc/A2-08-yaw-inertia`) |
| 3 | A2-09: повторить для roll/pitch | A2 | все три оси зелёные | NEXT |
| 4 | A7-09: независимый прогон; почему `test_dynamic` не ловил (мерил motor delta, не yaw rate) | A7 | отчёт в `audit/<ts>/report.md` | NEXT |
| 5 | A8-09: занести в бэклог как P0 | A8 | строка A9-01 | DONE |

---

# 4. NEXT

## 4.1. A9-02 (P1) — UI с мышью, основа для остальных

Владелец: A5. Со-владельцы: A3 (виджеты в HUD), A4 (SDL mouse events).

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A5-08 | Immediate-mode UI: `include/ui/ui.h`, `src/ui/ui.cpp`, клик/ховер/слайдер | ★★★ | M | A5 | ядро + draw list + `test_ui` | P1 / DONE (PR #5; интеграция в HUD → A5-14/A3-12) |
| A5-09 | Переключатели ARM/DISARM, HUD on/off, autotune — дублируют Space/F1/F4 | ★★ | L | A5 | клики меняют то же состояние, что клавиши | P1 / NEXT |
| A3-08 | Виджеты рисуются в HUD-текстуре | ★★ | M | A3 | 0 дополнительных draw call'ов | P1 / NEXT |
| A4-08 | SDL mouse events в `platform_window_poll_quit()`, экранные px | ★★ | L | A4 | `platform_mouse_poll()` + edge-флаги | P1 / DONE (PR #6) |
| A6-10 | Тест UI-логики без рендера | ★★ | L | A6 | hit-test слайдера, clamp значений | P1 / NEXT |

## 4.2. A9-03 (P2) — реальная аппаратура и калибровка

Владелец: A4. Со-владельцы: A5 (UI), A8 (DoD), A6 (latency). Заменяет эмулятор без изменений `FCInput`.

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| TASK-14 | Raw HID (Win/Linux/WebHID): реальный пульт вместо эмулятора | ★★★ | H | A4 | p99 ≤ 3 мс; fallback работает | P2 / NEXT (зонтик A4-09/A4-10) |
| A4-09 | Реальный `IHid`: Windows hidapi+QPC, Linux hidraw+EVIOCGRAB, WebHID EM_JS; `1209:4F54`, 64-byte report, Mode 2 CRSF | ★★★ | H | A4 | пульт управляет стиками без SDL Joystick | P2 / PARTIAL (Windows Win32 HID + CRSF + fallback, PR #6; Linux/WebHID → A4-02/A4-03) |
| A4-10 | SPSC queue `pushNearest`/timestamp (ТЗ §6.1) | ★★★ | M | A4 | задержка p99 ≤ 3 мс | P2 / PARTIAL (`InputQueue` + `test_hid`, PR #6; интеграция в цикл → A4-05) |
| A5-10 | UI «Radio»: Connect, список устройств, live stick bars, Endpoints/Trim, калибровка min/max/center, реверс оси | ★★ | M | A5 | калибровка мышью | P2 / NEXT (зависит от A9-02) |
| A5-11 | Сохранение калибровки в профиль (`config/drone_profile.h`) | ★★ | L | A5 | калибровка переживает перезапуск | P2 / NEXT |
| A6-11 | `test_hid_latency` + smoke с реальным пультом; WebHID fallback Gamepad | ★★★ | M | A6 | p99 ≤ 3 мс задокументирован | P2 / NEXT |
| A4-01 | TASK-14: raw HID Windows | ★★★ | H | A4 | p99 ≤ 3 мс | P2 / NEXT (входит в A4-09) |
| A4-02 | TASK-14: Linux `/dev/hidraw` + `EVIOCGRAB` | ★★ | M | A4 | udev rule в README | P3 / NEXT |
| A4-03 | TASK-14: WebHID + кнопка «Подключить пульт» + Gamepad fallback | ★★★ | H | A4 | Chrome работает, 0 ошибок консоли | P2 / NEXT |
| A4-04 | Заменить эмулятор реальным HID без изменений `FCInput` | ★★★ | M | A4 | `test_input` зелёный + реальный пульт | P2 / NEXT |
| A4-05 | SPSC input queue `popNearest` в `loop.cpp` | ★★ | M | A4 | тест на порядок/потерю пакетов | P2 / NEXT |
| A4-06 | Input lag в HUD/телеметрии (`FrameStats.input_lag_us`) | ★★ | L | A4 | цифра видна в HUD | P3 / NEXT |
| A4-07 | CI-скрипт: `build_all.ps1` + WASM smoke + артефакты | ★★ | L | A4 | одна команда, проверка exit code | P2 / NEXT |

## 4.3. A9-04 (P3) — рейты и PID через UI

Владелец: A5. Со-владельцы: A2 (`fc_get_config`/`fc_set_pid` уже есть), A8 (acceptance), A6 (регрессия).

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A5-12 | UI «PID Tuning»: P/I/D/FF для R/P/Y, Apply/Reset/Autotune(F4) | ★★ | M | A5 | значения применяются на лету | P3 / NEXT |
| A5-13 | UI «Rates»: type (Actual/BF), center/max °/с, expo, transition | ★★ | M | A5 | curve перестраивается | P3 / NEXT |
| A2-10 | Плавное применение конфига в полёте без разрыва continuous state | ★★ | H | A2 | нет скачка после Apply | P3 / NEXT |
| A6-12 | Регрессия `test_bounce`/`test_dynamic`/`test_yaw_inertia` после Apply | ★★ | M | A6 | автопрогон в UI-тесте | P3 / NEXT |
| A8-10 | Default values и acceptable ranges в бэклоге | ★★ | L | A8 | таблица ranges | P3 / NEXT |

## 4.4. Остатки TASK-12/13/15/16 и BUG-11

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A3-01 | Projected decals + baked AO (blob shadow уже готов) | ★★ | M | A3 | ≤ 3 draw call'а, FPS не падает | P2 / NEXT (PARTIAL) |
| A3-02 | Radial taps + vignette/CA (feedback MB и post-pass готовы) | ★★ | M | A3 | скриншот WASM, 60 FPS | P2 / NEXT (PARTIAL) |
| A3-03 | Динамическое разрешение: FBO scale 0.7…1.0 по frame time | ★★ | M | A3 | scale не ниже 0.70; тест на нагрузке | P2 / NEXT |
| A3-04 | Resize-aware projection aspect (BUG-11) | ★★ | M | A3 | нет растяжения при resize | P1 / NEXT (aspect войдёт в A3-14) |
| A5-05 | WASM WebAudio fallback (жест пользователя) | ★★ | M | A5 | Chrome без ошибок | P2 / NEXT |
| A5-04 | Замер CPU аудио < 2% и underruns==0 (SDL audio готов) | ★★ | L | A5 | цифра в `IMPLEMENTATION_LOG.md` | P2 / NEXT (PARTIAL) |
| TASK-15r | Replay: `seed + timeline` → детерминированный прогон | ★★ | M | A1/A6 | replay-хэш = хэш оригинала | P2 / NEXT |
| TASK-16a | Приёмка §8.3: FPS 60 на E8400+8600 GT, RAM < 80 МБ, WASM gzip < 3 МБ, p99 ≤ 3 мс, ctest 100% | ★★★ | H | A6/A8 | все чекбоксы §8.3 отмечены | P1 / NEXT (зависит от TASK-12/14/15) |

## 4.5. Физика и FC — качество полёта

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A2-01 | Ground effect (моментная теория, `h/R < 2`) | ★★★ | M | A2 | тест в `test_physics`, без раскачки | P1 / NEXT |
| A2-02 | TPA + anti-gravity как в BF 4.5 | ★★ | M | A2 | `test_dynamic` gas 0.9, overshoot ≤ 15% | P2 / NEXT |
| A2-03 | I-term rotation (поворот I при рыскании) | ★★ | M | A2 | тест FUNNEL-маневра | P2 / NEXT |
| A2-04 | RPM-телеметрия: фильтр/валидация + fallback | ★★ | M | A2 | контур замкнут по RPM | P2 / NEXT |

> A2-05..07 (профили, payload/CG, blackbox) вынесены в раздел 6 «LATER» — они за гейтом L-17.

## 4.6. Core / инфраструктура

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A1-01 | SIMD-математика (SSE2 / WASM SIMD) с fallback | ★★ | M | A1 | бенчмарк; результаты = scalar | P2 / NEXT |
| A1-02 | Упаковка вершин до 16 байт (int16/uint8) | ★★ | M | A1 | RAM < 200 МБ, картинка та же | P2 / NEXT (с A3-05) |
| A1-03 | `constants.h` как single source, без дублей чисел | ★★ | L | A1 | grep дублей = 0 | P2 / NEXT |
| A1-04 | `FS_LOG` level filtering + `--log=debug\|info\|warn` | ★ | L | A1 | release без лог-строк | P3 / NEXT |
| A1-05 | FixedStepper: журнал дропов + `dropped_steps` | ★★ | L | A1 | тест с лагом 200 мс | P3 / NEXT |
| A1-06 | `FS_ASSERT` policy + NaN quarantine | ★★ | M | A1 | debug abort / release no-op; тест | P2 / NEXT |
| A1-07 | CMake target `check` (build + ctest + WASM smoke) | ★ | L | A1 | одна команда | P3 / NEXT |

## 4.7. Рендер / мир

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A3-05 | Упаковка вершин (с A1-02) | ★★ | M | A3 | картинка бит-в-бит | P2 / NEXT |
| A3-06 | Ground effect визуально + ворота-триггеры lap timer | ★★ | M | A3 | `test_track` | P3 / NEXT |
| A3-07 | Atlas 1024² + ручные мипмапы | ★ | M | A3 | < 100 мс старт | P3 / NEXT |

## 4.8. Аудио / UI

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A5-06 | OSD-меню: PID, профиль дрона, калибровка стиков | ★★ | M | A5 | вызовы `fc_set_pid` из UI | P2 / NEXT (пересекается с A5-10/12) |
| A5-07 | Autotune-статус в HUD (сейчас в заголовке; ARM/sag уже в HUD) | ★ | L | A5 | скриншот HUD | P3 / NEXT (PARTIAL) |

## 4.9. QA / регрессия

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A6-01 | Держать `test_bounce`/`test_dynamic`/`test_integration`/`test_physics` обязательными | ★★★ | L | A6 | 15+ тестов зелёные | P1 / ONGOING |
| A6-02 | Перенести 20 аудит-тестов в регулярный ctest | ★★★ | M | A6 | `ctest` 35+ | P1 / NEXT |
| A6-03 | Тест NaN/Inf quarantine | ★★ | M | A6 | state finite после NaN | P2 / NEXT |
| A6-04 | Тест profile-switch (BUG-01) | ★★ | M | A6 | зелёный | P2 / NEXT |
| A6-05 | Тест displaced impulse (BUG-02): смещённый удар меняет `w`, центральный — нет | ★★ | M | A6 | зелёный | P2 / NEXT |
| A6-06 | Замерить FPS и input lag native+WASM | ★★★ | M | A6 | цифры в `IMPLEMENTATION_LOG.md` | P1 / NEXT |
| A6-07 | `-Werror` + проверка exit code | ★★★ | L | A6 | чек-лист в HANDOFF | P1 / NEXT |
| A6-08 | Обновлять HANDOFF после крупных задач | ★★ | L | A6 | актуальный раздел «где находимся» | P1 / ONGOING |

## 4.10. Аудитор

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A7-01 | STATIC SWEEP `-Wall -Wextra -Werror` native+WASM | ★★ | L | A7 | все warnings собраны | P1 / NEXT |
| A7-02 | DYNAMIC AUDIT: повторить 20 тестов на текущем коде | ★★ | M | A7 | регрессии зафиксированы | P2 / NEXT |
| A7-03 | SPEC COMPLIANCE: таблица «требование / факт / статус» | ★★★ | M | A7 | 1 кГц, rates, draw calls, HID ≤ 3 мс | P1 / NEXT |
| A7-04 | RESOURCE AUDIT: VBO/текстуры, аллокации, размер | ★★ | M | A7 | отчёт без утечек | P2 / NEXT |
| A7-05 | PHYSICS SANITY: ховер, τ, OCV, yaw-момент vs blackbox | ★★ | M | A7 | расхождения > 10% = finding | P2 / NEXT |
| A7-06 | LOW-HARDWARE RISK: 8600 GT fill rate, WebGL1 | ★★ | M | A7 | оценка + план | P2 / NEXT |
| A7-07 | POST-MORTEM по BUG-01..06 и FF-отскоку | ★★ | L | A7 | «корень / почему тест не поймал» | P2 / NEXT |
| A7-08 | PUBLIC REPORT: новый `audit/<ts>/report.md` P0–P3 | ★★★ | M | A7 | отчёт опубликован | P2 / NEXT |

## 4.11. Features

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A8-06 | Acceptance-test для каждой фичи передать A6 | ★★ | L | A8 | метрики из `docs/features/*` → тесты A6 | P2 / NEXT |
| A8-07 | Feature freeze перед релизом | ★★ | L | A8 | версия, known issues, HANDOFF/ТЗ обновлены | P3 / LATER |

## 4.12. A9-05 (P1/P2) — Полноценный UI и меню калибровки пульта

Эпик: довести ядро A5-08 до полноценного интерфейса симулятора и отдельного мастера калибровки пульта.
Владелец: A5. Со-владельцы: A3 (отрисовка виджетов в HUD-текстуре), A4 (мышь/HID), A6 (тесты), A9 (ручная приёмка).
A5-15 расширяет существующие A5-10/A5-11, не дублируя их: добавляет deadband, Reset, wizard-поток и приёмку.

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A5-14 | Оболочка UI: стек экранов, навигация, фокус, ввод мышь+клавиатура, масштабирование под окно | ★★★ | M | A5 | экраны открываются/закрываются, фокус и клик работают, 0 лишних draw call'ов | P1 / NEXT (после A5-08) |
| A5-15 | Экран «Radio Calibration»: Connect/список устройств, live-бары 8 каналов, capture min/max/center, deadband, trim, endpoints, reverse по оси, Reset | ★★★ | M | A5 | калибровка мышью сохраняется (A5-11) и переживает перезапуск | P2 / NEXT (A5-10/A5-11) |
| A5-16 | Полировка UI: единицы/значения, tooltips, disabled-состояния, подтверждение Apply, горячие клавиши, скриншот-приёмка | ★★ | L | A5 | Agent 9 подтверждает скриншотами native+WASM | P2 / NEXT |
| A3-12 | Отрисовка UI draw list в HUD-текстуре (текст + rect, без дополнительных draw call'ов) | ★★ | M | A3 | UI виден в HUD, FPS не падает | P1 / NEXT (A3-08) |
| A6-13 | Тесты UI-навигации и калибровки без рендера: стек экранов, фокус, min/max/center, deadband | ★★ | M | A6 | зелёные `test_ui`/`test_calibration` | P2 / NEXT |

Зависимости: A5-14 → A5-15/A5-16; A5-15 требует A4-09/A4-10 и A5-11; A3-12 параллельно A5-14; A6-13 после A5-14/A5-15.

## 4.13. A9-06 (P2; aspect-часть P1) — Камера: FOV и угол наклона

Как в Velocidrone/Liftoff/DRL: пользователь настраивает FOV и наклон камеры, значения переживают перезапуск.
Сейчас `src/render/scene.cpp` жёстко зашивает `mat4_perspective(95°, 1280/720, 0.04, 400)`.
Владелец: A3 (рендер). Со-владельцы: A5 (UI), A2 (config), A4 (input), A6 (тесты). Приёмка: A9. Спека: `docs/features/camera-fov.md`.

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| A3-14 | FOV как параметр рендера (60…120°, дефолт 95°), aspect = размер окна (объединяет A3-04/BUG-11), tilt 0…45° в view-матрице, near/far | ★★ | M | A3 | скриншоты FOV 60/95/120° и tilt 0/20/40°; нет растяжения при resize; HUD не искажается | P1 / NEXT (aspect-часть = BUG-11) |
| A5-17 | Экран «Camera» в UI: слайдеры FOV/tilt, пресеты Cinematic/Normal/Racing, Reset, live-предпросмотр значений; встраивается в A5-14 | ★★ | L | A5 | значения меняют картинку сразу; пресеты и Reset работают мышью | P2 / NEXT (после A5-14) |
| A2-12 | Хранение FOV/tilt/offset камеры в профиле дрона или sim-конфиге, валидация диапазонов, дефолты, сохранение между запусками | ★★ | L | A2 | clamp 60…120° и 0…45°; значения переживают перезапуск (совместно с A5-11) | P2 / NEXT |
| A4-11 | Горячие клавиши FOV +/- и tilt (PageUp/PageDown, Home/End) + колесо мыши в экране «Camera» | ★ | L | A4 | клавиши меняют значение на шаг 1°; колесо работает в UI | P3 / NEXT |
| A6-14 | Тесты: FOV→матрица проекции, clamp диапазонов, round-trip сохранения, отсутствие регрессии `test_track`/`test_integration` | ★★ | L | A6 | все тесты зелёные; старые не сломаны | P2 / NEXT |
| A9-06a | Ручная приёмка native+WASM скриншотами (FOV 60/95/120°, tilt 0/20/40°, resize) | ★★ | L | A9 | скриншоты приложены к PR; расхождений нет | P2 / NEXT |

Зависимости: A5-17 требует A5-14 (UI shell); A2-12 сохраняет совместно с A5-11; A3-14 закрывает aspect-часть BUG-11/A3-04; A6-14 после A3-14/A2-12; A9-06a после A3-14/A5-17/A2-12.

---

# 5. Триаж аудита (A8-08)

| Finding | Приоритет аудита | Статус | Задача бэклога |
|---|---|---|---|
| BUG-01 collision runtime params | P0 | DONE (`6b1ffc7`) | тест A6-04 |
| BUG-02 angular impulse | P0 | DONE (`6b1ffc7`) | тест A6-05 |
| BUG-03 NaN quarantine | P0 | DONE (`6b1ffc7`) | тест A6-03 |
| BUG-04 GL leaks | P0 | DONE (`6b1ffc7`) | A7-04 |
| BUG-05 input per physics step | P0 | DONE (`6b1ffc7`) | A4-05 |
| BUG-06 parallel notches | P0 (переклассифицирован) | DONE (`6b1ffc7`) | A7-02 |
| BUG-07 `aero_wash_at` skip | P2 | DONE | A7-02 |
| BUG-08 dt guard | P2 | DONE | A6-03 |
| BUG-09 exact float в тесте | P2 | DONE | A6-01 |
| BUG-10 null в `fc_step` | P2 | DONE | A7-01 |
| BUG-11 resize aspect | P1 | PARTIAL | A3-04 |
| BUG-12 stepper drop log | P2 | DONE | A1-05 |
| BUG-13 sentinel | P3 | DONE | A7-01 |
| BUG-14 penetration depth | P3 | DONE | A7-02 |
| BUG-15 battery reset pattern | P3 | N/A (не баг) | — |
| BUG-16 audio отсутствует | P3 | DONE (TASK-13) | A5-05 |
| BUG-17 duplicate include | P3 | DONE | A7-01 |
| BUG-18 HUD buffer | P3 | DONE | A7-01 |
| P1 #6 input lag | P1 | DONE (BUG-05) | A4-05 |
| P1 #7 ground effect | P1 | TODO | A2-01 |
| P1 #9 glViewport | P1 | PARTIAL | A3-04 |

---

# 6. LATER / BLOCKED (PHASE 2, гейт L-17)

| ID | Название | Ценность | Риск | Owner | DoD | Приоритет/статус |
|---|---|---|---|---|---|---|
| TASK-17 | DroneProfile: 8 классов, `validate/derive/hash` | ★★★ | H | A2 | 75-мм вуп и 15" heavylift летают; KT ∝ R⁴ | P3 / BLOCKED (MVP gate) |
| TASK-18 | Payload и CG | ★★★ | H | A2 | +0.5 кг → ховер-газ +20–35%; нет NaN | P3 / BLOCKED (TASK-17) |
| TASK-19 | UI-редактор профиля и тюнинг | ★★★ | H | A5 | сборка своего дрона; предупреждения T/W и hover-gas | P3 / BLOCKED (TASK-18) |
| TASK-20 | Валидация классов по blackbox | ★★ | H | A2 | расхождение < 10% на класс | P3 / BLOCKED (TASK-19) |
| A2-05 | Профили whoop/7"/10" | ★★★ | H | A2 | часть TASK-17 | P3 / LATER |
| A2-06 | Payload/CG | ★★★ | H | A2 | часть TASK-18 | P3 / LATER |
| A2-07 | Blackbox-валидация | ★★ | H | A2 | часть TASK-20 | P3 / LATER |

---

# 7. Правила ведения бэклога

1. Любая новая строка: ID, DoD (проверяемый), Owner-агент, приоритет. Без этого в работу не берётся.
2. DONE ставится только при зелёном тесте/метрике из DoD; PARTIAL — если DoD выполнен частично, остаток обязан быть отдельной строкой.
3. P0 блокирует остальные фичи, пока `test_yaw_inertia` не зелёный (ASSIGNMENTS).
4. Findings аудитора получают ID `A7-NN`; P0/P1 превращаются в строки бэклога в течение одного цикла (A8-08).
5. При конфликте источников: код+тесты > `IMPLEMENTATION_LOG.md` > `HANDOFF.md` > устные заметки. Устаревшие записи HANDOFF исправляет A6 (A6-08).
6. PHASE 2 (TASK-17+) не начинается без явного подтверждения MVP пользователем (L-17).
