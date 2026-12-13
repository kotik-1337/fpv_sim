#pragma once
#include "core/types.h"
#include "platform/hid.h"
#include "ui/calibration.h"

namespace fs {

// A5-25: экран Radio, мастер калибровки пульта и гейт безопасности ввода.
//
// Слои:
//   - src/ui/radio.cpp: состояние калибровки, персистентность во временном
//     файле, гейт ввода и модель мастера (шаги/захват/черновик);
//   - src/ui/ui.cpp: отрисовка экрана Radio и виджетов мастера.
//
// Пока пульт не откалиброван, его сигналы не попадают в FCInput (вход в
// нейтраль Mode 2). Клавиатурный эмулятор не гейтится.

// Временный файл калибровки. Точка интеграции A2-15: когда в DroneProfile
// появится поле StickCalibration, radio_cal_file() будет указывать на профиль,
// а save/load пойдут через него.
constexpr const char* RADIO_CAL_PATH = "radio_cal.bin";

// Шаг мастера калибровки.
enum RadioCalStep : u8 {
    RADIO_CAL_IDLE = 0,  // мастер закрыт: экран Radio
    RADIO_CAL_CENTER,   // шаг 1: стики в центре
    RADIO_CAL_RANGE,    // шаг 2: полный диапазон
    RADIO_CAL_REVIEW    // шаг 3: review, deadband/reverse, Save
};

// --- Сохранённая калибровка и гейт ---

// Есть сохранённая валидная калибровка (гейт ввода открыт)?
bool radio_cal_is_calibrated();
// Текущая калибровка (пресет Betaflight, пока ничего не сохранено).
const StickCalibration& radio_cal_current();

// Проверить и зафиксировать калибровку как рабочую (кнопка Save).
// Файл не пишет: персистентность вызывающий делает явно.
bool radio_cal_commit(const StickCalibration& cal);
// Сброс к пресету Betaflight и закрытие гейта (кнопка Reset).
void radio_cal_clear();

// Путь временного файла калибровки (по умолчанию RADIO_CAL_PATH).
const char* radio_cal_file();
// Переключить путь; nullptr возвращает RADIO_CAL_PATH. Точка интеграции
// для профиля A2-15 и тестов.
void radio_cal_set_file(const char* path);

// Персистентность: CAL_BLOB_SIZE байт cal_save/cal_load.
bool radio_cal_save_file(const char* path);
bool radio_cal_load_file(const char* path);

// Гейт ввода реального пульта. Без сохранённой калибровки каналы
// заменяются нейтралью Mode 2 (газ 1000, остальные 1500). С калибровкой
// raw пересчитывается cal_apply и возвращается в шкалу 1000..2000,
// поэтому разметка FCInput в sim/loop.cpp не меняется.
void radio_input_gate(StickSample& s);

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
// Save на REVIEW: validate + commit. true при успехе (шаг закрывается).
bool radio_cal_draft_commit();

} // namespace fs
