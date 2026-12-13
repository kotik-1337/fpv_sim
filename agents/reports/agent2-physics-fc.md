# Agent 2 (Physics/FC) — отчёт

## A2-15: хранение калибровки пульта в профиле (A9-03 / A5-11)

Ветка: `agent/agent2-physics-fc/A2-15-calibration-persist` (от `origin/main` `77ffda9`).

### [PLAN]
1. `include/config/radio_calibration.h` + `src/config/radio_calibration.cpp` (новые):
   - `radio_cal_save/load/reset`, путь профиля и его override для тестов;
   - файл `ace_radio.cal` (по умолчанию в рабочем каталоге): magic `FSRC`, версия файла u16,
     размер payload u16, payload `cal_save()` (59 B), FNV-1a32;
   - загрузка: строгая проверка размера/версии/CRC, затем `cal_load()` (версия + `cal_validate`);
     при любой ошибке `cal` не меняется, false = «не откалиброван»;
   - запись атомарная: `.tmp` + rename; `reset` удаляет файл.
2. `include/config/drone_profile.h` аддитивно (major change, запрошен оркестратором):
   `StickCalibration radio_cal; bool radio_cal_valid;`. Дефолт профиля — не откалиброван;
   `drone_profile_apply()` не принимает невалидную калибровку.
3. `src/sim/loop.cpp` (интеграция, явно запрошена в задаче, вне обычной зоны):
   при старте `sim_run` грузим калибровку в профиль; реальный пульт без калибровки не
   управляет (нейтраль, гейт; UI-часть — A5-25); `make_fc_input` применяет `cal_apply`.
4. `tests/test_radio_calibration.cpp`: нет файла, round-trip, битый файл (magic/версия/размер/CRC/
   усечение/мусорный payload), reset, совместимость с `cal_default`, дефолты и санитайз профиля.
5. `.\scripts\build_native.ps1` → exit 0, весь ctest зелёный; отчёт, коммит, push, PR.

### [PROGRESS]

- `radio_calibration.h/.cpp`: формат файла `FSRC` + версия u16 + размер payload u16 +
  payload `cal_save()` + FNV-1a32; строгая проверка размера (файл длиннее формата тоже
  отвергается), затем `cal_load()` (версия раскладки + `cal_validate`). `cal` при
  ошибке не меняется; запись через `.tmp` + rename.
- `DroneProfile`: аддитивные `radio_cal`/`radio_cal_valid` в конце структуры; дефолт
  профиля — `cal_default()` + не откалиброван; `drone_profile_apply()` санитайзит
  невалидную калибровку (major change `drone_profile.h`, запрошен оркестратором).
- `src/sim/loop.cpp` (вне обычной зоны, интеграция явно запрошена в задаче):
  загрузка при старте `sim_run`, гейт реального пульта до калибровки (нейтраль),
  применение `cal_apply` в `make_fc_input`; replay и клавиатурный эмулятор не задеты.
- `tests/test_radio_calibration.cpp`: 55 проверок, все группы зелёные.

### [DONE]

**Формат файла** (`ace_radio.cal`, версия файла `RADIO_CAL_FILE_VERSION = 1`,
71 байт): `magic "FSRC"` (4) | версия файла u16 | размер payload u16 (= `CAL_BLOB_SIZE`
59) | payload `cal_save()` (версия раскладки u16 + 7×4 i16 + reverse_mask) | FNV-1a32.
Путь по умолчанию — рабочий каталог процесса (`ace_radio.cal` рядом с exe при запуске
из `build/`), переопределяется `radio_cal_set_path()` (тесты/CLI).

**Семантика:** `radio_cal_load` false = файла нет/битый/чужая версия/невалидная
калибровка → пульт считается неоткалиброванным; `radio_cal_reset` удаляет файл
(идемпотентно).

