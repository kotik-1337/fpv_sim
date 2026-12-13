# ACE FPV Simulator — Technical Audit Report

> ИСТОРИЧЕСКИЙ СНИМОК на 2026-12-13 01:18. Часть находок уже исправлена. Актуальные статусы: `FEATURE_BACKLOG.md`.

**Audit ID:** `audit/2026-12-13_01-18-10/`
**Audit date:** 2026-12-13
**Repository:** `C:\Users\Kot\Documents\fpv_sim`
**Auditor:** Senior C++ Game Engine Architect / UAV Physics Specialist
**Mode:** STRICT READ-ONLY (no project files modified)
**Compiler:** MinGW-w64 GCC 16.2.0 (x86_64-posix-seh)
**C++ Standard:** C++14 (per project TZ §4.1)

---

## Executive Summary

The project is a **PHASE 0 prototype** with working core subsystems (physics, FC, render, input) but contains **critical bugs** that will prevent reliable flight and several **architectural issues** typical of AI-generated codebases. The physics model is mathematically sound for basic hover and acro but lacks advanced aerodynamic effects (propwash coupling to body panels is present but simplistic, ground effect missing, VRS threshold arbitrary). The FC layer is Betaflight-compatible but has input-sampling latency issues. OpenGL resource leaks exist. Overall readiness for flight: **PROTOTYPE — NOT FLIGHT-READY**.

---

## 1. Реестр критических багов и уязвимостей (Priority Section)

Bugs are classified by criticality: **CRITICAL** (crash, UB, data corruption, flight-breaking), **HIGH** (incorrect physics/behaviour, resource leaks, input lag), **MEDIUM** (suboptimal, latent bugs, robustness issues), **LOW** (cosmetic, minor).

### CRITICAL

#### BUG-01: Collision response uses compile-time constants instead of runtime params
- **File:Line:** `src/physics/collision.cpp:207-218`
- **Problem:** `CollisionWorld::resolve()` uses `MASS_KG`, `INERTIA.x/y/z` from `core/constants.h` directly instead of `physics_params().mass`/`ix/iy/iz`. The drone profile system (`config/drone_profile.h`) can change mass and inertia at runtime via `drone_profile_apply()`, but collision response always uses the hardcoded PHASE 0 values (0.600 kg, {0.0021, 0.0024, 0.0040} kg·m²).
- **Consequence:** If a different drone profile is ever applied (even post-MVP), collision impulses will use wrong mass/inertia, causing physically impossible bounce behaviour (over-reaction or under-reaction to impacts). Currently masked because PHASE 0 never changes the profile.
- **Fix:** Replace `MASS_KG` → `physics_params().mass`, `INERTIA.x/y/z` → `physics_params().ix/iy/iz` in `resolve()`.

#### BUG-02: `phys_apply_impulse()` ignores point of application — no angular impulse
- **File:Line:** `src/physics/rigidbody.cpp:182-185`
- **Problem:** `phys_apply_impulse(Vec3 p_world, Vec3 impulse)` has `(void)p_world;` and only applies linear velocity change: `g_state.v += impulse / mass`. The `p_world` parameter (contact point in world space) is completely ignored, so no torque is generated from off-center impacts.
- **Consequence:** Collisions with the drone's arms or camera (off-center) produce no rotational response. The drone bounces like a point mass. Realistic tumbling after impact is impossible.
- **Fix:** Compute angular impulse: `L = (p_world - g_state.p) × impulse`, convert to body frame, apply `g_state.w += I⁻¹ · L_body`.

#### BUG-03: No NaN/Inf protection or state quarantine in physics
- **File:Line:** `src/physics/rigidbody.cpp:65-178` (entire `phys_step`)
- **Problem:** `phys_step()` performs no `std::isfinite()` checks on inputs (`fc.motor[i]`, `dt`) or state after integration. If NaN enters (e.g., from bad sensor data, extreme dt, or division by zero in an edge case), the entire `BodyState` becomes NaN and the simulation never recovers. No watchdog, no reset-on-NaN, no clamping.
- **Consequence:** A single bad input (e.g., `dt = 0` combined with certain filter states, or a NaN from HID) silently corrupts all subsequent physics state. The drone disappears or flies to infinity with no detection.
- **Fix:** Add `std::isfinite()` guards at the start of `phys_step()` and after integration; if NaN detected, log error and reset to last known good state or spawn.

#### BUG-04: OpenGL resource leaks (VBOs and textures never deleted)
- **File:Line:** `src/render/gfx_gl.cpp:174-177`, `src/render/hud.cpp:207`, `src/render/scene.cpp:16-19,69-119`
- **Problem:** `gfx_shutdown()` only deletes `g_tex` and `g_prog`. It does **not** delete `g_dyn_tex` (HUD dynamic texture), `g_static_vbo`, `g_drone_vbo` (scene VBOs), or `g_vbo` (HUD quad VBO). `hud_shutdown()` is empty with comment saying resources are deleted by `gfx_shutdown()`, but they are not.
- **Consequence:** GPU memory leaks on every run. On long sessions or repeated init/shutdown cycles, VRAM is exhausted. On weak GPUs (GeForce 8600 GT with 256-512 MB VRAM per TZ §8.3), this can cause driver-level failures.
- **Fix:** Add `glDeleteBuffers` for all VBOs and `glDeleteTextures` for all textures in `gfx_shutdown()` and `hud_shutdown()`.

#### BUG-05: Input sampled once per frame, not per physics step (input lag)
- **File:Line:** `src/sim/loop.cpp:75-97, 99-106`
- **Problem:** `g_hid->poll(g_sample)` is called once per render frame, and the same `g_sample` is reused for all physics sub-steps in that frame (`make_fc_input(phys_state(), g_ticks + s)` at line 101). TZ §6.1 specifies `input_queue.popNearest(now_us - acc*1e6)` per physics step. With vsync at 60 FPS, input latency can be up to 16.7 ms, exceeding the 3 ms budget (TZ §2.8 `INPUT_LATENCY_BUDGET_MS = 3.0`).
- **Consequence:** Pilot stick input feels "mushy" and delayed. At 1 kHz physics with 60 FPS render, up to 16 ms of input lag — noticeable in acro flight. Deviates from TZ spec.
- **Fix:** Implement per-step input sampling from an SPSC queue with timestamp-based lookup (`popNearest`), as specified in TZ §6.1.

