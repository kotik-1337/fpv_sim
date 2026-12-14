# ACE FPV Simulator

Ультралёгкий FPV-симулятор с физикой уровня Betaflight.
Полное техническое задание: [`FPV_SIM_TECH_SPEC.md`](FPV_SIM_TECH_SPEC.md).

## Стадия проекта (на 2026-12-13, main `85916a6`)

**Поздний PHASE 0 (MVP формально не принят) + параллельно разрешённые пользователем пост-MVP эпики A9-xx; гейт L-17 остаётся для TASK-17…20 и требует явного подтверждения пользователя.**

- Тесты: 21/21 ctest (native). Живой реестр статусов: [`FEATURE_BACKLOG.md`](FEATURE_BACKLOG.md), снимок: [`HANDOFF.md`](HANDOFF.md).
- PHASE 0 (TASK-00…16): жёстко зашитый профиль 5″ race 4S, без UI смены дронов.

## Управление (эмулятор пульта, Mode 2)

Пока реального пульта нет, стики эмулируются клавиатурой (каналы CRSF: CH1 Roll, CH2 Pitch, CH3 Throttle, CH4 Yaw):

| Клавиши | Стик (Mode 2) | Канал CRSF |
|---|---|---|
| **W/S** | левый: газ вверх/вниз | CH3 Throttle |
| **A/D** | левый: yaw влево/вправо | CH4 Yaw |
| **I/K** | правый: pitch, I = нос вниз, K = нос вверх | CH2 Pitch |
| **J/L** | правый: roll влево/вправо | CH1 Roll |

- **↑/↓/←/→** больше не управляют стиками — зарезервированы камере (FOV/tilt, задача Agent 3)
- **Esc / Tab** — открыть меню UI (Main: Continue / Radio / PID Tuning / Rates / Quit); в меню **Esc** — назад, **↑/↓** или мышь — фокус, **Enter** или клик — активировать. Выход из симулятора — пункт **Quit** в меню или закрытие окна
- **Space** — ARM / DISARM (при DISARM моторы стоят, при ARM работает dynamic idle ~1500 RPM)
- **R** — сброс дрона, **F1** — включить/выключить отладочный HUD, **F4** — запустить PID autotune

Порядок источников стиков: реальный пульт (Win32 HID / Linux hidraw / WebHID) → SDL Gamepad →
клавиатурный эмулятор. Все источники отдают одинаковые каналы CRSF Mode 2, `FCInput` не меняется.

### Калибровка пульта (экран Radio)

Пока калибровки нет, реальный пульт не управляет (вход нейтрален). **Radio → CALIBRATE**:
мастер без таймаутов, каждый шаг завершает пользователь.

1. **RANGE** — подвигайте все стики по полному ходу. Панель показывает ход каналов, тумблеры
   (CH5+) распознаются как SWITCH и в осях не участвуют. **Enter** = FINISH (можно пропустить,
   но тогда SAVE будет недоступен).
2. **DETECT** — по одной оси: левый стик влево-вправо (YAW), вверх-вниз (THROTTLE), правый
   влево-вправо (ROLL), вверх-вниз (PITCH). Найденный канал показывается как `DETECTED CHn`;
   **NEXT** — принять, **RETRY** — повторить шаг, **SKIP** — пропустить ось.
3. **REVIEW** — таблица осей (канал, min/center/max), invert по осям и deadband-слайдер.
   **SAVE** активен только когда все 4 оси найдены и диапазон снят полностью.
   **RESET** отбрасывает результат, **CANCEL** закрывает мастер.

Итоговая раскладка каналов (`source_ch`) сохраняется в профиле `ace_radio.cal` и применяется
при следующем запуске; старый профиль без раскладки читается как AETR.

### Реальный пульт на Linux (udev)

USB-пульт EdgeTX/RadioMaster определяется как HID `1209:4F54` и читается из `/dev/hidraw*`.
Чтобы открывать его без root, добавьте udev-правило:

```bash
# /etc/udev/rules.d/99-ace-fpv.rules
KERNEL=="hidraw*", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="4f54", MODE="0660", TAG+="uaccess"
```

Применить и переподключить пульт:

```bash
sudo udevadm control --reload-rules && sudo udevadm trigger
```

