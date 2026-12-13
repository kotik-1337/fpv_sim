# HANDOFF — состояние проекта для следующих агентов

**Дата:** 2026-12-13
**Репозиторий:** `kotik-1337/fpv_sim`, локально `C:\Users\Kot\Documents\fpv_sim`
**ТЗ:** `FPV_SIM_TECH_SPEC.md` (единственный источник истины)
**Аудит:** `audit/2026-12-13_01-18-10/report.md` (прочитать перед изменениями физики/ФК)
**Мультиагентная стратегия:** `agents/README.md` — 8 агентов; ближайшие назначения в `agents/ASSIGNMENTS.md` (P0 — инерция yaw, P1 — UI/мышь, P2 — реальный пульт/калибровка, P3 — PID/rates через UI).

---

## 1. Где находимся

**PHASE 0 prototype, готов к базовому полёту, НЕ release.** Оценка аудита: 4/10.

Работают: core (типы/математика/PRNG/SPSC/arena), физика (rigid body 1 кГц, мотор τ=12 мс,
Thevenin АКБ, BEMT-lite Ct(J), propwash, VRS, drag, swept-коллизии), FC (BF 4.5 PID с
масштабами, Actual rates 70→670°/с, RC smoothing 30 Гц, I-term relax, FF с LPF,
dynamic notch по RPM, ARM/DISARM, dynamic idle ~1500 RPM, autotune F4), рендер
(OpenGL 2.1, Gouraud, процедурная трасса 100 ворот + 400 препятствий, текстура 256²,
FPV-камера, HUD с крестиками стиков/углами/телеметрией), ввод (клавиатурный эмулятор Mode 2,
опрос на каждом physics-шаге), сборка native + WASM.

**Управление:** A/D roll, W/S pitch, ↑/↓ газ, Q/E yaw (Q влево, E вправо), Space arm/disarm,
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

Текущее состояние: **15/15 тестов**, WASM `ace.wasm` ~435 КБ.

---

## 3. Ключевые решения/отклонения от ТЗ

| Что | Почему |
|---|---|
| FC 1 кГц (`FC_RATIO=1`, `FC_DT=0.001`) вместо 4 кГц | при 4 подшагах с одним gyro D/FF давали 4× скачки |
| PID дефолт P40/I40/D30 вместо BF-стока 45/80/40 | autotune под наш плант: over≈1.00, bounce=0 |
| Dynamic notch: параллельная схема + защита от одинаковых центров | 4 последовательных notcha расходились |
| Вершина 44 байта вместо 16 | MVP, позже упаковать int16 |
| Стойки ворот не коллидируют | только земля + 400 препятствий |
| Звук | TASK-13 реализован (SDL audio, 0 файлов); WASM требует user gesture |

---

## 4. Что осталось (приоритет)

1. **TASK-12** — blob shadows + motion blur + пост + динамическое разрешение.
2. **TASK-13** — ✅ сделано: wavetable 4 mip, harmonics, turbulence/wind/impact, SDL 44.1 кГц. Осталось: WebAudio-жест в браузере, замер CPU < 2%.
3. **TASK-14** — реальный HID/WebHID (RadioMaster Pocket `1209:4F54`, Mode 2, 64-байт репорт);
   интерфейс `IHid` готов, эмулятор заменяется без изменений FC.
4. **TASK-17+** — профили дронов (whoop 75 мм → 15″), нагрузка/CG, UI-редактор.
   База уже есть: `config/drone_profile.h`, `physics/params.h`.
5. Ground effect, реальная RPM-телеметрия ESC вместо оценки, TPA/anti-gravity,
   I-term rotation, resize-aware projection aspect (BUG-11 частично: glViewport уже динамический).
6. Производительность на 8600 GT: замерить FPS с полной сценой, оптимизировать fill rate.

---

## 5. Исправленные баги аудита (2026-12-13)

BUG-01 (collision runtime params), BUG-02 (угловой импульс), BUG-03 (NaN quarantine в phys_step),
BUG-04 (GL-утечки), BUG-05 (ввод на каждом physics-шаге), BUG-06 (notch при одинаковых центрах),
BUG-07 (skip в aero_wash_at), BUG-08 (dt guard), BUG-09 (exact float), BUG-10 (null в fc_step),
BUG-12 (log дропов), BUG-13 (sentinel), BUG-14 (глубина проникновения), BUG-17/18 (мелочи).
**Не исправлено:** BUG-11 только частично (aspect в проекции всё ещё 1280/720); BUG-16 закрыт TASK-13.

---

## 6. Правила для агентов

- Не собирать без `--timeout` и не доверять старым exe.
- Любая смена `fc_api.h` / `physics.h` / `gfx.h` = major change, уведомлять всех.
- Тест-фичи перед реализацией; регрессию `test_bounce`, `test_dynamic`, `test_integration` не отключать.
- Читать `agents/README.md` перед работой — зоны ответственности без конфликтов.