**Изменённые файлы:**
- `include/config/radio_calibration.h`, `src/config/radio_calibration.cpp` (новые);
- `include/config/drone_profile.h`, `src/config/drone_profile.cpp` (аддитивно);
- `src/sim/loop.cpp` (интеграция; зона Agent 4 — согласовано задачей);
- `tests/test_radio_calibration.cpp` (новый);
- `.gitignore` (runtime-файлы `ace_radio.cal`/`.tmp`).

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 35/35 passed**
(включая новый `test_radio_calibration`, регрессии `test_bounce`, `test_dynamic`,
`test_integration`, `test_calibration`). WASM: `.\scripts\build_wasm.ps1` → exit 0
(`ace.wasm` ≈ 672 КБ; новый `src/config/radio_calibration.cpp` компилируется и в web-таргете).

**PR:** [#52](https://github.com/kotik-1337/fpv_sim/pull/52) — `A2-15: config: persist radio calibration in profile`.
Ветка: `agent/agent2-physics-fc/A2-15-calibration-persist`. Мерж в `main` — решение оркестратора.

## A2-13: parity рейтов с Betaflight 4.5 (Actual)

Ветка: `agent/agent2-physics-fc/A2-13-rates-parity` (от `origin/main` `a236b4c`).

### [PLAN]
1. Эталон — реальные исходники BF 4.5.1: `src/main/fc/rc.c` (`applyActualRates`) и
   `src/main/fc/controlrate_profile.c` (дефолты ACTUAL: rcRates=7, rates=67, expo=0).
   ```
   expof = |x| * (x^5 * expo + x * (1 - expo));
   center = rcRates * 10;                  // 70 °/с
   movement = max(0, rates * 10 - center); // 600 °/с
   rate = x * center + movement * expof;   // при expo=0: 70x + 600x|x|
   ```
   Примечание: у BF при expo=0 кривая Actual **квадратичная** (`x|x|`), а не линейная.
2. Тест-first `tests/test_rates.cpp`: golden-таблица 21 точка × 3 оси (хардкод чисел,
   посчитанных по формуле BF, а не снятых с нашей реализации), допуск 1% (в центре 0.5 °/с),
   плюс expo-точки. Ожидаю красный на текущей `fc_actual_rate_dps()`.
3. Если красный — переписать `fc_actual_rate_dps()` строго по BF-формуле, обновить
   устаревшие ожидания в `tests/test_fc.cpp`, комментарии и строку README (70→670 °/с).
4. `.\scripts\build_native.ps1` → exit 0, весь ctest зелёный (включая `test_rates`).
5. HANDOFF/IMPLEMENTATION_LOG не правлю (зона A6) — только предложение в отчёте.

### [PROGRESS]
- Прочитаны BF 4.5.1 `rc.c`/`controlrate_profile.c` (реальные исходники), `rc_curves.*`,
  `fc_config.cpp`, `fc_bridge.cpp`, `test_fc.cpp`.
- Наш код поддерживает только тип Actual (`fc_actual_rate_dps`); `fc_rc_command()` —
  общая expo-кривая, не один из типов BF (BETAFLIGHT/QUICK в проекте не реализованы),
  её не меняю.
- **Тест красный (до фикса):** `tests/test_rates.cpp` → `test_rates: FAILED (58)`,
  `actual grid 21x3: max|delta|=150.0000 dps, max=415.385%`.

### [DONE]

**Причина расхождения:** наша `fc_actual_rate_dps()` при expo=0 давала линейную кривую
`max*|x|`, а BF Actual — квадратичную `x*center + (max-center)*x|x|`. Плюс expo применялся
к `(max-center)` кубической смесью, а в BF expo входит как
`expof = |x| * (x^5 * expo + x * (1 - expo))` и масштабирует только `(max-center)`.

**Фикс строго по BF 4.5.1 `rc.c applyActualRates()`** (без подгонки под тест):
```c
const f32 ax = fabsf(x), e = clampf(expo, 0, 1);
const f32 center = max(0, center_dps);
const f32 movement = max(0, max_dps - center);
const f32 x5 = x*x*x*x*x;                       // power5
const f32 expof = ax * (x5*e + x*(1 - e));
return x*center + movement*expof;
```

**Отклонения от BF (golden по формуле BF, сетка 0.1):**

| x | BF, °/с | до, °/с | до, Δ | до, % | после, Δ |
|---|---|---|---|---|---|
| 0.0 | 0 | 0 | 0 | — | 0 |
| 0.1 | 13 | 67 | 54 | 415.4% | 0 |
| 0.2 | 38 | 134 | 96 | 252.6% | 0 |
| 0.3 | 75 | 201 | 126 | 168.0% | 0 |
| 0.4 | 124 | 268 | 144 | 116.1% | 0 |
| 0.5 | 185 | 335 | 150 | 81.1% | 0 |
| 0.6 | 258 | 402 | 144 | 55.8% | 0 |
| 0.7 | 343 | 469 | 126 | 36.7% | 0 |
| 0.8 | 440 | 536 | 96 | 21.8% | 0 |
| 0.9 | 549 | 603 | 54 | 9.8% | 0 |
| 1.0 | 670 | 670 | 0 | 0% | 0 |

(для −x симметрично; центр и края совпадали всегда, поэтому DoD «в центре < 0.5°/с»
не ловил разрыв). **Макс. отклонение: 150 °/с (415.4%) до → 0.0000 °/с (0.000%) после.**
То же для expo=0.5: x=0.5 было 222.5 вместо 114.6875 (Δ=107.8), x=0.25 было 97.19 вместо 36.32.

**Изменённые файлы:**
- `src/fc/rc_curves.cpp` — `fc_actual_rate_dps()` по формуле BF;
- `include/fc/rc_curves.h` — комментарий к функции;
- `tests/test_rates.cpp` (новый) — 21×3 golden BF (хардкод чисел, не снятых с реализации),
  допуск 1% (центр 0.5 °/с) + expo-точки 0.5/1.0;
- `tests/test_fc.cpp` — устаревшее ожидание 335 °/с на полустике → 185 °/с (BF);
- `tests/test_yaw_inertia.cpp` — санити-пик меряется во время отклонения стика
  (3.238 rad/s), а не как остаток после центра: DoD-порог 0.1 rad/s не менялся,
  после фикса рейтов остаток после центра стал меньше по определению.

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 27/27 passed**
(включая новый `test_rates`, регрессии `test_bounce`, `test_dynamic`, `test_integration`,
`test_yaw_inertia`, `test_rp_inertia`). WASM не трогал (задача не касается web/wasm).

**README/HANDOFF:** строка README «70°/с в центре → 670°/с на полном стике» остаётся верной
(края не изменились) — не правил. A6: в `HANDOFF.md` §1 можно добавить уточнение, что при
expo=0 кривая Actual квадратичная (BF), а не линейная; `IMPLEMENTATION_LOG.md` предложение:
`| A2-13 (rates parity BF 4.5.1 Actual) | b3fa9d3 | 27/27 | не трогался | #32 |`.

**PR:** [#32](https://github.com/kotik-1337/fpv_sim/pull/32) — `A2-13: fc: verify rates against Betaflight`.
Ветка: `agent/agent2-physics-fc/A2-13-rates-parity`. Мерж в `main` — решение оркестратора.

## A2-09: инерция roll/pitch после возврата стика в центр (A9-01 / P0)

Ветка: `agent/agent2-physics-fc/A2-09-rp-inertia` (от `origin/main` `17ddd42`).

### [PLAN]
1. Тест-first: `tests/test_rp_inertia.cpp` — газ 0.5, стик roll/pitch 0→0.5→0 (рампа 2.5/с),
   замер `w.x`/`w.y` и углов через 0.2/0.3/0.5/1.0/2.0 с после центра. DoD: `|w| ≤ 0.1` с +0.3 с.
2. Локализовать вклад P/I/D/FF зондом (временный файл, удалён): сравнить варианты `I=0`, `D=0`,
   `FF=0`, BF-сток, разные I.
3. Сверить с BF 4.5.1 (`pid.c`, `rc.c`, `pid_init.c`, `pid.h`) и исправить причину BF-подобно.
4. Регрессии: `test_bounce`, `test_dynamic`, `test_integration`, `test_yaw_inertia`, полный ctest.

### [PROGRESS]

**Красная тест-база (до фикса), roll/pitch:**

```
[roll] peak |w| during stick hold: 6.462 rad/s
  +0.2 s after center: w=+0.297 rad/s  att=+165.7 deg
  +0.3 s after center: w=+0.115 rad/s  att=+166.8 deg     <- DoD 0.1
  +0.5 s after center: w=+0.017 rad/s  att=+167.4 deg
[pitch] peak |w| during stick hold: 6.476 rad/s
  +0.2 s after center: w=+0.299 rad/s  att=+14.2 deg
  +0.3 s after center: w=+0.114 rad/s  att=+13.1 deg     <- DoD 0.1
  +0.5 s after center: w=+0.016 rad/s  att=+12.6 deg
test_rp_inertia: FAILED (2)
```

**Локализация (зонд, удалён из репозитория):** обнуление отдельных слагаемых PID:

```
default    w(+0.3)=+0.115  I(center)=+74
I=0        w(+0.3)=-0.000                     <- весь остаток от I-term
D=0        w(+0.3)=+0.132
FF=0       w(+0.3)=-0.005  I(center)=+6      <- без FF-импульса I не раскручивается
```

То есть «доедание» R/P — это не yaw-механизм (integrated yaw не нужен) и не отсутствие
iterm relax (relax RP включён ещё в A2-08): I-term раскручивается **тормозным FF-импульсом**
на отпускании стика (дрон проскакивает ноль в обратную сторону, ошибка остаётся
положительной, I накапливается) и затем медленно разряжается.

**Причина в коде (BF-справка):** `pid_init.c` (BF 4.5.1) — `Kf = FEEDFORWARD_SCALE * (F * 0.01f)`:
F задаётся в единицах конфигуратора (0..1000). У нас в `fc_config.cpp` было
`F * BF_FF_SCALE` без `0.01` → FF в **100 раз** больше BF и постоянно упирался в кламп ±150
в `pid.cpp`, работая как bang-bang тормоз вместо пропорционального упреждения.

### [DONE]

**Фикс (BF-подобный, без изменения гейнов и без yaw-решения):**
- `src/fc/fc_config.cpp` — `Kf = F * 0.01 * BF_FF_SCALE` (как `pid_init.c`; константа
  `BF_FF_CONFIG_SCALE` с комментарием). Тюн P/I/D/F в единицах конфигуратора не менялся.
- `README.md` — пояснение, что FF задаётся в единицах BF-конфигуратора (`F/100`).
- `tests/test_rp_inertia.cpp` (новый) — roll и pitch сценарии.

**До/после** (`test_rp_inertia`, рад/с; DoD |w| ≤ 0.1 с +0.3 с):

| после центра | roll до | roll после | pitch до | pitch после |
|---|---|---|---|---|
| +0.2 с | +0.297 | **+0.023** | +0.299 | **+0.018** |
| +0.3 с | +0.115 | **+0.009** | +0.114 | **+0.007** |
| +0.5 с | +0.017 | **+0.001** | +0.016 | **+0.001** |
| +1.0 с | +0.000 | +0.000 | +0.000 | +0.000 |
| +2.0 с | +0.000 | +0.000 | +0.000 | +0.000 |

I-term в центре стика: +74 → +16 (FF больше не раскручивает интегратор).
Углы после центра: roll +168.3° стабилен, pitch +11.7° стабилен (нет «доедания» угла).

**Регрессии:** `test_yaw_inertia` PASS (+0.3 с: `w.z=-0.028`, пик 1.281 > 1),
`test_bounce` PASS (пик roll 134.1°, угол после отпускания не возвращается),
`test_dynamic`/`test_integration` PASS.

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 24/24 passed**
(включая `test_rp_inertia`). WASM не трогал (задача не касается web/wasm).

## A2-08: «доедание» и отскок по yaw после возврата стика в центр (A9-01 / P0)

Ветка: `agent/agent2-physics-fc/A2-08-yaw-inertia` (от `origin/agent/agent6-qa/A6-09-yaw-inertia-test`,
слит `origin/main` с инфраструктурными коммитами агентов).

### [PLAN]
1. Воспроизвести красный тест QA `tests/test_yaw_inertia.cpp` (не трогать сам тест).
2. Проверить yaw-путь: знак target (BF: `+Z` — влево), FF на возврате стика, I-term relax, clamp.
3. Сверить с исходниками Betaflight 4.5.1 (`pid.c`, `rc.c`) и 4.6 (yaw-hold из PR #13576).
4. Исправлять только BF-подобными механизмами, без подгонки под тест.
5. Прогнать `.\scripts\build_native.ps1` (ctest) и убедиться, что 17/17 зелёные.

### [PROGRESS]
- Базовая линия (красный тест подтверждён): `+0.2 s: -0.823; +0.3 s: -0.212; +0.5 s: +0.214; +1.0 s: -0.028`.
- Знак yaw корректен: `target = -rate(rc)` для оси yaw согласован с миксером
  `yaw={+1,-1,+1,-1}` и физикой (`+Z` = рыскание влево, `spin={+1,-1,+1,-1}`) —
  ошибки инверсии нет.
- Найдена реальная причина: при газе 0.5 yaw-ось упирается в аэродинамическое
  демпфирование (`~300 °/с`) и не достигает setpoint 335 °/с. I-term копит ошибку
  (к центру стика до -220 в pidSum), после возврата он медленно разряжается: это и
  есть «доедание», а пересечение I нуля даёт отскок в обратную сторону (+0.214).
- Сделано по BF 4.5.1 (реальные исходники):
  - `iterm_relax = RP` по умолчанию (yaw без relax; раньше relax применялся и к yaw,
    из-за чего I «замерзал» на возврате стика);
  - `dynCi` (itermWindupPointPercent=85): накопление I душится пропорционально
    дифференциалу миксера (`(1 - motorMixRange) * 100/85`) — убирает раскрутку I.
- Проверен и отклонён вариант с BF 4.6 `feedforward_yaw_hold` (медленный high-pass
  setpoint, τ=100 мс): импульс тормозит ещё до центра стика, дрон останавливается
  раньше, и санити-проверка теста (`peak |w.z| > 1`) падает; отскок I он не убирает.
- Принято решение по BF `use_integrated_yaw` (реальная опция BF, документация
  «Integrated Yaw»): выход yaw = leaky-интеграл pidSum, P ведёт себя как D, I как P.
  Это штатное лекарство BF именно для инерционной yaw-оси. Тюн по документации BF:
  P30/I0/D20 F60, D=25, `integrated_yaw_relax`=255 (быстрая утечка под слабое
  демпфирование).

### [DONE]

**Итог по тесту** (`test_yaw_inertia`, рад/с; DoD |w.z| ≤ 0.1 начиная с +0.3 с):

| после центра | до фикса | после фикса |
|---|---|---|
| +0.2 с | -0.823 | -0.491 |
| +0.3 с | -0.212 | **+0.021** |
| +0.5 с | +0.214 (перелёт) | **-0.024** |
| +1.0 с | -0.028 | -0.000 |
| +2.0 с | -0.000 | -0.000 |

Пик после центра: 2.283 рад/с (санити `> 1.0` проходит).

**Изменённые файлы:**
- `src/fc/pid.cpp` — `use_integrated_yaw` для yaw (leaky-интеграл, relax 255);
  накопление I умножается на dynCi.
- `include/fc/pid.h` — параметр `is_yaw`, `iterm_windup` в `update()`, поле `yaw_sum_`.
- `src/fc/fc_bridge.cpp` — BF dynCi из `motorMixRange` прошлого шага; yaw инициализируется
  с `iterm_relax = 0` (BF default RP).
- `src/fc/fc_config.cpp` — yaw-тюн: P30/I0/D25 F60 (integrated yaw).

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 17/17 passed**
(включая `test_yaw_inertia`, `test_bounce`, `test_dynamic`, `test_integration`, `test_physics`).
WASM не трогал (задача не касается web/wasm).

**Причина бага:** yaw-ось инерционна и почти без аэродинамического демпфирования;
на газе 0.5 плант упирается в предел по скорости рыскания, PI-регулятор копит I-term,
который после возврата стика сначала «доедает» вращение, а затем отскакивает в
обратную сторону. Интегратор BF `use_integrated_yaw` + dynCi убирают и то, и другое.

**PR:** [#2](https://github.com/kotik-1337/fpv_sim/pull/2) — `A2-08: yaw integrated-yaw + BF dynCi/relax defaults`.
Ветка: `agent/agent2-physics-fc/A2-08-yaw-inertia`. Мерж в `main` — решение оркестратора.

## Доработка по ревью PR #2

Ветка: `agent/agent2-physics-fc/A2-08-yaw-inertia` (та же, без нового PR).

1. **`src/fc/pid.cpp`** — `100.0f`, `100000.0f`, `0.000125f` вынесены в `IY_SUM_SCALE`,
   `IY_RELAX_SCALE`, `IY_REF_DT` с комментарием BF-формулы; утечка считается как
   `(IY_RELAX / IY_RELAX_SCALE) * dt / IY_REF_DT` (порядок операций сохранён → поведение
   бит-в-бит прежнее).
2. **`src/fc/fc_bridge.cpp`** — `g_mix_range` инициализируется `0.0f` (и в `clear_state`):
   как `motorMixRange` в BF, на первом шаге данных нет → `dynCi = 1` (без подавления).
   Раньше первый шаг давал `dynCi = 0`, что замораживало I без причины.
3. **`README.md`** — строка про тюн обновлена: roll/pitch `P40/I40/D30`, yaw
   `P30/I0/D25 F60` + `use_integrated_yaw`.
4. Отчёт обновлён (этот раздел).

**Проверка:** `.\scripts\build_native.ps1` → exit 0, **ctest 17/17 passed**;
`test_yaw_inertia` — числа без изменений (+0.3 с: +0.021; +0.5 с: -0.024).

## A2-11: мерцание экрана = провал дрона в текстуры (P0)

Ветка: `agent/agent2-physics-fc/A2-11-collision-penetration` (от актуального `origin/main`).

### [PLAN]
1. Тест-first: `tests/test_ground_penetration.cpp` — сброс в спавн `{0,0,1}`, моторы 0,
   свободное падение 4 с; каждый тик проверяем, что ни одна из 6 сфер дрона не ниже земли,
   eye камеры (`p + 0.015`) над землёй, нет однокадровых телепортов по z (≤ 10 мм) и что
   после 2 с дрон покоится. Отдельные кейсы: спавн, точка вдали от диагонали ground-треугольников,
   падение с креном 40° (касаются лучи/камера, а не центральная сфера).
2. Найти корень в `physics/collision.cpp` / `rigidbody.cpp` и исправить честно в физике.
3. Если корень окажется в камере/рендере (Agent 3) — зафиксировать и не трогать чужие файлы.

### [PROGRESS]
**До фикса** (новый тест красный, вывод):

```
spawn fall: min_z=0.0300 max_dz=0.0293 max_dvz=5.346 min_eye_z=0.0450 below=0
spawn rest: z=0.0423 vz=-0.6055              <- не покоится, вечный отскок
offdiag fall: min_z=0.0000 max_dz=0.0293 max_dvz=5.426 min_eye_z=0.0150 below=1963
offdiag rest: z=0.0057 vz=-0.6936            <- тонет в земле
test_ground_penetration: FAILED (8)
```

**Первопричина (3 бага в коллизиях):**
1. `CollisionWorld::sphere_sweep()`: плоскость треугольника тестировалась по пересечению
   *центра* сферы с плоскостью, без учёта радиуса. Сфера успевала провалиться под землю
   на целый радиус (до 30 мм) до того, как коллизия вообще обнаруживалась, а затем
   коррекция «выстреливала» её обратно вверх на один кадр — это и есть мерцание.
2. `CollisionWorld::resolve()`: глубина проникновения считалась как
   `max(0.001, DRONE_SPHERE_R - |p - hit.point|)` для *центральной* сферы независимо от того,
   какой сферой был контакт (луч/камера), и без знака. Для контакта лучом выталкивание было
   фиксированным 1 мм → дрон оставался в геометрии.
3. `resolve()` делал `return` при `vn >= 0` *до* выталкивания: покоящийся дрон не
   депенетрировался, оседал под гравитацией и потом резко отскакивал. Плюс нормаль
   переворачивалась по скорости CoM и могла выталкивать вниз.

### [DONE]

**Исправлено (физика, без костылей в рендере/HUD):**
- `src/physics/collision.cpp`:
  - `sphere_sweep()`: контакт с плоскостью треугольника ищется при `|знаковое расстояние| == radius`
    (Möller–Trumbore + radius offset, как в ТЗ §6.5), включая случай «уже касаемся» в начале шага
    (t=0) — это даёт депенетрацию в покое; `Hit::point` теперь реальная точка контакта,
    для рёбер нормаль — от ребра к центру сферы.
  - `resolve()`: знаковое расстояние `dist` до поверхности, глубина `radius - |dist|` для
    конкретной сферы контакта; выталкивание выполняется всегда (даже при `vn >= 0`);
    импульс отделён от выталкивания и использует нормаль против относительной скорости
    точки контакта (а не скорости CoM).
- `include/physics/collision.h`: `resolve(..., f32 radius, const Hit&)` (внутренний интерфейс
  физики, не замороженный).
- `src/physics/rigidbody.cpp`: в цикле сфер начало свипа сдвигается на уже накопленную
  коррекцию тела (`dp`) — иначе после выталкивания следующая сфера «прочёсывает»
  поверхность фантомно (отскок вверх гасился ложным контактом снизу); радиус передаётся в `resolve`.

**После фикса** (тест зелёный, вывод):

```
spawn: min_z=0.0300 min_surface=0.0000 max_dz=0.0043 max_dvz=5.346 min_eye_z=0.0450 below=0
spawn rest: z=0.0301 vz=-0.0078
offdiag: min_z=0.0300 min_surface=0.0000 max_dz=0.0043 max_dvz=5.346 min_eye_z=0.0450 below=0
offdiag rest: z=0.0301 vz=-0.0078
tilted: min_z=0.0300 min_surface=0.0000 max_dz=0.0037 max_dvz=1.857 min_eye_z=0.0450 below=0
tilted rest: z=0.0300 vz=-0.0373
test_ground_penetration: PASS
```

Однокадровый скачок z упал с 29.3 мм до 4.3 мм (это нормальное свободное падение 4.3 мм/тик),
дрон стоит на `z=0.0301` (радиус центральной сферы) и не мерцает. `max_dvz=5.346` на первом
ударе — легитимный отскок (restitution 0.25 от ~4.4 м/с), тест его не ограничивает.

**Остаточный риск (не моя зона, Agent 3):** eye камеры `src/render/scene.cpp:148` =
`p + q_rotate(q, {0.07,0,0.015})`, near plane 0.04. В покое eye на `z≈0.0451` — запас до near
всего ~5 мм; при тангаже вперёд ~10° у земли eye опускается до `≈0.033 < 0.04` и near-плоскость
срезает землю (визуальный «провал» уже без физического проникновения). При ~33° eye уходит под
землю. Нужен отдельный тикет для камеры/рендера (near plane или подъём eye при контакте).

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 20/20 passed**
(включая `test_ground_penetration`, регрессии `test_bounce`, `test_dynamic`,
`test_integration`, `test_physics`, `test_collision`). WASM не трогал (задача не касается web/wasm).

**PR:** [#9](https://github.com/kotik-1337/fpv_sim/pull/9) — `A2-11: physics: fix ground penetration flicker`.
Ветка: `agent/agent2-physics-fc/A2-11-collision-penetration`. Мерж в `main` — решение оркестратора.

## A2-01: ground effect (эффект земли)

Ветка: `agent/agent2-physics-fc/A2-01-ground-effect` (worktree `fa97b6/docs-ui`, от `origin/main` `03bb8e3`).

### [PLAN]
1. Тест-first `tests/test_ground_effect.cpp`:
   - юнит-свойства `aero_ground_effect(h/R)`: монотонно убывает, `GE(0.5R) > GE(1R) > 1`,
     `GE(2R) == 1`, конечно при h → 0, без разрывов на границах затухания;
   - «стенд тяги»: держим высоту deadbeat-коррекцией вертикальной скорости и сравниваем
     установившееся вертикальное ускорение на h = 0.5R, 1R, 2R и без земли
     (монотонность «ближе — больше тяга» + затухание ровно на 2R);
   - свободный полёт у земли: v.z ограничена, конечна, без знакопеременной раскачки;
   - симметрия по крену: +25° и −25° дают одинаковое вертикальное ускорение.
2. Реализация `aero_ground_effect()` в `aero.cpp/h`: моментная теория
   `T/T∞ = 1/(1 − (R/4h)²)`, clamp `GE_MAX = 1.6`, smoothstep-затухание к 1 на `h/R ∈ [1.5, 2]`.
3. `rigidbody.cpp`: для каждого винта высота его плоскости над поверхностью под ним
   (вертикальный `sphere_sweep` в `IWorldQuery`, радиус 2 мм, дальность 2R) → множитель
   к тяге после VRS (propwash/VRS не меняются).
4. Регрессии: `test_physics`, `test_bounce`, `test_dynamic`, `test_integration`
   (у них `phys_init(nullptr)` → эффекта земли нет). Полная сборка `.\scripts\build_native.ps1`.

### [PROGRESS]

**Тест-first (до интеграции в rigidbody, красный):**

```
thrust: a(0.5R)=5.1434 a(1R)=5.1434 a(2R)=5.1434 a(far)=5.1434
FAIL tests/test_ground_effect.cpp:99: a05 > a1
FAIL tests/test_ground_effect.cpp:100: a1 > a2
FAIL tests/test_ground_effect.cpp:102: a05 - a1 > 0.05f
free: z=0.030 vz=-0.000 max|vz|=0.163 reversals=0
roll symmetry: a(+25)=2.6305 a(-25)=2.6305
test_ground_effect: FAILED (3)
```

Стенд тяги: держим высоту deadbeat-коррекцией вертикальной скорости и меряем
чистое ускорение `(v_after − v_before)/dt` за шаг. До эффекта земли все высоты равны.

### [DONE]

**Модель:** моментная теория Cheeseman–Bennett `T/T∞ = 1/(1 − (R/4h)²)`, где `h` —
высота плоскости винта над поверхностью под ним:
- `GE_MAX = 1.6` (формула уходит в ∞ при h→0), ниже `h/R = 0.4` — clamp;
- smoothstep-затухание к 1 на `h/R ∈ [1.5, 2]`, при `h/R >= 2` ровно 1 (нет разрыва
  производной → нет раскачки);
- применяется к тяге каждого винта после propwash/VRS (их формулы не менялись);
- высота — вертикальный `sphere_sweep` из центра винта вниз на `2R`, учитываются
  только поверхности с нормалью вверх (`normal.z > 0.3`), радиус луча 2 мм.

**После (зелёный):**

```
thrust: a(0.5R)=10.1252 a(1R)=6.1404 a(2R)=5.1434 a(far)=5.1434
free: z=0.277 vz=-0.193 max|vz|=0.307 reversals=0
roll symmetry: a(+25)=3.3757 a(-25)=3.3757
test_ground_effect: PASS
```

На `0.5R` тяга выше на ~4.98 м/с² (≈ +97% к (тяга−вес) на газе 0.5), на `1R` — на ~0.997 м/с²,
на `2R` совпадает с полётом без земли бит-в-бит. Свободный полёт у земли: `|v.z| ≤ 0.31`,
0 реверсов на 100 Гц выборке, без NaN. Крен ±25° — одинаковое вертикальное ускорение.

**Изменённые файлы:**
- `tests/test_ground_effect.cpp` (новый) — кривая, порядок тяги по высоте, затухание на 2R,
  отсутствие раскачки, симметрия по крену;
- `include/physics/aero.h`, `src/physics/aero.cpp` — `aero_ground_effect(h/R)` + параметры;
- `src/physics/rigidbody.cpp` — высота винта над поверхностью и множитель к тяге.

**Сборка/тесты:** `.\scripts\build_native.ps1` → exit 0, **ctest 21/21 passed**
(включая `test_ground_effect`, регрессии `test_physics`, `test_bounce`, `test_dynamic`,
`test_integration`, `test_ground_penetration`). WASM не трогал (задача не касается web/wasm).

**PR:** [#11](https://github.com/kotik-1337/fpv_sim/pull/11) — `A2-01: physics: ground effect`.
Ветка: `agent/agent2-physics-fc/A2-01-ground-effect`. Мерж в `main` — решение оркестратора.
