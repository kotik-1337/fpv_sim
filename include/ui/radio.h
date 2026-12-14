#pragma once
#include "core/types.h"
#include "platform/hid.h"
#include "ui/calibration.h"

namespace fs {

// A5-25/A5-32: экран Radio и мастер калибровки пульта.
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
//
// A5-32/A5-35: шаги без таймаутов, каждый завершается действием пользователя:
//   RANGE  - покрутить стики по кругу (16 каналов, неполный ход допустим),
//            Enter = закончить; кандидаты в оси - пропорциональные каналы;
//   DETECT - по одной оси (YAW, THROTTLE, ROLL, PITCH), channel/invert по
//            направленному движению, NEXT/RETRY/SKIP;
//   REVIEW - таблица осей, invert/deadband, SAVE/RESET/CANCEL.
// SAVE доступен, когда все 4 оси назначены и диапазоны не вырождены
// (cal_can_save); полнота хода до 1000/2000 не требуется.

// Шаг мастера калибровки.
enum RadioCalStep : u8 {
    RADIO_CAL_IDLE = 0,  // мастер закрыт: экран Radio
    RADIO_CAL_RANGE,    // шаг 1: полный диапазон всех каналов
    RADIO_CAL_DETECT,   // шаг 2: автодетект осей (CAL_AXES подшагов)
    RADIO_CAL_REVIEW    // шаг 3: review, deadband/reverse, Save
};

// --- Калибровка в профиле (A2-15) ---

// Есть сохранённая валидная калибровка (гейт ввода открыт)?
bool radio_cal_is_calibrated();
// Текущая калибровка профиля (пресет Betaflight, пока ничего не сохранено).
const StickCalibration& radio_cal_current();

// Проверить, сохранить в ace_radio.cal и зафиксировать калибровку в
// DroneProfile (гейт открывается), затем применить source_ch к hid_axis_map.
// false = невалидна или файл не записался.
bool radio_cal_commit(const StickCalibration& cal);
// Сброс: удалить файл профиля, закрыть гейт и вернуть AETR-mapping (кнопка Reset).
void radio_cal_clear();

// --- Модель мастера калибровки ---

// Начать мастер: черновик = текущая калибровка, шаг RANGE.
void radio_cal_start();
// Отмена: черновик отбрасывается, сохранённая калибровка не меняется.
void radio_cal_cancel();
// Подать живой семпл (раз в кадр): RANGE копит диапазон, DETECT - шаг оси,
// панель каналов классифицируется всегда.
void radio_cal_feed(const StickSample& s);

RadioCalStep radio_cal_step();
const char* radio_cal_status();     // подсказка шага (HUD-строка)

// --- Шаг RANGE ---
// Прогресс хода канала 0..15 (0 у тумблеров/кнопок).
f32 radio_cal_range_progress(u32 channel);
// Тумблер/кнопка по живой классификации (не участвует в осях).
bool radio_cal_channel_is_switch(u32 channel);
// Enter: посчитать диапазон и перейти к DETECT. Неполный ход сохраняется:
// SAVE в REVIEW зависит от назначения осей и невырожденности диапазонов.
void radio_cal_range_finish();

// --- Шаг DETECT ---
u32  radio_cal_detect_axis();      // текущая ось CAL_ROLL..CAL_YAW
u32  radio_cal_detect_step_no();   // 1..CAL_AXES для подписи «N/4»
u32  radio_cal_detect_channel();   // найденный канал 0..15 или 0xFF
bool radio_cal_detect_inverted();  // движение против ожидаемого направления
u8   radio_cal_detect_status();    // CalDetectStatus
// NEXT: зафиксировать найденный канал и перейти к следующей оси (на последней -
// в REVIEW). CONFLICT/RETRY не фиксируются.
void radio_cal_detect_next();
// RETRY: начать шаг оси заново (назначения прошлых осей сохраняются).
void radio_cal_detect_retry();
// SKIP: перейти к следующей оси без назначения (в REVIEW будет неполный маппинг).
void radio_cal_detect_skip();

// --- Шаг REVIEW ---
// Черновик: min/max/center/endpoints/source_ch заполнены cal_detect_fill,
// reverse_mask/deadband правятся пользователем.
const StickCalibration& radio_cal_draft();
// Канал оси по итогам детекта (0..15) или 0xFF, если ось не найдена.
u32 radio_cal_axis_channel(u32 axis);
// Все 4 оси назначены и диапазоны не вырождены (cal_can_save) - SAVE активен.
bool radio_cal_can_save();
void radio_cal_set_deadband(f32 us);
f32  radio_cal_deadband();
void radio_cal_set_invert(u32 axis, bool on);
bool radio_cal_inverted(u32 axis);
// Reset на REVIEW: черновик к пресету и маппинг сбрасывается (SAVE станет
// недоступен, не сохраняется).
void radio_cal_draft_reset();
// Save на REVIEW: validate + radio_cal_commit. true при успехе (шаг закрывается,
// status = "SAVED").
bool radio_cal_draft_commit();

// --- Панель каналов (A5-32) ---
// Последний поданный семпл (нули, если ещё не было).
const StickSample& radio_cal_sample();
// A5-35: значение слота 0..15; CH9..16, пришедшие битами buttons, - 1000/2000.
i16 radio_cal_channel_value(u32 ch);
// Живая классификация каналов 0..15 (кнопки классифицируются как дискретные).
CalChannelKind radio_cal_channel_kind(u32 ch);
// Кнопка CH9..CH16 нажата (bit ch-8).
bool radio_cal_button_pressed(u32 ch);

} // namespace fs
