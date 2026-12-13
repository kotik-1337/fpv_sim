# HANDOFF — состояние проекта для следующих агентов

**Дата:** 2026-12-13
**Репозиторий:** `kotik-1337/fpv_sim`, локально `C:\Users\Kot\Documents\fpv_sim`
**ТЗ:** `FPV_SIM_TECH_SPEC.md` (требования)
**Живой реестр статусов:** `FEATURE_BACKLOG.md` (единственный источник текущих статусов)
**Иерархия источников:** код + тесты → `FEATURE_BACKLOG.md` → `FPV_SIM_TECH_SPEC.md` → `HANDOFF.md` → отчёты агентов
**Исторический аудит:** `audit/2026-12-13_01-18-10/report.md` — снимок на 01:18 2026-12-13; часть находок уже исправлена, актуальные статусы только в бэклоге
**Мультиагентная стратегия:** `agents/README.md` — 12 ролей/подролей (1–9 + 3a/3b/3c мира: 1–5 разработка, 6 QA, 7 аудит, 8 фичи, 9 приёмка); ближайшие назначения в `agents/ASSIGNMENTS.md`.

---

## Стадия проекта (на 2026-12-13, main `ec7b3fa`)

**Поздний PHASE 0 (MVP формально не принят) + параллельно разрешённые пользователем пост-MVP эпики A9-xx; гейт L-17 остаётся для TASK-17…20 и требует явного подтверждения пользователя.**

- Тесты: **28/28 ctest** (native, 2026-12-13; включая `test_world`, `test_spawn`,
  `test_rates`, `test_rp_inertia`, `test_qa_regressions`). WASM собирается; артефакты не в git (`ace.wasm` ≈ 574 КБ, последний замер).
- Отклонения от L-17 (одобрены): `TASK-14a` (`DroneProfile`), `A9-04`/`A9-05`/`A9-06`, `A9-07`.
- `.kkrieger`-style генерация мира вписана в ТЗ §6.7 до реализации (эпик A9-07).

---

## 1. Где находимся

Работают: core (типы/математика/PRNG/SPSC/arena), физика (rigid body 1 кГц, мотор τ=12 мс,
Thevenin АКБ, BEMT-lite Ct(J), propwash, VRS, drag, ground effect, swept-коллизии), FC (BF 4.5 PID с
масштабами, Actual rates 70→670°/с, RC smoothing 30 Гц, I-term relax, FF с LPF,
dynamic notch по RPM, ARM/DISARM, dynamic idle ~1500 RPM, autotune F4), рендер
(OpenGL 2.1, Gouraud, процедурная трасса 100 ворот + 400 препятствий, текстура 256²,
FPV-камера, HUD с крестиками стиков/углами/телеметрией, blob shadow, motion blur, post-pass),
ввод (клавиатурный эмулятор Mode 2, Windows HID + CRSF-парсер + InputQueue), UI-ядро,
звук, сборка native + WASM.

**Управление (Mode 2, A4-12):** W/S газ (CH3), A/D yaw (CH4), I/K pitch (CH2, I = нос вниз),
J/L roll (CH1), ←/→ FOV, ↑/↓ tilt камеры, Q/E свободны, Space arm/disarm,
R reset, F1 HUD, F4 autotune.

---

## 2. Как собирать и проверять (ВСЕГДА проверяйте exit code!)

```powershell
.\scripts\build_native.ps1     # configure + build + ctest (--timeout 30)
.\scripts\build_wasm.ps1       # Emscripten + копирование в web/
.\scripts\build_all.ps1        # оба таргета
python -m http.server 8765 --directory web   # WASM страница
```

**ВАЖНЫЙ УРОК:** ранее сборка падала, а я запускал старые exe и думал, что изменения работают.
Всегда смотрите вывод `cmake --build` и `ctest`, а не только «зелёный» результат из кэша.

После ремапа A4-12 старые `build/ace.exe` и `web/ace.wasm` показывают прежнюю раскладку
(стрелки = газ, WASD = pitch/roll, Q/E = yaw) — перед разбором «управление не изменилось»
пересоберите native и WASM.

---

