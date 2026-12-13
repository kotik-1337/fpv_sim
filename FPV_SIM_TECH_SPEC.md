# ТЕХНИЧЕСКОЕ ЗАДАНИЕ (ТЗ) — FPV-симулятор «ACE»

**Версия:** 1.0 (**ревизия r2**, 2026-12-13)
**Дата:** 2026-12-12 (r1) → 2026-12-13 (r2)
**Статус:** ЗАФИКСИРОВАНО. Требования проекта; при расхождении с фактом действует иерархия источников ниже.
**Назначение:** пошаговая, однозначная спецификация для разработки игры с помощью нейросетей (OpenCode / Claude / GPT-агент).

**Иерархия источников истины (единая для всех документов):**
1. **код + тесты** — фактическое поведение;
2. **`FEATURE_BACKLOG.md`** — живой реестр статусов, приоритетов и гейтов;
3. **этот ТЗ** — требования; зафиксированные отклонения помечены `ОТКЛОНЕНИЕ`/`{ADDENDUM}`;
4. **`HANDOFF.md`** — короткий снимок состояния;
5. **`agents/reports/*`** и `audit/*` — история.

Требование важнее факта только если отклонение не зафиксировано; при зафиксированном отклонении факт важнее.

**Стадия проекта (на 2026-12-13, main `85916a6`):**
**Поздний PHASE 0 (MVP формально не принят) + параллельно разрешённые пользователем пост-MVP эпики A9-xx; гейт L-17 остаётся для TASK-17…20 и требует явного подтверждения пользователя.**

**Сопутствующие документы (обязательно к прочтению):**
- `HANDOFF.md` — текущее состояние, что сделано, что осталось, как собирать;
- `FEATURE_BACKLOG.md` — живой реестр статусов, приоритетов и гейтов;
- `audit/2026-12-13_01-18-10/report.md` — **исторический** технический аудит (18 багов, P0–P3; снимок на 01:18 2026-12-13, часть уже исправлена);
- `agents/README.md` — мультиагентная стратегия: 12 ролей/подролей (1–9 + 3a/3b/3c мира) с зонами ответственности и пулами задач.

**Журнал ревизий:**

| Ревизия | Дата | Изменения |
|---|---|---|
| r1 | 2026-12-12 | Первая версия ТЗ. |
| r2 | 2026-12-13 | FC 1 кГц синхронизирован с физикой (L-05); `DroneProfile` разрешён как TASK-14a (отклонение); статусы задач §11; процедурная генерация мира `.kkrieger`-style (§6.7/§6.8); 9 агентов; иерархия источников. Живой реестр — `FEATURE_BACKLOG.md`. |

---

## 0. КАК ИСПОЛЬЗОВАТЬ ЭТОТ ДОКУМЕНТ АГЕНТУ

Прочитай **весь** файл перед написанием любого кода. Затем работай строго по §11 «ДЕКОМПОЗИЦИЯ ЗАДАЧ».

### 0.1. Обязательные правила поведения агента

