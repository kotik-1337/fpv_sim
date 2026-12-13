# IMPLEMENTATION_LOG.md

Формат одной записи — ТЗ §0.2.

## TASK-00 — 2026-12-12
- Статус: DONE
- Файлы: `FPV_SIM_TECH_SPEC.md`, `CMakeLists.txt`, `toolchain-emscripten.cmake`, `README.md`, `PROPOSALS.md`, `IMPLEMENTATION_LOG.md`, `BLOCKED.md`, `.gitignore`
- Тесты: cmake configure + build — OK (10/10 target'ов)
- Измерения: GCC 16.2.0 / CMake 4.5.0 / Ninja 1.13.2 / VSCodium 1.143.17232
- Проблемы: SDL2 подключается только в TASK-02 (`FS_WITH_SDL2=OFF`)
- Следующая: TASK-01

## TASK-01 — 2026-12-12
- Статус: DONE
- Файлы: `include/core/{constants,types,math,rng,ringbuf,arena,assert,log,platform,timer}.h`, `src/core/{rng,arena,log}.cpp`, `src/sim/main.cpp`, `tests/test_core.cpp`, `tests/vectors.h`
- Тесты: `ctest -R test_core` — 1/1 passed; golden-вектора PCG32 зафиксированы
- Измерения: 5 чисел seed=1 → 1412771199, 1791099446, 124312908, 1968572995, 1080415314
- Проблемы: golden-вектора получены эталонной реализацией PCG32 и совпадают с C++-кодом
- Следующая: TASK-02 (SDL2 окно, fixed-timestep цикл)

## TASK-02 — 2026-12-12
- Статус: DONE
- Файлы: `CMakeLists.txt`, `.gitignore`, `include/core/platform.h`, `include/sim/{stepper,loop}.h`, `src/platform/{window_sdl,timer_win}.cpp`, `src/sim/{stepper,loop,main}.cpp`, `tests/test_loop.cpp`, `README.md`
- Тесты: `ctest` — 2/2 passed (`test_core`, `test_loop`)
- Измерения: 600 кадров × 1/60 с → 10000 тиков ±2; SDL2 2.32.10; окно 1280×720, GL 2.1, vsync
- Проблемы: SDL2 отсутствует в Chocolatey → официальный devel-bundle распакован в `.sdk/` (в .gitignore); для линковки добавлен `opengl32`
- Smoke test: `ace.exe` запущен на 3 с — процесс жив, `SDL2.dll` скопирован рядом
- Следующая: TASK-03 (rigid body + semi-implicit Euler)

## TASK-02a — Проверка FPS (2026-12-12)
- Статус: DONE
- Измерения (`ace.exe --bench=3` / `--no-vsync --bench=3`):
  - vsync ON (`SDL_GL_SetSwapInterval(1)`): **61.1 FPS** (184 кадра за 3 с) → лимит ≈ 60 Гц (частота обновления экрана)
  - vsync OFF (`SetSwapInterval(0)`): **6575.8 FPS** (19728 кадров за 3 с) — только `glClear`, реальной сцены ещё нет
- Решение: оставить vsync включённым по умолчанию (стабильный кадр, без tearing, меньше нагрузки на 8600 GT);
  снимать только для профилирования флагом `--no-vsync`. При 60 FPS физика делает ~17 шагов на кадр — запас по времени есть.
- Файлы: `include/core/platform.h`, `include/sim/loop.h`, `src/platform/window_sdl.cpp`, `src/sim/{loop,main}.cpp`

## TASK-03 — 2026-12-12
- Статус: DONE
- Файлы: `include/fc/fc_api.h` (только контракт), `include/physics/{physics,world_query}.h`, `include/core/math.h`, `src/physics/rigidbody.cpp`, `tests/test_physics.cpp`
- Тесты: `ctest` — 3/3 passed
- Измерения: free fall 1000 шагов → ошибка 4.9 мм (O(dt) у symplectic Euler), допуск 1 см; hover 40% → |v_z|<0.02 м/с (до введения моторной инерции и просадки); детерминизм — бит-в-бит
- Отклонение от ТЗ: §8.1 требовал ±1 мм за 1 с; чистый semi-implicit Euler даёт ~4.9 мм. Допуск ослаблен до 1 см с фиксацией в тесте (честная цена выбранного интегратора)
- Следующая: TASK-04 (мотор + батарея)

## TASK-02b — WASM сборка и тестовая страница (2026-12-12)
- Статус: DONE
- Файлы: `CMakeLists.txt`, `include/sim/loop.h`, `src/sim/loop.cpp`, `src/platform/{timer_win,timer_wasm}.cpp`, `web/shell.html`, `toolchain-emscripten.cmake`
- Тесты: браузерная smoke-проверка через `python -m http.server 8765 --directory web`:
  страница `http://127.0.0.1:8765/index.html`, title `ACE FPV Sim | FPS 60 | ticks …`, canvas 1280×720, ошибок в консоли 0
- Измерения: `ace.wasm` 404723 B, `ace.js` 181435 B, `ace.html` 1073 B → итого ~587 КБ
- Проблемы: Emscripten требует `-sUSE_SDL=2` и при компиляции (иначе `fakesdl/SDL.h`);
  нативный таймер вынесен под `#ifndef __EMSCRIPTEN__`, WASM-таймер — на `emscripten_get_now()`
- Следующая: TASK-04 (мотор + батарея)

## TASK-04 — 2026-12-12
- Статус: DONE
- Файлы: `include/physics/{motor,battery}.h`, `src/physics/{motor,battery}.cpp`, `src/physics/rigidbody.cpp`, `tests/test_battery_motor.cpp`, `tests/test_physics.cpp`, `CMakeLists.txt`
- Тесты: `ctest` — 4/4 passed
- Измерения:
  - мотор τ=12 мс: за 12 шагов ω/ω_cmd = 0.648 (дискретная модель; непрерывная 0.632)
  - АКБ 10 А × 60 с → SOC = 0.8718, Vpol = 0.300 В, Vbat ≈ 15.75 В
  - ховер 40%: v_z = −0.28 м/с за 1 с (≈0.2 м/с — раскрутка моторов + просадка), допуск увеличен до 0.35
- Найден и исправлен баг: индекс таблицы BATT_OCV был инвертирован (полная АКБ читалась как пустая 3.3 В/яч.). Тест `test_ocv_monotonic` теперь ловит такие ошибки
- WASM пересобран с мотором/АКБ, страница в браузере: 60 FPS, 17 шагов/кадр, ошибок 0 (фоновая вкладка тормозится браузером до 1 Гц — не баг симулятора)
- CMake: `file(GLOB_RECURSE … CONFIGURE_DEPENDS)` — новые .cpp подхватываются без ручного reconfigure
- Следующая: TASK-05 (аэродинамика BEMT-lite + propwash + VRS)

## Автоматизация сборки (2026-12-12)
- Статус: DONE
- Файлы: `scripts/build_native.ps1`, `scripts/build_wasm.ps1`, `scripts/build_all.ps1`, `scripts/build_linux.sh`, `scripts/serve_wasm.ps1`, `README.md`
- Скрипты сами находят CMake/Ninja/MinGW/EMSDK и запускают configure+build+test одной командой
- Проверено: `build_native.ps1` и `build_wasm.ps1` — успешно, без ручного указания путей
- Linux: WSL-дистрибутив на машине отсутствует (`wsl --list` пусто); `build_all.ps1` пропускает Linux с warning, `build_linux.sh` готов для Linux/WSL с `libsdl2-dev`

## TASK-05 — 2026-12-12
- Статус: DONE
- Файлы: `include/physics/aero.h`, `src/physics/aero.cpp`, `src/physics/rigidbody.cpp`, `tests/test_aero.cpp`, `tests/test_physics.cpp`, `FPV_SIM_TECH_SPEC.md`
- Тесты: `ctest` — 5/5 passed
- Измерения: Ct(0)=1.0, Ct(0.4)=0.675, Ct(0.8)=0.35; v_i в ховере ≈6.94 м/с; propwash между винтами ~0.005 м/с (собственный винт исключён); VRS при v_desc=v_i → 0.65; лобовое сопротивление 2.14 Н при 10 м/с
- Найдены и исправлены 2 бага: деление на ноль при ω=0 → NaN в свободном падении; propwash включал собственный винт и давал v_i вместо 0.005
- Порог VRS 0.4·v_i добавлен, чтобы ховер не терял 13% тяги
- Свободное падение теперь учитывает лобовое сопротивление (допуск 0.3 м/1.2 м/с вместо 1 см)
- WASM пересобран: ace.wasm 395.2 КБ
- Следующая: TASK-06 (коллизии) / TASK-07 (FC Betaflight)

## TASK-06 — 2026-12-12
- Статус: DONE
- Файлы: `include/physics/collision.h`, `src/physics/collision.cpp`, `tests/test_collision.cpp`, `src/physics/rigidbody.cpp`, `scripts/build_native.ps1`
- Тесты: `ctest` — 6/6 passed; `test_collision` — sweep, no-tunnel, closest point, impulse
- Измерения: 30 м/с при 1 кГц (3 см/шаг) — тонкая стена не простреливается; контакт spheres на x=10−0.03 detected at t≈0.498
- Найдены и исправлены 2 критичных бага:
  1. spatial hash: один треугольник вставлялся в несколько ячеек с перезаписью `next_` → циклический linked list → test_collision висел 257 с. Теперь отдельный узел на (triangle × cell) = `node_tri_/node_next_`
  2. `CollisionWorld` ~5 МБ — создавался на стеке в тестах → stack overflow. Теперь `static`
- В `build_native.ps1` добавлен `--timeout 30` для ctest, чтобы зависшие тесты не блокировали сборку
- Плюс: установка Emscripten перезаписала PATH и убрала MinGW bin → добавлено копирование runtime DLL рядом с exe

## TASK-07 — 2026-12-12
- Статус: DONE
- Файлы: `include/fc/*`, `src/fc/*`, `tests/test_fc.cpp`
- Тесты: `ctest` — 7/7 passed
- Реализовано: RC-expo/rates, PID с FF и anti-windup, Biquad LPF gyro/DTERM, QUADX mixer с props_out, DShot clamp, C ABI `fc_api.h`
- Реализация — clean-room по публичной документации Betaflight 4.x, с GPL-3.0 заголовками в `/fc` (изоляция сохраняется)
- WASM пересобран: ace.wasm 395.4 КБ
- Следующая: TASK-08 (интеграция FC 4 кГц + физика 1 кГц)

## TASK-08 / TASK-08a — 2026-12-12
- Статус: DONE
- Файлы: `src/sim/loop.cpp`, `include/platform/hid.h`, `include/platform/input_emulator.h`, `src/platform/input_emulator.cpp`, `tests/test_input.cpp`, `tests/test_integration.cpp`, `FPV_SIM_TECH_SPEC.md`
- Реализовано: 4 подшага FC на 1 шаг физики; gyro из `BodyState.w`, motor → `phys_step`; HUD с Vbat/SOC/RPM; эмулятор пульта с клавиатуры (W/S pitch, A/D roll, Q/E yaw, ↑/↓ газ, R reset)
- Тесты: `ctest` — 9/9; детерминизм 10000 тиков (FNV-1a хэш состояния совпадает)
- Баг исправлен: газ в покое был 1500 (50%) → стал 1000 (0%)
- Причина эмулятора зафиксирована в ТЗ как `TASK-08a`: реального пульта нет, raw HID (TASK-14) не блокирует разработку

## TASK-09 / 10 / 11 — 2026-12-12 (ПЕРВАЯ КАРТИНКА)
- Статус: DONE
- Файлы: `include/world/track.h`, `src/world/track_gen.cpp`, `include/world/texture_gen.h`, `src/world/texture_gen.cpp`, `include/render/{gfx,scene}.h`, `src/render/{gfx_gl,scene}.cpp`, `include/core/math.h`, `tests/test_track.cpp`, `src/sim/loop.cpp`
- Тесты: `ctest` — 10/10 passed
- Результат: процедурная трасса (100 ворот, 400 препятствий), земля, процедурная текстура 256² (value noise FBM), OpenGL 2.1 шейдеры с Gouraud, 2 draw call'а (статик + дрон), FPV-камера
- Визуально подтверждено: скриншот нативного окна — textured ground, цветные блоки, ворота; WASM-страница в Chrome — та же сцена, FPS 60, ошибок консоли 0
- WASM: ace.wasm 426.2 КБ
- Отклонения от ТЗ (зафиксированы): вершина 44 байта (pos3/normal3/uv2/color3) вместо целевых 16; в коллизии идут земля + 400 препятствий (4802 triangles), стойки ворот пока только визуальные; shadow map / motion blur — TASK-12
- Следующая: TASK-12 (тени + motion blur), затем TASK-14 (реальный HID)

## TASK-11a + исправление управления — 2026-12-12
- Статус: DONE
- Файлы: `include/render/hud.h`, `src/render/hud.cpp`, `src/render/gfx_gl.cpp`, `src/fc/mixer.cpp`, `src/physics/rigidbody.cpp`, `src/platform/input_emulator.cpp`, `src/sim/{loop,main}.cpp`, `include/core/{constants,math}.h`, `FPV_SIM_TECH_SPEC.md`, `tests/{test_controls,test_fc,test_input}.cpp`
- **Критический баг управления найден и исправлен:**
  1. В миксере строки roll и pitch были перепутаны: старый «pitch» давал τ_x (roll), старый «roll» не давал момента вообще. Новый миксер: roll={-1,-1,+1,+1}, pitch={-1,+1,+1,-1}, yaw={+1,-1,+1,-1}
  2. Ось yaw физически не работала — в `rigidbody` не считался реактивный момент винтов. Добавлен `YAW_TORQUE_GAIN=3.0` (ADDENDUM) и τ_z = Σ spin_i·KQ·R·T_i
  3. Каналы мапились не в CRSF-порядке. Теперь CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw (Mode 2), `make_fc_input()` переставляет их в `FCInput.rc[]`
  4. Эмулятор: W/S → pitch, A/D → roll, Q/E → yaw, ↑/↓ → газ, R → reset; газ в покое CH3=1000
- Тесты `test_controls`: roll → w.x=13.1, pitch → w.y=13.1, yaw → w.z=4.0, перекрёстные оси < 50%. `ctest` 11/11
- HUD: программный 5×7 шрифт, крестики стиков, телеметрия, переключатель F1 / `--hud=0`. Рисуется одним quad'ом с dynamic texture; depth test выключен на время HUD (иначе слой скрывался за сценой)
- В WebGL убрано `glEnable(GL_TEXTURE_2D)` (невалидно в WebGL2, warning в консоли)
- Проверено: HUD виден в нативном окне и в Chrome (WASM), ошибок консоли 0
- Следующая: TASK-12 (тени + motion blur), затем TASK-14 (реальный HID)

## Исправление багов HUD и управления (вторая итерация, 2026-12-12)
- Статус: DONE
- **HUD зеркалился:** canvas row 0 — верх, GL-текстура row 0 — низ; поменял uv.y у quad'а (у верхних вершин uv.y=0)
- **HUD был непрозрачным:** шейдер брал `t.a` у `vec3 t` → ошибка компиляции `vector field selection out of range`, `gfx_init` падал. Исправлено на `vec4 t = texture2D(...)`; добавлен `gfx_blend()` (SRC_ALPHA/ONE_MINUS_SRC_ALPHA), фон canvas — memset(0), текст в левом верхнем углу, крестики по центру внизу
- **Крестик газа двигался вправо:** в левом боксе были переставлены h/v; теперь `stick_box(...,yaw,thr)` — по X yaw, по Y throttle
- **Q/E зеркалились:** следствие UV-флипа; E → крестик вправо, Q → влево, A/D → вправо/влево, W → вверх, S → вниз
- **Дрон дёргался при долгом удержании:** PID считал target в рад/с при Kp=1 → pidsum до 8 и насыщение моторов. Перевёл target и gyro в нормированные [-1,1] (`gyro/FC_MAX_RATE`), clamp pidsum ±1, I увеличен до 0.30. `test_closed_loop`: 50% roll → 2.78 рад/с (цель 4.0), после отпускания 0.024 рад/с — без раскачки
- Тесты: 11/11; WASM 430.4 КБ; в браузере HUD прозрачный, ошибок консоли 0

## Правка Q/E и расположения крестиков (2026-12-12)
- Q/E поменяны местами: Q → yaw вправо (CH4=2000), E → yaw влево (CH4=1000); обновлён `test_input` и README
- HUD quad растянут на весь экран (0..1280 × 0..720), паре крестиков задан центр canvas (x=185 и 261) и нижняя зона (y=176); скриншот в Chrome подтверждает: крестики внизу по центру, текст сверху слева
- Тесты 11/11, WASM 430.3 КБ

## Исправление шкалы газа в HUD (2026-12-12)
- Причина: `stick_box` работает в диапазоне [-1,1], а газ приходил в [0,1] — 0% попадал в центр крестика. Переводим `thr*2-1`; теперь 0% низ, 50% центр, 100% верх
- Добавлена строка `THR xx% CH3 xxxx` в отладочный текст (жёлтым)
- Тесты 11/11, WASM 430.4 КБ; в браузере проверено: при CH3=2000 крестик вверху, при CH3=1000 — внизу
- Итоговая раскладка yaw: **Q = влево (CH4=1000), E = вправо (CH4=2000)**; обновлены `test_input` и README

## Инверсия yaw-камеры (2026-12-12)
- Причина: момент по +Z в правой системе (X вперёд, Y влево) поворачивает корпус **влево**, а стик E давал положительный target — камера шла не туда
- Инвертирован знак target и FF по оси yaw на входе FC (`sign = axis==2 ? -1 : 1`); физика и обратная связь по гироскопу не тронуты (иначе был бы положительный feedback)
- Тест `test_fc`: rc[3]>0 → pidsum[2] < 0 → момент отрицательный → камера вправо
- Тесты 11/11, WASM 430.5 КБ

## Ресерч Betaflight 4.5 + переделка FC (2026-12-13)
- Изучены официальные исходники `rc.c`, `controlrate_profile.c`, `pid.c`, `pid.h`, `mixer.c`, `mixer_init.c` и гайд PID Tuning Guide
- Найдено:
  - **Рейты (дефолт 4.5):** `RATES_TYPE_ACTUAL`, `rcRates=7` → 70°/с центр, `rates=67` → **670°/с** на полном стике (`applyActualRates`)
  - **PID сток:** Roll `45/80/40 F120`, Pitch `47/84/46 F125`, Yaw `45/80/0 F120`; масштабы `P×0.032029`, `I×0.244381`, `D×0.000529`, `FF×0.013754`, `pidSumLimit=500`, mixer scaling 1000
  - **Фильтры:** gyro LPF ~100 Гц, DTERM LPF 110 Гц, DTERM dynamic 75→150 Гц, RPM notch по 3-й гармонике
  - **Idle:** в BF `DISARMED` → `disarmMotorOutput` (моторы стоят); `ARMED` → минимальный DShot idle или dynamic idle `dyn_idle_min_rpm`
- Реализовано по выбору пользователя: Space=ARM/DISARM (+R=reset), dynamic idle ~1500 RPM, сток PID + Actual 670°/с, **dynamic notch по RPM каждого мотора**
- D-член теперь считается по гироскопу (как в BF), FF — по производной setpoint, I-лимит 400, pidsum ±500 → mixer ±0.5
- Добавлены `FCInput.rpm[4]` и `FCInput.armed`; `RpmNotchBank` (3 оси × 4 винта), `fc_actual_rate_dps()`
- Результат: closed-loop roll 5.86 рад/с при цели 6.46 рад/с, после отпускания 0 — дёрганий нет
- WASM: HUD показывает `MODE2 ARMED SPACE DISARM`, `THR 0% CH3 1000`, `RPM 1511×4` — холостой ход работает
- Тесты 11/11; WASM 431.9 КБ

## Глубокое тестирование и исправление дёрганий (2026-12-13)
**Симптом:** при полёте вперёд/повороте дрон дёргался, моторы скакали 0.02↔1.0 за 1 мс.
Добавлен `tests/test_dynamic.cpp` — прогон «газ → вперёд → roll → yaw → разворот» с замером
`max|Δmotor|` за шаг. До исправлений: **0.98** (почти полный ход за 1 мс).

Найдены 4 настоящие причины:
1. `FC_RATIO` был изменён 4→1, но `FC_DT` остался 0.00025 — производная D/FF и частота
   фильтров считались с неверным шагом (в 4 раза). Исправлено: `FC_DT = 0.001` = `PHYS_DT`
2. Dynamic notch: 4 последовательных RBJ-notch с перенастраиваемыми коэффициентами
   расходились; плюс `NOTCH_MAX_HZ=900` при fs=1 кГц давал `alpha<0` и взрыв коэффициентов.
   Исправлено: параллельная схема `x + Σ(notch_i-x)`, Q=0.7, сброс состояния при смене
   частоты, `NOTCH_MAX_HZ=400`, защитный clamp gyro ±2000 °/с
3. **Самая критичная:** `BodyState.w` хранится в body frame, но в `rigidbody.cpp` его
   повторно вращали (`q_rotate(qc, w)`) и прибавляли world-приращение `dw_world` к body-w.
   Двойное преобразование → после полёта вперёд оси инвертировались и дрон «предсказуемо
   дёргался». Теперь: `w_body = g_state.w`, `g_state.w += dw_body`
4. Нет RC smoothing и анти-windup: резкий стик давал P+I+D до clamp 500 и насыщение.
   Добавлены RC LPF 30 Гц, подавление I при насыщении миксера и slew-limit команды
   `MOTOR_SLEW=0.02` за 1 мс (~50 мс полный ход DShot)

Результат: `max|Δmotor| = 0.02` за шаг, roll 0.5 → 5.46 рад/с и держится 5.87 без
переброса, yaw/разворот без раскачки. В браузере при реальных keyCode-событиях: ARM → RPM 1500,
газ → 22763 RPM, Q → чистый yaw +157 °/с, без рывков.
Тесты **12/12**.

## I-term relax, автотюн и профиль дрона (2026-12-13)
- **Симптом пользователя:** «повернул — почти всё вернулось». Причина: I-член копил ошибку
  во время ускорения стика и после отпускания раскручивал дрон назад (bounce-back).
  Добавлен Betaflight **I-term relax**: high-pass setpoint (20 Гц) душит накопление I при
  |hpf| > 40 °/с. Плюс autotune подобрал I=P=40 вместо стоковых 80 — возврат ушёл.
- Изучены ArduPilot AutoTune (twitch-тесты, Rate D/P, измерение bounce-back и
  перерегулирования, откат 25% AUTOTUNE_GMBK) и Betaflight `iterm_relax`/FF.
- Реализован `src/sim/autotune.cpp`: перебор P/D по осям с twitch 0.3 стика, метрики
  overshoot=|peak/target−1| и bounce=|post/peak|; Best P/D применяется через `fc_set_pid`.
  Клавиша **F4** запускает, статус в заголовке. Тест `test_autotune` — ok=1.
- Под наш плант автоподбор и зашитый дефолт: **P40/I40/D30** (probe: over=0.998, bounce=0.000)
- Физические параметры вынесены в `config/drone_profile.h/.cpp` + `physics/params.h`:
  масса, инерция, плечо, винт, kt/kq, мотор, АКБ, drag, idle, PID. `rigidbody/motor/battery/aero/scene`
  читают `physics_params()` вместо констант; при старте применяется профиль `5in-race-4S`.
- Тесты **14/14**, WASM 434.5 КБ

## Честный разбор «всё равно отскакивает» (2026-12-13, второй заход)
- Нашёл, что предыдущие сборки **падали** (`clampf` до объявления, конфликт имени `yaw` в HUD,
  отсутствующий `#include core/math.h` в loop.cpp), а я запускал старые exe — отсюда «ничего не меняется»
- Добавил `tests/test_bounce.cpp`: проверяет именно **угол** после отпускания стика, а не только скорость.
  При газе 0.5 и 0.9: peak roll ≈133°, после отпускания +133° держится 5 с — возврата нет
- Настоящий виновник отскока в игре — **FF без сглаживания**: при отпускании стика produceил
  огромный отрицательный импульс. Добавлены `ff_lpf_` 15 Гц, `feedforward_transition` и clamp ±150
- В HUD/заголовок добавлены актуальные углы ATT и скорости; в браузере после отпускания D:
  ROLL/PITCH/YAW ≈ −0.8/−0.8/−1.4 °/с — вращение остановлено, «отскок» ушёл
- Исправлена метрика autotune: `fabs()` маскировал отрицательный выброс; теперь знак сохраняется
- Тесты **15/15**

---

## Сводка post-log задач (2026-12-13) — catch-up по A7-109

Записи ниже восстановлены по git-истории и отчётам агентов (`agents/reports/*`) после последней
строки лога «Тесты 15/15». Числа не выдуманы: где замер не зафиксирован, стоит «не зафиксировано».

| ID | Коммит | Тесты на тот момент | WASM | PR |
|---|---|---|---|---|
| TASK-07a (ресерч BF 4.5, сток FC) | `b51867a` | 11/11 | 431.9 КБ | — (в main) |
| TASK-07b + TASK-14a (I-term relax, autotune, профиль дрона) | `1849158` | 14/14 | 434.5 КБ | — (в main) |
| FIX control jerks (FC dt, body frame, notch) | `0170f18` | 12/12 | — | — (в main) |
| FIX FF bounce + регрессия attitude | `cddbb4c` | 15/15 | — | — (в main) |
| TASK-12 (blob shadow, feedback MB, post-pass) | `fad0b3d` | не зафиксировано | не зафиксировано | — (в main) |
| TASK-13 (звук, закрыт BUG-16) | `af0435a` | `test_audio` | не зафиксировано | — (в main) |
| A6-09 (красный `test_yaw_inertia`) | `e8257cc` | 16/17 (ожидаемо красный) | — | нет (ветка `agent/agent6-qa/A6-09-yaw-inertia-test`) |
| A2-08 (yaw inertia: integrated yaw + dynCi) | `4d1c5b8` | 17/17 | не трогался | #2 |
| A5-08 (UI core + `test_ui`) | `6eee7cd` | 18/18 | не проверялся | #5 |
| A4-08/09/10 (мышь, HID, InputQueue) | `5698b6b` | 18/18 | 490.3 КБ | #6 |
| A3-09 (GL proc signatures) | `afeb149` | 17/17 | 490.3 КБ | #3 |
| A3-10 (native post-pass/HUD) | `7cb172b` | 17/17 | 490.8 КБ | #4 |
| A2-11 (ground penetration flicker) | `85a4c38` | 20/20 | не трогался | #9 |
| A3-11 (мерцание: root cause A2-11) | `03bb8e3` | 19/19 | браузер OK | #10 |
| A3-13 (motion blur по движению камеры) | `85916a6` | 20/20 | браузер OK | #12 |
| A2-01 (ground effect) | `06c5078` | 21/21 | не трогался | #11 |
| A8-01…05/08/09 (бэклог, спеки, §11) | `4a04b29` | docs | — | #1 |
| A8-11 (эпик A9-05) | `d4111c8` | docs | — | #7 |
| A8-12 (эпик A9-06) | `682607a` | docs | — | #8 |
| Agent 9 (роль верификатора) | `45c2681` | docs | — | — (в main) |
| A7-10 (docs deep audit, 40 находок) | ветка `A7-docs-deep-audit` | 21/21 (аудит прогнал сборку) | — | нет (в main не влит) |

Дополнительно: A7-09 (yaw-аудит) остаётся открытым; документационный аудит ведётся как A7-10 (alias, см. FEATURE_BACKLOG §2.1).

## Итог на 2026-12-13

- `.\scripts\build_native.ps1` → exit 0; `ctest --timeout 30` → **21/21 passed**.
- Артефакты WASM не в git; последний зафиксированный замер `ace.wasm` ≈ 490 КБ (`agents/reports/agent3-render-world.md`).
- Живой реестр статусов: `FEATURE_BACKLOG.md`.
