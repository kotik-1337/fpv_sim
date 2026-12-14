#include "platform/hid.h"
#include <cstdio>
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

// A4-19/A4-21: реальный EdgeTX classic report — ровно 19 байт (3 байта
// кнопок + 8 × u16 осей). Advanced-отчёт с 8 осями и кнопками бывает
// длиннее (кнопок до 4 байт + батарея), но без дескриптора 19 байт
// однозначно трактуется как classic (см. hid_parse_report).
constexpr u32 EDGETX_CLASSIC_LEN  = 19;
constexpr u32 EDGETX_CLASSIC_AXES = 8;
constexpr u32 STICK_AXES_MAX      = 16;   // размер StickSample.ch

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
// Слоты 0..axis_count-1 — оси отчёта; оставшиеся слоты 8..15 — кнопки
// (CH9 = bit0, ... CH16 = bit7). Слоты axis_count..7 (advanced с < 8 осями)
// не трогаются: у них нет физического источника.
void channels_feed(const StickSample& s) {
    u32 axes = s.axis_count;
    if (axes == 0) axes = EDGETX_CLASSIC_AXES;
    if (axes > HID_CHANNELS) axes = HID_CHANNELS;
    for (u32 i = 0; i < HID_CHANNELS; ++i) {
        if (i < axes) ch_push(g_ch[i], clamp_us(s.ch[i]));
        else if (i >= 8) ch_push_button(g_ch[i], ((s.buttons >> (i - 8)) & 1u) != 0);
    }
}

// ── A4-20/A4-21: глобальное состояние платформенного слоя ─────────────
HidRawSink g_raw_sink = nullptr;   // A4-20: диагностический перехват сырых отчётов
void* g_raw_user = nullptr;
u32 g_report_len = 0;             // объявленная длина input-отчёта (HIDP_CAPS)

HidReportDesc g_desc = {HID_LAYOUT_UNKNOWN, 0, 0, 0};   // A4-21: AUTO по длине
HidAxisMap g_axis_map = {{0, 1, 2, 3}};                 // A4-21: AETR Mode 2

// A4-21: последний успешно разобранный отчёт для hid_dump_channels().
StickSample g_last_sample{};
bool g_have_last_sample = false;

// ── A4-22: descriptor-driven нормализация осей ─────────────────────────
//
// Отчёт пульта может быть не только 11-битным EdgeTX: встречаются 12-битные
// оси, 16-битные unsigned 0..65535, 16-битные signed -32768..32767 и
// нестандартные logical min/max. Всё это описано в HID report descriptor,
// поэтому оси читаются по битовому смещению/ширине поля, а диапазон
// нормализуется как 1000 + (v-min)*1000/(max-min) с clamp [1000,2000].

// Чтение битового поля (LSB-first внутри отчёта).
bool rd_bits(const u8* p, u32 avail_bits, u32 off, u32 size, u32& out) {
    if (!p || size == 0 || size > 32) return false;
    if (off > avail_bits || size > avail_bits - off) return false;
    u32 v = 0;
    for (u32 b = 0; b < size; ++b) {
        const u32 pos = off + b;
        if (p[pos >> 3] & static_cast<u8>(1u << (pos & 7u))) v |= 1u << b;
    }
    out = v;
    return true;
}

// Знаковое значение поля (two's complement) шириной bits.
i64 sign_value(u32 raw, u32 bits) {
    if (bits == 0 || bits >= 32) return static_cast<i32>(raw);
    const u32 sign = 1u << (bits - 1);
    if (raw & sign)
        return static_cast<i64>(raw) - (static_cast<i64>(1) << bits);
    return static_cast<i64>(raw);
}

// value в логическом диапазоне → 1000..2000 (clamp).
i16 axis_range_us(i64 v, i32 min, i32 max) {
    if (max <= min) return 1500;   // вырожденный диапазон — нейтраль
    const i64 span = static_cast<i64>(max) - static_cast<i64>(min);
    i64 rel = v - static_cast<i64>(min);
    if (rel < 0) rel = 0;
    if (rel > span) rel = span;
    return static_cast<i16>(1000 + rel * 1000 / span);
}

