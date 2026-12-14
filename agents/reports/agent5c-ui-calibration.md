# Agent 5c (UI: Radio Calibration Logic) — отчёт

Ветка: `agent/agent5c-ui-calibration/A5-22-calibration`
Задача: **A5-22** (эпик A9-05, экран A5-15) — чистая логика калибровки пульта.

## [PLAN]

- `include/ui/calibration.h` + `src/ui/calibration.cpp` (новые файлы, без UI/HID-драйвера):
  - POD `StickCalibration` для Mode 2 (CH1 Roll, CH2 Pitch, CH3 Throttle, CH4 Yaw):
    `version`, `min/max/center[4]`, `trim[4]`, `deadband[4]`, `endpoint_lo/hi[4]`, `reverse_mask`.
  - A5-22b: захват из окна `StickSample` (N ≤ 512, по умолчанию 400) — робастные min/max
    с отбросом 5% крайних отсчётов (защита от выбросов), центр = медиана (у газа — середина),
    `moved_mask` по ходу оси, детект «стик не двигался» (`CAL_MOVE_MIN`).
  - A5-22c: применение raw 1000..2000 → [-1,1] (газ [0,1]) с deadband (рескейл, у газа —
    у idle), trim (у газа сдвигает idle), асимметричными endpoints, reverse; clamp и NaN-защита.
  - A5-22d: сериализация POD little-endian в буфер профиля (59 байт), версия и валидация
    для A5-11/A5-19.
  - A5-22e: Betaflight-подобный пресет (`cal_default`) и `cal_reset`.
- `tests/test_calibration.cpp`: min/max/center, deadband, trim, endpoints, reverse, clamp,
  NaN/Inf, газ отдельно, захват (выброс, «не двигался», неполное окно), round-trip.
- Сборка `.\scripts\build_native.ps1`, ctest.

## [PROGRESS]

- API и семантика маппинга задокументированы в заголовке: индексы осей совпадают с
  `StickSample.ch[0..3]`, перестановок нет.
- Захват: буфер 4×512 i16, сортировка вставками на finish; min/max после trim 5%
  остаются реальными отсчётами (не краями гистограммы), одиночный спайк отбрасывается.
- Применение: все ветки защищены от мусорных endpoints/deadband/trim (0/0, отрицательные
  диапазоны); выход всегда конечный и в допуске.
- Сериализация field-by-field LE: формат не зависит от выравнивания/порядка байт хоста,
  загрузка отвергает чужую версию и мусор, `cal` при ошибке не меняется.
- `tests/test_calibration.cpp`: 14 групп проверок, включая точные значения робастного
  захвата и отброс выброса 2600.

## [DONE]

- Изменённые файлы: `include/ui/calibration.h`, `src/ui/calibration.cpp`,
  `tests/test_calibration.cpp`, `agents/reports/agent5c-ui-calibration.md`.
- API:
  - `StickCalibration`, `cal_default`, `cal_reset`, `cal_validate`;
  - `cal_apply_axis`, `cal_apply_raw`, `cal_apply` (StickSample);
  - `CalCapture`/`CalCaptureResult`, `cal_capture_begin/push/full/finish/apply`;
  - `cal_save`/`cal_load` (blob 59 байт, `CAL_BLOB_SIZE`).
- Сборка: `.\scripts\build_native.ps1` → exit 0 (native, MinGW, `-Wall -Wextra -Werror`).
- Тесты: **24/24 passed** (ctest), включая новый `test_calibration`.
- Интеграция в UI-экран (A5-15) и профиль (A5-11) не входит в эту задачу.
- PR: https://github.com/kotik-1337/fpv_sim/pull/30 (не мержить, решение за оркестратором).

## A5-26 (P1): автодетект осей и устойчивый захват центра

