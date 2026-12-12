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

} // namespace fs
