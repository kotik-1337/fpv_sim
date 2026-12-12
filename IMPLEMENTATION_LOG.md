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
