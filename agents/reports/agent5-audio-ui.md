# Agent 5 (Audio & UI) — отчёт

Ветка: `agent/agent5-audio-ui/A5-25-radio-calibration-ui`
Задача: **A5-25** (P1) — экран Radio + мастер калибровки пульта + гейт безопасности ввода.

## [PLAN]

- `include/ui/radio.h`, `src/ui/radio.cpp` (новый модуль UI-слоя):
  - состояние калибровки (`StickCalibration` + флаг «сохранена/валидна»);
  - персистентность `cal_save/cal_load` во временный файл `radio_cal.bin`
    (точка интеграции: поле в `DroneProfile`, задача A2-15 ещё не готова);
  - гейт ввода: без калибровки каналы пульта → нейтраль Mode 2; с
    калибровкой raw → `cal_apply` → обратно в шкалу 1000..2000, чтобы
    маппинг `FCInput` в `sim/loop.cpp` не менялся;
  - модель мастера: CENTER → RANGE → REVIEW, захват через
    `cal_capture_begin/push/finish/apply` (A5-22).
- `src/ui/ui.cpp`: экран Radio (статус, имя устройства, 8 live-баров,
  NOT CALIBRATED, кнопки CALIBRATE/SAVE/RESET/BACK) и мастер (прогресс,
  per-axis прогресс, review-таблица, deadband-слайдер, invert-тумблеры,
  SAVE/RESET/CANCEL).
- `include/ui/ui.h`: `UiContext` получает `StickSample` и имя HID.
- `src/sim/loop.cpp` (минимально): загрузка калибровки на старте и гейт в
  `make_fc_input` (эмулятор клавиатуры и replay не гейтятся).
- `tests/test_ui.cpp`: переходы мастера, отмена, reset, deadband/invert,
  «без калибровки вход нейтрален», персистентность.
- Сборка: `.\scripts\build_native.ps1` → exit 0, все ctest; WASM → браузер
  (8765) без ошибок, скриншот экрана Radio.

## [PROGRESS]

- Старт: ветка от `origin/main` `77ffda9`, дерево чистое.
- `include/ui/radio.h` + `src/ui/radio.cpp`: состояние калибровки, гейт,
  персистентность и модель мастера (окна CENTER 64 семпла, RANGE 256).
- `include/ui/ui.h`: `UiContext { fc, stick, radio_name, radio_connected,
  armed, vbat }` вместо `ch`.
- `src/ui/ui.cpp`: экран Radio переписан (480×216, 8 баров, статус, имя
  HID в верхнем регистре под HUD-шрифт), добавлен мастер с шагами
  CENTER/RANGE/REVIEW.
- `src/sim/loop.cpp`: `radio_input_gate()` перед маппингом в `FCInput`,
  `radio_cal_load_file(radio_cal_file())` после создания HID.
- `tests/test_ui.cpp`: `test_radio_calibration` (149 строк).

## [DONE]

### Шаги мастера (`radio_cal_step`)

1. **CENTER** (`CALIBRATE 1/3`): «HOLD STICKS CENTER», прогресс окна 64 семпла,
   живые raw-значения осей; по заполнению медианы пишутся в `center[]`
   (кламп в `(min+10, max-10)`) → переход к RANGE.
2. **RANGE** (`CALIBRATE 2/3`): «MOVE ALL STICKS», полоса прогресса по каждой
   оси (живой размах / 700 us), окно 256 семплов; по заполнению
   `cal_capture_apply()` пишет min/max/center/endpoints только сдвинутых осей.
   Если ни одна ось не двигалась — окно начинается заново («NO MOVEMENT - RETRY»).
3. **REVIEW** (`CALIBRATE 3/3`): таблица `MIN/C/MAX` по 4 осям, invert-тумблер
   на ось, общий deadband-слайдер 0..200 us, кнопки SAVE / RESET / CANCEL.
   SAVE = `cal_validate` + commit + запись файла; RESET = черновик к пресету;
   CANCEL = черновик отбрасывается, сохранённая калибровка не меняется.

