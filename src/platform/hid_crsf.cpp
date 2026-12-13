#include "platform/hid.h"

namespace fs {

namespace {

// Сырой 12-битный канал (центр 2048) → CRSF 1000..2000.
// Инверсия осей как в EdgeTX usb_joystick.cpp: value = 2048 - raw (ТЗ §6.11).
i16 raw_to_us(u16 raw) {
    i32 v = 2048 - static_cast<i32>(raw);
    if (v < -1024) v = -1024;
    if (v > 1024) v = 1024;
    return static_cast<i16>(1500 + v * 500 / 1024);
}

} // namespace

bool hid_parse_crsf_report(const u8* data, u32 len, u64 t_us, u8 seq, StickSample& out) {
    if (!data || len < 18) return false;
    for (u32 i = 0; i < 8; ++i) {
        const u16 raw = static_cast<u16>(
            data[i * 2] | (static_cast<u16>(data[i * 2 + 1]) << 8));
        out.ch[i] = raw_to_us(raw);
    }
    out.buttons = static_cast<u16>(data[16] | (static_cast<u16>(data[17]) << 8));
    out.t_us = t_us;
    out.seq = seq;
    return true;
}

} // namespace fs
