#pragma once
#include "core/types.h"

namespace fs {

struct StickSample {
    u64  t_us;                 // монотонная метка времени
    i16  ch[8];                // Raw каналы 1000..2000 (как EdgeTX)
    u16  buttons;
    u8   seq;
};

class IHid {
public:
    virtual ~IHid() = default;
    virtual bool open() = 0;
    virtual void close() = 0;
    virtual bool poll(StickSample& out) = 0;   // не блокирует
    virtual const char* name() const = 0;
};

IHid* hid_create_native();       // TASK-14: raw HID
IHid* hid_create_web();          // TASK-14: WebHID
IHid* hid_create_fallback();     // SDL Gamepad
IHid* hid_create_emulator();     // TASK-08a: клавиатура

// A4-09: разбор 64-байтного input report (ТЗ §6.11). Экспортируется для тестов,
// реальное устройство не требуется. Формат:
//   [0..15]  8 × u16 LE — сырые каналы CH1..CH8 (центр 2048, инверсия value = 2048 - raw)
//   [16..17] u16 LE — кнопки
//   [18..63] зарезервировано
// Порядок каналов CRSF/EdgeTX classic: CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw.
bool hid_parse_crsf_report(const u8* data, u32 len, u64 t_us, u8 seq, StickSample& out);

} // namespace fs