1. **Не изобретай константы.** Все числа берутся из §2. Если число отсутствует — остановись, задай вопрос, затем добавь в §2 с пометкой `{ADDENDUM}`.
2. **Не пересматривай архитектуру.** Решения в §1 помечены `🔒 LOCKED`. Если кажется, что лучше по-другому — зафиксируй предложение в `PROPOSALS.md`, но продолжай по ТЗ.
3. **Одна задача = один цикл.** Для каждого `TASK-NN`: прочитай → реализуй → напиши тесты → запусти → обнови `IMPLEMENTATION_LOG.md` → только потом следующая задача.
4. **Ноль аллокаций в кадре.** В hot path запрещены `new`, `malloc`, `std::vector::push_back`, `std::string`, `printf`, исключения.
5. **Не добавляй зависимости** без явного разрешения пользователя. Разрешены: SDL2, libc/libm, Emscripten SDK. Всё остальное — только свой код.
6. **Старые файлы вне репозитория.** Папка `C:\Users\Kot\Documents\FERRIT\fuck-landing\` (`index.html`, `main.js`, `styles.css`, `_backup_pre_win95/`) находится **вне** этого репозитория. Не копируй её файлы в `fpv_sim/`. Корень репозитория — `C:\Users\Kot\Documents\fpv_sim\`; для веб-страницы уже есть свой `web/shell.html`.
7. **Идентификаторы** — английский язык. **Коммиты** — `Conventional Commits`, префикс ID задачи: `TASK-07: hid: add raw HID polling`.
8. **При расхождении с реальностью** (например, драйвер не доступен) — не выдумывай заглушку, которая «похожа на работу». Пиши честный `return false` + лог и помечай задачу как `BLOCKED` в логе.
9. **Не делай реверс-инжиниринг** коммерческих симуляторов (Velocidrone/Liftoff/Uncrashed). Код Betaflight используется только в соответствии с §1.5.
10. **После каждой задачи** запускай `ctest --output-on-failure` и пиши результат в лог. Тест, который «просто прошёл», но не проверяет число/инвариант — не считается.

### 0.2. Формат отчёта агента после задачи

```markdown
## TASK-07 — 2026-12-12
- Статус: DONE | BLOCKED | PARTIAL
- Файлы: src/platform/hid_win.cpp, include/platform/hid.h
- Тесты: ctest -R hid — 3/3 passed
- Измерения: latency 2.4 мс (Windows, QPC)
- Проблемы: для hidapi требуется admin? — нет, hidapi works в user-mode
- Следующая: TASK-08
```

---

## 1. ЗАФИКСИРОВАННЫЕ РЕШЕНИЯ (LOCKED DECISIONS)

| ID | Решение | Обоснование |
|---|---|---|
| L-01 | **C++14**, без исключений и RTTI | zero-cost абстракции + совместимость с C-кодом Betaflight |
| L-02 | **SDL2 + кастомный OpenGL 2.1 / GLES2 / WebGL1 слой** | Sokol требует GL 3.3+/GLES3/WebGL2 → не проходит требование OpenGL 2.1; raylib избыточен |
| L-03 | **Sokol, raylib, Unity, Unreal, Godot — ЗАПРЕЩЕНЫ** | Размер, GC, latency, контроль draw calls |
| L-04 | **Физика 1000 Гц**, `dt = 0.001` | Требование проекта |
| L-05 | **FC 1000 Гц**, синхронизирован с физикой (ИЗМЕНЕНО с 4000 Гц / 4 подшага) | При 4 подшагах с одним и тем же gyro D/FF давали 4× скачки и дёргания; синхронизация устранила раскачку |
| L-06 | **Semi-implicit (symplectic) Euler** | При dt/τ ≈ 0.08 устойчив, в 4× дешевле RK4 |
| L-07 | **FC-математика из Betaflight (GPL-3.0), изолирована в `/fc`** | Это и есть «душа» реализма; аэродинамику пишем свою |
| L-08 | **SITL не используется как физика** | `src/test/sitl/sitl_harness.py`: "just enough plant … not a physics simulation" |
| L-09 | **PRNG PCG32, один seed на всё** | Детерминизм, replay, кросс-платформенность |
| L-10 | **Процедурка: всё из кода и seed, без внешних ассетов; никакого runtime-raymarching** | Старт < 300 мс. `.kkrieger`-style *генерация контента* (макро-грамматика, heightfield, правила структур, atlas) разрешена с бюджетом (§6.7); raymarching/SDF-рендер в рантайме по-прежнему запрещён |
| L-11 | **Звук — wavetable-синтез, 0 аудио-файлов** | Жёсткий потолок бинарника 20 МБ; MVP-бюджет §8.3: native < 5 МБ, WASM gzip < 3 МБ |
| L-12 | **Motion blur = feedback accumulation + radial blur** | 2 fullscreen quad'а, дешевле velocity-buffer |
| L-13 | **Тени = blob + projected decals + baked AO** | Shadow map только как опция «High» |
| L-14 | **WASM по умолчанию однопоточный** | SharedArrayBuffer требует COOP/COEP → хрупкий деплой |
| L-15 | **Пульт = raw HID (не XInput/DirectInput/SDL Joystick)** | Минимальный input lag |
| L-16 | **Корень репозитория — `C:\Users\Kot\Documents\fpv_sim\`**, файлы старой папки `FERRIT\fuck-landing\` не трогаем | Изоляция от веб-лендинга, всё в одном месте |
| L-17 | **PHASE GATE: смена дронов и настроек — ТОЛЬКО ПОСЛЕ MVP** (задачи TASK-17+) | Сначала валидируемый прототип; конфигуратор без проверенной физики создаёт ложное ощущение реализма |
| L-18 | **PHASE 0: жёстко зашит профиль «5″ race 4S»**, UI выбора дрона отсутствует | Все константы §2 уже соответствуют этому профилю; см. §2.9 |

---

## 2. ЕДИНАЯ ТАБЛИЦА КОНСТАНТ (Single Source of Truth)

> Реализовать как `include/core/constants.h` с `constexpr`. **Запрещено** дублировать числа в .cpp — только ссылка на эти имена.
>
> **PHASE 0 (L-18):** все числа ниже описывают **типичный 5″ гоночный дрон** (профиль `PROFILE_5IN_RACE_4S`, §2.9). Смена дрона/настроек пользователем **запрещена до завершения MVP** (L-17). С TASK-14a эти константы читаются через `DroneProfile`/`physics_params()` (§5.13, отклонение от L-17); 8 классов — после MVP (§6.12).

### 2.1. Время и интегратор

| Имя | Тип | Значение | Примечание |
|---|---|---|---|
| `PHYS_DT` | f32 | `0.001f` | 1 кГц |
| `FC_DT` | f32 | `0.001f` | 1 кГц = `PHYS_DT` (L-05) |
| `FC_RATIO` | u32 | `1` | FC синхронизирован с физикой (L-05) |
| `MAX_CATCHUP_STEPS` | u32 | `100` | защита от spiral of death |
| `MAX_FRAME_DELTA_S` | f32 | `0.1f` | ограничение accumulator |
| `G` | f32 | `9.80665f` | м/с² |
| `AIR_RHO` | f32 | `1.225f` | кг/м³ |

### 2.2. Дрон (5" quad, масса 600 г)

| Имя | Значение | Примечание |
|---|---|---|
| `MASS_KG` | `0.600f` | всего |
| `INERTIA` | `{0.0021f, 0.0024f, 0.0040f}` | кг·м², principal axes |
| `ARM_LENGTH` | `0.115f` | м, центр→мотор |
| `PROP_R` | `0.063f` | м (5") |
| `PROP_BLADES` | `3` | |
| `KT` | `1.36e-6f` | Н·с²/рад², тяга = KT·ω² |
| `KQ_RATIO` | `0.070f` | Kq/Kt → figure of merit ≈ 0.7 |
| `MOTOR_TAU` | `0.012f` | с, постоянная времени мотора |
| `OMEGA_MAX` | `2600.0f` | рад/с при 4S и полном газе |
| `KV` | `2300.0f` | KV мотора |
| `HOVER_THROTTLE_REF` | `0.40f` | эталон для теста TASK-04 |
| `BODY_DRAG_CDA` | `0.035f` | м², лобовое |
| `ANG_DRAG` | `0.0040f` | Н·м·с/рад |

**Проверка согласованности констант (должна выполняться в тесте TASK-04):** при `ω = 0.4·2600 = 1040 рад/с` тяга одного мотора `= 1.36e-6 · 1040² = 1.47 Н`; четырёх = `5.88 Н` = `0.600 кг · 9.80665` ✓.

### 2.3. Батарея (4S LiPo 1300 mAh)

| Имя | Значение |
|---|---|
| `BATT_CELLS` | `4` |
| `BATT_CAP_AH` | `1.3f` |
| `BATT_R0` | `0.030f` Ом (pack) |
| `BATT_R1` | `0.030f` Ом |
| `BATT_C1` | `1.0f` Ф (τ = 30 мс) |
| `BATT_OCV[10]` | `{4.20, 4.10, 4.02, 3.94, 3.86, 3.78, 3.68, 3.56, 3.42, 3.30}` В (SOC 1.0 → 0.0, шаг 0.1) |
| `BATT_CUTOFF_V` | `3.30f` В/ячейка |
| `ESC_EFF` | `0.92f` |

### 2.4. Аэродинамика

| Имя | Значение |
|---|---|
| `CT_TABLE_N` | `32` |
| `J_MIN / J_MAX` | `0.0f / 0.8f` |
| `CT_AT_J0` | `1.0f` (нормировка) |
| `CT_AT_J08` | `0.35f` (контрольная точка) |
| `VRS_K` | `0.35f` |
| `PROPWAKE_DECAY` | `2.0f` |
| `PROPWAKE_RADIAL` | `1.3f` · R |
| `BODY_PANELS` | `6` |
| `PANEL_CDA` | `0.005f` м² |

`{ADDENDUM}` `PANEL_CDA` — эффективная площадь панелей корпуса для downwash (TASK-05).

### 2.5. Коллизии

| Имя | Значение |
|---|---|
| `CELL_SIZE` | `2.0f` м |
| `HASH_BUCKETS` | `4096` |
| `DRONE_SPHERE_R` | `0.030f` м |
| `ARM_SPHERE_R` | `0.022f` м |
| `SPHERE_COUNT` | `6` (1 центр + 4 луча + камера) |
| `RESTITUTION` | `0.25f` |
| `FRICTION_MU` | `0.40f` |
| `MAX_CONTACTS` | `16` |

### 2.6. Трасса и процедурка

| Имя | Значение |
|---|---|
| `DEFAULT_SEED` | `0xC0FFEEu` |
| `GATE_SPACING_MIN/MAX` | `8.0f / 20.0f` м |
| `GATE_TURN_MAX_DEG` | `70.0f` |
| `GATE_H_MIN/MAX` | `1.0f / 6.0f` м |
| `GATE_COUNT` | `100` |
| `OBSTACLE_COUNT` | `400` |
| `OBSTACLE_MIN_DIST` | `2.5f` м |
| `TEX_ATLAS_SIZE` | `1024` |
| `TEX_TILE_SIZE` | `256` |
| `TEX_PADDING` | `4` px |
| `NOISE_OCTAVES` | `4` |
| `MAX_VERTS` | `200000` |

**Генерация мира (`.kkrieger`-style, §6.7) — `{ADDENDUM}` 2026-12-13:**

| Имя | Значение | Примечание |
|---|---|---|
| `WORLD_ARENA_R` | `70.0f` м | текущая арена (`Track::arena_radius`); трасса вписана в неё |
| `TRACK_PATH_R` | `42.0f` м | базовый радиус кольцевой трассы (модуляция ±9 м от seed) |
| `SECTOR_COUNT` | `4` | сектора трассы: палитра/стиль/плотность структур |
| `TERRAIN_CELLS` | `128` | число клеток heightfield на сторону |
| `TERRAIN_CELL_M` | `2.0f` м | размер клетки → span 256 м |
| `TERRAIN_HEIGHT_MAX` | `25.0f` м | амплитуда рельефа (fbm + domain warp) |
| `WORLD_GEN_BUDGET_MS` | `500` | потолок CPU-генерации всего мира (native); к первому кадру (§8.3, < 300 мс) обязательны слои [1], [5], [6]; отдельно `track_generate` — < 15 мс (§8.1) |
| `TEX_TILE_COUNT` | `16` | тайлов в atlas 1024² (4×4 × 256²) |
| `GATE_ARCHETYPES` | `4` | архетипы ворот (`Gate::type`) |
| `OBSTACLE_ARCHETYPES` | `8` | архетипы препятствий (`Obstacle::type`) |

### 2.7. Рендер и звук

| Имя | Значение |
|---|---|
| `TARGET_FRAME_MS` | `14.0f` |
| `RENDER_SCALE_MIN` | `0.70f` |
| `RENDER_SCALE_STEP` | `0.05f` |
| `MAX_DRAW_CALLS` | `40` |
| `MB_KEEP` | `0.35f` |
| `MB_TAPS` | `8` |
| `MB_START_SPEED` | `12.0f` м/с |
| `SHADOW_FADE_H` | `4.0f` м |
| `WAVETABLE_SAMPLES` | `256` |
| `WAVETABLE_MIPS` | `4` |
| `HARMONICS` | `8` |
| `AUDIO_RATE` | `44100` |
| `MAX_AUDIO_VOICES` | `4` |

### 2.8. Ввод

| Имя | Значение |
|---|---|
| `HID_VID` | `0x1209` |
| `HID_PID` | `0x4F54` |
| `HID_REPORT_SIZE` | `64` |
| `HID_QUEUES` | `8` |
| `RC_MIN / RC_MID / RC_MAX` | `1000 / 1500 / 2000` |
| `INPUT_LATENCY_BUDGET_MS` | `3.0` |
| `GAMEPAD_POLL_HZ` | `250` (fallback) |
| `RC_MODE` | **Mode 2** (левый стик THR/YAW, правый PITCH/ROLL) |

**FC defaults (ресерч BF 4.5, 2026-12-13):** PID stock `45/80/40 F120`, `47/84/46 F125`,
`45/80/0 F120`; Actual rates — 70°/с в центре, 670°/с на полном стике; gyro LPF 100 Гц,
DTERM LPF 110 Гц; dynamic notch по 3-й гармонике каждого винта; ARM=Space, DISARM=Space,
dynamic idle ≈1500 RPM. Реализовано в TASK-07a.

**Порядок каналов `StickSample.ch[]` зафиксирован по CRSF/EdgeTX classic:**
`CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw`. Эмулятор (TASK-08a), реальный HID (TASK-14)
и WebHID обязаны отдавать именно этот порядок — `make_fc_input()` в `loop.cpp` мапит его
в `FCInput.rc[0..3]` без перестановок.

### 2.9. PHASE 0 — зашитый профиль «типичный 5″ гоночный дрон»

> **Почему именно он:** это самый распространённый класс FPV-гонок; по нему больше всего эталонных blackbox-логов и стендовых измерений, значит его проще всего валидировать против реальности. Все числа §2.1–2.8 уже согласованы с этим профилем.

**Референсный дрон (профиль `PROFILE_5IN_RACE_4S`, id=0):**

| Параметр | Значение | Комментарий / источник |
|---|---|---|
| Класс | 5-inch racing quad | Гонки / фристайл |
| Статор моторов | **2207**, 4 шт. | Стандарт для 5″ (X-TeamRC 2026, Oscar Liang) |
| KV | **2300–2800 @ 4S** (принято 2300, см. §2.2) | 1600–2100 @ 6S (ChinaDrone guide) |
| Масса мотора | 32–35 г × 4 | 2207, ~2660 мм³ статора |
| Max thrust мотора | **~1180 г @ 4S + 5″ винт** | Спецификация Eachine Wizard X220 V2 (2207 2550KV) |
| Винт | **5″**, шаг 4.3–5.0″, 3 лопасти | 5×4.3×3 / 5×5 — типичный выбор (UAVModel guide) |
| Батарея | **4S 1300–1500 mAh**, ~155 г | Наша модель: 4S, 1.3 Ah, R0=30 мОм |
| Взлётная масса (AUW) | **550–650 г** (принято 600 г) | Совпадает с `MASS_KG=0.600` |
| Суммарная max тяга | 4 × ~1180 г ≈ 4.7 кг | Наша модель: 3.76 кг @ 14.8V → 6.3:1 |
| Thrust-to-weight | **5–8:1** | Стендовые данные; у нас 6.3:1 |
| ESC | 30–45 A, BLHeli_32 / BLHeli_S, DShot600 | |
| Полётный контроллер | F4/F7, MPU6000/ICM42688 | Источник PID-математики — Betaflight 4.x |
| Размах по диагонали | ~220 мм (мотор-мотор) | `ARM_LENGTH = 0.115 м` |
| Макс. скорость | 120–140 км/ч | Ориентир для motion blur (TASK-12) |
| Ховер-газ | 30–45% (принято 40%) | Совпадает с `HOVER_THROTTLE_REF=0.40` |

**Ограничения PHASE 0 (проверяются в TASK-15/16a):**
- ❌ Никакого меню выбора дрона / винтов / KV / АКБ / полезной нагрузки.
- ❌ Никаких JSON/INI-профилей на диске (все ресурсы должны быть procedure-generated/inline).
- ✅ `DroneProfile` **существует с TASK-14a** как основа `physics_params()` — это **ОТКЛОНЕНИЕ** от L-17, одобренное 2026-12-13 (см. §5.13). Запрет относится только к UI выбора дрона и к расширению на 8 классов (§6.12, TASK-17+).
- ✅ В HUD можно показывать **только** телеметрию текущего профиля.

---

## 3. СТРУКТУРА РЕПОЗИТОРИЯ

> Раздел разделён на **фактическую** структуру (что реально лежит в git на 2026-12-13, `85916a6`) и **целевую** (после MVP). Целевые файлы не создавать до соответствующей задачи.
> Фактический список генерируется командой `git ls-files include src tests scripts web | sort`.

### 3.1. Фактическая структура (на 2026-12-13)

```
fpv_sim/  (= C:\Users\Kot\Documents\fpv_sim\)   ← КОРЕНЬ РЕПОЗИТОРИЯ, здесь работаем

    CMakeLists.txt  toolchain-emscripten.cmake
    README.md  HANDOFF.md  IMPLEMENTATION_LOG.md  FEATURE_BACKLOG.md
    PROPOSALS.md  BLOCKED.md  FPV_SIM_TECH_SPEC.md
    agents/  audit/  docs/features/  .opencode/
    include/
        audio/{synth,wavetable}.h
        config/drone_profile.h            ← TASK-14a (ОТКЛОНЕНИЕ от L-17, §5.13)
        core/{arena,assert,constants,log,math,platform,ringbuf,rng,timer,types}.h
        fc/{dshot,fc_api,fc_config,filters,mixer,pid,rc_curves}.h
        physics/{aero,battery,collision,motor,params,physics,world_query}.h
        platform/{hid,input_emulator,input_queue,mouse}.h
        render/{gfx,hud,scene}.h
        sim/{autotune,loop,stepper}.h
        ui/ui.h
        world/{texture_gen,track}.h
    src/
        audio/{synth,wavetable}.cpp
        config/drone_profile.cpp
        core/{arena,log,rng}.cpp
        fc/{dshot,fc_bridge,fc_config,filters,mixer,pid,rc_curves}.cpp
        physics/{aero,battery,collision,motor,params,rigidbody}.cpp
        platform/{hid_crsf,hid_fallback,hid_win,input_emulator,mouse_sdl,timer_wasm,timer_win,window_sdl}.cpp
        render/{gfx_gl,hud,scene}.cpp
        sim/{autotune,loop,main,stepper}.cpp
        ui/ui.cpp
        world/{texture_gen,track_gen}.cpp
    tests/             ← 21 ctest-таргета (2026-12-13), golden-вектора в vectors.h
    scripts/           ← build_native/build_wasm/build_all/build_linux/serve_wasm
    web/shell.html
```

### 3.2. Целевая структура (после MVP; не создавать до гейта)

```
    include/
        platform/{window,audio_device}.h          ← по мере появления задач
        world/geometry_bake.h
        render/{batch,atlas,shadows,motionblur,post,camera}.h
        sim/{telemetry,replay,input_map}.h
    src/
        platform/{hid_linux,hid_web,audio_sdl,timer_posix}.cpp
        world/geometry_bake.cpp
        render/{batch,atlas,shadows,motionblur,post,camera}.cpp
        sim/{telemetry,replay}.cpp
    shaders/            ← scene.vs/fs, blur.fs, post.fs (инлайн при сборке)
    tools/              ← inline_shaders.py, log_analyzer.py, latency_capture.cpp
    tests/test_render.cpp  tests/test_determinism.cpp
```

---

## 4. СТАНДАРТЫ КОДИРОВАНИЯ

### 4.1. Язык и компиляция

- C++14. `-std=c++14`. **Без** `-fexceptions`, **без** `-frtti`.
- Флаги release (обязательные):
  ```
  -Os -flto -ffunction-sections -fdata-sections
  -fno-exceptions -fno-rtti -fno-threadsafe-statics
  -fno-unwind-tables -fno-asynchronous-unwind-tables
  -ffp-contract=off
  -Wall -Wextra -Werror
  -Wl,--gc-sections -s
  ```
- WASM: `-Oz -msimd128` (с `#ifdef FS_SIMD` fallback), `-s USE_SDL=2`, `-s ALLOW_MEMORY_GROWTH=0`, `-s INITIAL_MEMORY=64MB`, `--closure 1`.

