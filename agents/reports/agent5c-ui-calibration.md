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