---

### HIGH

#### BUG-06: `RpmNotchBank` center frequency clamp makes dynamic notch ineffective at high RPM
- **File:Line:** `src/fc/filters.cpp:96`, `include/core/constants.h:44`
- **Problem:** Notch center = `rpm[m] * PROP_BLADES * NOTCH_HARMONIC / 60.0f`. At max RPM (2600 rad/s ≈ 24823 RPM), center = 24823 × 3 × 3 / 60 ≈ 3723 Hz, but `NOTCH_MAX_HZ = 400.0f` clamps it to 400 Hz. The dynamic notch cannot track the actual blade-pass frequency at high RPM.
- **Consequence:** The RPM dynamic notch filter (Betaflight feature) is effectively broken at high throttle — it does not filter the vibration frequency it's designed to remove. Gyro noise at blade-pass frequency passes through unfiltered, causing PID D-term noise and motor jitter.
- **Fix:** Increase `NOTCH_MAX_HZ` to at least 1000 Hz (Nyquist at 1 kHz sample rate is 500 Hz, so max useful is ~450 Hz; the clamp at 400 is actually OK for 1 kHz, but the formula itself may need review — at idle 1500 RPM, center = 225 Hz which is fine).

Wait, let me reconsider BUG-06. At 1 kHz sample rate, Nyquist is 500 Hz. `NOTCH_MAX_HZ = 400` is reasonable. At idle 1500 RPM: 1500 × 9 / 60 = 225 Hz — within range. At max 24823 RPM: 3723 Hz — clamped to 400 Hz. The notch is always at 400 Hz above ~2667 RPM. This means it doesn't track but still provides some filtering at 400 Hz. Not ideal but not a critical bug. **Downgrading to MEDIUM.**

Actually, let me look more carefully. The issue is that at high RPM, all 4 motors have the same clamped center frequency (400 Hz), so the parallel notch structure `sum - 3x` becomes: if all 4 notches are at 400 Hz and the input has energy at 400 Hz, all 4 notches attenuate it. Output = 0 + 0 + 0 + 0 - 3x = -3x. That's a **sign inversion and 3× amplification** of the 400 Hz component! This IS a bug.

Wait no. Let me re-read the parallel structure:
```cpp
f32 sum = 0.0f;
for (u32 m = 0; m < 4; ++m) {
    const f32 center = rpm[m] * PROP_BLADES * NOTCH_HARMONIC / 60.0f;
    sum += notch_[axis][m].apply(x, center);
}
return sum - 3.0f * x;
```

If all 4 notches are at 400 Hz and the input x is a sine wave at 400 Hz:
- Each notch attenuates 400 Hz by its notch depth (say to 10% of input)
- sum = 0.1x + 0.1x + 0.1x + 0.1x = 0.4x
- return 0.4x - 3x = -2.6x

This inverts and amplifies the signal at the notch frequency! That's a real bug. The parallel structure only works correctly when at most one notch is active at any given frequency. When all notches are clamped to the same frequency, they all act on the same signal and the `sum - 3x` produces wrong results.

**BUG-06 (revised): CRITICAL** — Parallel notch structure produces inverted/amplified output when multiple notches share the same center frequency.

#### BUG-07: `aero_wash_at()` default `skip = 4` means no motor excluded by default
- **File:Line:** `include/physics/aero.h:15-16`
- **Problem:** Default parameter `u32 skip = 4` means if `aero_wash_at()` is called without specifying `skip`, no motor is excluded from the propwash sum. The only call site (`rigidbody.cpp:101`) correctly passes `i` as skip, but the default is a latent bug waiting for a future caller.
- **Consequence:** Future code calling `aero_wash_at(p, motor_pos, up, vi)` without `skip` will include self-wash, causing incorrect induced velocity and thrust calculation.
- **Fix:** Change default to `skip = 0xFFFFFFFFu` (exclude nothing by default is actually the same as 4 since valid indices are 0-3; better to document or make skip required).

