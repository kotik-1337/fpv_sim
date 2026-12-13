# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-25-radio-calibration-ui`
Задача: **A5-25** (P1) — экран Radio + мастер калибровки пульта + гейт безопасности ввода.

## [PLAN]

- `include/ui/radio.h`, `src/ui/radio.cpp` (модуль UI-слоя): мастер
  калибровки CENTER → RANGE → REVIEW на готовой логике `ui/calibration`
  (A5-22), обёртки над калибровкой профиля.
- `src/ui/ui.cpp`: экран Radio (статус, имя устройства, 8 live-баров,
  NOT CALIBRATED, CALIBRATE/SAVE/RESET/BACK) и мастер (прогресс, per-axis
  прогресс, review-таблица, deadband-слайдер, invert-тумблеры, SAVE/RESET/CANCEL).
- `include/ui/ui.h`: `UiContext` получает `StickSample` и имя HID.
- `src/sim/loop.cpp` (минимально): единый гейт/применение калибровки.
- `tests/test_ui.cpp`: переходы мастера, отмена, reset, deadband/invert,
  гейт «без калибровки вход нейтрален», персистентность.
- Сборка: `.\scripts\build_native.ps1` → exit 0, все ctest; WASM → браузер
  (8765) без ошибок, скриншот экрана Radio.

## [PROGRESS]

- Старт: ветка от `origin/main` `77ffda9`, дерево чистое.
- Реализованы экран Radio, мастер и временный `radio_cal.bin`
  (до мержа A2-15).
- Во время работы в main слили **A2-15** (персистентность калибровки):
  `include/config/radio_calibration.h`, `radio_cal_save/load/reset`,
  `ace_radio.cal`, `DroneProfile::radio_cal/radio_cal_valid` и гейт
  реального пульта в `src/sim/loop.cpp`.
- `git merge origin/main` → конфликт в `src/sim/loop.cpp` (гейт HEAD vs
  гейт A2-15). Разрешён вручную, см. ниже.

## [DONE]

### Мастер калибровки (`radio_cal_step`)

1. **CENTER** (`CALIBRATE 1/3`): «HOLD STICKS CENTER», прогресс окна 64 семпла,
   живые raw-значения осей; по заполнению медианы пишутся в `center[]`
   (кламп в `(min+10, max-10)`) → переход к RANGE.
2. **RANGE** (`CALIBRATE 2/3`): «MOVE ALL STICKS», полоса прогресса по каждой
   оси (живой размах / 700 us), окно 256 семплов; по заполнению
   `cal_capture_apply()` пишет min/max/center/endpoints только сдвинутых осей.
   Если ни одна ось не двигалась — окно заново («NO MOVEMENT - RETRY»).
3. **REVIEW** (`CALIBRATE 3/3`): таблица `MIN/C/MAX` по 4 осям, invert-тумблер
   на ось, общий deadband-слайдер 0..200 us, SAVE / RESET / CANCEL.
   SAVE = validate + save в профиль; RESET = черновик к пресету (не сохраняется);
   CANCEL = черновик отбрасывается, сохранённая калибровка не меняется.

Экран Radio: имя HID + CONNECTED/OFFLINE, `CAL: OK` / `CAL: NOT CALIBRATED`,
`INPUT: LIVE` / `INPUT: BLOCKED` / `INPUT: N/A`, 8 live-баров (raw; для CH1..4
ещё нормализованное значение из `cal_apply`), кнопки CALIBRATE/SAVE/RESET/BACK.
Навигация мышью и клавиатурой (стрелки + Enter), Esc закрывает экран.

### Разрешение конфликта с A2-15 (единый гейт)

`src/sim/loop.cpp`:
- оставлена сторона **A2-15**: загрузка `radio_cal_load()` в `DroneProfile`
  при старте и гейт/применение в `make_fc_input` — без калибровки реальный
  пульт получает `rc = 0` (нейтраль), с калибровкой `cal_apply(prof.radio_cal,
  g_sample, rc)`; клавиатурный эмулятор (`g_radio_connected == false`) и replay
  (`g_replay_playing`) не гейтятся;
- удалён мой дублирующий `radio_input_gate()` и мой временный `radio_cal.bin`
  (вместе с загрузкой этого файла на старте);
- сохранены мои изменения `UiContext` (`stick`, `radio_name`) из A5-25.

`src/ui/radio.cpp` переведён на API A2-15:
- `radio_cal_is_calibrated()` / `radio_cal_current()` читают
  `DroneProfile::radio_cal_valid` / `radio_cal`;
- `radio_cal_commit()` = `cal_validate` → `radio_cal_save()` (ace_radio.cal) →
  `drone_profile_apply()` с новой калибровкой (гейт открывается);
- `radio_cal_clear()` = `radio_cal_reset()` (удаляет файл) + профиль в
  `cal_default()` / `radio_cal_valid = false`;
- мастер (CENTER/RANGE/REVIEW, SAVE/RESET/CANCEL, invert/deadband) не менялся,
  только SAVE теперь идёт через `radio_cal_commit()`.

Замечание: `drone_profile_apply()` вызывает `fc_set_pid()` и
`physics_params_set()`; сохранение калибровки из меню переинициализирует PID
(известное поведение A2-10, не регрессия этого PR).

### Тесты

- `tests/test_ui.cpp::test_radio_calibration` (обновлён под A2-15):
  - без калибровки `radio_cal_is_calibrated() == false`,
    `DroneProfile::radio_cal_valid == false` (loop.cpp → нейтраль);
  - проход мастера CENTER (64 кадра) → RANGE (256 кадров размаха) → REVIEW;
  - invert ROL + deadband клавиатурой, SAVE → профиль валиден;
  - после Save `cal_apply` даёт ожидаемое: центр в мёртвой зоне, инверсия
    меняет знак, газ в середине ~0.5;
  - `radio_cal_load()` читает записанный ace_radio.cal-формат;
  - отмена мастера не трогает сохранённую калибровку;
  - RESET закрывает гейт, удаляет файл профиля и возвращает пресет.
- `.\scripts\build_native.ps1` → exit 0, **35/35 ctest** зелёные (включая
  `test_bounce`, `test_dynamic`, `test_integration`, `test_ui`,
  `test_radio_calibration` A2-15).
- Нативный smoke: приложение запускается, в логе
  `[radio] калибровки нет (ace_radio.cal): пульт не управляет до калибровки`;
  в этой сессии пульт не обнаружен → `[sim] input: keyboard-emulator`
  (эмулятор не гейтится). Реальный RadioMaster проверялся ранее через WASM/PR.

### WASM

- `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 677.5 KB), сервер 8765.
- Браузер: Main → RADIO → экран Radio; CALIBRATE → шаг CENTER мастера.
  Консоль без JS-исключений (только штатный stderr-лог приложения).
- Скриншоты: `agents/verification/A5-25_radio_wasm.jpeg`,
  `agents/verification/A5-25_calibrate_wasm.jpeg`.

### Коммиты

- `A5-25: ui: radio screen, calibration wizard and input gate`
- `A5-25: tests: radio calibration wizard, gate and persistence`
- `A5-25: ui: verify radio screen in WASM, report`
- merge-коммит `A5-25: merge main (A2-15 calibration persistence)`

PR: https://github.com/kotik-1337/fpv_sim/pull/53
(не мержить: решение за оркестратором).
