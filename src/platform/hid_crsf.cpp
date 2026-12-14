#include "platform/hid.h"
#include <cstring>

namespace fs {

namespace {

// A4-19 (A7-12-F01): EdgeTX отдаёт 11-битные оси 0..2047(2048) с центром
// 1024 (channelOutputs + 1024), а не 12-битные с центром 2048. Инверсия
// 2048 - value есть только опция Inversion в advanced-режиме, поэтому в
// базовом пути её нет (реверс делает reverse_mask калибровки).
//   0 → 1000, 1024 → 1500, 2048 → 2000, 2047 → 1999.
i16 axis_to_us(u16 raw) {
    if (raw > 2048) raw = 2048;
    return static_cast<i16>(1000 + static_cast<u32>(raw) * 1000u / 2048u);
}

// A4-19: реальный EdgeTX classic report — ровно 19 байт (3 байта кнопок +
// 8 × u16 осей). Advanced-отчёт не бывает длиной 19: N*2 + 3 кнопки +
// батарея(+dpad) даёт 18 или 20+, поэтому длина однозначно различает layout.
constexpr u32 EDGETX_CLASSIC_LEN = 19;

// ── A4-19: классификация каналов ─────────────────────────────────────
// На канал хранится окно последних CH_WINDOW значений. По окну считаются
// занятые уровни (корзины CH_BUCKET_US) и число семплов в зонах:
// низ (1000..1200), центр (1400..1650), верх (1850..2000), промежуточные.
//   - устойчивые промежуточные уровни → пропорциональный канал (стик);
//   - заняты низ, центр и верх → трёхпозиционный тумблер;
//   - заняты только края → двухпозиционный тумблер или momentary:
//     momentary почти всё окно проводит в покое, тумблер — в обоих концах.
// Шум ±десятки µs не выходит за пределы корзины, поэтому не делает
// тумблер осью.
constexpr u32 CH_WINDOW      = 128;   // значений в окне на канал
constexpr u32 CH_BUCKET_US   = 50;    // ширина корзины уровня
constexpr u32 CH_BUCKETS     = 21;    // 1000..2050
constexpr u32 CH_MIN_SAMPLES = 8;     // меньше — тип ещё не определить
constexpr u32 CH_INTER_MIN   = 4;     // семплов в промежуточной зоне → ось
constexpr u32 CH_END_TOL     = 150;   // «на конце» для pressed
constexpr u32 CH_MOM_RATIO   = 5;     // меньший конец < 1/5 окна → momentary
                                     // (A7-12 §5.2: базовый кластер >= 80%)

struct ChState {
    HidChannelInfo pub;
    u16 ring[CH_WINDOW];   // окно значений
    u16 bucket[CH_BUCKETS]; // счётчики уровней в окне
    u32 mask;              // занятые корзины (bit b = bucket[b] > 0)
    u32 head;              // следующая позиция записи в ring
    u32 filled;            // сколько значений в окне (<= CH_WINDOW)
    u32 low_cnt, mid_cnt, high_cnt, inter_cnt;  // семплы по зонам окна
};

ChState g_ch[HID_CHANNELS];

u32 popcount(u32 v) {
    u32 n = 0;
    while (v) {
        v &= v - 1;
        ++n;
    }
    return n;
}

u16 clamp_us(i32 v) {
    if (v < 1000) return 1000;
    if (v > 2000) return 2000;
    return static_cast<u16>(v);
}

u32 bucket_of(u16 v) {
    if (v <= 1000) return 0;
    if (v >= 1000 + CH_BUCKET_US * CH_BUCKETS) return CH_BUCKETS - 1;
    return (v - 1000) / CH_BUCKET_US;
}

bool is_low(u32 b)   { return b <= 3; }
bool is_mid(u32 b)   { return b >= 8 && b <= 12; }
bool is_high(u32 b)  { return b >= 17; }
bool is_inter(u32 b) { return (b >= 4 && b <= 7) || (b >= 13 && b <= 16); }

void zone_count(ChState& c, u32 b, bool add) {
    u32* cnt = nullptr;
    if (is_low(b)) cnt = &c.low_cnt;
    else if (is_mid(b)) cnt = &c.mid_cnt;
    else if (is_high(b)) cnt = &c.high_cnt;
    else if (is_inter(b)) cnt = &c.inter_cnt;
    if (!cnt) return;
    if (add) ++*cnt;
    else if (*cnt > 0) --*cnt;
}

bool near_end(u16 v, u16 end) {
    const int tol = static_cast<int>(CH_END_TOL);
    return v > end ? static_cast<int>(v) - end <= tol
                   : static_cast<int>(end) - v <= tol;
}

void classify(ChState& c) {
    HidChannelInfo& p = c.pub;
    p.pressed = false;
    if (c.filled < CH_MIN_SAMPLES) {
        p.type = HID_CH_UNKNOWN;
        return;
    }

    const bool low = (c.mask & 0x0000000Fu) != 0;    // корзины 0..3
    const bool mid = (c.mask & 0x00001F00u) != 0;    // корзины 8..12
    const bool high = (c.mask & 0x001E0000u) != 0;   // корзины 17..20

    if (c.inter_cnt >= CH_INTER_MIN) {
        p.type = HID_CH_PROPORTIONAL;
    } else if (low && mid && high) {
        p.type = HID_CH_SWITCH_3;
    } else if (low && high) {
        const u32 minority = c.low_cnt < c.high_cnt ? c.low_cnt : c.high_cnt;
        const u32 total = c.low_cnt + c.high_cnt;
        p.type = (total && minority * CH_MOM_RATIO < total)
                     ? HID_CH_MOMENTARY : HID_CH_SWITCH_2;
    } else {
        p.type = HID_CH_UNKNOWN;
    }

    switch (p.type) {
    case HID_CH_SWITCH_3:
        // Оба края активны, центр — «отпущено».
        p.pressed = near_end(p.value, p.min_seen) || near_end(p.value, p.max_seen);
        break;
    case HID_CH_SWITCH_2:
        // У двухпозиционного нет центра: верхний конец считаем «включено»
        // (инверсию при необходимости делает UI по value).
        p.pressed = near_end(p.value, p.max_seen);
        break;
    case HID_CH_MOMENTARY: {
        // Покой — конец, где канал проводит больше времени; нажат — другой.
        const u16 rest = (c.low_cnt >= c.high_cnt) ? p.min_seen : p.max_seen;
        const u16 active = (rest == p.min_seen) ? p.max_seen : p.min_seen;
        p.pressed = near_end(p.value, active);
        break;
    }
    default:
        break;
    }
}

void ch_push(ChState& c, u16 v) {
    HidChannelInfo& p = c.pub;
    const bool first = (c.filled == 0);

    if (c.filled == CH_WINDOW) {
        // Вытесняем самое старое значение окна.
        const u32 ob = bucket_of(c.ring[c.head]);
        if (c.bucket[ob] > 0 && --c.bucket[ob] == 0)
            c.mask &= ~(1u << ob);
        zone_count(c, ob, false);
    } else {
        ++c.filled;
    }

    c.ring[c.head] = v;
    c.head = (c.head + 1) % CH_WINDOW;
    const u32 nb = bucket_of(v);
    if (c.bucket[nb]++ == 0) c.mask |= 1u << nb;
    zone_count(c, nb, true);

    p.value = v;
    if (first) {
        p.min_seen = v;
        p.max_seen = v;
    } else {
        if (v < p.min_seen) p.min_seen = v;
        if (v > p.max_seen) p.max_seen = v;
    }
    p.distinct = static_cast<u8>(popcount(c.mask));
    classify(c);
}

void ch_push_button(ChState& c, bool on) {
    ch_push(c, on ? 2000 : 1000);
    // Кнопка цифровая: всегда momentary, pressed = текущее состояние бита.
    c.pub.type = HID_CH_MOMENTARY;
    c.pub.pressed = on;
}

// Каждый успешный разбор отчёта обновляет историю каналов.
void channels_feed(const StickSample& s) {
    for (u32 i = 0; i < 8; ++i)
        ch_push(g_ch[i], clamp_us(s.ch[i]));
    for (u32 i = 0; i < 8; ++i)
        ch_push_button(g_ch[8 + i], ((s.buttons >> i) & 1u) != 0);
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
    if (len == EDGETX_CLASSIC_LEN) {
        // Реальный EdgeTX classic: 3 байта кнопок впереди, затем оси.
        // buttons u16 вмещает только CH9..CH24 (StickSample v2 нужен для 24).
        out.buttons = static_cast<u16>(data[0] | (static_cast<u16>(data[1]) << 8));
        for (u32 i = 0; i < 8; ++i) {
            const u16 raw = static_cast<u16>(
                data[3 + i * 2] | (static_cast<u16>(data[4 + i * 2]) << 8));
            out.ch[i] = axis_to_us(raw);
        }
    } else {
        // Advanced/§6.11: N × u16 осей сначала, затем 3 байта кнопок
        // (StickSample.buttons u16 берёт первые два).
        for (u32 i = 0; i < 8; ++i) {
            const u16 raw = static_cast<u16>(
                data[i * 2] | (static_cast<u16>(data[i * 2 + 1]) << 8));
            out.ch[i] = axis_to_us(raw);
        }
        out.buttons = static_cast<u16>(data[16] | (static_cast<u16>(data[17]) << 8));
    }
    out.t_us = t_us;
    out.seq = seq;
    channels_feed(out);
    return true;
}

u32 hid_channel_count() {
    return HID_CHANNELS;
}

const HidChannelInfo& hid_channel_info(u32 ch) {
    static const HidChannelInfo none = HidChannelInfo();
    return ch < HID_CHANNELS ? g_ch[ch].pub : none;
}

void hid_channels_reset() {
    std::memset(g_ch, 0, sizeof(g_ch));
}

} // namespace fs
