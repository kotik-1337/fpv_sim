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

// A4-20: диагностический перехват сырых отчётов (см. hid.h). Один на процесс;
// проба ставит его на время захвата, игра не трогает.
HidRawSink g_raw_sink = nullptr;
void* g_raw_user = nullptr;
u32 g_report_len = 0;

} // namespace

void hid_set_raw_sink(HidRawSink sink, void* user) {
    g_raw_sink = sink;
    g_raw_user = user;
}

void hid_emit_raw_report(const u8* data, u32 len) {
    if (g_raw_sink) g_raw_sink(data, len, g_raw_user);
}

u32 hid_input_report_length() { return g_report_len; }
void hid_set_input_report_length(u32 len) { g_report_len = len; }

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