FC по умолчанию уже настроен под наш плант: roll/pitch autotuned (`P40/I40/D30`,
перерегулирование ~1.00, bounce-back 0), yaw — Betaflight `use_integrated_yaw`
с рекомендованным тюном `P30/I0/D25 F60` (D поднят с 20 для демпфирования).
FF задаётся в единицах конфигуратора BF: `Kf = FEEDFORWARD_SCALE * F / 100`
(как в `pid_init.c`), поэтому `F120` — это небольшая добавка, а не насыщенный кламп.
Autotune (по образцу ArduPilot) делает twitch по каждой оси, ищет P/D с минимальным
перерегулированием и «возвратом» угла и применяет результат; статус выводится в заголовке окна.

Физические параметры вынесены в `include/config/drone_profile.h` / `src/config/drone_profile.cpp`
и `physics/params.h`: сейчас один профиль `5in-race-4S`, но структура готова к whoop/7"/15".

Рейты/фильтры: Betaflight Actual **70°/с в центре → 670°/с на полном стике**, gyro LPF 100 Гц,
DTERM LPF 110 Гц, I-term relax 20 Гц и dynamic notch по RPM каждого винта (3-я гармоника).

HUD показывает крестики обоих стиков, roll/pitch/yaw, скорость, высоту, Vbat, ток, SOC и RPM.
Отключить при запуске: `ace.exe --hud=0`. Реальный HID (TASK-14) подключится к тому же интерфейсу `IHid` без изменений FC.

## Сборка одной командой (автоматизация)

```powershell
.\scripts\build_native.ps1          # Windows: configure + build + ctest
.\scripts\build_wasm.ps1            # WASM: configure + build + копирование в web/
.\scripts\build_all.ps1             # оба таргета; Linux — если есть WSL-дистрибутив
.\scripts\serve_wasm.ps1            # HTTP-сервер для web/index.html
```

Скрипты сами находят CMake/Ninja/MinGW/EMSDK, поэтому не нужно помнить полные пути.
На Linux (или в WSL): `bash scripts/build_linux.sh` (нужны `cmake ninja g++ libsdl2-dev`).
Скрипт включает `FS_WITH_SDL2=ON`, если найден `pkg-config sdl2`, иначе собирает без SDL (`FS_WITH_SDL2=OFF`).
**Известное ограничение (A1-08):** `CMakeLists.txt` ищет SDL2 только в `.sdk/` (MinGW-бандл) с
`NO_DEFAULT_PATH`, поэтому с системным `libsdl2-dev` конфигурация может упасть. Временно:
`-DFS_WITH_SDL2=OFF` или `-DFS_SDL2_ROOT=<путь к SDL2>`.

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

## WASM (Emscripten 3.1.40)

Emscripten установлен через `choco install emscripten -y` в `C:\Users\Kot\AppData\Local\emsdk`.

```powershell
$env:EMSDK = 'C:\Users\Kot\AppData\Local\emsdk'
$env:PATH  = "$env:EMSDK;$env:EMSDK\upstream\emscripten;$env:PATH"
$tc = "$env:EMSDK\upstream\emscripten\cmake\Modules\Platform\Emscripten.cmake"
& 'C:/Program Files/CMake/bin/cmake.exe' -S . -B build-wasm -G Ninja `
  -DCMAKE_BUILD_TYPE=MinSizeRel "-DCMAKE_TOOLCHAIN_FILE=$tc"
& 'C:/Program Files/CMake/bin/cmake.exe' --build build-wasm -j2

Copy-Item build-wasm\ace.html web\index.html -Force
Copy-Item build-wasm\ace.js   web\ace.js   -Force
Copy-Item build-wasm\ace.wasm web\ace.wasm -Force
python -m http.server 8765 --bind 127.0.0.1 --directory web
```

Откройте **http://127.0.0.1:8765/index.html**. Страница-шаблон — `web/shell.html`
(в неё Emscripten подставляет `{{{ SCRIPT }}}`). `file://` не работает — нужен HTTP-сервер.

Единственное место с размерами артефактов: `ace.wasm` ≈ 490 КБ (последний замер 2026-12-13,
`agents/reports/agent3-render-world.md`), `ace.js` ≈ 181 КБ, HTML ≈ 1 КБ. Артефакты не коммитятся
(в git только `web/shell.html`) — цифры в других документах не дублируются.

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