Экран Radio: имя HID + CONNECTED/OFFLINE, `CAL: OK` / `CAL: NOT CALIBRATED`,
`INPUT: LIVE` / `INPUT: BLOCKED` / `INPUT: N/A`, 8 live-баров (raw; для CH1..4
ещё нормализованное значение из `cal_apply`), кнопки CALIBRATE/SAVE/RESET/BACK.
Навигация мышью и клавиатурой (стрелки + Enter), Esc закрывает экран.

### Гейт безопасности

- `radio_input_gate(StickSample&)` в UI-слое: без сохранённой калибровки
  каналы заменяются нейтралью Mode 2 (газ 1000, остальные 1500); с
  калибровкой raw пересчитывается `cal_apply` и возвращается в шкалу
  1000..2000.
- `sim/loop.cpp` вызывает гейт только для реального пульта
  (`g_radio_connected`) и не во время replay; клавиатурный эмулятор не
  гейтится. HUD и экран Radio по-прежнему видят сырой `g_sample`, поэтому
  калибровать можно по живым барам.
- Пока калибровки нет, лог на старте: `[radio] NOT CALIBRATED: radio input blocked`.

### Персистентность

- `cal_save/cal_load` (59-байтный blob) во временный файл `radio_cal.bin`,
  путь переключается `radio_cal_set_file()`.
- Явная точка интеграции: A2-15 (профиль дрона) добавит поле
  `StickCalibration` в `DroneProfile`; тогда `radio_cal_file()` и
  save/load заменяются на профиль (комментарий в `include/ui/radio.h`).
  Ветка A2-15 на момент работы ещё не содержала коммитов.
- В WASM файл живёт в MEMFS и не переживает перезагрузку страницы — та же
  точка интеграции.

### Тесты

- `tests/test_ui.cpp::test_radio_calibration`: гейт без калибровки (нейтраль),
  проход мастера CENTER (64 кадра) → RANGE (256 кадров размаха) → REVIEW,
  invert ROL + deadband клавиатурой, SAVE → CALIBRATED, применение
  (центр в мёртвой зоне, инверсия меняет знак), гейт после калибровки,
  save/load blob, отмена мастера не трогает сохранённую калибровку,
  RESET закрывает гейт и возвращает пресет.
- `.\scripts\build_native.ps1` → exit 0, **34/34 ctest** зелёные (включая
  `test_bounce`, `test_dynamic`, `test_integration`, `test_ui`).

### WASM

- `.\scripts\build_wasm.ps1` → exit 0 (ace.wasm 677.5 KB), сервер 8765.
- Браузер: Main → RADIO → экран Radio; CALIBRATE → шаг CENTER мастера.
  Консоль: 18 сообщений, все — штатный stderr-лог приложения
  (`[world]`, `[sim]`, `[radio]`, `[dynres]`), ни одного JS-исключения
  (проверено фильтром по `Uncaught|exception|TypeError|ReferenceError|RuntimeError|abort`).
- Скриншоты: `agents/verification/A5-25_radio_wasm.jpeg` (экран Radio),
  `agents/verification/A5-25_calibrate_wasm.jpeg` (мастер, шаг CENTER/далее).
- Замечание: в WASM `WebHid::open()` всегда успешен, поэтому
  `g_radio_connected = true` даже без реального пульта; гейт применяется ко
  всему источнику WebHID, включая его внутренний fallback на эмулятор.
  В нативной сборке без пульта источником является сам эмулятор
  (`radio_connected = false`) и он не гейтится. Разделение источников
  внутри WebHid — зона Agent 4.

### Коммиты

- `A5-25: ui: radio screen, calibration wizard and input gate`
- `A5-25: tests: radio calibration wizard, gate and persistence`
- `A5-25: ui: verify radio screen in WASM, report`

PR: https://github.com/kotik-1337/fpv_sim/pull/53
(не мержить: решение за оркестратором).
