#pragma once
#include "core/types.h"
#include "platform/hid.h"
#include "ui/calibration.h"

namespace fs {

// A5-25: экран Radio и мастер калибровки пульта.
//
// Слои:
//   - src/ui/radio.cpp: мастер (шаги/захват/черновик) и обёртки над
//     калибровкой профиля;
//   - src/ui/ui.cpp: отрисовка экрана Radio и виджетов мастера;
//   - A2-15 (src/config/radio_calibration.cpp): хранение калибровки в
//     ace_radio.cal, DroneProfile::radio_cal/radio_cal_valid и гейт реального
//     пульта в sim/loop.cpp.
//
// Пока пульт не откалиброван, его сигналы не попадают в FCInput (нейтраль
// Mode 2). Клавиатурный эмулятор не гейтится.

// Шаг мастера калибровки.
enum RadioCalStep : u8 {
    RADIO_CAL_IDLE = 0,  // мастер закрыт: экран Radio
    RADIO_CAL_CENTER,   // шаг 1: стики в центре
    RADIO_CAL_RANGE,    // шаг 2: полный диапазон
    RADIO_CAL_REVIEW    // шаг 3: review, deadband/reverse, Save
};

// --- Калибровка в профиле (A2-15) ---

// Есть сохранённая валидная калибровка (гейт ввода открыт)?
bool radio_cal_is_calibrated();
// Текущая калибровка профиля (пресет Betaflight, пока ничего не сохранено).
const StickCalibration& radio_cal_current();

// Проверить, сохранить в ace_radio.cal и зафиксировать калибровку в
// DroneProfile (гейт открывается). false = невалидна или файл не записался.
bool radio_cal_commit(const StickCalibration& cal);
// Сброс: удалить файл профиля и закрыть гейт (кнопка Reset).
void radio_cal_clear();

// --- Модель мастера калибровки ---

// Начать мастер: черновик = текущая калибровка, шаг CENTER.
void radio_cal_start();
// Отмена: черновик отбрасывается, сохранённая калибровка не меняется.
void radio_cal_cancel();
// Подать живой семпл (раз в кадр): продвигает захват CENTER/RANGE.
void radio_cal_feed(const StickSample& s);

RadioCalStep radio_cal_step();
const char* radio_cal_status();     // подсказка шага (HUD-строка)
f32 radio_cal_progress();           // прогресс окна захвата 0..1
f32 radio_cal_axis_progress(u32 axis); // прогресс оси в шаге RANGE 0..1
bool radio_cal_axis_moved(u32 axis);

// Черновик и правки шага REVIEW.
const StickCalibration& radio_cal_draft();
void radio_cal_set_deadband(f32 us);
f32 radio_cal_deadband();
void radio_cal_set_invert(u32 axis, bool on);
bool radio_cal_inverted(u32 axis);
// Reset на REVIEW: черновик к пресету (не сохраняется).
void radio_cal_draft_reset();
// Save на REVIEW: validate + radio_cal_commit. true при успехе (шаг закрывается).
bool radio_cal_draft_commit();

} // namespace fs
