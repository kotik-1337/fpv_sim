# Agent 1 — Core / Architecture

**Зона:** `include/core/*`, `src/core/*`, `sim/stepper.*`, `CMakeLists.txt`, `toolchain-emscripten.cmake`.

**Не трогать:** `fc/`, `physics/`, `render/`, `sim/loop.cpp` без согласования.

## Пул задач

- **A1-01** Перевести математику на SIMD (SSE2 / WASM SIMD) с fallback: горячие точки `Vec3`/`Quat` (`v3_cross`, `q_mul`, `q_to_mat3`). DoD: бенчмарк, одинаковые результаты с scalar.
- **A1-02** Упаковать вершины до 16 байт (int16 pos/uv, uint8 color) — требует координации с агентом 3. DoD: RAM < 200 МБ, картинка не изменилась.
- **A1-03** Заменить `constexpr` константы на `constants.h` single source + профильные override без дублирования. DoD: `grep` на дубли чисел = 0.
- **A1-04** Добавить `FS_LOG` level filtering и runtime verbosity (`--log=debug|info|warn`). DoD: release-бинарник без лог-строк.
- **A1-05** Улучшить `FixedStepper`: журнал дропов в ring buffer + telemetry `dropped_steps`. DoD: тест с искусственным лагом 200 мс.
- **A1-06** Единый `FS_ASSERT` policy (debug abort, release no-op) + тест на NaN state quarantine (совместно с агентом 6).
- **A1-07** CMake: CONFIGURE_DEPENDS уже есть; добавить `cmake --build --target check` (build + ctest + wasm smoke).

**Интерфейсы на проверку:** `types.h`, `math.h`, `constants.h`, `ringbuf.h`, `stepper.h`.