// A4-22: разбор отчёта по битовым смещениям и диапазонам из дескриптора.
// Оси читаются по Report Size (не фиксированные u16), кнопки — как битовое
// поле по своему смещению (в classic они стоят до осей).
bool parse_descriptor_report(const u8* p, u32 n, const HidReportDesc& desc,
                             StickSample& out) {
    if (!p || n == 0) return false;
    u32 specs = desc.axis_specs;
    if (specs > STICK_AXES_MAX) specs = STICK_AXES_MAX;
    if (specs == 0) return false;
    const u32 avail = n * 8;

    for (u32 i = 0; i < specs; ++i) {
        const HidAxisSpec& a = desc.axis[i];
        u32 raw = 0;
        if (!rd_bits(p, avail, a.bit_offset, a.bit_size, raw)) return false;
        const i64 v = (a.flags & HID_AXIS_SIGNED)
                          ? sign_value(raw, a.bit_size)
                          : static_cast<i64>(raw);
        out.ch[i] = axis_range_us(v, a.min, a.max);
    }

    // Кнопки: до 32 бит; если отчёт короче объявленного поля — берём
    // доступные младшие биты (как раньше делал advanced-путь).
    if (desc.button_bit_size > 0) {
        u32 bits = desc.button_bit_size;
        if (bits > 32) bits = 32;
        u32 bv = 0;
        if (rd_bits(p, avail, desc.button_bit_offset, bits, bv)) {
            out.buttons = bv;
        } else if (desc.button_bit_offset < avail) {
            u32 part = avail - desc.button_bit_offset;
            if (part > bits) part = bits;
            if (rd_bits(p, avail, desc.button_bit_offset, part, bv))
                out.buttons = bv;
        }
    }

    out.axis_count = static_cast<u8>(specs);
    u8 layout = desc.layout;
    if (layout == HID_LAYOUT_UNKNOWN)
        layout = (desc.button_bit_size > 0 &&
                  desc.button_bit_offset < desc.axis[0].bit_offset)
                     ? HID_LAYOUT_CLASSIC : HID_LAYOUT_ADVANCED;
    out.layout = layout;
    return true;
}

u16 rd_u16(const u8* p) {
    return static_cast<u16>(static_cast<u16>(p[0]) |
                            (static_cast<u16>(p[1]) << 8));
}

// Кнопки: до 4 байт little-endian (EdgeTX classic 3, advanced до 4).
u32 rd_buttons(const u8* p, u32 bytes) {
    u32 v = 0;
    if (bytes > 4) bytes = 4;
    for (u32 i = 0; i < bytes; ++i) v |= static_cast<u32>(p[i]) << (8 * i);
    return v;
}

const char* layout_name(u8 layout) {
    switch (layout) {
    case HID_LAYOUT_CLASSIC:  return "classic";
    case HID_LAYOUT_ADVANCED: return "advanced";
    default:                 return "unknown";
    }
}

const char* ch_type_name(HidChType t) {
    switch (t) {
    case HID_CH_PROPORTIONAL: return "PROP";
    case HID_CH_SWITCH_2:     return "SW2";
    case HID_CH_SWITCH_3:     return "SW3";
    case HID_CH_MOMENTARY:    return "MOM";
    default:                 return "UNK";
    }
}

// Classic: [0..2] 24 кнопки, [3..18] 8 × u16 LE осей (X,Y,Z,Rx,Ry,Rz,S1,S2).
bool parse_classic(const u8* p, u32 n, StickSample& out) {
    if (n < 3 + EDGETX_CLASSIC_AXES * 2) return false;
    out.buttons = rd_buttons(p, 3);
    for (u32 i = 0; i < EDGETX_CLASSIC_AXES; ++i)
        out.ch[i] = axis_to_us(rd_u16(p + 3 + i * 2));
    out.axis_count = static_cast<u8>(EDGETX_CLASSIC_AXES);
    out.layout = HID_LAYOUT_CLASSIC;
    return true;
}

// Advanced: [0..N*2-1] оси, [N*2..] кнопки (button_bytes), затем батарея/dpad.
bool parse_advanced(const u8* p, u32 n, u32 axes, u32 button_bytes,
                    StickSample& out) {
    if (axes == 0 || axes > STICK_AXES_MAX) return false;
    if (n < axes * 2) return false;
    for (u32 i = 0; i < axes; ++i)
        out.ch[i] = axis_to_us(rd_u16(p + i * 2));
    const u32 avail = n - axes * 2;
    u32 bb = button_bytes ? button_bytes : (avail >= 3 ? 3 : avail);
    if (bb > avail) bb = avail;
    out.buttons = rd_buttons(p + axes * 2, bb);
    out.axis_count = static_cast<u8>(axes);
    out.layout = HID_LAYOUT_ADVANCED;
    return true;
}

} // namespace

