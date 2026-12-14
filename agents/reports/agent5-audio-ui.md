# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-32-ui-wizard-v2` (worktree agent3b, от origin/main `0e6f95d`).

## [PLAN] A5-32: мастер калибровки Radio v2

Поток мастера (без таймаутов, всё по действиям пользователя):

1. **RANGE** — `cal_range_*`: пользователь двигает все стики по полному ходу;
   8 живых полос каналов, тумблеры (по классификации `CalChannelWatch`)
   исключаются из осей; Enter = закончить/пропустить.
2. **DETECT ×4** — `cal_detect_*` по одной оси: YAW (левый стик влево-вправо),
   THROTTLE (левый вверх-вниз), ROLL (правый влево-вправо), PITCH (правый
   вверх-вниз). Показ DETECTED CH + направление, кнопки NEXT/RETRY/SKIP.
3. **REVIEW** — таблица осей (канал, min/center/max, invert), deadband-слайдер,
   SAVE/RESET/CANCEL; SAVE только при 4 найденных осях и полном диапазоне.
4. **Панель каналов** на экране Radio: 16 значений с типом
   (PROP/SWITCH/MOM), CH9+ из `StickSample.buttons`.
5. **Persist** `source_ch[4]` в `StickCalibration` (`CAL_VERSION=2`, миграция
   v1→v2), при загрузке профиля — `hid_set_axis_map()`.
6. Гейт «не откалиброван → вход нейтрален» в `make_fc_input` не меняется.
7. Тесты `tests/test_ui.cpp`: RANGE→DETECT×4→REVIEW→SAVED, отмена, skip/retry,
   неполный маппинг → SAVE недоступен.

Проверка: `build_native.ps1` (ctest), `build_wasm.ps1`, браузер 8765 +
скриншот экрана Radio.

## [PROGRESS]

Калибровка v2 в этой ветке содержала `CalRange`/`CalDetect`, но не содержала
`source_ch` в профиле (A5-30) и старого UI — они реализованы в рамках A5-32.

- `include/ui/calibration.h`, `src/ui/calibration.cpp`:
  - `StickCalibration.source_ch[CAL_AXES]`, `CAL_VERSION = 2`;
  - blob v2 = version(2) + source_ch(4) + 7×4 i16 + reverse(1) = 63 байта,
    `CAL_BLOB_SIZE_V1` = 59;
  - `cal_load` читает v1 (source_ch = AETR 0..3) и v2, `cal_validate`
    проверяет range/уникальность source_ch;
  - `cal_detect_fill` пишет найденный канал в `source_ch`.
- `include/config/radio_calibration.h`, `src/config/radio_calibration.cpp`:
  версия файла 2, чтение v1-файлов с миграцией.
- `include/ui/radio.h`, `src/ui/radio.cpp`: шаги `RANGE → DETECT → REVIEW`,
  `CalRange`/`CalDetect`, NEXT/RETRY/SKIP, `radio_cal_can_save()` требует
  полный диапазон + все 4 оси, commit применяет `hid_set_axis_map`,
  панель каналов (16 слотов, классификация `CalChannelWatch`).
- `src/ui/ui.cpp`: экраны мастера (полосы RANGE, подсказки DETECT,
  таблица REVIEW, disable SAVE), панель 16 каналов на экране Radio.
- `src/sim/loop.cpp`: загрузка профиля применяет axis mapping; UI получает
  СЫРЫЕ каналы (`source_ch` индексирует их), нормализация для полёта идёт
  через `hid_axis_map()` в `make_fc_input`.
- Тесты: `tests/test_ui.cpp` (полный поток через UI, отмена в RANGE, skip/retry,
  SAVE disabled при неполном маппинге и при пропущенном RANGE, кнопки CH9+),
  `tests/test_radio_qa.cpp` (новый поток), `tests/test_radio_calibration.cpp`
  (миграция v1-файла), `README.md` (инструкция пилоту).

## [DONE]

- **Native:** `.\scripts\build_native.ps1` → exit 0, **44/44 ctest** (вкл.
  `test_ui`, `test_calibration`, `test_radio_calibration`, `test_radio_qa`,
  `test_radio_probe`, регрессии `test_bounce`, `test_dynamic`, `test_integration`).
- **WASM:** `.\scripts\build_wasm.ps1` → exit 0, `ace.wasm` 755.5 KB.
- **Браузер:** `http://127.0.0.1:8765/index.html` — `Running (60 Гц, vsync)`,
  0 JS-исключений. Ограничение: headless Chrome не принимает инжектированные
  клавиши (SDLK keyboard state), поэтому скриншоты UI сняты с нативного окна
  на рабочем десктопе (тот же UI draw list).
- **Скриншоты (нативные, снятые вручную):** `agents/reports/a5-32/`:
  - `radio.jpg` — экран Radio: панель 16 каналов (тип PROP/SWITCH/MOM, CH9+ BTN),
    CAL/INPUT статус;
  - `range.jpg` — шаг RANGE: полосы хода по 8 каналам, FINISH/CANCEL;
  - `detect.jpg` — DETECT после движения левого стика: `DETECTED CH4 YAW DIR +`,
    живые значения каналов, NEXT/RETRY/SKIP/CANCEL;
  - `review.jpg` — REVIEW: таблица 4 осей (канал, min/center/max), invert-переключатели,
    deadband-слайдер, SAVE/RESET/CANCEL.
- Ветка запушена: `git push -u origin HEAD`.
- **PR:** https://github.com/kotik-1337/fpv_sim/pull/80 (не мержится этим агентом).
