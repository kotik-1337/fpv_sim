# Agent 1 (Core/Architecture) — отчёт

## TASK-15r — deterministic input replay

- **Ветка:** `agent/agent1-core/TASK-15r-replay` (worktree `fa97b6/agent3c`, от `origin/main 57f6943`)

### [PLAN]

**Цель:** `seed + timeline` → детерминированный прогон; запись без heap, версия и
контроль целостности; хэш состояния (BodyState + FC через `fc_debug_terms`/моторы);
тест «запись → replay → тот же хэш», «другие входы → другой хэш», «порча → ошибка».

**Формат записи (little-endian, без heap):**

| Секция | Размер | Поля |
|---|---|---|
| header | 32 B | magic `FSRP`, version u16, flags u16, seed u32, frames u32, first_tick u64, FNV-1a64 header |
| frame | 40 B | t_us u64, ch[8] i16, tick u32, buttons u16, seq u8, flags u8 (armed/reset), reserved[8] |
| trailer | 16 B | end magic `REND`, frames u32, FNV-1a64 по header+кадрам |

- Ёмкость задаёт вызывающий (`u8* buffer, u32 capacity`), максимум `REPLAY_MAX_FRAMES = 65536`
  (≈ 2.5 МБ, ~65 с при 1 кГц). Переполнение → запись помечается failed и не сохраняется.
- Кадр фиксирует **эффективный** `StickSample` на тике (после poll) + `armed` + бит
  `reset`; между кадрами вход удерживается последним значением. `FCInput` не пишется:
  его gyro/vbat/rpm выводятся из детерминированного состояния, а rc — из стиков.

**Хэш состояния:** FNV-1a64 по битам полей `BodyState` (p,q,v,w,моторы,soc,vbat,vpol,tick)
+ FC-состояние (`fc_debug_terms` p/i/d/f + `fc_get_rpm_estimate` ×4). Хэш таймлайна =
trailer hash записи.

**Файлы:**
1. `include/sim/replay.h`, `src/sim/replay.cpp` — API `replay_record_*`, `replay_play_*`,
   `replay_hash_*`, `replay_save_file`/`replay_load_file`.
2. `tests/test_replay.cpp` — детерминизм, различие seed/входов, удержание семпла,
   reset-бит, переполнение, порча/обрезка/неверный размер, файловый roundtrip.
3. Минимальная интеграция (координация с A4): `sim/loop.h` + `main.cpp` флаги
   `--replay=<file>` / `--record=<file>`, в `loop.cpp` — запись/подмена HID-входа,
   seed из записи для генерации мира, сохранение записи при выходе.

**Проверка:** `.\scripts\build_native.ps1` → exit 0, все ctest зелёные.

### [PROGRESS]

- `include/sim/replay.h` + `src/sim/replay.cpp`: формат v1 (header/frame/trailer,
  явная LE-сериализация, FNV-1a64 header и payload), `ReplayRecorder`/`ReplayPlayer`
  поверх внешнего буфера, файловые save/load, хэши `replay_hash_body/fc/state`.
- `tests/test_replay.cpp`: 1500 тиков вход → FC → физика с записью; replay даёт
  бит-в-бит тот же state hash. Проверены: повторный прогон с тем же seed, другой
  seed, другие входы при том же seed, удержание семпла, reset-бит, пустой
  таймлайн, переполнение, нарушение порядка тиков, порча header/frame/trailer,
  обрезка, лишний байт, файловый roundtrip и отказ при малом буфере.
  Хэши прогона теста: timeline `2a9350ff1bdec13e`, state `884ebda53fd35ec6`.
- Интеграция в `sim/loop.cpp` (минимальная, с уважением к зоне A4):
  `--record=<file>` пишет эффективный вход каждый тик, `--replay=<file>` подменяет
  HID-опрос и заканчивает приложение ровно после последнего записанного тика.
  Seed из записи используется для генерации мира. Клавиши R/Space/F4 во время
  playback игнорируются (сброс по R во время записи кодируется битом RESET).
- App-level smoke (реальная SDL-сессия, окно закрыто WM_CLOSE):
  записано 4912 кадров (196528 B, timeline hash `d0a9260afa2d632d`),
  replay: промежуточные хэши на тиках 500…4500 и финальный
  `73fd88cff10aa12d` (тик 4912) совпали бит-в-бит.
  (Сам smoke-файл не коммитится.)
- `.\scripts\build_native.ps1` → exit 0, 28/28 ctest passed.
- WASM: `ace` (Emscripten) собирается и линкуется в отдельной temp-папке; `web/`
  не тронут. Ограничение: в WASM `--record` пишет в виртуальную FS (MEMFS),
  выгрузка файла в браузере не подключена.

### [DONE]

**Изменённые файлы:**
- `include/sim/replay.h`, `src/sim/replay.cpp` (новые — модуль replay)
- `tests/test_replay.cpp` (новый)
- `include/sim/loop.h`, `src/sim/main.cpp`, `src/sim/loop.cpp` (минимальная интеграция)
- `agents/reports/agent1-core.md` (этот отчёт)

**Результаты:**
- `build_native.ps1`: exit 0, ctest 28/28 passed (Release, MinGW, `-Wall -Wextra -Werror`).
- `test_replay`: PASS; replay-прогон воспроизводит state hash бит-в-бит, порча
  записи даёт корректный отказ без UB.
- WASM `ace`: сборка/линковка OK (temp build dir).
- App smoke: запись → replay → финальный хэш совпал.

**Использование:**
```
ace.exe --record=flight.fsrp     # писать вход
ace.exe --replay=flight.fsrp     # воспроизвести и выйти на конце таймлайна
```

**Ограничения:** replay воспроизводит входной таймлайн; изменение профиля/PID
(autotune, UI-тюнинг) во время записи в таймлайн не входит. При `--replay`
клавиши R/Space/F4 отключены для сохранения детерминизма.

**PR:** #38 — https://github.com/kotik-1337/fpv_sim/pull/38 (ветка `agent/agent1-core/TASK-15r-replay`).