HidReportDesc hid_report_desc_default() {
    HidReportDesc d{};
    d.layout = HID_LAYOUT_UNKNOWN;   // остальные поля — нули (AUTO/legacy)
    return d;
}

void hid_set_report_desc(const HidReportDesc& desc) { g_desc = desc; }
const HidReportDesc& hid_report_desc() { return g_desc; }

// A4-21: единый разбор отчёта. Descriptor-driven путь используют бэкенды,
// знающие HID report descriptor (hid_win/hid_linux → hid_parse_report_descriptor).
// AUTO-путь (hid_parse_crsf_report) сохраняет прежнюю трактовку по длине:
//   19 байт  → classic (3 байта кнопок + 8 осей);
//   >= 18    → advanced §6.11: 8 осей, кнопки по смещению 16 (до 3 байт);
//   < 18     → отказ.
// 19-байтный отчёт неоднозначен (classic 3+16 или advanced 8 осей + 3 кнопки
// без батареи) — его разрешает только дескриптор; в AUTO принят classic.
bool hid_parse_report(const u8* data, u32 len, const HidReportDesc& desc,
                      u64 t_us, u8 seq, StickSample& out) {
    if (!data || len == 0) return false;
    if (desc.prefix_bytes >= len) return false;
    const u8* p = data + desc.prefix_bytes;
    const u32 n = len - desc.prefix_bytes;

    StickSample s{};
    for (u32 i = 0; i < STICK_AXES_MAX; ++i) s.ch[i] = 1500;   // нейтраль

    bool ok = false;
    if (desc.axis_specs > 0) {
        // A4-22: axes с диапазонами/битовостью из дескриптора.
        ok = parse_descriptor_report(p, n, desc, s);
    } else {
        // Без дескриптора — прежняя трактовка по длине (11-бит classic).
        u8 layout = desc.layout;
        if (layout == HID_LAYOUT_UNKNOWN) {
            if (n == EDGETX_CLASSIC_LEN) layout = HID_LAYOUT_CLASSIC;
            else if (n >= 18) layout = HID_LAYOUT_ADVANCED;
            else return false;
        }
        if (layout == HID_LAYOUT_CLASSIC) {
            ok = parse_classic(p, n, s);
        } else if (layout == HID_LAYOUT_ADVANCED) {
            u32 axes = desc.axis_count;
            if (axes == 0) axes = EDGETX_CLASSIC_AXES;   // AUTO/§6.11
            ok = parse_advanced(p, n, axes, desc.button_bytes, s);
        }
    }
    if (!ok) return false;

    s.t_us = t_us;
    s.seq = seq;
    out = s;
    g_last_sample = s;
    g_have_last_sample = true;
    channels_feed(s);
    return true;
}

bool hid_parse_crsf_report(const u8* data, u32 len, u64 t_us, u8 seq,
                          StickSample& out) {
    return hid_parse_report(data, len, g_desc, t_us, seq, out);
}