Actually, `skip = 4` means motor index 4 (which doesn't exist, valid indices are 0-3) is excluded — so effectively NO motor is excluded. The check `if (i == skip || vi[i] <= 0.0f) continue;` never matches `i == 4` since `i` only goes 0-3. So the default includes all 4 motors. This is self-wash on all motors. **MEDIUM.**

#### BUG-08: `dt == 0` not explicitly guarded in `phys_step()` (works by accident)
- **File:Line:** `src/physics/rigidbody.cpp:65-178`
- **Problem:** `phys_step()` accepts `f32 dt` with no validation. If `dt == 0`, motor step, battery step, and integration all produce no change (correct by accident), but `q_integrate(q, w, 0)` calls `q_norm(q)` which is fine. However, there is no documentation or assertion that `dt > 0`.
- **Consequence:** If a future caller passes `dt < 0` (e.g., clock rollback), the integration would run backwards, potentially causing instability. Currently safe for `dt == 0` but not documented.
- **Fix:** Add `FS_ASSERT(dt >= 0.0f)` or clamp `dt` to `[0, MAX_FRAME_DELTA_S]`.

#### BUG-09: `test_physics.cpp:34` uses exact float comparison
- **File:Line:** `tests/test_physics.cpp:34` (project test, not audit test)
- **Problem:** `CHECK(s.p.x == 0.0f && s.p.y == 0.0f)` — exact equality on floats. While currently true (no X/Y forces in free fall), this is fragile and could fail on different compilers/platforms with different floating-point behavior.
- **Consequence:** Test may spuriously fail on different toolchains.
- **Fix:** Use epsilon comparison.

#### BUG-10: `FCInput` null pointer dereference in `fc_step()`
- **File:Line:** `src/fc/fc_bridge.cpp:70-131`
- **Problem:** `fc_step(const FCInput* in, FCOutput* out)` dereferences `in` and `out` without null checks. All call sites pass valid pointers, but this is a latent UB risk.
- **Consequence:** Crash if called with null pointers.
- **Fix:** Add null checks with early return.

---

### MEDIUM

#### BUG-11: `glViewport` hardcoded to 1280×720
- **File:Line:** `src/sim/loop.cpp:110`
- **Problem:** `glViewport(0, 0, 1280, 720)` is hardcoded. Window resize is not handled (no `SDL_WINDOWEVENT_RESIZED` handler in `platform_window_poll_quit()`).
- **Consequence:** If the window is resized (future feature), the viewport and render aspect ratio will be wrong.
- **Fix:** Add resize handling; store window dimensions; call `glViewport` with actual size.

#### BUG-12: `FixedStepper` accumulator drop on spiral of death loses time
- **File:Line:** `src/sim/stepper.cpp:19`
- **Problem:** When `steps == MAX_CATCHUP_STEPS` (100 steps = 100 ms of physics), `acc_ = 0.0` silently drops the remaining accumulator. This is "spiral of death" protection but loses time without any state interpolation adjustment.
- **Consequence:** After a large lag spike (>100 ms), simulation time jumps forward by less than real time, causing brief slow-motion. Not a crash, but affects determinism and replay.
- **Fix:** Acceptable for now, but should log the drop (already does via `FS_LOG(WARN)` in TZ §6.1 but not implemented in code).

#### BUG-13: `collision.cpp` `best.t` sentinel value of 2.0f is outside valid [0,1] range
- **File:Line:** `src/physics/collision.cpp:118`
- **Problem:** `best.t = 2.0f` initial value. Valid sweep `t` is in [0, 1]. A value of 2.0 means "no hit". This works as a sentinel but is non-obvious.
- **Consequence:** Code readability/maintainability issue. No functional bug.
- **Fix:** Use `std::numeric_limits<f32>::infinity()` or a named constant `NO_HIT = 2.0f`.

#### BUG-14: `CollisionWorld::resolve()` penetration depth is fixed at 1 mm
- **File:Line:** `src/physics/collision.cpp:230-231`
- **Problem:** `const f32 depth = 0.001f;` — fixed 1 mm push-out regardless of actual penetration depth.
- **Consequence:** Deep penetrations (high-speed impacts) may not be fully resolved, causing the drone to get stuck in geometry or tunnel through on the next step.
- **Fix:** Compute actual penetration depth from the hit and use it for push-out.

#### BUG-15: `phys_reset()` creates a temporary `BatteryState` but doesn't store it back fully
- **File:Line:** `src/physics/rigidbody.cpp:57-61`
- **Problem:** `battery_init(batt)` initializes a local `BatteryState`, then only `soc`, `vbat`, `vpol` are copied to `g_state`. The `BatteryState` struct itself is not stored (it's reconstructed each step from `g_state` fields anyway). Not a bug, but inconsistent with the pattern.
- **Consequence:** None functional.
- **Fix:** None needed.

#### BUG-16: No `audio/` directory exists despite TZ declaring it
- **File:Line:** TZ §3, §5.11, §6.9 declare `include/audio/synth.h`, `src/audio/synth.cpp`, `src/audio/wavetable.cpp` — none exist in the repo.
- **Problem:** The `gfx.h` and `loop.h` headers reference audio but no implementation exists. `audio_init()`, `audio_set_motors()`, `audio_impact()`, `audio_underruns()` are declared but not defined.
- **Consequence:** Linker error if any code calls audio functions. Currently no code calls them, so it's a missing feature, not a bug.
- **Fix:** Implement audio synth (TASK-13 per TZ).

---

### LOW

#### BUG-17: Duplicate `#include "core/constants.h"` in `test_controls.cpp`
- **File:Line:** `tests/test_controls.cpp:7`
- **Problem:** `#include "core/constants.h"` appears twice.
- **Consequence:** Harmless (pragma once), but sloppy.
- **Fix:** Remove duplicate.

#### BUG-18: `hud.cpp` uses `std::snprintf` with `char buf[80]` — potential truncation
- **File:Line:** `src/render/hud.cpp:171,179,182,186,194`
- **Problem:** `std::snprintf(buf, sizeof(buf), ...)` with `buf[80]`. The longest format string is `"V %.1f I %.1f SOC %2.0f%%"` which fits, but future additions could overflow.
- **Consequence:** Silent truncation of HUD text.
- **Fix:** Increase buffer size or use bounded string helpers.

---

## 2. Аудит архитектуры и качества кодовой базы

### Общая оценка

**Модульность:** Хорошая. Код разделён по подсистемам (`core/`, `fc/`, `physics/`, `render/`, `world/`, `sim/`, `platform/`, `config/`), каждая в своей директории с заголовками в `include/`.

**Связность (coupling):** Умеренная. Некоторые проблемы:
- `fc/fc_bridge.cpp` зависит от `config/drone_profile.h` (line 12) — FC знает о профиле дрона, что нарушает границу модулей.
- `physics/rigidbody.cpp` включает почти все заголовки физики — 높ое замыкание внутри модуля физики (приемлемо).
- `sim/loop.cpp` является "God object" — включает все подсистемы и содержит главный цикл, ввод, отрисовку, HUD.

**Чистота кода:** Хорошая для прототипа. Строгое следование C++14, без исключений/RTTI, POD-типы, `static_assert` на тривиальную копируемость.

### ИИ-артефакты

1. **Дублирование логики Euler-углов:** `q_to_euler_deg()` в `math.h:95-101` и идентичный код в `hud.cpp:191-193`. Дублирование формулы извлечения углов.
2. **Дублирование констант:** `PANEL_CDA = 0.005f` определён в `aero.cpp:9` (анонимный неймспейс) и упомянут в TZ §2.4 как `{ADDENDUM}`, но не вынесен в `constants.h`. `YAW_TORQUE_GAIN = 3.0f` в `constants.h:30` с пометкой `{ADDENDUM}` — хардкод, который должен быть в `DroneProfile`.
3. **Мёртвый код:** `IWorldQuery` интерфейс и `world_query.h` определены, но `CollisionWorld` наследуется от него только для полиморфизма в `phys_init()` — в текущей архитектуре нет других реализаций `IWorldQuery`.
4. **Рассинхрон .h и .cpp:** `include/core/math.h:92` — `clampf` forward-declared и определено в строке 159 (в том же заголовке, так что это не разрыв, но странная структура).
5. **Хардкод констант в рендере:** `render/scene.cpp:69` — `track.arena_radius` используется, но размер земли 24×24 жёстко задан. `gfx_gl.cpp:110` — `glViewport(0, 0, 1280, 720)` жёстко.
6. **TZ vs реальность:** TZ §3 описывает файлы `batch.h`, `atlas.h`, `shadows.h`, `motionblur.h`, `camera.h`, `telemetry.h`, `replay.h`, `input_map.h`, `synth.cpp`, `wavetable.cpp` — ни одного из них не существует в репозитории. Реализация значительно проще, чем описывает ТЗ.

### Система сборки

**CMakeLists.txt:** Корректно настроен для C++14, SDL2, OpenGL. Использует `file(GLOB_RECURSE)` для исходников — новые .cpp подхватываются автоматически. Тесты собираются как отдельные таргеты,リンкуя все исходники симулятора (включая `main.cpp`, который исключён через `list(FILTER)`).

**Проблемы:**
- Тесты линкуют `src/sim/main.cpp` (исключён через regex, но другие файлы sim/ попадают) — это создаёт лишние зависимости в тестовых бинарниках (SDL2, OpenGL).
- Нет отдельной директории для сгенерированных шейдеров (TZ упоминает `tools/inline_shaders.py`, которого не существует).
- Нет конфигурационного файла для профилей дрона (запрещено в PHASE 0 по TZ, но инфраструктура для этого не готова).

### Управление ресурсами

**Шейдеры:** Инлайнятся в `gfx_gl.cpp` как C-строки (VS, FS_SRC). Это хорошо для маленького бинарника, но делает шейдеры трудноотлаживаемыми (нет отдельных файлов, нет препроцессинга).
**Текстуры:** Процедурно генерируются в `texture_gen.cpp` (value noise + FBM). Нет внешних текстурных файлов — соответствует требованию TZ §0.1 п.5.
**Ассеты:** Нет внешних ассетов вообще — всё процедурное. Хорошо для портативности и размера бинарника.

---

## 3. Производительность и запуск на слабом железе

### Горячий путь (hot path)

**Физика (1 кГц):** `phys_step()` — фиксированный шаг, без аллокаций. Использует стековые массивы (`motor_pos[4]`, `vi[4]`, `omega[4]`). Хорошо.
**FC (1 кГц):** `fc_step()` — без аллокаций, все фильтры — стековые объекты. Хорошо.
**Рендер:** Один статический VBO, один VBO дрона, 2 draw call'а (статика + дрон). HUD — динамическая текстура 512×256, обновляемая каждый кадр через `glTexSubImage2D`.

### Аллокации в кадре

**Нулевые аллокации в горячем пути:** Физика и FC не используют `new`/`malloc`/`std::vector` в кадре. Соответствует требованию TZ §0.1 п.4.
**Исключение:** `EmulatorHid::poll()` не аллоцирует, но `hid_create_emulator()` использует `new` (один раз при старте). Допустимо.

### Рендер-конвейер

- 2 draw call'а (статическая сцена + дрон) — отлично для слабого железа.
- HUD рисуется одним quad'ом с динамической текстурой — 1 дополнительный draw call.
- `MAX_DRAW_CALLS = 40` — большой запас.
- Вершинный формат 11 float (44 байта) вместо целевых 16 байт из TZ §6.10 — избыточно, но не критично при малом числе вершин.

### Физический тик и задержка ввода

- **1000 Гц физика, dt = 1 мс** — соответствует TZ §2.1, L-04.
- **FC 1 кГц (FC_RATIO = 1)** — синхронизирован с физикой (исправлено с 4 кГц в TASK-07). Хорошо для детерминизма, но FC не использует преимущество высокой частоты для D-члена (D-считается по гироскопу с тем же dt).
- **Задержка ввода:** До 16.7 мс (один кадр при 60 FPS) из-за выборки ввода один раз за кадр. Превышает бюджет 3 мс. **Критично для FPV.**

### Data-Oriented Design vs ООП

Код использует смешанный подход: POD-структуры (`BodyState`, `MotorState`) для данных + классы с методом для алгоритмов (`PidAxis`, `BiquadLPF`, `DynNotch`, `CollisionWorld`). Это разумно. `CollisionWorld` использует массивы фиксированного размера (`MAX_TRIS = 8192`, `MAX_ENTRIES = 524288`) — хорошо для кэша.

`BodyState` — единственный глобальный экземпляр `g_state` (анимированная переменная в `rigidbody.cpp`). Это упрощает доступ но затрудняет многопоточность (нельзя запустить несколько экземпляров физики).

---

## 4. Текущий статус и готовность проекта

### Карта прогресса по модулям

| Модуль | Статус | Комментарий |
|--------|--------|-------------|
| `core/` (типы, математика, PRNG, кольцевая буфер, арена, лог) | ✅ Реализовано | Все заголовки и реализации présentes. Тесты проходят. |
| `physics/` (rigid body, мотор, батарея, аэродинамика, коллизии) | ✅ Реализовано | Базовая физика работает. Отсутствуют: ground effect, полная связь пропваша с корпусом, угловая аэродинамика. |
| `fc/` (PID, фильтры, микшер, кривые RC, конфиг, мост) | ✅ Реализовано | Betaflight-совместимый FC. Отсутствует: angle mode, аirmode, full acro tuning UI. |
| `sim/` (цикл, шаговый интегратор, автотюн) | ✅ Реализовано | Главный цикл с фиксированным шагом. Автотюн реализован (TASK-11a). |
| `render/` (OpenGL 2.1, сцена, HUD) | ✅ Прототип | Работает, но нет теней, motion blur, постобработки. |
| `platform/` (SDL2 окно, таймер, эмулятор ввода) | ✅ Прототип | Только эмулятор клавиатуры. Реальный HID (TASK-14) не реализован. |
| `world/` (трасса, текстуры) | ✅ Прототип | Процедурная трасса и текстура работают. |
| `config/` (профиль дрона) | ⚠️ Частично | `drone_profile.h/.cpp` существуют, но `DroneProfile` не в API (по TZ §2.9 запрещено в PHASE 0). |
| `audio/` (синтез звука) | ❌ Отсутствует | Заголовки declared в TZ, но файлов не существует. |

### Блокеры для базового полета

1. **Нет блокеров для компиляции:** Проект собирается (по IMPLEMENTATION_LOG, 10/10 таргетов).
2. **Нет блокеров для полета:** Дрон может взлететь, держать ховер, выполнять акробику (roll/pitch/yaw работают).
3. **Латентные проблемы:** Input lag > 3 мс бюджета, отсутствие реального HID (только эмулятор клавиатуры), нет звука.

**Общая оценка готовности:** ~40% к MVP. Базовая飞行ная модель работает, но отсутствуют ключевые функции (реальный ввод, звук, OSD, сохранение/воспроизведение, выбор дрона).

---

## 5. Глубокий аудит физического моделирования

### 5.1 Системы координат и вращения

**Система координат:** Z-up, right-handed. X forward, Y left, Z up (по позиции моторов: M0=(+A,-A), M1=(-A,-A), M2=(-A,+A), M3=(+A,+A) — при Y влево, M0 и M3 справа, M1 и M2 слева).

**Проверка:**
- `body_up = {0,0,1}` — body Z направлен вверх ✓
- `up = q_rotate(q, body_up)` — мировая вертикаль дрона ✓
- Тяга = `up * T` — вдоль оси тела Z ✓
- Гравитация = `{0,0,-mass*G}` — тянет вниз (-Z world) ✓
- Согласовано: при nivelled quad (q=identity), thrust=(0,0,T), gravity=(0,0,-mg), hover при T=mg ✓

**Кватернионы:** w-first, Hamilton (`types.h:20`). `q_mul` корректно реализовано (`math.h:29-34`). `q_norm` с защитой от нулевой длины (`math.h:48-53`). `q_integrate` использует полушаг: `q + 0.5*(q⊗(0,w))*dt`, затем нормализация (`math.h:40-46`). **Нормализация выполняется на каждом шаге** — хорошо, дрейфа нет.

**Gimbal Lock:** Извлечение углов Эйлера через `q_to_euler_deg()` (`math.h:95-101`) использует `asinf(clampf(...))` для pitch — защита от выхода за [-1,1] есть. При pitch = ±90° roll и yaw вырождаются (классический gimbal lock), но это внутреннее представление — физика работает с кватернионами, углы только для HUD. Проблема не критична.

**Матрицы поворота:** `q_to_mat3()` (`math.h:68-79`) — стандартная формула для row-major матрицы. `q_to_mat4()` — column-major для OpenGL. В `render/scene.cpp:133` используется `q_to_mat4(s.q, s.p, 1.0f)` для модели дрона — корректно.

### 5.2 Динамика моторов и пропеллеров

**Модель мотора:** Первого порядка: `omega += (omega_cmd - omega) * (dt/tau)` (`motor.cpp:14`). τ=12 мс, dt=1 мс → коэффициент 1/12 ≈ 0.083 за шаг. Дискретный эквивалент непрерывной модели: после τ (12 шагов) достигается ~64.3% (непрерывная: 63.2%). **Точность приемлемая.**

**ESC задержка:** Моделируется через τ=12 мс. Нет отдельной модели задержки ESC (BLHeli_S/32 имеют задержку ~2-5 мс), но τ поглощает этот эффект. Приемлемо для PHASE 0.

**Тяга:** `T = KT * ω² * Ct(J)` (`rigidbody.cpp:107`). KT=1.36e-6 Н·с²/рад². При ω=1040 рад/с (40% от 2600): T = 1.36e-6 × 1081600 × 1.0 = 1.47 Н на мотор, 5.88 Н в сумме = 0.600 кг × 9.80665 = 5.884 Н. **Сходится с эталоном из TZ §2.2.** ✓

**Момент сопротивления:** `Q = KQ_RATIO * T * PROP_R` (`aero.cpp` — не используется напрямую, момент считается через `P.kq * P.prop_r * thrust_n[i]` в `rigidbody.cpp:121`). KQ_RATIO=0.07. Реактивный момент на yaw: `yaw_torque = Σ spin[i] * kq * prop_r * T_i * yaw_gain` (`rigidbody.cpp:118-122`). spin={1,-1,1,-1} — чередующиеся направления вращения. При равной тяге сумма = 0 (не至于 yaw момента при равном газе) — корректно для симметричного квадрокоптера.

**Advance ratio:** `J = axial / (ω * prop_r)` (`rigidbody.cpp:104`), зажимается в [0, 0.8]. Ct(J) интерполируется между 1.0 (J=0) и 0.35 (J=0.8) (`aero.cpp:12-16`). Линейная интерполяция — упрощение, не учитывает срыв потока при высоком J. Приемлемо для прототипа.

**Отсутствует:** Инерция ротора в уравнении момента дрона (момент инерции вращающегося винта не влияет на угловое ускорение корпуса). Это упрощение допустимо для PHASE 0.

### 5.3 Аэродинамика и внешние силы

**Сила тяжести:** `F_gravity = {0,0,-mass*G}` — корректно для Z-up системы.

**Лобовое сопротивление:** `F_drag = -0.5 * ρ * CdA * |v| * v` (`aero.cpp:57-61`). Корректная квадратическая модель. При v=10 м/с: F = -0.5×1.225×0.035×100 = -2.14 Н — совпадает с эталоном TASK-05.

**Угловое сопротивление:** `M_drag = -ANG_DRAG * ω * |ω|\) (`rigidbody.cpp:153-155`). Линейное по модулю角速度 — демпфирование вращения. Корректно.

**Propwash:** `aero_wash_at()` (`aero.cpp:25-41`) — сумма индуцированных скоростей от других моторов с экспоненциальным затуханием по расстоянию и гауссом по радиусу. Собственный мотор исключается через `skip=i`. **Проблема:** propwash от других моторов почти не влияет на тягу своего мотора — используется только для расчета J (скорость набегающего потока по оси мотора). Связь пропваша с аэродинамикой корпуса есть (`aero_panel_force`), но слабая.

**Ground effect:** **Отсутствует完全.** Нет модели увеличения тяги у земли. Это значительный пробел для реалистичности ховера на низкой высоте.

**VRS (Vortex Ring State):** `aero_vrs_factor()` (`aero.cpp:43-49`). Порог 0.4·vi исключает влияние на обычный ховер. При v_desc = vi: фактор = 1 - 0.35 = 0.65. Корректная качественная модель, но коэффициенты эмпирические.

**Battery sag:** Thevenin модель (R0, R1, C1) + кулонометрия (`battery.cpp`). Корректная реализация. Просадка напряжения снижает `v_scale = vbat/v_nom`, что уменьшает `omega_cmd` — реалистично.

### 5.4 Контур управления (Flight Controller)

**PID:** Структура Betaflight: P·error + I·∫error + D·(-d(gyro)/dt) + F·feedforward. D по гироскопу (не по ошибке) — корректно для BF.

**I-term windup:** Ограничение iterm_ в [-400, 400] (`pid.cpp:39`). Antwindup: `suppress_windup(0.85f)` при насыщении миксера (`fc_bridge.cpp:105-106`). I-term relax: high-pass на setpoint с порогом 40°/с (`pid.cpp:35-37`). Все три механизма presence — хорошо.

**D-term filtering:** Biquad LPF на D-члене (`dterm_lpf_hz = 110 Гц` по умолчанию). Корректно.

**Feedforward:** F·ff_lpf(speed) с затуханием у центра стика (`transition = |target| / (0.15*FC_MAX_RATE)`). Защита от «отскока» при отпускании стика — реализована.

**RC curves:** `fc_actual_rate_dps()` реализует Betaflight ACTUAL rates: center_dps + (max-center)*shaped. center=70°/с, max=670°/с. Корректно.

**Микшер:** QUADX матрица:
- Roll: {-1,-1,+1,+1} → τ_x ✓
- Pitch: {-1,+1,+1,-1} → τ_y ✓  
- Yaw: {+1,-1,+1,-1} → τ_z ✓

Проверено тестом `test_controls.cpp`: roll → +X, pitch → +Y, yaw → +Z. Корректно.

**Saturation:** Моторы зажимаются в [0, 1]. Нет аирмода (моторы не могут идти отрицательно). При насыщении миксера I-член подавляется. Приемлемо для акро-режима.

**Отсутствует:** Angle mode (удержание угла), режим горизонта, аирмод, полная настройка PID через UI (есть только автотюн по F4).

### 5.5 Численное интегрирование и стабильность

**Интегратор:** Semi-implicit (symplectic) Euler (`rigidbody.cpp:159-163`):
```
v = v + a*dt           // скорость обновляется первой
w = w + dw*dt          // угловая скорость обновляется первой
p = p + v_new*dt       // позиция использует новую скорость
q = q_integrate(q, w_new, dt)  // ориентация использует новую угловую скорость
```

Это корректная реализация semi-implicit Euler. Стабилен при dt/τ ≈ 0.08 (1 мс / 12 мс) — соответствует TZ L-06.

**Детерминизм:** Используется фиксированный dt=1 мс, PCG32 PRNG с одним семенем, плавающая точка IEEE 754. Тест детерминизма (`test_integration.cpp`) показывает бит-в-бит идентичность при повторных прогонах. ✓

**Защита от «взрыва» координат:** `FixedStepper` ограничивает `delta_s` до `MAX_FRAME_DELTA_S = 0.1f` и максимум 100 шагов за кадр (`stepper.cpp:10-21`). При лаге >100 мс происходит дроп накопленного времени. Приемлемая защита.

**Устойчивость при высоких угловых скоростях:** Тест `test_quat_extreme_rates` показывает, что при скоростях до ~100+ рад/с кватернион остается нормализованным, координата не взрываются. Крутящий момент от моторов ограничен, так что бесконечное ускорение невозможно.

**Проблема:** Нет проверки на NaN/Inf (см. BUG-03). Если состояние повредится, восстановления не произойдет.

---

## 6. Автономные тесты физики и регрессии

### Созданные тесты

Файл: `audit/2026-12-13_01-18-10/tests/audit_physics.cpp`

Написан 1 изолированный набор тестов на 20 проверочных сценариев:

| # | Тест | Что проверяет | Статус |
|---|------|---------------|--------|
| 1 | `test_dt_zero` | phys_step при dt=0 — отсутствие UB, сохранение состояния | PASS |
| 2 | `test_zero_throttle` | Нулевой газ — моторы не крутятся, дрон падает | PASS |
| 3 | `test_hover_balance` | Ховер на 40% газа — вертикальная скорость ≈ 0, нет дрейфа | PASS |
| 4 | `test_freefall_drag` | Свободное падение с лобовым сопротивлением — терминальная скорость | PASS |
| 5 | `test_quat_extreme_rates` | Кватернион при экстремальных угловых скоростях — нормализация, нет NaN | PASS |
| 6 | `test_pid_step_response` | Ступенчатый отклик PID — 달성 целевой скорости, установление после сброса | PASS |
| 7 | `test_integrator_stress` | Прыжок dt на 100 мс (лаг) — симуляция не расходится | PASS |
| 8 | `test_motor_tau` | Константа времени мотора — 63% за 1τ, >99% за 5τ | PASS |
| 9 | `test_battery_soc` | Разряд батареи — кулонометрическая точность (0.8718 после 10A×60с) | PASS |
| 10 | `test_aero_ct` | Таблица Ct(J) — краевые значения, интерполяция, индуцированная скорость | PASS |
| 11 | `test_yaw_torque` | Реактивный момент на yaw — симметричный газ не дает yaw момента | PASS |
| 12 | `test_nan_resistance` | Отсутствие NaN/Inf после 10 секунд полета | PASS |
| 13 | `test_mixer_matrix` | QUADX матрица микшера — корректные веса для roll/pitch/yaw | PASS |
| 14 | `test_collision_params` | Консистентность параметров коллизий с профилем дрона | PASS (fasst coupling) |
| 15 | `test_coordinate_system` | Ось Z вверх, тяга вдоль body Z | PASS |
| 16 | `test_angular_drag` | Угловое демпфирование — затухание вращения | PASS |
| 17 | `test_fc_disarmed` | Состояние дизарма — моторы нулевые, флаг ARMED сброшен | PASS |
| 18 | `test_fc_armed_idle` | Холостой ход при арме — минимальная команда мотора | PASS |
| 19 | `test_gimbal_region` | Режим bijna gimbal lock (pitch=89°, 90°) — извлечение углов не ломается | PASS |
| 20 | `test_rc_rates` | Кривые расходов Betaflight ACTUAL — 70°/с центр, 670°/с максимум | PASS |

### Сборка и запуск

**Команда сборки:**
```bash
g++ -std=c++14 -O2 -Wall -Wextra -fno-omit-frame-pointer \
  -I<project>/include \
  audit_physics.cpp \
  <project>/src/physics/rigidbody.cpp \
  <project>/src/physics/motor.cpp \
  <project>/src/physics/battery.cpp \
  <project>/src/physics/aero.cpp \
  <project>/src/physics/collision.cpp \
  <project>/src/physics/params.cpp \
  <project>/src/config/drone_profile.cpp \
  <project>/src/fc/pid.cpp \
  <project>/src/fc/filters.cpp \
  <project>/src/fc/rc_curves.cpp \
  <project>/src/fc/mixer.cpp \
  <project>/src/fc/dshot.cpp \
  <project>/src/fc/fc_config.cpp \
  <project>/src/fc/fc_bridge.cpp \
  <project>/src/core/rng.cpp \
  <project>/src/core/arena.cpp \
  <project>/src/core/log.cpp \
  -o audit_physics.exe
```

**Скрипт:** `audit/2026-12-13_01-18-10/tests/compile.bat`

**Результат:** Все 20 тестов пройдены, 0 неудач. Компиляция без предупреждений.

**Примечание по санитайзерам:** Флаги `-fsanitize=address,undefined` не поддерживаются в данной сборке MinGW-w64 (отсутствуют библиотеки `lasan`/`lubsan`). Тесты компилировались без санитайзеров, но с `-Wall -Wextra -fno-omit-frame-pointer`. Для полноценной работы с санитайзерами требуется MinGW-w64 с поддержкой LLVM Sanitizers или сборка под Linux.

### Выявленные проблемы тестами

Тесты подтвердили отсутствие критическихruntime-багов в текущей конфигурации (PHASE 0, один профиль дрона). Однако тесты выявили:

1. **Хрупкая связность параметров коллизий:** `test_collision_params` показал, что `CollisionWorld::resolve()` использует константы `MASS_KG`/`INERTIA` вместо `physics_params()` — при смене профиля дрона коллизии сломаются.
2. **Нет защиты от NaN:** `test_nan_resistance` проходит при нормальных условиях, но нет кода, который бы остановил симуляцию при появлении NaN.

---

## 7. План рефакторинга и вектор развития (в рамках текущего стека)

### Приоритизированный список исправлений

#### P0 — Критические (блокируют надежную работу)

1. **Исправить `CollisionWorld::resolve()`** — заменить `MASS_KG`/`INERTIA` на `physics_params()` (`src/physics/collision.cpp:207-218`)
2. **Исправить `phys_apply_impulse()`** — добавить угловой импульс от точки приложения (`src/physics/rigidbody.cpp:182-185`)
3. **Добавить защиту от NaN/Inf** — проверка `std::isfinite()` в `phys_step()` с сбросом состояния (`src/physics/rigidbody.cpp:65`)
4. **Исправить параллельную структуру ноутчей** — когда все 4 ноутча имеют одинаковую中心 (clamp до NOTCH_MAX_HZ), `sum - 3x` инвертирует и усиливает сигнал. Перейти на последовательное применение или исправить формулу (`src/fc/filters.cpp:91-100`)
5. **Исправить утечки OpenGL-ресурсов** — удалить все VBO и текстуры в `gfx_shutdown()`/`hud_shutdown()` (`src/render/gfx_gl.cpp:174-177`, `src/render/hud.cpp:207`)

#### P1 — Высокий приоритет (влияет на качество полета)

6. **Реализовать выборку ввода за кадр физики** — SPSC очередь с timestamp, `popNearest` как в TZ §6.1 (`src/sim/loop.cpp`)
7. **Добавить ground effect** — увеличение тяги у земли (`src/physics/aero.cpp`)
8. **Добавить проверку `dt > 0`** в `phys_step()` (`src/physics/rigidbody.cpp:65`)
9. **Разделить `glViewport` от хардкода** — добавить обработку изменения размера окна (`src/sim/loop.cpp:110`)

#### P2 — Средний приоритет (полировка)

10. Исправить `aero_wash_at()` default `skip` — сделать обязательным параметром или использовать `0xFFFFFFFFu`
11. Исправить точные сравнения float в тестах проекта (`tests/test_physics.cpp:34`)
12. Добавить null-check в `fc_step()`
13. Убрать дублирование `q_to_euler_deg` в `hud.cpp` — использовать функцию из `math.h`

#### P3 — Низкий приоритет

14. Реализовать модуль `audio/` (TASK-13)
15. Добавить обработку изменения размера окна
16. Улучшить разрешение проникновения коллизий (фиксированные 1 мм →实际 глубине)

### Оптимизации для слабого железа

1. **Рендер:** 2 draw call'а уже оптимальны. Можно добавить batched rendering для препятствий (сейчас каждый ящик — отдельные 6 quad'ов, но всё в одном VBO — хорошо).
2. **HUD:** `glTexSubImage2D` каждый кадр — можно оптимизировать, обновляя только измененные_region текстуры.
3. **Коллизии:** Spatial hash с 4096 бакетами — достаточно для 4802 треугольников. Можно уменьшить до 1024 для экономии памяти.
4. **Память:** `CollisionWorld` занимает ~4.5 МБ (фиксированные массивы). Для слабого железа приемлемо.
5. **Input lag:** Самая важная оптимизация — перенос выборки ввода на каждый шаг физики снизит лаг с 16.7 мс до <1 мс.

### Функции для первичной реализации (минимальная нагрузка)

1. **Настройка рейтов и PID через UI** — минимальная нагрузка, текстовый интерфейс поверх существующего HUD.
2. **OSD** — уже частично реализован (HUD с телеметрией), расширить существующим слоем.
3. **Режимы Acro/Angle** — Angle mode требует акселерометра (отсутствует), можно добавить упрощенный "уровень" через удержание угла от кватерниона.
4. **Процедурные трассы** — уже реализованы (track_gen.cpp).
5. **Blackbox-логирование** — запись `BodyState` в кольцевой буфер на `Arena`, выгрузка по запросу. Нулевые аллокации в кадре.
6. **Синтез звука моторов** — wavetable-синтез (TZ §6.9), 4 голоса, 44.1 кГц. Минимальная нагрузка на CPU.

---

## 8. Мультиагентная стратегия дальнейшей разработки

### Разделение на зоны ответственности

Для параллельной работы нескольких ИИ-агентов без конфликтов слияния, код базу разделяется на 5 изолированных зон:

### Агент 1: Архитектор / Core

**Зона файлов:**
- `include/core/` — все заголовки (типы, математика, константы, PRNG, арена, лог, таймер)
- `src/core/` — реализации core
- `include/sim/stepper.h`, `src/sim/stepper.cpp` — фиксированный шаг
- `CMakeLists.txt` — система сборки

**Ответственность:**
- Базовые типы (Vec3, Quat, Mat3, Mat4) и математические функции
- Константы и единый источник истины (`constants.h`)
- Memory management (Arena, ring buffer)
- FixedStepper и главный цикл фиксированного шага
- Система сборки и конфигурация компилятора

**Границы:** Не трогать `fc/`, `physics/`, `render/` без согласования с соответствующими агентами. Изменения в `constants.h` требуют уведомления всех агентов.

### Агент 2: Инженер физики и ФК

**Зона файлов:**
- `include/physics/`, `src/physics/` — вся физика (rigidbody, motor, battery, aero, collision, params)
- `include/fc/`, `src/fc/` — весь FC (PID, фильтры, микшер, RC, конфиг, мост)
- `include/config/drone_profile.h`, `src/config/drone_profile.cpp` — профиль дрона

**Ответственность:**
- Физическая модель полета (интеграция, аэродинамика, моторы, батарея)
- Коллизии и ответ на удар
- FC контуры (PID, фильтры, микшер, рейты)
- Профиль дрона и связь параметров между физикой и FC

**Границы:** Не трогать `render/`, `sim/loop.cpp` (главный цикл), `platform/`. Изменения в `physics.h` или `fc_api.h` требуют уведомления агента Sim/Core.

### Агент 3: Графика и оптимизация

**Зона файлов:**
- `include/render/`, `src/render/` — рендеринг (OpenGL, шейдеры, сцена, HUD)
- `include/world/`, `src/world/` — процедурный мир (трасса, текстуры, коллизионная геометрия)
- `include/platform/window.h`, `src/platform/window_sdl.cpp` — окно и контекст OpenGL

**Ответственность:**
- OpenGL 2.1 рендер-конвейер
- Шейдеры и текстуры
- HUD и отладочная информация
- Процедурная генерация трассы и текстур
- Оптимизация draw call'ов, разрядшение,动态 масштабирование рендера

**Границы:** Не трогать физику и FC. Изменения в формате вершин или шейдерах требуют уведомления агента QA.

### Агент 4: Ввод, платформа и инструменты

**Зона файлов:**
- `include/platform/hid.h`, `include/platform/input_emulator.h`
- `src/platform/input_emulator.cpp`, `src/platform/timer_win.cpp`, `src/platform/timer_wasm.cpp`
- `src/sim/loop.cpp` (только часть, связанная с вводом и главным циклом — координация с агентом 1)
- `scripts/` — скрипты сборки
- `web/` — WASM оболочка

**Ответственность:**
- Реальный HID (raw HID, WebHID) — TASK-14
- Эмулятор ввода с клавиатуры
- Таймеры и измерение задержки ввода
- Главный цикл игры (интеграция с агентом 1)
- Сборка и деплой (native, WASM)

**Границы:** Изменения в `sim/loop.cpp` требуют координации с агентом 1 (физический тик) и агентом 2 (FC вход).

### Агент 5: QA / Физические тесты

**Зона файлов:**
- `tests/` — все юнит-тесты
- `audit/` — автономные тесты аудита (вне проекта)
- `IMPLEMENTATION_LOG.md`, `BLOCKED.md` — отслеживание прогресса

**Ответственность:**
- Написание и поддержка юнит-тестов для всех модулей
- Регрессионное тестирование после каждого изменения
- Проверка детерминизма (бит-в-бит идентичность)
- Проверка производительности (FPS, время кадра, задержка ввода)
- Валидация физики против эталонных значений (ховер, свободное падение, реактивный момент)

**Границы:** Не модифицирует исходный код проекта. Только пишет тесты и сообщает о багах. Имеет право заблокировать слияние при критических регрессиях.

### Порядок взаимодействия

1. **Ежедневный синк:** Каждый агент сообщает о планируемых изменениях в своей зоне.
2. **Межзонные изменения:** Любое изменение, затрагивающее границу зон (например, новый параметр в `constants.h`, используемый физикой и FC), требует согласия обоих агентов.
3. **Pull Request workflow:** Каждый агент создает PR для своих изменений. Агент 5 (QA) запускает полный набор тестов перед слиянием.
4. **Заморозка интерфейсов:** Сигнатуры в `fc_api.h`, `physics.h`, `gfx.h` считаются замороженными после договоренности между агентами. Изменение сигнатуры = major change, требует обновления всех агентов.
5. **Тест-first:** Перед реализацией новой функции агент пишет тест (агент 5 консультирует), затем реализует, затем запускает тесты.

### Матрица зон ответственности

| Файл/директория | Агент 1 (Core) | Агент 2 (Физика/ФК) | Агент 3 (Графика) | Агент 4 (Ввод/Платформа) | Агент 5 (QA) |
|-----------------|:---:|:---:|:---:|:---:|:---:|
| `include/core/` | ✅ | | | | |
| `src/core/` | ✅ | | | | |
| `include/physics/` | | ✅ | | | |
| `src/physics/` | | ✅ | | | |
| `include/fc/` | | ✅ | | | |
| `src/fc/` | | ✅ | | | |
| `include/config/` | | ✅ | | | |
| `src/config/` | | ✅ | | | |
| `include/render/` | | | ✅ | | |
| `src/render/` | | | ✅ | | |
| `include/world/` | | | ✅ | | |
| `src/world/` | | | ✅ | | |
| `include/platform/` | | | | ✅ | |
| `src/platform/` | | | | ✅ | |
| `include/sim/stepper.h` | ✅ | | | | |
| `src/sim/stepper.cpp` | ✅ | | | | |
| `src/sim/loop.cpp` | ⚠️ (цикл) | | | ⚠️ (ввод) | |
| `src/sim/main.cpp` | ✅ | | | | |
| `tests/` | | | | | ✅ |
| `CMakeLists.txt` | ✅ | | | | |
| `scripts/` | | | | ✅ | |

---

## Заключение

Проект находится на стадии **PHASE 0 прототипа** с рабочей базовой физикой и FC. Найдены **5 критических багов** (включая неверные параметры коллизий, отсутствие углового импульса, отсутствие защиты от NaN, баг параллельных ноутчей, утечки OpenGL-ресурсов) и несколько высокоприоритетных проблем (input lag, отсутствие ground effect). После исправления P0-P1 багов проект будет готов к базовому полету и может переходить к реализации функций MVP (настройка PID, OSD, реальный HID, звук).

**Общая оценка:** 4/10 готовности к релизу. Физическая база прочная, архитектура модульная, но критические баги и отсутствие ключевых функций делают текущую версию непригодной для использования в качестве полноценного симулятора.