### 4.2. Имена

| Объект | Правило | Пример |
|---|---|---|
| namespace | `fs` (вложенные: `fs::fc`, `fs::phys`) | `namespace fs {` |
| типы | `PascalCase` | `BodyState`, `Rng32` |
| функции | `snake_case` | `v3_normalize()` |
| константы | `UPPER_SNAKE` | `PHYS_DT` |
| chлены structural types | `snake_case`, **без** конструкторов | `Vec3 { f32 x, y, z; }` |
| макросы | `FS_` префикс | `FS_ASSERT()` |

### 4.3. Типы (строго)

- `f32 = float`, `f64 = double`, `u8/u16/u32/u64`, `i8/i16/i32/i64` из `<cstdint>`.
- `f64` **разрешён только** в `accumulator` главного цикла. В остальном hot path — `f32`.
- Все POD-структуры должны быть `trivially_copyable` (проверка `static_assert` в `types.h`).
- **Запрещено** в hot path: `std::vector`, `std::string`, `std::function`, `std::map`, `new`, `malloc`, `printf`, `iostream`.
- Разрешено: `std::array`, `static_assert`, `constexpr`, `<cstring>` (`memcpy`), `<cmath>` (только `sqrtf`, `sinf`, `cosf`, `fminf`, `fmaxf`, `fabsf`).

### 4.4. Память

- Один `Arena` на старт, размером 8 МБ, `reset()` раз в кадр для временных структур.
- Snapshot'ы физики — `alignas(64)` (исключение false sharing на Core 2 Duo).
- SPSC-очереди — `alignas(64)` head/tail.

### 4.5. Логи и ошибки

- `FS_LOG(LEVEL, fmt, ...)` → в debug пишет в stderr, в release компилируется в `((void)0)`.
- `FS_ASSERT(cond)` → в release `((void)0)`; в debug abort с файлом/строкой.
- Возврат ошибки — `bool` или `enum class Err`, **никогда** исключения.

### 4.6. Заголовки GPL

Каждый файл в `src/fc/` и `include/fc/` (кроме `fc_api.h`, который должен быть нейтральным C ABI) начинается с:

```cpp
/* ЧАСТЬ ЭТОГО ФАЙЛА ПРОИЗВЕДЕНА ИЗ БЕТАFLIGHT (https://github.com/betaflight/betaflight),
 * LICENSE: GPL-3.0-or-later. Изменения: адаптация под симулятор.
 * НЕ ИСПОЛЬЗОВАТЬ ЭТОТ ФАЙЛ ВНЕ МОДУЛЯ /fc БЕЗ СОГЛАСОВАНИЯ (см. ТЗ §1.5). */
```

---

## 5. ПРОТОКОЛЫ И ИНТЕРФЕЙСЫ (точные сигнатуры)

> Агент обязан реализовать **именно эти** сигнатуры. Изменение сигнатуры = нарушение ТЗ.

### 5.1. `include/core/types.h`

```cpp
#pragma once
#include <cstdint>
namespace fs {
using f32=float; using f64=double;
using u8=uint8_t; using u16=uint16_t; using u32=uint32_t; using u64=uint64_t;
using i8=int8_t;  using i16=int16_t;  using i32=int32_t;  using i64=int64_t;

struct Vec3 { f32 x, y, z; };          // aggregate, trivial
struct Quat { f32 w, x, y, z; };       // w-first
struct Mat3 { f32 m[9]; };             // row-major
struct Mat4 { f32 m[16]; };            // column-major (GL)

constexpr f32 PI = 3.14159265359f;
constexpr f32 DEG2RAD = PI / 180.0f;
static_assert(sizeof(Vec3)==12 && sizeof(Quat)==16, "POD layout");
}
```

### 5.2. `include/core/math.h`

```cpp
Vec3 v3_add(Vec3 a, Vec3 b);
Vec3 v3_sub(Vec3 a, Vec3 b);
Vec3 v3_scale(Vec3 a, f32 s);
f32  v3_dot(Vec3 a, Vec3 b);
Vec3 v3_cross(Vec3 a, Vec3 b);
f32  v3_len2(Vec3 a);
Vec3 v3_norm(Vec3 a);            // безопасный: при len²<1e-12 возвращает {0,0,0}
Quat q_mul(Quat a, Quat b);
Quat q_norm(Quat q);
Quat q_axis_angle(Vec3 axis, f32 rad);
Vec3 q_rotate(Quat q, Vec3 v);
Mat3 q_to_mat3(Quat q);
Mat4 q_to_mat4(Quat q, Vec3 t, f32 scale);
f32 lerp(f32 a, f32 b, f32 t);
f32 clampf(f32 v, f32 lo, f32 hi);
```

### 5.3. `include/core/rng.h` — PCG32

```cpp
class Rng32 {
public:
    explicit Rng32(u32 seed);
    u32 next_u32();                    // PCG-XSH-RR
    f32 next_f32();                    // [0,1)
    f32 range(f32 lo, f32 hi);
    i32 range_i(i32 lo, i32 hi);
private:
    u64 state_; u64 inc_;
};
```

### 5.4. `include/core/ringbuf.h`

```cpp
template<class T, u32 N> class Spsc {
public:
    bool push(const T& v);             // false при переполнении
    bool pop(T& out);                  // false если пусто
    u32  size() const;
private:
    alignas(64) T data_[N];
    alignas(64) u32 head_, tail_;
};
```

### 5.5. `include/platform/hid.h`

```cpp
struct StickSample {
    u64  t_us;                         // CLOCK_MONOTONIC / QPC в микросекундах
    i16  ch[8];                        // Raw CRSF-каналы 1000..2000
    u16  buttons;
    u8   seq;
};

class IHid {
public:
    virtual ~IHid() = default;
    virtual bool open() = 0;           // true если устройство найдено
    virtual void close() = 0;
    virtual bool poll(StickSample& out) = 0;  // НЕ блокирует; true если новый репорт
    virtual const char* name() const = 0;
};

IHid* hid_create_native();             // Win/Linux — raw HID
IHid* hid_create_web();                // WASM — WebHID мост
IHid* hid_create_fallback();           // SDL Gamepad API
```

### 5.6. `include/fc/fc_api.h` (C ABI — контракт с Betaflight)

```c
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct FCConfig {
    float p[3], i[3], d[3], f[3];       // PID + feedforward
    float gyro_lpf_hz, dterm_lpf_hz;
    float rates[3];                     // Betaflight rate values
    float rc_expo[3], rc_center[3];
    uint8_t motor_order[4];             // индексы 0..3
    uint8_t props_out;
} FCConfig;

typedef struct FCInput {
    float gyro[3];                      // рад/с, body frame
    float rc[4];                        // -1..1, throttle в [0]
    float vbat;                         // В, pack
    uint32_t tick;
} FCInput;

typedef struct FCOutput {
    float motor[4];                     // 0..1 (DShot normalized)
    float pidsum[3];
    uint16_t flags;                     // bit0=ARMED, bit1=FAILSAFE
} FCOutput;

void  fc_init(const FCConfig* cfg);
void  fc_step(const FCInput* in, FCOutput* out);
void  fc_reset(void);
void  fc_set_pid(const FCConfig* cfg);  // tunable в рантайме
float fc_get_rpm_estimate(uint8_t motor);

#ifdef __cplusplus
}
#endif
```

### 5.7. `include/physics/physics.h`

```cpp
struct MotorState { f32 omega; f32 cmd; f32 current; f32 rpm() const; };
struct BodyState {
    Vec3 p; Quat q; Vec3 v; Vec3 w;
    MotorState motor[4];
    f32 soc, vbat, vpol;
    u64 tick;
};
class IWorldQuery;                     // из world_query.h

void phys_init(const IWorldQuery* world);
void phys_reset(Vec3 spawn, Quat rot);
void phys_step(const FCOutput& fc, f32 dt);
const BodyState& phys_state();
void phys_apply_impulse(Vec3 p_world, Vec3 impulse);
```

### 5.8. `include/physics/world_query.h`

```cpp
struct Hit { bool hit; f32 t; Vec3 point; Vec3 normal; u32 user_id; };
class IWorldQuery {
public:
    virtual ~IWorldQuery() = default;
    virtual bool sphere_sweep(Vec3 from, Vec3 to, f32 radius, Hit& out) const = 0;
    virtual bool closest_point(Vec3 p, Vec3& out, Vec3& normal, u32& id) const = 0;
};
```

### 5.9. `include/world/track.h`

**Фактически (2026-12-13):**

```cpp
struct Gate { Vec3 p; Quat q; u16 type; u16 flags; };   // 32 байта
struct Obstacle { Vec3 p; Quat q; Vec3 half; u16 type; u16 id; };
struct Track {
    Gate gate[100]; u32 gate_count;
    Obstacle obs[400]; u32 obs_count;
    f32 arena_radius;
    u32 seed;
};
bool track_generate(u32 seed, Track& out);
void track_collision(const Track& track, CollisionWorld& world);  // земля + препятствия → triangle soup
```

**Целевое для A9-07 (§6.7)** — поля добавляются **в конец** POD-структуры, существующий код не ломается:

```cpp
struct Sector { Vec3 center; f32 radius; u8 palette; u8 density; u16 style; };
struct Track {
    // ... существующие поля без изменений ...
    Sector sector[SECTOR_COUNT]; u32 sector_count;   // A9-07
    Vec3   spawn; Quat spawn_q;                       // A9-07: старт на трассе
    u32    terrain_origin;                            // A9-07: смещение сетки heightfield
};
bool track_generate(u32 seed, Track& out);            // < 15 мс; трасса + сектора (A9-07)
bool world_generate(u32 seed, Track& out);            // весь мир: < WORLD_GEN_BUDGET_MS (A9-07)
void track_collision(const Track&, CollisionWorld&);  // террейн + структуры запекаются сюда
f32  world_height_at(const Track&, f32 x, f32 z);     // A9-07: высота террейна (тот же шум)
```

### 5.10. `include/render/gfx.h`

> **Замороженный интерфейс** (`agents/README.md`): изменение = major change с уведомлением всех агентов.

**Фактически (2026-12-13):**

```cpp
bool gfx_init(u32 width, u32 height);
void gfx_shutdown();
u32  gfx_vbo(const void* vertices, u32 bytes);
u32  gfx_texture_rgba(const u8* rgba, u32 w, u32 h);
u32  gfx_texture_dynamic(u32 w, u32 h);
void gfx_texture_update(u32 tex, const u8* rgba, u32 w, u32 h);
void gfx_draw(u32 vbo, u32 tex, u32 vertex_count, const Mat4& mvp);
void gfx_clear();
void gfx_depth_test(bool enabled);
void gfx_blend(bool enabled);
void gfx_set_alpha(f32 alpha);
u32  gfx_texture_empty(u32 w, u32 h);
u32  gfx_fbo_create(u32 tex, u32 w, u32 h, bool with_depth);
void gfx_bind_fbo(u32 fbo);
void gfx_bind_screen();
void gfx_post_draw(u32 vbo, u32 tex_cur, u32 tex_prev, f32 keep, f32 speed, const Mat4& mvp);
void gfx_set_motion_vector(f32 du, f32 dv);   // A3-13
constexpr u32 GFX_STRIDE = 11 * sizeof(f32);  // pos3 normal3 uv2 color3
```

**Целевые добавления для A9-07 (атлас и merged static VBO):** существующих `gfx_vbo`/`gfx_texture_rgba`/`gfx_draw` достаточно для одного merged VBO на слой и одного draw call на слой. Нужны только:

```cpp
u32  gfx_texture_rgba_mips(const u8* rgba, u32 w, u32 h);   // ручные мипмапы атласа
void gfx_texture_filter(u32 tex, bool linear, bool repeat); // wrap/filter для атласа
```

### 5.11. `include/audio/synth.h`

```cpp
bool audio_init(u32 sample_rate);
void audio_shutdown();
void audio_set_motors(const f32 rpm[4], const f32 throttle[4], f32 airspeed);
void audio_impact(f32 strength);
u32  audio_underruns();                // должен быть 0
```