// ── A4-21: разбор HID report descriptor ───────────────────────────────
namespace {

// A4-22: Global-состояние дескриптора (Usage Page, Logical Min/Max,
// Report Size/Count/ID). Push/Pop сохраняют и восстанавливают его.
struct DescGlobal {
    u32 usage_page;
    i32 logical_min;
    i32 logical_max;
    u32 report_size;
    u32 report_count;
    u32 report_id;
};

// A4-22: поля одного input-отчёта (report ID): битовая позиция, порядок
// Input-полей (classic = кнопки до осей), описания осей и поле кнопок.
struct DescReport {
    u32 id;
    u32 bit_pos;
    u32 order;
    u32 axis_order, button_order;
    u32 axes, buttons, button_bits;
    u32 button_off;
    u32 spec_n;
    HidAxisSpec spec[HID_DESC_AXES_MAX];
};

constexpr u32 DESC_USAGE_NONE = 0xFFFFFFFFu;

// Logical Minimum/Maximum item data: 1/2/4 байта со знаком; item size 0
// (например 0x14) означает значение 0 без данных.
i32 desc_sign_extend(u32 v, u32 bytes) {
    if (bytes == 0) return 0;
    if (bytes == 1) return static_cast<i32>(static_cast<i8>(static_cast<u8>(v)));
    if (bytes == 2) return static_cast<i32>(static_cast<i16>(static_cast<u16>(v)));
    return static_cast<i32>(v);
}

void desc_report_reset(DescReport& r, u32 id) {
    std::memset(&r, 0, sizeof(r));
    r.id = id;
    r.axis_order = DESC_USAGE_NONE;
    r.button_order = DESC_USAGE_NONE;
}

// Первый отчёт с осями становится описанием устройства; поля остальных
// report ID (например, отдельного collection) в разбор не попадают.
void desc_finalize(const DescReport& r, HidReportDesc& out, bool& have) {
    if (r.axes == 0 || have) return;
    have = true;
    out.layout = (r.button_order < r.axis_order) ? HID_LAYOUT_CLASSIC
                                                 : HID_LAYOUT_ADVANCED;
    out.axis_count = static_cast<u8>(r.axes > STICK_AXES_MAX ? STICK_AXES_MAX : r.axes);
    out.axis_specs = static_cast<u8>(r.spec_n > HID_DESC_AXES_MAX
                                         ? HID_DESC_AXES_MAX : r.spec_n);
    for (u32 i = 0; i < out.axis_specs; ++i) {
        out.axis[i] = r.spec[i];
        if (out.axis[i].flags & HID_AXIS_SIGNED) out.signed_mask |= 1u << i;
    }
    u32 bb = (r.buttons + 7) / 8;
    if (bb > 4) bb = 4;
    out.button_bytes = static_cast<u8>(bb);
    out.button_bit_offset = static_cast<u16>(r.button_off);
    out.button_bit_size = static_cast<u16>(r.button_bits);
}

// Usage: extended (32-бит) несёт страницу в старших 16 битах, иначе
// действует текущая Global Usage Page.
void desc_usage(const DescGlobal& g, u32 raw, u32& page, u32& id) {
    const u32 upper = raw >> 16;
    page = upper ? upper : g.usage_page;
    id = raw & 0xFFFFu;
}

// Поле k внутри Input-item — ось Generic Desktop 0x30..0x37?
bool desc_field_is_axis(const DescGlobal& g, const u32* usages, u32 usage_n,
                        u32 usage_min, u32 usage_max, u32 k) {
    u32 page = 0, id = 0;
    if (usage_n > 0) {
        desc_usage(g, usages[k < usage_n ? k : usage_n - 1], page, id);
        return page == 0x01 && id >= 0x30 && id <= 0x37;
    }
    if (usage_min == DESC_USAGE_NONE) return false;
    u32 last_page = 0, last_id = 0;
    desc_usage(g, usage_min, page, id);
    desc_usage(g, usage_max, last_page, last_id);
    if (page != 0x01 || last_page != 0x01) return false;
    u32 u = id + k;
    if (u > last_id) u = last_id;
    return u >= 0x30 && u <= 0x37;
}

bool desc_field_is_button(const DescGlobal& g, const u32* usages, u32 usage_n,
                          u32 usage_min) {
    u32 page = 0, id = 0;
    if (usage_n > 0) {
        desc_usage(g, usages[0], page, id);
        return page == 0x09;
    }
    if (usage_min == DESC_USAGE_NONE) return false;
    desc_usage(g, usage_min, page, id);
    return page == 0x09;   // Button; padding-поля без usage не в счёт
}

// Разбор коротких item'ов HID report descriptor: Global/ Local/Main.
// Input-поля: Generic Desktop 0x30..0x37 (оси) и Button (кнопки). Порядок
// Input-полей различает раскладки EdgeTX: classic = кнопки, затем оси;
// advanced = оси, затем кнопки. Report ID делает первый байт отчёта
// префиксом на Windows/Linux. Для осей сохраняются Logical Min/Max,
// Report Size и битовое смещение поля (A4-22).
bool parse_desc(const u8* d, u32 len, HidReportDesc& out) {
    DescGlobal g;
    std::memset(&g, 0, sizeof(g));
    DescGlobal stack[4];
    std::memset(stack, 0, sizeof(stack));
    u32 stack_n = 0;

    u32 usages[64];
    u32 usage_n = 0;
    u32 usage_min = DESC_USAGE_NONE, usage_max = DESC_USAGE_NONE;
    u32 report_id_seen = 0;

    DescReport cur;
    desc_report_reset(cur, 0);
    bool have = false;

    u32 i = 0;
    while (i < len) {
        const u8 b = d[i];
        if (b == 0xFE) {   // long item: 0xFE, size, tag, data
            if (i + 2 >= len) break;
            const u32 n = d[i + 1];
            if (i + 3 + n > len) break;
            i += 3 + n;
            continue;
        }
        const u32 sz   = b & 0x03u;
        const u32 type = (b >> 2) & 0x03u;
        const u32 tag  = (b >> 4) & 0x0Fu;
        const u32 dsz  = (sz == 3) ? 4 : sz;
        if (i + 1 + dsz > len) break;
        u32 val = 0;
        for (u32 k = 0; k < dsz; ++k)
            val |= static_cast<u32>(d[i + 1 + k]) << (8 * k);
        i += 1 + dsz;

        if (type == 0) {            // Main
            if (tag == 0x8) {       // Input
                // Новый report ID — начало отдельного input-отчёта.
                if (g.report_id != cur.id) {
                    desc_finalize(cur, out, have);
                    desc_report_reset(cur, g.report_id);
                }
                const u32 rc = g.report_count ? g.report_count : 1;
                const u32 bits = g.report_size * rc;
                const bool constant = (val & 0x01u) != 0;
                if (!constant && g.report_size >= 1 && g.report_size <= 32) {
                    bool axis_field = false, button_field = false;
                    for (u32 k = 0; k < rc; ++k) {
                        if (desc_field_is_axis(g, usages, usage_n, usage_min,
                                               usage_max, k))
                            axis_field = true;
                    }
                    button_field = desc_field_is_button(g, usages, usage_n, usage_min);
                    if (axis_field) {
                        if (cur.axis_order == DESC_USAGE_NONE)
                            cur.axis_order = cur.order;
                        for (u32 k = 0; k < rc; ++k) {
                            if (!desc_field_is_axis(g, usages, usage_n, usage_min,
                                                    usage_max, k))
                                continue;
                            if (cur.spec_n < HID_DESC_AXES_MAX) {
                                HidAxisSpec& a = cur.spec[cur.spec_n++];
                                a.min = g.logical_min;
                                a.max = g.logical_max;
                                a.bit_offset = static_cast<u16>(
                                    cur.bit_pos + k * g.report_size);
                                a.bit_size = static_cast<u8>(g.report_size);
                                a.flags = (g.logical_min < 0) ? HID_AXIS_SIGNED : 0;
                            }
                            ++cur.axes;
                        }
                        ++cur.order;
                    } else if (button_field) {
                        if (cur.button_order == DESC_USAGE_NONE) {
                            cur.button_order = cur.order;
                            cur.button_off = cur.bit_pos;
                        }
                        cur.buttons += rc;
                        cur.button_bits += bits;
                        ++cur.order;
                    }
                }
                cur.bit_pos += bits;
            }
            // Local-состояние сбрасывается после любого Main item.
            usage_n = 0;
            usage_min = usage_max = DESC_USAGE_NONE;
        } else if (type == 1) {     // Global
            if (tag == 0x0) {
                g.usage_page = val;
            } else if (tag == 0x1) {   // Logical Minimum (знаковый)
                g.logical_min = desc_sign_extend(val, dsz);
            } else if (tag == 0x2) {   // Logical Maximum
                // Знаковый, только если Logical Minimum отрицательный.
                g.logical_max = (g.logical_min < 0) ? desc_sign_extend(val, dsz)
                                                    : static_cast<i32>(val);
            } else if (tag == 0x7) {
                g.report_size = val;
            } else if (tag == 0x8) {
                g.report_id = val;
                if (val != 0) report_id_seen = val;
            } else if (tag == 0x9) {
                g.report_count = val;
            } else if (tag == 0xA) {   // Push
                if (stack_n < 4) stack[stack_n++] = g;
            } else if (tag == 0xB) {   // Pop
                if (stack_n > 0) g = stack[--stack_n];
            }
        } else if (type == 2) {     // Local
            if (tag == 0x0) {
                if (usage_n < 64) usages[usage_n++] = val;
            } else if (tag == 0x1) {
                usage_min = val;
            } else if (tag == 0x2) {
                usage_max = val;
            }
        }
    }
    desc_finalize(cur, out, have);
    if (!have) return false;
    out.prefix_bytes = report_id_seen ? 1 : 0;
    return true;
}

} // namespace