Ветка: `agent/agent5c-ui-calibration/A5-26-calibration-v2`.
База: origin/main `064becb`. Учтён ресерч A7-12
(`audit/2026-12-14_08-34-32/radio-calibration-research.md`, PR #71).

### [PLAN]

- `include/ui/calibration.h` + `src/ui/calibration.cpp`:
  - классификация канала по кластерам значений (dwell/weight, покрытие хода,
    число далёких позиций): STATIC / PROPORTIONAL / 2POS / 3POS / MOMENTARY / NPOS;
    нормализация aux и кнопок относительно базовой линии («нажато» = отклонение
    от покоя, а не абсолютное 1000/2000);
  - `CalRange` - первый шаг мастера: полный диапазон по всем 8 каналам,
    гистограмма значений O(1) по памяти, без таймаута и фиксированного окна;
    результат: робастные p5/p95, маска тумблеров/кнопок, полнота;
  - `CalCenter` - захват центра по устойчивости: медиана окна, допуск 25 мкс,
    защита от дрейфа, газ исключается; завершение только по устойчивости
    (24 семпла = 400 мс при 60 Гц), отмена - пользователем;
  - `CalDetect` - пошаговый автодетект по направленным действиям
    (YAW, THROTTLE, ROLL, PITCH): ход канала = p95-p5, argmax, отсев
    хода < 300 мкс и < 2x второго, инверсия по знаку движения, дубликат
    канала - только по явному подтверждению; центр = среднее покоя,
    deadband - из шума покоя;
  - `cal_detect_fill` - заполнение StickCalibration: endpoints из полного
    диапазона, center/deadband/reverse из шага оси, газ односторонний.
    Частичный результат НЕ применяется: нужны все 4 оси и полный ход каждой.
- `src/ui/radio.cpp` (минимальная проводка): шаг центра по устойчивости без
  таймаута, тумблеры не участвуют в захвате осей, диапазон применяется только
  целиком.
- `tests/test_calibration.cpp`: синтетические потоки на все ветки.

### [PROGRESS]

- API калибровки не зависит от порядка каналов: ищется любой из ch[0..7] по
  фактическому движению, поэтому AETR/TAER/RETA и «левый стик не на CH1..4»
  работают одинаково. Инверсия и центр определяются эмпирически.
- Тумблеры и кнопки: канал считается дискретным, если покрытие хода низкое
  (кластеры, а не непрерывный проход) и есть >= 2 далёкие позиции. Непрерывный
  ход стика тумблером не становится (покрытие >= 40%), решение sticky.
- Никаких таймаутов: у CalRange/CalCenter/CalDetect нет предельного числа
  семплов; шаг завершает пользователь (Enter = подтвердить/повторить) или
  готовность центра. Память O(1) от длительности (гистограмма 96 бинов).
- Крайние точки: p5/p95 по гистограмме, спайк не расширяет диапазон; при
  неполном ходе хотя бы одной оси `cal_capture_apply_complete` и
  `cal_detect_fill` отказывают, калибровка не меняется.
- Ограничение: StickSample хранит 8 осей (CH1..CH8); CH9..CH16 приходят
  кнопками и осями быть не могут по построению. Расширение до 16 осей -
  A4-19 (StickSample v2).
- UI-поток «сначала диапазон, затем по одной оси» в ui.cpp/radio.h - зона A5
  (A5-32): модуль даёт готовые шаги CalRange -> CalDetect -> cal_detect_fill.

### [DONE]

- API (`include/ui/calibration.h`):
  - классификация: `CalChannelWatch`, `cal_watch_reset/push/kind`,
    `cal_aux_baseline/active/position`, `CalChannelKind`;
  - полный диапазон: `CalRange`, `CalRangeResult`,
    `cal_range_begin/push/finish`;
  - центр: `CalCenter`, `CalCenterResult`, `cal_center_begin/ignore/push/
    done/progress/switch_mask/prop_mask/finish`;
  - автодетект: `CalDetect`, `CalDetectResult`, `cal_detect_reset/
    ignore_switches/begin/push/result/commit(confirm)/fill(range)`.
- Шаги автодетекта (Mode 2, порядок подсказок):
  1. «левый стик влево-вправо» -> YAW;
  2. «левый стик вверх-вниз» -> THROTTLE;
  3. «правый стик влево-вправо» -> ROLL;
  4. «правый стик вверх-вниз» -> PITCH.
  На каждом шаге: пользователь двигает стик, нажимает Enter; результат -
  канал, инверсия, центр, deadband, либо «нет движения -> повтори».
  Итог применяется только когда все 4 оси найдены и диапазоны полные.
- Тесты (`tests/test_calibration.cpp`): классификация всех типов каналов,
  aux-нормализация полярностей 1000/2000, центр по устойчивости (спайк
  сбрасывает, дрейф не фиксируется, газ игнорируется, тумблер CH5 не мешает),
  полный диапазон (тумблер отвергнут, неполный диапазон не complete),
  неожиданный канал оси, инверсия, шум -> RETRY, неоднозначность,
  дубликат канала, тумблер не ось, заполнение и отказ частичного результата.
- Сборка: `.\scripts\build_native.ps1` -> exit 0 (MinGW, `-Wall -Wextra -Werror`).
- ctest: **41/41 passed** (в т.ч. `test_calibration`, `test_ui`, `test_radio_qa`).

## A5-35 (P1): 16 каналов, неполный диапазон и назначение осей по движению

Ветка: `agent/agent5c-ui-calibration/A5-35-calibration-16ch`. База: `origin/main` 8b474bd.

### [PLAN]

- `CAL_CHANNELS = 16`, `CAL_AXES = 4`; маски каналов (`switch/moved/candidate/
  ignore/prop`) на `u16`, все массивы/циклы на 16.
- Убрать требование полного хода (`span >= CAL_AXIS_MIN_SPAN`) из
  `cal_detect_fill`; ввести `CAL_AXIS_MIN_VALID_SPAN = 50` (вырождение/шум).
  Endpoints = фактические min/max (объединение шага RANGE и шага оси), center
  и края отдаются и для неполного хода.
- Новый критерий SAVE `cal_can_save()`: `cal_validate` + невырожденность
  диапазонов; полнота хода не требуется. `radio_cal_can_save` больше не зависит
  от `range_res.complete`.
- `CalRangeResult`: `center[16]`, `travel[16]`, `candidate_mask` (пропорциональные
  кандидаты), `moved_mask` по невырожденному ходу.
- `CalDetect`: `candidate_mask`, `cal_detect_set_candidates`; ось ищется по
  направленному движению среди кандидатов, инверсия по знаку отклонения.

### [PROGRESS]

- API `include/ui/calibration.h`: `CAL_CHANNELS = 16`, `CAL_AXIS_MIN_VALID_SPAN = 50`,
  16-битные маски каналов в `CalRangeResult`/`CalCenter`/`CalCenterResult`/
  `CalDetect`, новые поля `CalRangeResult.center/travel/candidate_mask/candidate_count`,
  `CalDetect.candidate_mask`, `cal_detect_set_candidates`, `cal_can_save`.
- `src/ui/calibration.cpp`: `cal_range_finish` считает p5/p50/p95, кандидатов
  (`kind == PROPORTIONAL`, не тумблер/кнопка/статик), `moved_mask` по
  `CAL_AXIS_MIN_VALID_SPAN`; `cal_detect_result` фильтрует по кандидатам и
  невырожденному ходу; `cal_detect_fill` принимает неполный ход (1200..1800),
  отвергает вырожденный (< 50 us), проверяет `cal_can_save`.
- `src/ui/radio.cpp`: `channel_view` раскладывает CH9..CH16 из `buttons` в слоты
  8..15 (видны и классифицируются); RANGE передаёт `switch_mask` и
  `candidate_mask` в DETECT; `radio_cal_can_save = draft_filled && cal_can_save`;
  REVIEW показывает предупреждение «PARTIAL RANGE - SAVE OK» при недостижении
  номинальных краёв 1000/2000, но не блокирует SAVE.
- `src/ui/ui.cpp`: только комментарии/статусы под новый критерий (полный UX - A5-33).
- `tests/test_calibration.cpp`: сценарий реального пульта (16 каналов,
  roll=CH3, pitch=CH4, throttle=CH5, yaw=CH6, неполный ход 1200..1800,
  инверсия pitch/yaw, `hid_axis_map_apply` + `cal_apply`), неполный диапазон,
  вырожденный/шумовой канал, CH9/CH10-кнопки не оси, `cal_apply` на неполном
  диапазоне; обновлены устаревшие проверки (16 каналов, `prop_mask = 0xFFFF`,
  неполный/вырожденный fill).
- `tests/test_ui.cpp`: сценарий «RANGE без движения + DETECT по осям» теперь
  ожидает `radio_cal_can_save() == true` (полнота хода не требуется).

### [DONE]

- Файлы: `include/ui/calibration.h`, `src/ui/calibration.cpp`, `src/ui/radio.cpp`,
  `include/ui/radio.h`, `src/ui/ui.cpp` (комментарии), `tests/test_calibration.cpp`,
  `tests/test_ui.cpp`, `agents/reports/agent5c-ui-calibration.md`.
- Критерий SAVE: все 4 оси назначены (`cal_detect_fill` / `CalDetect.solved_mask`),
  `cal_validate` проходит, `endpoint_hi - endpoint_lo >= 50 us` для каждой оси;
  полнота хода до 1000/2000 не требуется.
- Сборка: `.\scripts\build_native.ps1` -> exit 0.
- ctest: **44/44 passed** (включая `test_calibration`, `test_ui`, `test_radio_qa`).
- Осталось: A5-33 (полный UX REVIEW/предупреждения, ручной тумблер инверсии),
  A5-34 (тексты ошибок), A6 (golden-тесты реальных отчётов Pocket).
- PR: см. ссылку в итоговом сообщении/карточке PR.