### 5.12. `include/sim/loop.h`

```cpp
struct FrameStats {
    f32 physics_ms, fc_ms, render_ms, audio_ms;
    u32 steps, draw_calls, input_lag_us;
    f32 scale;
};
void sim_run();                        // бесконечный цикл до SDL_QUIT
const FrameStats& sim_stats();
```

### 5.13. `include/config/drone_profile.h`

> **ОТКЛОНЕНИЕ (TASK-14a, 2026-12-13):** модуль **существует и используется** как основа `physics_params()` раньше гейта L-17. Это одобрено 2026-12-13. Запрет L-17 относится к **UI выбора дрона** и к расширению на 8 классов (§6.12, TASK-17+), а не к существованию типа.

**Фактически (2026-12-13):**

```cpp
struct DroneProfile {
    char  name[32];
    f32   mass_kg; Vec3 inertia; f32 arm_length;
    f32   prop_diameter_m; u32 prop_blades;
    f32   kt, kq_ratio, motor_tau, omega_max, body_drag_cda, ang_drag, yaw_torque_gain;
    u32   cells; f32 batt_cap_ah, batt_r0, batt_r1, batt_c1, idle_rpm;
    FCConfig fc;
};
DroneProfile drone_profile_default();          // сейчас: один профиль «5in-race-4S»
void       drone_profile_apply(const DroneProfile& p);
const DroneProfile& drone_profile_current();
```

**Целевое (TASK-17+, после MVP):** `drone_profile_validate/derive/hash`, `PROFILES[]` на 8 классов, `PROFILE_COUNT`, `payload_kg`.

---

## 6. ДЕТАЛЬНЫЕ АЛГОРИТМЫ

### 6.1. Главный цикл (TASK-02)

```
last = now()
acc = 0.0 (f64)
while !quit:
    now_us = timer_now_us()
    delta = min((now_us-last)/1e6, MAX_FRAME_DELTA_S)
    last = now_us
    acc += delta                       ← f64 только здесь
    steps = 0
    while acc >= PHYS_DT and steps < MAX_CATCHUP_STEPS:
        sample = input_queue.popNearest(now_us - acc*1e6)  ← ближайшая по timestamp
        fc_step(sample)                                    ← 1 шаг FC на шаг физики (FC_RATIO=1, L-05)
        phys_step(fc_out, PHYS_DT)                         ← semi-implicit Euler
        pub.publish(phys_state())                          ← triple buffer
        acc -= PHYS_DT
        steps++
    if steps == MAX_CATCHUP_STEPS: acc = 0; FS_LOG(WARN, "catchup drop")
    alpha = (f32)(acc / PHYS_DT)
    render_interpolated(prev, cur, alpha)
    audio_update()                                         ← из физики, НЕ из рендера
    swap(); poll_window_events()
```

**Интерполяция:** только `p`, `q` (slerp), `w` — линейно; `motor` и `battery` — не интерполировать (телеметрия берёт последний snapshot).

### 6.2. Semi-implicit Euler (TASK-03)

```
a = (ΣF_thrust + F_drag + F_gravity) / MASS_KG
v = v + a*dt
ω = ω + I⁻¹·(M_total - ω×(I·ω))*dt      // M_total = Σ(r_i × T_i·n_i) + ΣQ_i + M_drag
p = p + v*dt
q = normalize(q + 0.5·q⊗(0,ω)·dt)
```

`I⁻¹` — диагональная, в body frame. `ω×(Iω)` считаем в body frame — затем `q` переводит в world.

### 6.3. Мотор и батарея (TASK-04)

```
// мотор (2 субшага при τ < 5 мс; у нас τ=12 мс → 1 шаг)
omega_cmd = cmd * OMEGA_MAX * (vbat / (BATT_CELLS*4.2f))  // просадка снижает ω_max
omega += (omega_cmd - omega) / MOTOR_TAU * dt
current_i = (KQ_RATIO*KT*omega²) / (KV * omega_cmd * ESC_EFF) + idle_current
I_pack = Σ current_i

// Thevenin
dVpol = (I_pack*BATT_R1 - vpol)/(BATT_R1*BATT_C1)
vpol += dVpol*dt
soc -= I_pack/(3600*BATT_CAP_AH)*dt
ocv  = lerp_table(BATT_OCV, soc)
vbat = ocv - I_pack*BATT_R0 - vpol
```

**Тест:** постоянный ток 10 А в течение 60 с → `soc` уменьшится на `600/(3600·1.3)=0.1282` → `soc≈0.8718` ± 0.002.

### 6.4. Аэродинамика (TASK-05)

```
for each motor i:
    n_i = q_rotate(q, {0,0,1})                // ось винта в world
    v_air = v + ω×r_i + induced_i
    V_ax  = dot(v_air, n_i)
    J     = clamp(V_ax/(omega_i*PROP_R), J_MIN, J_MAX)
    Ct    = lerp_table(CT_TABLE, J)            // 32 узла, Ct(0)=1.0, Ct(0.8)=0.35
    T_i   = KT * omega_i² * Ct
    Q_i   = KQ_RATIO * T_i * PROP_R

// propwash: для каждой точки p_k (6 панелей + 3 других ротора)
d = |p_k - motor_i|; r = проекция на плоскость диска
ind_k += sqrt(T_i/(2·ρ·A)) · (1+(d/PROP_R)²)^(-PROPWAKE_DECAY)
                            · exp(-(r/(1.3·PROP_R))²)

// vortex ring state при снижении в own downwash
v_desc = -dot(v, {0,0,1}) (world up)
if v_desc > 0:
    T_i *= 1 - VRS_K*exp(-pow(v_desc/v_i - 1, 2))

F_drag = -0.5·ρ·BODY_DRAG_CDA·|v|·v
M_drag = -ANG_DRAG·ω·|ω|
```

### 6.5. Коллизии (TASK-06)

```
// Broadphase: spatial hash 2 м, 4096 buckets, open addressing
for sphere in 6:
    cells = aabb_cells(sphere swept AABB)
    for cell in cells:
        for candidate in bucket[hash(cell)&(BUCKETS-1)]:
            if !aabb_overlap: continue
            // Narrowphase: swept sphere vs triangle (Möller–Trumbore + radius offset)
            if sphere_sweep(from, to, r, hit) && hit.t < best.t: best = hit

// Response: нормальный импульс + трение + угловая поправка
j = -(1+e)·dot(rel_v, n) / (1/m + dot(n, I⁻¹·(r×n)×r))
apply Impulse(j·n) + friction impulse
```

`IWorldQuery::sphere_sweep` реализуется в `collision.cpp` через `Track` → triangle soup. Список треугольников запекается в `Track` при генерации (см. TASK-09).

### 6.6. Betaflight-совместимый FC (TASK-07)

```
rcCommand[0..3] = apply_rc_curves(raw)          // expo + rates, БЕЗ двойного expo в HID!
error = targetRate - gyro
pid = P*error + I*∫error + D*d(error)/dt + F*feedforward(rc)
dterm → Biquad LPF (dterm_lpf_hz)
gyro → Biquad LPF (gyro_lpf_hz)
iterm clamp + antiwindup
mix: motor[i] = throttle + Σ(pid[k]*mix[k][i])   // порядок из motor_order
motor[i] = clamp(motor[i], 0, 1)
```

**Критично:** драйвер HID отдаёт **сырые** каналы 1000..2000. Expo/rates применяются **только здесь**, один раз.

### 6.7. Процедурная генерация мира (`.kkrieger`-style) (TASK-09/10, A9-07)

> **Принцип:** весь мир — трасса, террейн, структуры, декорации, текстуры, коллизии и статический VBO — генерируется из **кода и одного seed**. **Никаких внешних ассетов** (моделей, PNG, аудио). Один и тот же seed + код = бит-в-бит одинаковый мир на Win/Linux/WASM.
> **Спека эпика:** `docs/features/world-generation.md`. **Реестр:** `FEATURE_BACKLOG.md` → A9-07 (подзадачи A3-16…A3-19, A6-15, A9-07a).
>
> **Запрещено:** «простой noise без структуры» (плоский fbm-рельеф, случайно разбросанные кубы, шумная текстура без материала) — из-за этого карта выглядит уродливо. Каждый слой обязан иметь структуру: грамматику, архетип, правило размещения или палитру.

#### 6.7.1. Пайплайн (порядок обязателен)

```
seed ──► [1] макро-грамматика трассы ──► spline, секторы
              │
              ├──► [2] heightfield-террейн (fbm + domain warp + сглаживание)
              │
              ├──► [3] структуры: ворота/препятствия по правилам и архетипам
              │
              ├──► [4] декорации (по секторам и палитре)
              │
              ├──► [5] процедурный texture atlas
              │
              └──► [6] запекание: collision triangle soup + merged static VBO
```

Все слои читают **один** seed, но каждый слой получает собственный детерминированный substream:
`Rng32 rng(hash(seed, layer_id))` (PCG32, §5.3) — добавление слоя не меняет результат предыдущих.

#### 6.7.2. [1] Макро-грамматика трассы

- Сплайн: замкнутая кривая через контрольные точки вокруг центра арены `WORLD_ARENA_R = 70 м`.
  Фактически сейчас: кольцо `TRACK_PATH_R = 42 ± 9 м` с синусоидальной модуляцией от seed (`track_gen.cpp`).
  Целевое: Catmull-Rom по точкам секторов.
- Грамматика: `track := sector+`, `sector := {start | sweeper | chicane | elevation}`.
  Каждый сектор получает: центр, радиус влияния, палитру, плотность структур, стиль ворот (`SECTOR_COUNT = 4`).
- Ворота ставятся вдоль сплайна с шагом `GATE_SPACING_MIN..MAX`, поворот ≤ `GATE_TURN_MAX_DEG`,
  высота `GATE_H_MIN..MAX`; каждый ворот достижим (граф связности).

#### 6.7.3. [2] Heightfield-террейн

```
for z,x in 0..TERRAIN_CELLS:
    p = (x,z) * TERRAIN_CELL_M
    w = domain_warp(p, fbm(p*0.013, NOISE_OCTAVES) * 4 м)      // искажение координат
    h = fbm(w*0.006, NOISE_OCTAVES)                              // крупные формы
    h = h*0.75 + ridged(w*0.02, 3)*0.25                          // хребты
    h = blend(track_flat_h(p), h, distance_to_track(p))          // у трассы плоско
    h = box_smooth(h, 5×5)                                       // сглаживание
    grid[x][z] = h * TERRAIN_HEIGHT_MAX
```

- Сглаживание **обязательно** (box/gauss 5×5) — без него грани и «иглы».
- Вокруг трассы высота подрезается, чтобы ворота не стояли в склоне; стартовая площадка плоская.
- Террейн отдаётся в `IWorldQuery` через `CollisionWorld` [6]; `world_height_at(x,z)` интерполирует ту же сетку (bilinear) для размещения объектов.

#### 6.7.4. [3] Структуры: ворота и препятствия по архетипам

- `GATE_ARCHETYPES = 4` (арки/рамы/тоннель/флаги): ширина, высота, толщина, материал. Архетип выбирает **грамматика сектора**, не голый rng.
- `OBSTACLE_ARCHETYPES = 8` (скалы, мачты, ангары, стены, деревья…): jittered grid + Poisson rejection (`OBSTACLE_MIN_DIST = 2.5 м`), масштабы согласованы с дроном (5–30 м), посадка на террейн через `world_height_at`.
- Каждый архетип — функция `mesh_emit(archetype, params, MeshBatch&)` (shape grammar: базовая форма → детали → декор), а не случайный куб.
- Препятствия не перекрывают коридор ворот (зазор ≥ 2 диаметра ворот); ориентация и неотрицательный объём проверяются.

#### 6.7.5. [4] Декорации

- Палитра сектора задаёт цвет/материал (старт — бетон + жёлтая разметка, лесной сектор — земля/деревья).
- Декорации не коллидируют (кроме явно помеченных) и входят в тот же merged static VBO атласного слоя.
- Плотность ограничена бюджетом вершин `MAX_VERTS`; лимит объектов на сектор задаётся в спеке эпика.