bool hid_parse_report_descriptor(const u8* desc, u32 len, HidReportDesc& out) {
    if (!desc || len == 0) return false;
    HidReportDesc d = hid_report_desc_default();
    if (!parse_desc(desc, len, d)) return false;
    out = d;
    return true;
}

// ── A4-21: axis mapping ───────────────────────────────────────────────
HidAxisMap hid_axis_map_default() {
    HidAxisMap m = {{0, 1, 2, 3}};
    return m;
}

bool hid_axis_map_valid(const HidAxisMap& m) {
    for (u32 a = 0; a < HID_AXIS_SLOTS; ++a) {
        if (m.source_ch[a] >= HID_CHANNELS) return false;
        for (u32 b = 0; b < a; ++b)
            if (m.source_ch[b] == m.source_ch[a]) return false;
    }
    return true;
}

bool hid_axis_map_apply(const HidAxisMap& m, const StickSample& in,
                        StickSample& out) {
    out = in;
    if (!hid_axis_map_valid(m)) return false;
    for (u32 a = 0; a < HID_AXIS_SLOTS; ++a) out.ch[a] = in.ch[m.source_ch[a]];
    return true;
}

void hid_set_axis_map(const HidAxisMap& m) {
    if (hid_axis_map_valid(m)) g_axis_map = m;
}

