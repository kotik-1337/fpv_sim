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
    HidReportDesc d;
    d.layout = HID_LAYOUT_UNKNOWN;
    d.axis_count = 0;
    d.button_bytes = 0;
    d.prefix_bytes = 0;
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

    u8 layout = desc.layout;
    if (layout == HID_LAYOUT_UNKNOWN) {
        if (n == EDGETX_CLASSIC_LEN) layout = HID_LAYOUT_CLASSIC;
        else if (n >= 18) layout = HID_LAYOUT_ADVANCED;
        else return false;
    }

    bool ok = false;
    if (layout == HID_LAYOUT_CLASSIC) {
        ok = parse_classic(p, n, s);
    } else if (layout == HID_LAYOUT_ADVANCED) {
        u32 axes = desc.axis_count;
        if (axes == 0) axes = EDGETX_CLASSIC_AXES;   // AUTO/§6.11
        ok = parse_advanced(p, n, axes, desc.button_bytes, s);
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

// Разбор коротких item'ов HID report descriptor: Global/ Local/Main.
// Нас интересуют Input-поля: страница Generic Desktop с usage 0x30..0x37
// (оси) и страница Button (кнопки). Порядок первых Input-полей различает
// раскладки EdgeTX: classic = кнопки, затем оси; advanced = оси, затем
// кнопки. Report ID делает первый байт отчёта префиксом на Windows/Linux.
bool parse_desc(const u8* d, u32 len, HidReportDesc& out) {
    u32 i = 0;
    u32 usage_page = 0, report_count = 0, report_id = 0;
    u32 axes = 0, buttons = 0;
    u32 order = 0;
    u32 axis_order = 0xFFFFFFFFu, button_order = 0xFFFFFFFFu;
    u32 usages[32];
    u32 usage_n = 0, usage_min = 0xFFFFFFFFu, usage_max = 0xFFFFFFFFu;

    while (i < len) {
        const u8 b = d[i];
        if (b == 0xFE) {   // long item: 0xFE, size, tag, data
            if (i + 2 >= len) break;
            i += 3 + d[i + 1];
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
            if (tag == 0x8) {      // Input
                bool is_axis = false, is_button = false;
                if (usage_page == 0x01) {   // Generic Desktop
                    for (u32 u = 0; u < usage_n; ++u)
                        if (usages[u] >= 0x30 && usages[u] <= 0x37) is_axis = true;
                    if (usage_min != 0xFFFFFFFFu && usage_max >= 0x30 &&
                        usage_min <= 0x37)
                        is_axis = true;
                }
                if (usage_page == 0x09 &&
                    (usage_n > 0 || usage_min != 0xFFFFFFFFu))
                    is_button = true;   // Button; padding-поля без usage не в счёт
                if (is_axis) {
                    if (axis_order == 0xFFFFFFFFu) axis_order = order;
                    axes += report_count ? report_count : 1;
                    ++order;
                } else if (is_button) {
                    if (button_order == 0xFFFFFFFFu) button_order = order;
                    buttons += report_count ? report_count : 1;
                    ++order;
                }
            }
            // Local-состояние сбрасывается после любого Main item.
            usage_n = 0;
            usage_min = usage_max = 0xFFFFFFFFu;
        } else if (type == 1) {     // Global
            if (tag == 0x0) usage_page = val;
            else if (tag == 0x8) report_id = val;
            else if (tag == 0x9) report_count = val;
        } else if (type == 2) {     // Local
            if (tag == 0x0) {
                if (usage_n < 32) usages[usage_n++] = val;
            } else if (tag == 0x1) {
                usage_min = val;
            } else if (tag == 0x2) {
                usage_max = val;
            }
        }
    }
    if (axes == 0) return false;
    out.layout = (button_order < axis_order) ? HID_LAYOUT_CLASSIC
                                             : HID_LAYOUT_ADVANCED;
    out.axis_count = static_cast<u8>(axes > STICK_AXES_MAX ? STICK_AXES_MAX : axes);
    u32 bb = (buttons + 7) / 8;
    if (bb > 4) bb = 4;
    out.button_bytes = static_cast<u8>(bb);
    out.prefix_bytes = report_id ? 1 : 0;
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