#### 6.7.6. [5] Процедурный texture atlas

```
for tile in 0..TEX_TILE_COUNT-1:
    for y,x in TEX_TILE_SIZE²:
        n  = fbm(x/32, y/32, NOISE_OCTAVES)
        w  = worley(x/16, y/16)
        px = material[type](n, w, palette)   // concrete/brick/grass/metal/...
    blit into atlas at (tile%4*256, tile/4*256) with TEX_PADDING
build mipmaps 0..8 вручную (box 2×2)
```

- **Материал, а не шум:** структура (кирпич/трава/металл) задаётся функцией; шум только модулирует.
- Палитра согласована с сектором; никаких внешних PNG. Atlas — POT 1024² (WebGL1), мипмапы обязательны.
- **Бюджет:** < 100 мс на E8400; измерять и записывать в лог.

#### 6.7.7. [6] Запекание коллизий и merged static VBO

- **Collision bake:** каждый слой отдаёт треугольники в `CollisionWorld` (spatial hash 2 м, §6.5): террейн + препятствия + (по флагу) стойки ворот.
- **Static VBO:** все статические меши сливаются в 1 VBO на материал/атлас → 1 draw call на слой; всего ≤ `MAX_DRAW_CALLS = 40` вместе с дроном, HUD и постом.
- Вершина сейчас 44 байта (`pos3 normal3 uv2 color3`); упаковка до 16 байт — A1-02/A3-05.

#### 6.7.8. Бюджеты и детерминизм

| Метрика | Цель |
|---|---|
| `world_generate` (все слои) | < `WORLD_GEN_BUDGET_MS` = 500 мс native |
| `track_generate` (слой 1) | < 15 мс |
| atlas [5] | < 100 мс |
| Старт до первого кадра (§8.3) | < 300 мс: к первому кадру обязательны [1] + [5] + [6]; если [2]–[4] не влезают в остаток бюджета, они строятся с прогрессом после первого кадра (не блокируют старт) |
| Память | RAM < 80 МБ (§8.3), временные данные — в 8 МБ Arena (§4.4) |
| Draw calls | ≤ `MAX_DRAW_CALLS` = 40 |
| Детерминизм | `hash(world_generate(seed))` одинаков на Win/Linux/WASM; повторный вызов = бит-в-бит |

#### 6.7.9. Приёмка

- Обновлённый `test_track`: детерминизм (два вызова → одинаковый хэш), `gate_count == GATE_COUNT`, `obs_count == OBSTACLE_COUNT`, все координаты конечны (нет NaN/Inf), коллизии: `sphere_sweep` попадает в террейн и в каждое препятствие, спавн на поверхности.
- Скриншоты native + WASM, FPS ≥ 60 (scale 0.75) на целевом железе.
- Отчёт в `IMPLEMENTATION_LOG.md` с числами: время генерации, draw calls, FPS.

### 6.8. Текстуры (в составе §6.7)

> Раздел объединён с §6.7: см. §6.7.6 «Процедурный texture atlas». Бюджет < 100 мс на E8400 сохраняется. MVP-состояние TASK-10: один тайл 256²; atlas 1024² и мипмапы → A3-18.

### 6.9. Синтез звука (TASK-13)

```
f0 = rpm/60 * PROP_BLADES
phase += f0/AUDIO_RATE; phase = fract(phase)
a[k] = 1/pow(k,1.3), k=1..HARMONICS
wave = Σ a[k]*sin(2π*k*phase)
sample = wave * mip_select(f0) + turbulence_lpf(noise)*throttle
sample *= 1 + 0.15*sin(2π*f0*phase)       // prop chop
mix 4 voices → soft clip → ring buffer → SDL_QueueAudio
```

### 6.10. Рендер-пайплайн (TASK-11/12)

```
begin:
  bind FBO[cur] (RGBA8, w*scale × h*scale), clear
  draw static batch (1 call), gates batch (1), drone (1), shadows (1)
end:
  fullscreen quad → default FB:
    c = mix(tex(FBO[prev]), tex(FBO[cur]), MB_KEEP)
    if speed > MB_START_SPEED: c += radial_blur(tex(FBO[cur]), 8 taps, edge-weighted)
    c = vignette(c) + chromatic_aberration(c) + film_grain(c)
  swap(FBO[cur], FBO[prev])

dynamic scale: if frame_ms > TARGET_FRAME_MS: scale -= RENDER_SCALE_STEP (min 0.70)
               if frame_ms < TARGET_FRAME_MS-2 for 2s: scale += step (max 1.0)
```

### 6.11. Опрос пульта (TASK-14)

```
Windows:
  hid_open(VID,PID,NULL) → hid_set_nonblocking(FALSE)
  поток: hid_read(rep, 64) → t=QueryPerformanceCounter()
         rep[0..7] = 16-bit LE (инверсия: value = 2048 - raw)
         queue.push({t, ch[8], buttons, seq++})
Linux:
  open("/dev/hidrawN") → read(fd, buf, 64), ioctl(fd, EVIOCGRAB, 1)
  t=clock_gettime(CLOCK_MONOTONIC); та же раскладка
WASM:
  navigator.hid.requestDevice({filters:[{vendorId:0x1209,productId:0x4F54}]})  // по жесту!
  device.addEventListener('inputreport', e => {
      const u8 = new Uint8Array(e.data.buffer);
      Module._fs_hid_push(e.timeStamp*1000, ptr_copy(u8), u8.length);  // EM_JS → SPSC
  });
fallback: SDL_GameControllerUpdate() @250 Гц, маппинг осей в 1000..2000
```

**Инверсия осей** взята из `EdgeTX/radio/src/usb_joystick.cpp`: `value = 2048 - value`. драйвер отдаёт **сырые** каналы — expo/rates применяет только FC (§6.6).

### 6.12. Конфигуратор дронов — ТОЛЬКО ПОСЛЕ MVP (TASK-17+)

> **PHASE GATE (L-17).** Раздел описывает целевую архитектуру (8 классов, payload/CG, редактор), которая **не подлежит реализации в PHASE 0**. База `DroneProfile` уже реализована в TASK-14a (одобренное отклонение, §5.13) и работает с `PROFILE_5IN_RACE_4S` (§2.9). Расширение конфигуратора без подтверждения MVP = нарушение гейта.

**Цель:** заменить «размазанные» константы §2 на один агрегат `DroneProfile`, от 75-мм вупа до 15-дюймового heavy-lift, с полезной нагрузкой, массой, инерцией, АКБ и PID-настройками.

```cpp
struct DroneProfile {
    char    name[24];
    u32     id;
    f32     prop_diameter_m;   // 0.065 … 0.381  (65 мм … 15")
    f32     prop_pitch_m;      // = D*(0.45…0.90)
    u8      prop_blades;       // 2…6
    u8      motor_count;       // 4 (по умолчанию)
    f32     motor_kv;          // 300 … 25000
    f32     motor_tau_s;       // 0.002 … 0.10
    f32     arm_length_m;      // ≈ 1.8 * prop_r
    f32     frame_mass_kg;     // рама + FC + ESC + камера + VTX
    f32     payload_kg;        // 0 … 3.0, смещает CG и массу
    u8      cells;             // 1S … 6S (с запасом до 12S)
    f32     batt_cap_ah;       // 0.15 … 8.0
    FCConfig fc;               // PID/filters/rates — из §5.6
};
```

**Производные величины (вычисляются, не хранятся):**

```
prop_r      = prop_diameter_m / 2
A           = π * prop_r²
KT          = KT_REF * (prop_r/PROP_R)^4 * (prop_blades/3)     // kt = Ct·ρ·π·R⁴
OMEGA_MAX   = motor_kv * (cells*3.7f) * (2π/60) * 0.75         // 0.75 — load efficiency
MOTOR_TAU   = MOTOR_TAU_REF * (prop_r/PROP_R)^2.5
MASS_KG     = frame_mass_kg + 4*motor_mass_est + batt_mass_est + payload_kg
Izz         = MASS_KG * arm_length_m² * 0.50
Ixx = Iyy   = MASS_KG * arm_length_m² * 0.28
BATT_R0     = BATT_R0_REF * (cells/4)^1.5 * (1.3f/batt_cap_ah)
BODY_DRAG_CDA = BODY_DRAG_CDA_REF * (prop_diameter_m/(2*PROP_R))²
PID_scale   = sqrt(Izz/Izz_REF) * sqrt(KT_REF/KT)              // грубая оценка, валидировать blackbox'ом
```

**Классы дронов (ориентиры для TASK-17, требуют валидации):**

| Класс | Винт | Моторы | АКБ | AUW | KV | Комментарий |
|---|---|---|---|---|---|---|
| Whoop 65 | 65 мм, 4 лоп. | 0803 brushless | 1S 300 mAh | 35–45 г | 16000–25000 | Самый малый; `τ≈2 мс` → 2 подшага мотора |
| **Whoop 75** | 75 мм, 4 лоп. | 0803 / 1103 | 1S 450 mAh | 50–70 г | 12000–16000 | Требуемый пользователем минимум |
| 2" | 2", 3 лоп. | 1104 | 2S 450 mAh | 100–150 г | 6000–8000 | |
| 3" | 3", 3 лоп. | 1404 | 3S/4S 650 mAh | 200–250 г | 3000–4500 | |
| **5" race** | 5", 3 лоп. | 2207 | 4S 1300 mAh | 550–650 г | 2300–2800 | **PHASE 0 — единственный доступный** |
| 7" | 7", 3 лоп. | 2807 | 6S 1300–1800 | 900–1100 г | 1300–1700 | Long-range |
| 10" | 10", 3–4 лоп. | 4210 | 6S/12S 5000 | 3–5 кг | 400–700 |Payload 1–2 кг |
| 15" | 15", 3–4 лоп. | 5015 / 6020 | 12S/24S 10000+ | 8–15 кг | 200–400 |Payload 2–3 кг; нужен пересмотр `dt` коллизий |

**Правила TASK-17+:**

1. `DroneProfile` создаётся **только** через `drone_profile_validate()` — при выходе за диапазоны или T/W вне `[1.5; 12]` вернуть `false`, дрон не запускать.
2. Переключение профиля = **полный `phys_reset()` + `fc_reset()`**; нельзя «подменять» параметры на лету (иначе нарушится детерминизм).
3. Seed replay и include хэш профиля: `replay_key = {seed, profile_hash, input_timeline}`.
4. Профили хранятся **в коде** как `static const DroneProfile PROFILES[]` — никаких внешних JSON/INI (бюджет 20 МБ, требование §0.1 п.5).
5. UI-редактор профиля (TASK-19) показывает производные величины и **предупреждает**, если T/W > 12 или hover-gas вне `[0.2; 0.7]`.
6. Для 65–75 мм обязательны **2 подшага мотора** (τ≈2 мс против dt=1 мс) — уже предусмотрено §6.3.
7. Для 15" проверить корректность коллизий: при 20 м/с и dt=1 мс — 2 см/шаг, swept-тест (§6.5) сохраняется.

---

## 7. СБОРКА

### 7.1. `CMakeLists.txt`

> Актуальный файл — в корне репозитория (`CMakeLists.txt`, состояние на `85916a6`). Дублировать листинг в ТЗ запрещено, чтобы не было дрейфа документа и кода.
> Ключевые факты: SDL2 ищется в локальном `.sdk/SDL2-2.32.10` (`FS_WITH_SDL2`, `NO_DEFAULT_PATH`, при отсутствии — `FATAL_ERROR`); на Windows линкуются `hid setupapi` (A4-09); `file(GLOB_RECURSE … CONFIGURE_DEPENDS)`; WASM-таргет собирается с `-sUSE_SDL=2`, `-sALLOW_MEMORY_GROWTH=0`, `-sINITIAL_MEMORY=64MB` и `web/shell.html`.

### 7.2. Команды

Основной путь — скрипты (сами находят тулчейн):

```powershell
.\scripts\build_native.ps1     # configure + build + ctest --timeout 30
.\scripts\build_wasm.ps1       # Emscripten + копирование в web/
.\scripts\build_all.ps1        # оба таргета
```

Ручной путь:

```bash
cd fpv_sim
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure

# WASM
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-emscripten.cmake
cmake --build build-wasm -j2
# итог: build-wasm/ace.js + ace.wasm + index.html <= 3 МБ gzip (совпадает с §8.3)
```

---

## 8. ПЛАН ТЕСТИРОВАНИЯ

### 8.1. Юнит-тесты (обязательные проверки)

> Колонка «Статус» — фактическое состояние на 2026-12-13 (`85916a6`, ctest 21/21). Ожидания, которые разошлись с кодом, исправлены по факту; отклонения зафиксированы в `IMPLEMENTATION_LOG.md`.

| Тест | Проверка | Ожидаемый результат | Статус |
|---|---|---|---|
| `test_core::pcg32` | 5 первых `next_u32()` для seed=1 | golden-вектор из `tests/vectors.h` | DONE |
| `test_core::vec` | `q_rotate(q_axis_angle(z,π/2), {1,0,0})` | `{0,1,0}` ± 1e-6 | DONE |
| `test_physics::hover` | 0.4 газа 5 с, PID enable | фактически: модуль `v_z` < 0.35 м/с и модуль `p_z` < 0.30 м (исходный порог модуля `a_z` < 0.15 недостижим — отклонение зафиксировано в логе TASK-04) | DONE (отклонение) |
| `test_battery_motor::motor_tau` | cmd 0→1, замерить время до 63% | `0.012 с ± 0.001` | DONE |
| `test_battery_motor::battery` | 10 А · 60 с | `soc = 0.8718 ± 0.002` | DONE |
| `test_collision::no_tunnel` | шар r=0.03, v=30 м/с, тонкая стена | detected, прострела нет (`hit.t` нормирован в [0,1]) | DONE |
| `test_aero::symm` | одинаковый gas на 4 мотора | `w.x=w.y=0`, `p.x=p.y=0` ± 1e-4 | DONE |
| `test_fc::rate_curve` | стик 0.5, expo=0 | `rcCommand = rate·0.5` ± 1e-5 | DONE |
| `test_fc::mixer` | pid={1,0,0}, throttle=0.5 | веса по `motor_order`, сумма = 2.0 | DONE |
| `test_track::seed` | seed=0xC0FFEE | `gate_count=100`, `obs_count=400`, детерминизм | DONE |
| `test_track::time` | `track_generate` на E8400 | < 15 мс | DONE |
| `test_determinism` | seed+input → 10000 тиков | FNV-1a хэш `BodyState` совпадает на Win/Linux/WASM | DONE как функция внутри `tests/test_physics.cpp` (отдельного ctest-таргета нет) |
| `test_render::calls` | 100 гейтов + 400 препятствий | `gfx_draw_calls() <= 40` | TODO (A6-06/A7-03) |
| `test_hid::latency` | записать QPC в репорт и в phys_step | p99 ≤ 3.0 мс | TODO (A6-11): `test_hid` есть, задержка не измеряется |
| `test_profile::single_profile` | активен ровно один профиль `5in-race-4S`; UI выбора дрона нет | `drone_profile_current().name == "5in-race-4S"` | TODO (A6-02). **Заменяет** `test_profile::phase0` |
| `test_profile::default` | `5in-race-4S`: KT/mass/TW | `KT=1.36e-6`, `mass=0.600`, `TW≈6.3` | TODO (A6-02) |
| `test_profile::derive` (TASK-17+) | 75 мм → 15" монотонность KT и ω_max | KT растёт ∝ R⁴, ω_max падает ∝ 1/D | TODO (PHASE 2) |
| `test_profile::validate` (TASK-17+) | payload 3 кг на 75-мм вупе | `false`, T/W вне диапазона | TODO (PHASE 2) |

> **`test_profile::phase0` (grep `DroneProfile` → 0) — OBSOLETE с TASK-14a:** модуль существует по одобренному отклонению (§5.13). Снят, заменён на `test_profile::single_profile`.

### 8.2. Интеграционные тесты

1. **SITL-сравнение:** подать одинаковый `gyro`/`rc` в наш `fc_step` и в Betaflight SITL; сравнить `pidsum` и `motor` — расхождение < 3%.
2. **Blackbox-replay:** записанный лог реального полёта прогнать через симулятор; сравнить траекторию (RMSE позиции < 1.5 м за 30 с).
3. **Replay-детерминизм:** `seed + input_timeline` → бит-в-бит одинаковый финальный хэш на всех ОС.

### 8.3. Приёмочные тесты (Definition of Done проекта)

- [ ] 60+ FPS на Core 2 Duo E8400 @ 3.0 ГКц + GeForce 8600 GT, 1280×720, scale 0.75
- [ ] 1000 физических тиков/с, отклонение < 0.1%
- [ ] RAM < 80 МБ, бинарник < 5 МБ (WASM gzip < 3 МБ)
  > Иерархия бюджетов размера: **жёсткий потолок 20 МБ** (L-11) → **MVP-приёмка: native < 5 МБ, WASM gzip < 3 МБ** (§8.3). Проверять по MVP-бюджету; 20 МБ — только аварийный предел.
- [ ] Старт до первого кадра < 300 мс
- [ ] Задержка пульт→физика p99 ≤ 3 мс
- [ ] `ctest` — 100% passed
- [ ] WASM-сборка запускается в Chrome; fallback Gamepad работает в Firefox
- [ ] Никаких аудио/текстурных файлов в репозитории

---

## 9. РИСКИ И МИТИГАЦИИ

| Риск | Митигация |
|---|---|
| GPL-заражение Betaflight | Изоляция в `/fc`, C ABI `fc_api.h`, план clean-room замены (см. PROPOSALS.md) |
| Sokol Raylib «проще» | Запрещено L-02/L-03; при желании — в PROPOSALS.md |
| GL 2.1 нет texture arrays | At atlas 1024² + padding 4 px |
| 1 кГц + 4 кГц не укладываются | SIMD, zero-alloc, dynamic resolution, опционально 2-й поток |
| WebHID только Chrome/Edge/Opera | Gamepad API fallback + явный UI-текст |
| WebHID требует user gesture | Кнопка «Подключить пульт» |
| COOP/COEP для SAB | WASM по умолчанию однопоточный (L-14) |
| `.kkrieger`-style долгий старт | Многослойный CPU-bake с бюджетом < 500 мс (§6.7); замер по слоям; никакого runtime-raymarching |
| Дребезг/инверсия осей EdgeTX | `value = 2048 - value` в драйвере (из `usb_joystick.cpp`) |

---

## 10. ГЛОССАРИЙ

| Термин | Значение |
|---|---|
| FC | Flight Controller — полётный контроллер (PID, фильтры, mixer) |
| ESC / DShot | Регулятор моторов / цифровой протокол управления |
| PID | Пропорционально-интегрально-дифференциальный регулятор |
| DTERM | Дифференциальная составляющая PID |
| FF | Feedforward — упреждающая составляющая по стику |
| BEMT | Blade Element Momentum Theory — модель винта |
| VRS | Vortex Ring State — провал тяги при снижении в own downwash |
| Propwash | Индуцированный поток от винтов |
| SITL | Software-in-the-Loop — Betaflight без железа |
| blackbox | Лог полёта Betaflight |
| HID / WebHID | USB Human Interface Device / браузерный API к нему |
| SPSC | Single-Producer Single-Consumer (очередь) |
| SoA | Structure of Arrays — data-oriented раскладка |
| FBO | Framebuffer Object — render target |
| motion blur | Размытие в движении |
| golden vector | Эталонное число, зафиксированное в тесте |
| DroneProfile | Агрегат параметров дрона (винт/мотор/масса/АКБ/PID); существует с TASK-14a (отклонение), 8 классов и редактор — после MVP |
| Whoop | Ультралёгкий дрон с пропеллерами 65–85 мм и защитой винтов |
| AUW | All-Up Weight — взлётная масса с АКБ и полезной нагрузкой |
| T/W | Thrust-to-Weight — отношение максимальной тяги к весу |
| Payload | Полезная нагрузка (камера, релей, груз), влияет на массу и CG |
| Phase gate | Жёсткая точка в DAG: следующая задача не начинается раньше подтверждённого MVP |

---

## 11. ДЕКОМПОЗИЦИЯ ЗАДАЧ (DAG)

> Порядок строгий. Начинать задачу можно только когда все `deps` имеют статус DONE.

### Матрица статусов (2026-12-13)

> **Живой реестр статусов и приоритетов: `FEATURE_BACKLOG.md`.** Эта матрица фиксирует только DAG `TASK-00…20` и исторический прогресс; задачи `A9-xx` ведутся в бэклоге.
> Источник: `IMPLEMENTATION_LOG.md`, `HANDOFF.md`, git-история. Подробности и остатки — `FEATURE_BACKLOG.md`, спеки эпиков — `docs/features/`.
> Статусы: **DONE** — DoD выполнен; **PARTIAL** — база работает, есть остаток; **TODO** — не начато; **BLOCKED** — гейт/внешняя причина.

| Блок | Задачи | Статус |
|---|---|---|
| Core, цикл, WASM-каркас | TASK-00, 01, 02, 02b | DONE |
| Физика | TASK-03, 04, 05, 06 | DONE |
| FC | TASK-07, 07a, 07b | DONE |
| Интеграция + эмулятор пульта | TASK-08, 08a | DONE |
| Мир и рендер | TASK-09, 11, 11a | DONE |
| Текстуры | TASK-10 | DONE (MVP: один тайл; atlas → A3-07) |
| Пост-обработка | TASK-12 | PARTIAL (blob shadow, feedback MB, post-pass; decals/AO/radial/dynamic res → A3-01..03) |
| Звук | TASK-13 | DONE (WebAudio/CPU → A5-04/05) |
| Профиль дрона | TASK-14a | DONE (раньше гейта L-17, отклонение зафиксировано) |
| Реальный пульт | TASK-14 | PARTIAL (Windows HID/CRSF/queue: A4-09/A4-10; Linux/WebHID/интеграция → A4-02/A4-03/A4-05) → A9-03 |
| HUD/телеметрия/replay | TASK-15 | PARTIAL (HUD и телеметрия готовы; replay, live PID-tune, lap timer) |
| WASM и приёмка | TASK-16 | PARTIAL (WASM работает; чекбоксы §8.3 не все) |
| PHASE 2 | TASK-17…20 | BLOCKED (L-17: нужно подтверждение MVP) |

### TASK-00 — Инициализация репозитория
- **Статус:** DONE (2026-12-12)
- **deps:** —
- **inputs:** этот файл
- **outputs:** `fpv_sim/` с каталогами §3, `CMakeLists.txt`, `README.md`, `IMPLEMENTATION_LOG.md`, `PROPOSALS.md`, `BLOCKED.md`
- **инструкции:** создать структуру; CMake по §7.1; `README.md` с командами сборки; пустые лог-файлы с шапкой.
- **DoD:** `cmake -S . -B build && cmake --build build` собирает пустой `main.cpp`; `ctest` показывает 0 тестов без ошибки.

### TASK-01 — Core: типы, математика, PRNG, ringbuf, arena, log
- **Статус:** DONE (2026-12-12; golden-вектора PCG32 в `tests/vectors.h`)
- **deps:** TASK-00
- **outputs:** `include/core/*`, `src/core/*`, `tests/test_core.cpp`, `tests/vectors.h`
- **инструкции:** реализовать §5.1–5.5 и §4.2–4.5. Сгенерировать golden-вектора PCG32 (seed=1, 5 чисел) и закоммитить. `static_assert` на trivially_copyable.
- **тесты:** `test_core` — 8 проверок из §8.1.
- **DoD:** `ctest -R test_core` — passed; никаких `new/malloc` в `src/core` (проверить grep).

### TASK-02 — Главный цикл и таймеры
- **Статус:** DONE (2026-12-12; native + WASM-таймеры; TASK-02b — WASM shell)
- **deps:** TASK-01
- **outputs:** `src/sim/main.cpp`, `src/sim/loop.cpp`, `include/sim/loop.h`, `platform/timer_*.cpp`, `platform/window_sdl.cpp`
- **инструкции:** §6.1. SDL2 окно 1280×720, GL 2.1 контекст (`SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2)`, minor=1). Временный рендер — `glClearColor` + swap. Accumulator — `f64`.
- **тесты:** счётчик тиков за 10 с = 10000 ± 10.
- **DoD:** окно открывается, FPS в заголовке, лог тиков совпадает.