const HidAxisMap& hid_axis_map() { return g_axis_map; }

// ── A4-20: диагностика сырых отчётов ─────────────────────────────────
void hid_set_raw_sink(HidRawSink sink, void* user) {
    g_raw_sink = sink;
    g_raw_user = user;
}

void hid_emit_raw_report(const u8* data, u32 len) {
    if (g_raw_sink) g_raw_sink(data, len, g_raw_user);
}

u32 hid_input_report_length() { return g_report_len; }
void hid_set_input_report_length(u32 len) { g_report_len = len; }

// ── A4-21: дамп каналов ───────────────────────────────────────────────
void hid_dump_channels() {
    const HidAxisMap& m = g_axis_map;
    std::fprintf(stderr,
                 "[hid] axis map: ROLL<-ch%u PITCH<-ch%u THR<-ch%u YAW<-ch%u%s\n",
                 static_cast<unsigned>(m.source_ch[0]),
                 static_cast<unsigned>(m.source_ch[1]),
                 static_cast<unsigned>(m.source_ch[2]),
                 static_cast<unsigned>(m.source_ch[3]),
                 hid_axis_map_valid(m) ? "" : " (INVALID, ignored)");
    if (g_have_last_sample) {
        const StickSample& s = g_last_sample;
        std::fprintf(stderr,
                     "[hid] last report: layout=%s axes=%u buttons=%08x seq=%u t=%llu us\n",
                     layout_name(s.layout), static_cast<unsigned>(s.axis_count),
                     static_cast<unsigned>(s.buttons),
                     static_cast<unsigned>(s.seq),
                     static_cast<unsigned long long>(s.t_us));
        std::fprintf(stderr, "[hid]   raw ch:");
        for (u32 i = 0; i < STICK_AXES_MAX; ++i)
            std::fprintf(stderr, " %d", static_cast<int>(s.ch[i]));
        std::fprintf(stderr, "\n");
        std::fprintf(stderr, "[hid]   logical:");
        for (u32 a = 0; a < HID_AXIS_SLOTS; ++a)
            std::fprintf(stderr, " %d", static_cast<int>(s.ch[m.source_ch[a] < STICK_AXES_MAX
                                                                 ? m.source_ch[a]
                                                                 : a]));
        std::fprintf(stderr, "\n");
    } else {
        std::fprintf(stderr, "[hid] last report: none\n");
    }
    std::fprintf(stderr, "[hid] channels (CH9.. = buttons bit0..):\n");
    for (u32 i = 0; i < HID_CHANNELS; ++i) {
        const HidChannelInfo& c = g_ch[i].pub;
        std::fprintf(stderr, "  CH%-2u %4u [%4u..%4u] %-3s %s distinct=%u\n",
                     static_cast<unsigned>(i + 1),
                     static_cast<unsigned>(c.value),
                     static_cast<unsigned>(c.min_seen),
                     static_cast<unsigned>(c.max_seen),
                     ch_type_name(c.type), c.pressed ? "PRESSED" : "       ",
                     static_cast<unsigned>(c.distinct));
    }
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
