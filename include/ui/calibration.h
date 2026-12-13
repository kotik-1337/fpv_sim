#pragma once
#include "core/types.h"
#include "platform/hid.h"

namespace fs {

// A5-22: чистая логика калибровки пульта (без UI и без HID-драйвера).
// Mode 2: CH1 Roll, CH2 Pitch, CH3 Throttle, CH4 Yaw (ТЗ §2.8).
// Индексы осей CAL_ROLL..CAL_YAW совпадают с индексами StickSample.ch[0..3],
// поэтому калибровка применяется к семплу без перестановок.
// Модуль не зависит от SDL/OpenGL и тестируется на хосте (tests/test_calibration.cpp).

constexpr u32 CAL_AXES = 4;

constexpr u32 CAL_ROLL     = 0;
constexpr u32 CAL_PITCH    = 1;
constexpr u32 CAL_THROTTLE = 2;
constexpr u32 CAL_YAW      = 3;

// Номинальный диапазон CRSF/EdgeTX.
constexpr i16 CAL_RAW_MIN = 1000;
constexpr i16 CAL_RAW_MAX = 2000;

// Допустимые границы значений калибровки: чуть шире 1000..2000,
// т.к. endpoints 125% в Betaflight = 988..2012, а пульт может шуметь за края.
constexpr i16 CAL_RAW_LIMIT_LO = 800;
constexpr i16 CAL_RAW_LIMIT_HI = 2200;

// Версия раскладки: несовпадение при load = отказ (старый профиль не ломает загрузку).
constexpr u16 CAL_VERSION = 1;

// POD калибровки пульта. Все значения — raw us (как StickSample.ch),
// кроме version/reverse_mask.
struct StickCalibration {
    u16 version;               // == CAL_VERSION
    i16 min[CAL_AXES];         // снятый минимум
    i16 max[CAL_AXES];         // снятый максимум
    i16 center[CAL_AXES];      // центр (покой стика)
    i16 trim[CAL_AXES];        // подстройка центра; у газа сдвигает idle
    i16 deadband[CAL_AXES];    // мёртвая зона, raw us (0..500)
    i16 endpoint_lo[CAL_AXES]; // рабочий диапазон нормализации
    i16 endpoint_hi[CAL_AXES];
    u8  reverse_mask;          // bit i = инверсия оси i
};

static_assert(sizeof(StickCalibration) > 0, "StickCalibration: пустой тип");

// Betaflight-подобный пресет: центр 1500, ход 1000..2000, без trim/deadband/reverse.
StickCalibration cal_default();

// Reset к пресету (кнопка «Reset» в UI A5-15).
void cal_reset(StickCalibration& cal);

// Проверка структуры: версия, диапазоны, порядок min < center < max,
// endpoint_lo < center < endpoint_hi, допустимые trim/deadband/reverse_mask.
// Используется при загрузке профиля (A5-11/A5-19) и перед сохранением.
bool cal_validate(const StickCalibration& cal);

// Применение калибровки к одной оси. raw может быть любым f32
// (в т.ч. NaN/Inf) — на выходе всегда конечное значение в допуске.
//
// Центрированные оси (Roll/Pitch/Yaw):
//   c = center + trim (зажат в endpoints)
//   d = raw - c; |d| <= deadband → 0; иначе d сдвигается на deadband
//   out = d / (endpoint_hi - c - deadband)  при d > 0
//       = d / (c - endpoint_lo - deadband)  при d < 0
//   clamp [-1,1]; reverse инвертирует знак.
// Газ (Throttle):
//   lo = endpoint_lo + trim (idle)
//   t = (raw - lo) / (endpoint_hi - lo), clamp [0,1]
//   reverse: t = 1 - t
//   deadband гасит низ выхода: t < db → 0, иначе (t - db) / (1 - db)
// NaN, мусорные endpoints и неверный индекс оси → нейтраль (0).
f32 cal_apply_axis(const StickCalibration& cal, u32 axis, f32 raw);

// То же для массива первых 4 каналов и для семпла HID.
void cal_apply_raw(const StickCalibration& cal, const i16 raw[CAL_AXES], f32 out[CAL_AXES]);
void cal_apply(const StickCalibration& cal, const StickSample& s, f32 out[CAL_AXES]);

// --- Захват min/max/center из потока семплов (A5-22b) ---

// Окно захвата: до 512 семплов (при 100 Гц это ~5 с), по умолчанию 400.
constexpr u32 CAL_CAPTURE_MAX = 512;
constexpr u32 CAL_CAPTURE_DEFAULT = 400;

// Минимальный ход оси, чтобы считать «стик двигался», raw us.
constexpr i16 CAL_MOVE_MIN = 50;

// Доля отбрасываемых крайних семплов при робастном min/max (защита от выбросов).
constexpr u32 CAL_TRIM_PERCENT = 5;

// Накопитель окна калибровки. Хранит сырые отсчёты по осям.
struct CalCapture {
    u32 target;                        // сколько семплов нужно
    u32 count;                         // сколько уже набрано
    i16 v[CAL_AXES][CAL_CAPTURE_MAX];   // отсчёты [ось][индекс]
};

// Результат окна.
struct CalCaptureResult {
    i16 min[CAL_AXES];     // робастный минимум (без 5% крайних)
    i16 max[CAL_AXES];     // робастный максимум
    i16 center[CAL_AXES];  // медиана (у газа — середина диапазона)
    u8  moved_mask;        // bit i: ход оси >= CAL_MOVE_MIN
    bool complete;         // окно набрано полностью
};

// Начать окно на window семплов (зажимается в [16, CAL_CAPTURE_MAX]).
void cal_capture_begin(CalCapture& cap, u32 window);

// Добавить семпл. false, если окно уже полно (семпл игнорируется).
bool cal_capture_push(CalCapture& cap, const StickSample& s);

bool cal_capture_full(const CalCapture& cap);

// Посчитать результат окна. true только при полном окне; out заполняется
// и при неполном (complete=false), чтобы UI мог показать прогресс.
bool cal_capture_finish(const CalCapture& cap, CalCaptureResult& out);

// Записать в калибровку только те оси, которые двигались:
// min/max/center и endpoints = снятые min/max. Остальные оси и
// trim/deadband/reverse не трогаются. false, если окно неполно или всё стоит.
bool cal_capture_apply(const CalCapture& cap, StickCalibration& cal);

// --- Сериализация POD в профиль (A5-22d) ---

// Размер blob'а: version(2) + 7 массивов по 4 i16 + reverse_mask(1) = 59 байт.
constexpr u32 CAL_BLOB_SIZE = 2 + CAL_AXES * 2 * 7 + 1;

// Little-endian сериализация в буфер профиля. cal_save отказывает для
// невалидной калибровки или короткого буфера; cal_load проверяет
// версию и валидирует результат, при ошибке cal не меняется.
bool cal_save(const StickCalibration& cal, u8* buf, u32 len);
bool cal_load(StickCalibration& cal, const u8* buf, u32 len);

} // namespace fs