### TASK-03 — Rigid body + semi-implicit Euler
- **Статус:** DONE (2026-12-12; допуск free fall ослаблен до 1 см — зафиксировано в IMPLEMENTATION_LOG)
- **deps:** TASK-02
- **outputs:** `physics/rigidbody.cpp`, `physics/physics.h`, `tests/test_physics.cpp`
- **инструкции:** §5.7, §6.2. Пока без аэро — только гравитация + заглушка тяги.
- **тесты:** free fall: `p.z(t) = p0.z - 0.5·g·t²` ± 1e-3 за 1 с.
- **DoD:** `ctest -R test_physics` — passed.

### TASK-04 — Мотор + батарея (просадка АКБ)
- **Статус:** DONE (2026-12-12; `test_battery_motor`, hover 0.40)
- **deps:** TASK-03
- **outputs:** `physics/motor.cpp`, `physics/battery.cpp`, `include/physics/{motor,battery}.h`
- **инструкции:** §6.3. Таблица OCV интерполируется линейно. `rpm()` = `omega·60/(2π)`.
- **тесты:** `motor_tau`, `battery` (из §8.1), согласованность KT/hover (§2.2).
- **DoD:** все три теста passed; в лог записать `hover throttle = 0.40`.

### TASK-05 — Аэродинамика (BEMT-lite, propwash, VRS)
- **Статус:** DONE (2026-12-12; `test_aero`)
- **deps:** TASK-04
- **outputs:** `physics/aero.cpp`, `include/physics/aero.h`
- **инструкции:** §6.4. Таблица `CT[32]` генерируется из `Ct(J)=1-(1-0.35)·J/0.8` (линейно) либо заменяется на измеренную — зафиксировать в комментарии. 6 панелей корпуса.
- **тесты:** hover тест (§8.1), symm тест, VRS: при `v_desc = v_i` тяга падает на `VRS_K` ± 0.02.
- **DoD:** `|a_z| < 0.15` на 5-й секунде ховера; propwash влияет на соседний ротор (эффект асимметрии тяги).

### TASK-06 — Коллизии
- **Статус:** DONE (2026-12-12; `test_collision`, spatial hash)
- **deps:** TASK-03, TASK-05
- **outputs:** `physics/collision.cpp`, `include/physics/{collision,world_query}.h`
- **инструкции:** §6.5. Spatial hash 4096 bucket, open addressing. Swept sphere vs triangle. 6 сфер дрона.
- **тесты:** `no_tunnel`, ответ по нормали, 4 последовательных удара без NaN.
- **DoD:** тесты passed; `FS_ASSERT` на NaN в `BodyState`.

### TASK-07 — FC: Betaflight PID + фильтры + mixer + RC curves
- **Статус:** DONE (2026-12-12; clean-room BF 4.x, GPL-заголовки в `/fc`)
- **deps:** TASK-01, TASK-04
- **outputs:** `include/fc/*`, `src/fc/*`, `tests/test_fc.cpp`
- **инструкции:** §5.6, §6.6. Источник — официальный репозиторий Betaflight (`src/main/flight/pid.c`, `filters.c`, `rc_controls.c`, `mixes.c`), GPL-заголовок. Порядок моторов брать из `motorMixer`, **не хардкодить** `M1=RR…` из SITL-harness без комментария.
- **тесты:** `rate_curve`, `mixer`, сравнение с SITL (§8.2).
- **DoD:** расхождение `pidsum` с SITL < 3%; `ctest -R test_fc` passed.

### TASK-07a — Ресерч BF 4.5 и приведение FC к стоку (2026-12-13)
- **Статус:** DONE (2026-12-13)
- **deps:** TASK-07
- **outputs:** `include/fc/*`, `src/fc/*`, `include/core/constants.h`, `tests/test_fc.cpp`, `tests/test_controls.cpp`
- **инструкции:** Actual rates 70→670°/с, PID stock BF 4.5 с масштабами `BF_*_SCALE`, D по гироскопу, FF по setpoint, `pidSumLimit=500`; dynamic notch 3 оси × 4 мотора; ARM/DISARM на Space; dynamic idle ~1500 RPM
- **тесты:** `fc_actual_rate_dps`, idle/disarm, closed-loop roll (5.86 рад/с против цели 6.46), 11/11
- **DoD:** дёргания при удержании осей устранены; 0 RPM только при DISARM

### TASK-07b — I-term relax + autotune (2026-12-13)
- **Статус:** DONE (2026-12-13; `test_autotune`, P40/I40/D30)
- **deps:** TASK-07a
- **outputs:** `src/fc/pid.cpp`, `src/sim/autotune.cpp`, `include/sim/autotune.h`, `tests/test_autotune.cpp`
- **инструкции:** high-pass setpoint 20 Гц гасит накопление I при быстрых стиках (bounce-back);
  twitch-автотюн по ArduPilot: для каждой оси перебор P/D, метрики overshoot и bounce,
  результат через `fc_set_pid`; F4 — запуск в рантайме
- **DoD:** `test_autotune` ok=1, дефолт P40/I40/D30, перерегулирование ≈1.00, возврат 0

### TASK-14a — Профиль дрона (2026-12-13)
- **Статус:** DONE (2026-12-13; выполнен раньше гейта L-17 как основа physics_params — отклонение зафиксировано)
- **deps:** TASK-04
- **outputs:** `include/config/drone_profile.h`, `src/config/drone_profile.cpp`, `include/physics/params.h`, `src/physics/params.cpp`
- **инструкции:** все физические параметры (масса, инерция, плечо, винт, kt/kq, мотор, АКБ, drag, idle, PID) в одной структуре; физика читает `physics_params()`
- **DoD:** один профиль `5in-race-4S` применяется через `drone_profile_apply()`; база для whoop/7"/15"

### TASK-08 — Интеграция FC + физики (4 кГц → 1 кГц)
- **Статус:** DONE (2026-12-12; фактически FC 1 кГц = физика, отклонение зафиксировано)
- **deps:** TASK-05, TASK-06, TASK-07
- **outputs:** правки `src/sim/loop.cpp`, `tests/test_determinism.cpp`
- **инструкции:** §6.1 — FC синхронизирован с физикой: 1 шаг FC на 1 шаг физики (`FC_RATIO=1`, L-05); gyro из `BodyState::w`; motor → `FCOutput` → физика.
- **тесты:** determinism (10000 тиков, FNV-1a), отсутствие NaN за 60 с полёта.
- **DoD:** хэш стабилен между перезапусками.

### TASK-08a — Эмуляция пульта без «железа» (ДО real HID)
- **Статус:** DONE (2026-12-12; клавиатурный Mode 2, `test_input`)
- **deps:** TASK-08
- **outputs:** `include/platform/hid.h` (+`hid_create_emulator`), `src/platform/input_emulator.cpp`, `tests/test_input.cpp`
- **причина:** реального RadioMaster Pocket на машине нет, а TASK-14 (raw HID) требует его наличия. Без эмулятора нельзя отладить PID/трассу и получить управляемую картинку.
- **инструкции:** SDL-клавиатура → `StickSample {ch[4], buttons}` с плавным рампом (эмуляция стика):
  W/S — pitch, A/D — roll, Q/E — yaw, ↑/↓ — throttle, R — reset. Диапазон 1000…2000, как у EdgeTX. Чистая функция `emulator_axes(keys)` тестируется без окна. Реальный HID (TASK-14) заменяет эмулятор **без изменений FC** — контракт `IHid` уже готов.
- **тесты:** map-таблица направлений, рамп монотонен, clamp 1000..2000, детерминизм.
- **DoD:** дрон управляется с клавиатуры; `TASK-14` остаётся в DAG, но не блокирует разработку.
- **Очередность:** после TASK-08, перед TASK-09 (нужен для лётных тестов трассы).

### TASK-09 — Процедурная трасса
- **Статус:** DONE (2026-12-12; `test_track`, bake внутри `track_gen.cpp`)
- **deps:** TASK-06
- **outputs:** `world/track_gen.cpp`, `world/geometry_bake.cpp`, `include/world/track.h`
- **инструкции:** §6.7. Catmull-Rom, 100 гейтов, 400 препятствий, Poisson rejection. Запечь triangle soup для `IWorldQuery`.
- **тесты:** `seed`, `time` (< 15 мс), все гейты достижимы (граф связности).
- **DoD:** трасса видна как wireframe (временно), коллизии работают.

### TASK-10 — Процедурные текстуры и atlas
- **Статус:** DONE (MVP): один процедурный тайл 256²; atlas 1024² и мипмапы не сделаны → A3-07
- **deps:** TASK-09
- **outputs:** `world/texture_gen.cpp`, `render/atlas.cpp`
- **инструкции:** §6.8. 16 тайлов 256² в atlas 1024², padding 4, ручные мипмапы. Без внешних PNG.
- **тесты:** время генерации < 100 мс; нет bleeding на границах (визуальный + pixel test).
- **DoD:** лог времени генерации < 100 мс.

### TASK-11 — Рендер: батчинг, шейдеры, камера
- **Статус:** DONE (2026-12-12): GL 2.1 Gouraud, 2 draw call'а; вершина 44 байта вместо 16 → A1-02/A3-05
- **deps:** TASK-09, TASK-10
- **outputs:** `render/gfx_gl.cpp`, `render/batch.cpp`, `render/camera.cpp`, `shaders/*`
- **инструкции:** §4.1–4.2, §6.10. GLSL 110 / ES 100, Gouraud, 16-байтные вершины, `ANGLE_instanced_arrays` с fallback.
- **тесты:** `render::calls ≤ 40`, картинка на 8600 GT.
- **DoD:** сцена рисуется; draw calls ≤ 40.

### TASK-11a — Отладочный HUD (сделано вместе с TASK-11)
- **Статус:** DONE (2026-12-12; F1, стики, телеметрия)
- **deps:** TASK-11
- **outputs:** `include/render/hud.h`, `src/render/hud.cpp`, `sim/loop.cpp`, `sim/main.cpp`
- **инструкции:** программный 5×7 шрифт и крестики двух стиков, roll/pitch/yaw (°/с), скорость, высота, Vbat, ток, SOC, RPM; переключение **F1** или `--hud=0`. Слой рисуется текстурой 512×256 на одном quad'е, без внешних шрифтов
- **DoD:** HUD виден, отключается, не влияет на физику/FC

### TASK-12 — Тени, motion blur, пост, динамическое разрешение
- **Статус:** PARTIAL (2026-12-13, `fad0b3d`): blob shadow, feedback motion blur, fullscreen post-pass. Осталось: decals/AO (A3-01), radial/vignette/CA (A3-02), динамическое разрешение (A3-03)
- **deps:** TASK-11
- **outputs:** `render/shadows.cpp`, `render/motionblur.cpp`, `render/post.cpp`
- **инструкции:** §4.3–4.5, §6.10. Blob shadows, projected decals, baked AO; feedback `MB_KEEP=0.35`, 8 radial taps; vignette/CA/grain в одном passive.
- **тесты:** FPS ≥ 60 на целевом железе (или emulation), `scale` не падает ниже 0.70.
- **DoD:** motion blur виден при скорости > 12 м/с, FPS ≥ 60.

### TASK-13 — Синтез звука моторов
- **Статус:** DONE (2026-12-12, `af0435a`): wavetable, wind, impact, SDL 44.1 кГц. Осталось: WebAudio-жест (A5-05), замер CPU (A5-04)
- **deps:** TASK-08
- **outputs:** `audio/*`
- **инструкции:** §6.9. Wavetable 256 sample, 4 mip, 8 harmonics, turbulence, prop chop, wind, impact.
- **тесты:** `audio_underruns()==0`, частота f0 = rpm/60·3 ± 1%.
- **DoD:** звук меняется с RPM; 0 аудио-файлов.

