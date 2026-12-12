# ACE FPV Simulator

Ультралёгкий FPV-симулятор с физикой уровня Betaflight.
Полное техническое задание: [`FPV_SIM_TECH_SPEC.md`](FPV_SIM_TECH_SPEC.md).

## Текущая фаза

PHASE 0 (TASK-00…16): жёстко зашитый профиль 5″ race 4S, без смены дронов.

## Среда разработки на этой машине

- **VSCodium 1.143.17232** — открытая сборка VS Code: `C:\Program Files\VSCodium\VSCodium.exe`
- **MinGW-w64 GCC 16.2.0** (UCRT, POSIX, SEH): `C:\ProgramData\mingw64\mingw64\bin\`
- **CMake 4.5.0**: `C:\Program Files\CMake\bin\cmake.exe`
- **Ninja 1.13.2**: `C:\ProgramData\chocolatey\lib\ninja\tools\ninja.exe`
- **SDL2 devel 2.32.10** (open-source, MinGW-сборка): `.sdk\SDL2-2.32.10\x86_64-w64-mingw32\`

VSCodium/MinGW/CMake/Ninja установлены через Chocolatey (`choco install vscodium mingw cmake ninja -y`);
SDL2 скачан официальным bundle'ом с GitHub (пакета в Chocolatey нет) и распакован в `.sdk/`.
Если PATH не обновлён в текущем терминале, используйте полные пути, как в примере ниже.

## Сборка (нативная)

Требуется C++14 компилятор (GCC/MinGW-w64, Clang), CMake ≥ 3.16, Ninja (опционально).

```powershell
$cmake = 'C:/Program Files/CMake/bin/cmake.exe'
$mx    = 'C:/ProgramData/mingw64/mingw64/bin'
& $cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFS_WITH_SDL2=ON `
  "-DCMAKE_MAKE_PROGRAM=C:/ProgramData/chocolatey/lib/ninja/tools/ninja.exe" `
  "-DCMAKE_CXX_COMPILER=$mx/g++.exe" "-DCMAKE_C_COMPILER=$mx/gcc.exe" `
  "-DCMAKE_AR=$mx/ar.exe" "-DCMAKE_RANLIB=$mx/ranlib.exe"
& $cmake --build build -j2
& 'C:/Program Files/CMake/bin/ctest.exe' --test-dir build --output-on-failure
```

## WASM

```powershell
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=MinSizeRel `
  -DCMAKE_TOOLCHAIN_FILE=toolchain-emscripten.cmake
cmake --build build-wasm -j2
```

## Структура

- `include/core`, `src/core` — базовые типы, математика, PRNG, очереди, allocator
- `include/fc`, `src/fc` — FC (Betaflight-математика, GPL-3.0 изоляция)
- `include/physics`, `src/physics` — физика
- `include/render`, `src/render` — OpenGL 2.1 / WebGL1 рендер
- `include/world`, `src/world` — процедурная генерация
- `include/audio`, `src/audio` — синтез звука
- `include/platform`, `src/platform` — SDL2 окно, HID, аудио
- `include/sim`, `src/sim` — главный цикл
- `tests` — юнит-тесты

Прогресс ведётся в `IMPLEMENTATION_LOG.md`, идеи — в `PROPOSALS.md`, блокировки — в `BLOCKED.md`.
