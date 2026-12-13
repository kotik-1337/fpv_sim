# Agent 5 — Audio & UI

**Зона:** `include/audio/*`, `src/audio/*`, `ui/*`, HUD-текст (координация с агентом 3), `README.md` (инструкции для пилота).

**Не трогать:** физику, FC, рендер-конвейер (только текст HUD).

## Пул задач

- **A5-01** TASK-13: wavetable-синтез моторов по RPM (8 harmonics, 256 sample, 4 mip). DoD: 0 аудио-файлов, pitch = f(RPM).
- **A5-02** TASK-13: turbulence/noise + wind по airspeed + prop chop. DoD: звук меняется при газе/полёте.
- **A5-03** TASK-13: impact sound с ADSR; `audio_impact(strength)` вызывается из коллизий (согласовать с агентом 2).
- **A5-04** SDL audio device + ring buffer, `audio_underruns()==0`. DoD: 44.1 кГц, < 2% CPU.
- **A5-05** WASM WebAudio fallback. DoD: Chrome без ошибок.
- **A5-06** UI: OSD-меню тюнинга PID (вызов `fc_set_pid`), профиль дрона, калибровка стиков.
- **A5-07** Визуализация ARM/DISARM, autotune-статуса, battery sag в HUD. DoD: скриншот HUD.

**Интерфейсы:** `include/audio/synth.h`, `include/audio/wavetable.h` (существуют с TASK-13; изменения через задачи A5), `fc_api.h` — только чтение/вызов `fc_set_pid`.