### TASK-14 — Raw HID (Win / Linux / WebHID)
- **Статус:** TODO: реальный HID не реализован; сейчас работает эмулятор TASK-08a. Задача A9-03 (A4-09/A4-10)
- **deps:** TASK-02
- **outputs:** `platform/hid_win.cpp`, `hid_linux.cpp`, `hid_web.cpp`, `hid_fallback_sdl.cpp`, `tests/test_hid.cpp`
- **инструкции:** §6.11, §2.8, §5.5. EdgeTX VID:PID `1209:4F54`, classic: 8 осей / 24 кнопки / 16-bit, инверсия `2048-value`. Win — hidapi в потоке + QPC; Linux — hidraw/evdev + `EVIOCGRAB` + `CLOCK_MONOTONIC`; WASM — `navigator.hid.requestDevice` по жесту, `inputreport` → `EM_JS` → SPSC.
- **тесты:** `latency` p99 ≤ 3 мс, seq monotonic, drop-oldest при переполнении.
- **DoD:** пульт управляет стиками без SDL Joystick; fallback работает.

### TASK-15 — HUD / телеметрия / replay
- **Статус:** PARTIAL: HUD и телеметрия (Vbat/SOC/RPM/скорость/углы) готовы (TASK-11a); replay (`sim/replay.cpp`), live PID-tune и lap timer не сделаны → TASK-15r, A5-12, A3-06
- **deps:** TASK-08, TASK-13, TASK-14
- **outputs:** `sim/telemetry.cpp`, `sim/replay.cpp`, `ui/hud.cpp`
- **инструкции:** HUD: `vbat`, `soc`, `RPM×4`, `speed`, `lap`, `PID tune` (редактирование в реальном времени через `fc_set_pid`). Replay: `seed + timeline` → детерминированный прогон.
- **тесты:** replay-хэш совпадает с оригиналом.
- **DoD:** Просадка АКБ видна в HUD и слышна в звуке.

### TASK-16 — WASM-сборка и финальная оптимизация
- **Статус:** PARTIAL: WASM собирается и работает в браузере; чекбоксы §8.3 закрыты не все (нужны TASK-12/14/15) → TASK-16a
- **deps:** TASK-12, TASK-13, TASK-15
- **outputs:** `toolchain-emscripten.cmake`, WASM-артефакты, финальный лог
- **инструкции:** §7.2. `SIM_THREADS=OFF`. Gamepad fallback. Проверить размеры и RAM.
- **тесты:** приёмочные тесты §8.3.
- **DoD:** **ВСЕ** чекбоксы §8.3 отмечены. **Это и есть граница MVP / PHASE GATE (L-17).**

### ⛔ PHASE 2 — СТАРТ ТОЛЬКО ПОСЛЕ ПОДТВЕРЖДЁННОГО MVP

> **Не начинать TASK-17…20, пока TASK-00…16 не отмечены как DONE и пользователь явно не подтвердил прототип.** Нарушение гейта считается нарушением ТЗ (L-17).

#### TASK-17 — DroneProfile: ядро и 8 классов
- **Статус:** BLOCKED (L-17: нужен подтверждённый MVP). Фундамент TASK-14a уже сделан
- **deps:** TASK-16 + явное подтверждение MVP пользователем
- **outputs:** `include/config/drone_profile.h`, `src/config/drone_profile.cpp`, `tests/test_drone_profile.cpp`
- **инструкции:** §5.13, §6.12. `PROFILES[]` из 8 классов (65 мм … 15"), `drone_profile_validate/derive/hash`. Удалить прямое чтение констант §2 из физики — брать их через `derive`. Тест `test_profile::phase0` уже **OBSOLETE** с TASK-14a (модуль существует по отклонению); вместо него действует `test_profile::single_profile`.
- **тесты:** `test_profile::default`, `derive`, `validate`; детерминизм с profile_hash в replay.
- **DoD:** 75-мм вуп и 15-дюймовый heavylift запускаются и летают; KT ∝ R⁴, ω_max ∝ 1/D.

#### TASK-18 — Полезная нагрузка и центр масс (CG)
- **Статус:** BLOCKED (зависит от TASK-17)
- **deps:** TASK-17
- **outputs:** правки `src/physics/rigidbody.cpp`, `src/physics/aero.cpp`, `src/config/drone_profile.cpp`
- **инструкции:** `payload_kg` добавляется к массе и смещает CG: пересчёт точек приложения тяги `r_i` и инерции. Добавить крепление груза как 7-ю коллизионную сферу (сейчас `SPHERE_COUNT=6`).
- **тесты:** при `payload=0.5 кг` ховер-газ растёт на 20–35%; при смещённом CG появляется постоянный момент, компенсируемый PID.
- **DoD:** груз влияет на физику, звук и телеметрию; нет NaN.

#### TASK-19 — UI-редактор профиля и тюнинг
- **Статус:** BLOCKED (зависит от TASK-18)
- **deps:** TASK-18
- **outputs:** `src/ui/drone_editor.cpp`, правки `src/ui/hud.cpp`
- **инструкции:** выбор из `PROFILES[]`, редактирование KV/диаметра/шага/массы/АКБ/payload/PID. Предупреждения при T/W вне [1.5;12] и hover-gas вне [0.2;0.7]. Применение = `phys_reset()+fc_reset()`, как в §6.12 п.2.
- **тесты:** применение профиля не меняет seed-детерминизм других профилей.
- **DoD:** пользователь может собрать свой дрон; PHASE 0-запрет снят.

#### TASK-20 — Валидация классов по blackbox
- **Статус:** BLOCKED (зависит от TASK-19)
- **deps:** TASK-19
- **outputs:** `tests/data/README.md` (только описание sources, без бинарников), отчёт в `IMPLEMENTATION_LOG.md`
- **инструкции:** для 5", 7", 10", 15" найти публичные blackbox-логи/стендовые thrust-тесты, сравнить `pidsum`, `motor`, hover-gas. Зафиксировать отклонения и скорректировать `PID_scale`/`KT` в профилях.
- **DoD:** для каждого класса расхождение < 10% (5" — < 3% по уже существующему SITL-тесту).

---

## 12. ЧЕК-ЛИСТ АГЕНТА ПЕРЕД КАЖДЫМ КОММИТОМ

```
[ ] Я прочитал(а) весь FPV_SIM_TECH_SPEC.md
[ ] Я работаю строго в рамках текущей задачи и её deps
[ ] Константы взяты из §2, не придуманы
[ ] Нет новых зависимостей
[ ] Нет malloc/new в hot path (grep проверен)
[ ] Нет исключений и RTTI
[ ] GPL-заголовки в /fc на месте
[ ] Тесты написаны и запущены (ctest)
[ ] IMPLEMENTATION_LOG.md обновлён по формату §0.2
[ ] Существующие index.html/main.js/styles.css/_backup_pre_win95/ не тронуты
[ ] Коммит имеет вид TASK-NN: scope: description
```

---

## ПРИЛОЖЕНИЕ A — ИСТОЧНИКИ ДЛЯ АГЕНТА (проверены 2026-12-12)

- Sokol бэкенды (GL 3.3 / GLES3 / WebGL2 — **не GL 2.1**): https://github.com/floooh/sokol
- SITL «just enough plant, not a physics simulation»: https://github.com/betaflight/betaflight/blob/master/src/test/sitl/sitl_harness.py
- Betaflight SITL docs: https://betaflight.com/docs/development/SITL
- EdgeTX USB Joystick (VID:PID 1209:4F54, 8 axes, 24 buttons): https://manual.edgetx.org/edgetx-how-to/joystick-mapping-information-for-game-developers
- EdgeTX `usb_joystick.cpp` (инверсия 2048-value): https://github.com/EdgeTX/edgetx/blob/main/radio/src/usb_joystick.cpp
- WebHID (Chrome/Edge/Opera, secure context, user gesture): https://developer.mozilla.org/en-US/docs/Web/API/WebHID_API
- raylib rlgl (GL 1.1/2.1/ES2 — для справки, не используется): https://github.com/raysan5/raylib
- Сравнение реализма симуляторов (Velocidrone > Uncrashed > Liftoff): https://fpvcraft.com/5-best-fpv-drone-simulators
- 5" моторы 2207, KV 2300–2800 @4S / 1600–2100 @6S: https://chinadrone.com/guides/how-to-build-5-inch-fpv-drone
- 2207 = 32–35 г, ~2660 мм³ статора: https://x-teamrc.com/the-complete-guide-to-5-inch-fpv-drone-motors-selection-tuning-and-maintenance-2026
- 2207 2550KV, max thrust 1180 г @4S + 5" винт: https://eachine.com/Eachine-Wizard-X220-V2-5-Inch-4S-FPV-Racing-Drone-PNP-FOXEER-Arrow-Micro-Pro-Cam-F405-DJI-DUAL-BEC-V1-FPV-Drone-p-2259.html
- Выбор KV и шага винта 4.3–5.0": https://oscarliang.com/motors/ , https://blog.uavmodel.com/fpv-drone-motor-sizing-guide-thrust-to-weight-ratios-kv-and-stator-size-explained/

---

## ПРИЛОЖЕНИЕ K — ЛОКАЦИИ И ТРАССЫ 2.0 (A9-09)

> **Спека:** `docs/features/world-locations.md`. **Реестр:** `FEATURE_BACKLOG.md` → A9-09. **Ресерч:** `audit/2026-12-13_19-16-46/track-design-research.md` (A7-11). **Гейт приёмки:** `G-LOCATIONS`.

Эпик A9-09 расширяет §6.7 от одного архетипа мира до системы локаций и трасс:

- **DSL `.loc`** — текстовый рецепт (не бинарный ассет): `schema`, `seed`, `archetype`, `terrain`, `palette`, `lighting`, `kit`, `zone`, `rule`, `anchor`, `route`, `constraints`. Валидация с `файл:строка`, версия схемы, детерминированный хэш `FNV1a(schema, seed, location, generator_version, rule_set_hash)`, hot reload в dev; в WASM встроен в бинарь. Бинарных ассетов нет (L-10).
- **Три архетипа:** `open` (heightfield + ridge), `garage` (уровни/плиты), `stadium` (чаша/поле/трибуны) — разные `terrain mode`, `kit`, `lighting` и обязательные hero-элементы.
- **Таксономия ворот v2** (13 типов: square, championship, hex, ring, arch, lite whoop, micro, dive, launch, flags, start/finish, ladder/tower/double, invisible checkpoint) с классами размеров MultiGP и кодированием `type = arch | class<<4 | variant<<8` (POD `Gate` не меняется).
- **Детекция прохождения:** swept-сегмент → знак расстояния до плоскости ворот → интерполяция точки → маска проёма → направление → порядок → cooldown 250 мс; лап-таймер и сплиты.
- **Индикация:** FSM LOCKED/NEXT/PASSED/WRONG/FINISH; NEXT зелёный с правильной стороны и красный с обратной; подсветка хит-зоны только у NEXT; ping/buzz; HUD.
- **Правила красоты:** каждый проп из правила с якорем и маской (zone/grid/bay/ridge/cluster/…), иерархия hero/supporting/filler 1-3-9, негативное пространство, палитра сектора; случайный равномерный скаттер запрещён.
- **Приёмка:** скриншоты 3 миров, каталога ворот и индикации native+WASM, FPS ≥ 60 (scale 0.75), golden-хэши стабильны; бюджеты §6.7.8 сохраняются.

> **Практический гайд по DSL `.loc`:** `docs/locations/loc-dsl-guide.md` (A8-16) — грамматика v1, поля/дефолты, каталог ошибок, рецепты и чек-лист.

---

**Конец ТЗ.** Агент начинает с `TASK-00` и движется строго по DAG §11. Любые отклонения фиксируются в `PROPOSALS.md`, но не реализуются без апрува пользователя.

**Репозиторий:** `https://github.com/kotik-1337/fpv_sim` (аккаунт GitHub `kotik-1337`). Рабочая директория: `C:\Users\Kot\Documents\fpv_sim\`. PHASE 0 = TASK-00…16 (5″ race 4S, без UI смены дронов). PHASE 2 = TASK-17…20 (конфигуратор), старт только после явного подтверждения MVP.

**Текущая стадия (2026-12-13):** Поздний PHASE 0 (MVP формально не принят) + параллельно разрешённые пользователем пост-MVP эпики A9-xx; гейт L-17 остаётся для TASK-17…20 и требует явного подтверждения пользователя. Живой реестр: `FEATURE_BACKLOG.md`.
