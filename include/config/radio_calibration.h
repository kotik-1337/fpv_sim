#pragma once
#include "core/types.h"
#include "ui/calibration.h"

namespace fs {

// A2-15: хранение калибровки пульта между запусками (профиль калибровки).
//
// Файл по умолчанию — ace_radio.cal в рабочем каталоге (рядом с ace.exe при
// запуске из каталога сборки). Формат little-endian, не зависит от выравнивания
// и порядка байт хоста (WASM/Windows):
//   [0..3]  magic 'F','S','R','C'
//   [4..5]  версия файла u16 (RADIO_CAL_FILE_VERSION)
//   [6..7]  размер payload u16 (== CAL_BLOB_SIZE)
//   [8..]   payload cal_save(): version u16 + source_ch[4] + 7 массивов по 4 i16
//           + reverse_mask (v2; v1 без source_ch)
//   [..+3]  FNV-1a32 контрольная сумма всех предыдущих байт
// Битый файл, чужая версия или невалидная калибровка (cal_validate) →
// radio_cal_load возвращает false, cal не меняется.
//
// A5-32: версия файла 2 (payload v2). Файл v1 читается с миграцией:
// source_ch = 0..3 (AETR).

constexpr u16 RADIO_CAL_FILE_VERSION = 2;
constexpr u16 RADIO_CAL_FILE_VERSION_V1 = 1;
constexpr u32 RADIO_CAL_FILE_SIZE = 4 + 2 + 2 + CAL_BLOB_SIZE + 4;
constexpr u32 RADIO_CAL_FILE_SIZE_V1 = 4 + 2 + 2 + CAL_BLOB_SIZE_V1 + 4;
constexpr u32 RADIO_CAL_PATH_MAX = 260;
constexpr const char* RADIO_CAL_DEFAULT_PATH = "ace_radio.cal";

// Сохранение калибровки: cal_validate до записи. Пишет через временный файл и
// rename, чтобы обрыв не оставил половину профиля.
bool radio_cal_save(const StickCalibration& cal);

// Загрузка. false = файла нет / битый / чужая версия / невалидная калибровка;
// cal при этом не меняется, вызывающий считает пульт неоткалиброванным.
bool radio_cal_load(StickCalibration& cal);

// Сброс: удаляет файл профиля. true = файла нет после вызова (в т.ч. его не было).
bool radio_cal_reset();

// Путь профиля (для тестов, CLI и диагностики в логе).
const char* radio_cal_path();
// false = nullptr/пустая строка/длиннее RADIO_CAL_PATH_MAX-1; путь не меняется.
bool radio_cal_set_path(const char* path);

} // namespace fs
