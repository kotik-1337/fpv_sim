# ASSIGNMENTS — ближайшие задачи и распределение по агентам

Дата: 2026-12-13. Источник: запрос пользователя + `HANDOFF.md` + аудит.
Порядок приоритета: **P0 yaw-inertia → UI → apparatus/calibration → PID/rates tuning**.

---

## P0 — A9-01: инерция по yaw после возврата стика в центр

**Проблема:** после отпускания стика yaw дрон продолжает «доежать» по рысканью; проверить сначала yaw, затем roll/pitch.
**Владелец:** Agent 2 (Physics/FC). **Со-владелец:** Agent 6 (QA) — тест. **Консультант:** Agent 7 (Auditor).

### Шаги
1. **A6-09 (QA, first):** написать `tests/test_yaw_inertia.cpp` — газ 0.5, yaw стик 0→0.5→0 (рамп 2.5/с), замер `w.z` и `att_yaw` через 0.2/0.5/1.0/2.0 с после возврата. DoD: тест **показывает** текущий баг (красный) до исправления.
2. **A2-08 (Physics/FC):** в `fc_bridge` проверить sign инверсию yaw (target = -rc), FF-импульс при return-to-center, iterm relax и clamp. Для yaw FF должен затухать сильнее, чем для R/P (в BF есть `feedforwardYawHoldLpf`). DoD: `w.z` ≤ 0.1 рад/с через 0.3 с после центра.
3. **A2-09:** повторить тот же тест для roll и pitch; если есть «доедание» — применить то же лечение. DoD: все три оси зелёные.
4. **A7-09 (Auditor):** независимый прогон + отчёт, что найдено и почему тест `test_dynamic` не ловил (он мерил только motor delta, не yaw rate).
5. **A8-09 (Features):** занести в `FEATURE_BACKLOG.md` как P0 с DoD и владельцем.

**Файлы:** `src/fc/pid.cpp`, `src/fc/fc_bridge.cpp`, `tests/test_yaw_inertia.cpp`, `HANDOFF.md`.

---

## P1 — A9-02: UI с мышью (основа для остальных)

**Владелец:** Agent 5 (Audio/UI). **Со-владельцы:** Agent 3 (render — виджеты в HUD), Agent 4 (platform — SDL mouse events).

### Шаги
1. **A5-08:** `include/ui/ui.h`, `src/ui/ui.cpp`: immediate-mode панель (SDL_MOUSEMOTION/BUTTONDOWN), клик/ховер/слайдер. DoD: окошко рисуется в HUD, mouse работает.
2. **A5-09:** переключатели ARM/DISARM, HUD on/off, autotune кнопка — дублируют клавиши Space/F1/F4.
3. **A3-08:** виджеты рисуются в HUD-текстуре без дополнительных draw calls.
4. **A4-08:** SDL mouse event plumbing в `platform_window_poll_quit()`; координаты в экранных px.
5. **A6-10:** тест UI-логики (без рендера): hit-test слайдера, clamp значений.

---

## P2 — A9-03: подключение реальной аппаратуры и калибровка через UI

**Владелец:** Agent 4 (Platform/Input). **Со-владельцы:** Agent 5 (UI), Agent 8 (features/DoD), Agent 6 (QA latency test).

### Шаги
1. **A4-09:** `IHid` real implementation (Windows hidapi в потоке + QPC timestamp, Linux hidraw + EVIOCGRAB, WebHID через EM_JS). `1209:4F54`, 64-byte report, Mode 2 CRSF.
2. **A4-10:** SPSC queue `pushNearest`/timestamp уже в ТЗ §6.1; задержка p99 ≤ 3 мс.
3. **A5-10:** UI-экран «Radio»: кнопка Connect, список устройств, live stick bars, Endpoints/Trim, калибровка (снять min/max/center), переключатель «реверс оси».
4. **A5-11:** сохранение калибровки в профиль (`config/drone_profile.h`).
5. **A6-11:** `test_hid_latency` + smoke с реальным пультом (если появится); WebHID fallback Gamepad.

---

## P3 — A9-04: настройка рейтов и PID через UI

**Владелец:** Agent 5 (UI). **Со-владельцы:** Agent 2 (FC API `fc_get_config`/`fc_set_pid` уже есть), Agent 8 (acceptance), Agent 6 (регрессия).

### Шаги
1. **A5-12:** UI «PID Tuning»: sliders P/I/D/FF для R/P/Y (конфигураторские единицы), кнопки Apply/Reset/Autotune(F4).
2. **A5-13:** UI «Rates»: type (Actual/Betaflight), center °/с, max °/с, expo, transition.
3. **A2-10:** в `fc_bridge`安全地 применять конфиг во время полёта без разрыва continuous state (fc_set_pid пока реинициализирует фильтры — добавить плавный переход).
4. **A6-12:** регрессия `test_bounce`, `test_dynamic`, `test_yaw_inertia` после Apply — автоматический прогон в UI-тесте.
5. **A8-10:** зафиксировать в `FEATURE_BACKLOG.md`	default values и acceptable ranges.

---

## Матрица назначений

| Задача | A1 Core | A2 Phys/FC | A3 Render | A4 Input | A5 UI | A6 QA | A7 Auditor | A8 Features |
|---|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|
| A9-01 yaw inertia | | ✅ owner | | | | ✅ test | ✅ audit | ✅ backlog |
| A9-02 UI mouse | | | ✅ | ✅ | ✅ owner | ✅ test | | |
| A9-03 real HID | | | | ✅ owner | ✅ UI | ✅ latency | | ✅ DoD |
| A9-04 tuning UI | | ✅ API | | | ✅ owner | ✅ regression | | ✅ accept |

**Правило:** P0 блокирует остальные фичи, пока `test_yaw_inertia` не зелёный.