## 3. Ключевые решения/отклонения от ТЗ

| Что | Почему |
|---|---|
| FC 1 кГц (`FC_RATIO=1`, `FC_DT=0.001`) вместо 4 кГц | при 4 подшагах с одним gyro D/FF давали 4× скачки; синхронизация с физикой устранила раскачку (L-05) |
| PID дефолт P40/I40/D30 вместо BF-стока 45/80/40 | autotune под наш плант: overshoot ≈1.00, bounce=0 |
| Dynamic notch: параллельная схема + защита от одинаковых центров | 4 последовательных notch'а расходились |
| Вершина 44 байта вместо 16 | MVP, позже упаковать int16 (A1-02/A3-05) |
| Стойки ворот не коллидируют | только земля + 400 препятствий |
| Звук | TASK-13 реализован (SDL audio, 0 файлов); WASM требует user gesture (A5-05) |
| `DroneProfile` существует в PHASE 0 | TASK-14a: основа `physics_params()`; отклонение от L-17 одобрено 2026-12-13 (ТЗ §5.13) |

---

## 4. Что осталось (полный список: `FEATURE_BACKLOG.md`)

**P0/P1:**
1. **A2-09** — повторить тест инерции для roll/pitch (yaw закрыт A2-08, PR #2).
2. **A9-03** — реальный пульт: Linux hidraw (A4-02), WebHID (A4-03), интеграция InputQueue в цикл (A4-05), калибровка (A5-10/A5-11), замер p99 (A6-11).
3. **A9-02** — UI: кнопки (A5-09), виджеты в HUD (A3-08), тест UI-логики (A6-10).
4. **TASK-15r** replay, **A3-06** lap timer, **A5-12** live PID-tune.
5. **TASK-16a** — приёмка §8.3 (FPS/RAM/WASM/p99/ctest).
6. **BUG-11 / A3-04** — projection aspect при resize (войдёт в A3-14).
7. **A5-04/A5-05** — WebAudio-жест и замер CPU аудио.
8. **A7-09** — независимый аудит yaw-инерции (почему `test_dynamic` не ловил).

**P2/P3:**
- **A9-05** полный UI + калибровка (A5-14…16, A3-12, A6-13);
- **A9-06** камера FOV/tilt (A3-14, A5-17, A2-12, A4-11, A6-14, A9-06a);
- **A9-07** генерация мира `.kkrieger`-style (A3-16…19, A6-15, A9-07a);
- остатки TASK-12 (A3-01..03), физика A2-02..04, core A1-01..07, рендер A3-05/07/15, аудио A5-06/07, QA A6-02..07, аудитор A7-01..08.

**Заблокировано гейтом L-17:** TASK-17…20 (профили, payload/CG, редактор, blackbox).

---

## 5. Исправленные баги аудита (2026-12-13)

BUG-01 (collision runtime params), BUG-02 (угловой импульс), BUG-03 (NaN quarantine в phys_step),
BUG-04 (GL-утечки), BUG-05 (ввод на каждом physics-шаге), BUG-06 (notch при одинаковых центрах),
BUG-07 (skip в aero_wash_at), BUG-08 (dt guard), BUG-09 (exact float), BUG-10 (null в fc_step),
BUG-12 (log дропов), BUG-13 (sentinel), BUG-14 (глубина проникновения), BUG-17/18 (мелочи).
Позже: BUG-16 закрыт TASK-13, ground-penetration мерцание исправлено A2-11 (PR #9).
**Не исправлено:** BUG-11 частично (aspect в проекции всё ещё 1280/720) → A3-04/A3-14.

---

## 6. Правила для агентов

- Не собирать без `--timeout` и не доверять старым exe.
- Любая смена `fc_api.h` / `physics.h` / `gfx.h` / `drone_profile.h` = major change, уведомлять всех.
- Тест-фичи перед реализацией; регрессию `test_bounce`, `test_dynamic`, `test_integration` не отключать.
- Читать `agents/README.md` перед работой — зоны ответственности без конфликтов.
- Статусы не пересказывать в прозе: ссылаться на `FEATURE_BACKLOG.md` (правило единого реестра).
