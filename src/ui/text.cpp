// A5-21: текстовые хелперы под HUD-шрифт 5×7.
// Без heap, без локали, без исключений/RTTI; всё пишется в буфер вызывающего.
#include "ui/text.h"
#include <cfloat>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Степени десяти для дробной части (precision 0..6).
constexpr i64 POW10[7] = {1, 10, 100, 1000, 10000, 100000, 1000000};

// Предел |v| при precision 6: 9e12 * 1e6 = 9e18 < INT64_MAX (9.22e18).
constexpr f32 NUM_MAX = 9.0e12f;

i32 clamp_i32(i32 v, i32 lo, i32 hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Десятичная запись u64 без snprintf (детерминированно, без локали).
// Возвращает число символов; dst должен вмещать 20 байт.
i32 u64_to_dec(char* dst, u64 v) {
    char tmp[20];
    i32 n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + static_cast<i32>(v % 10u));
        v /= 10u;
    } while (v != 0u);
    for (i32 i = 0; i < n; ++i) dst[i] = tmp[n - 1 - i];
    return n;
}

// Длина C-строки с ограничением, без отрицательных значений.
i32 str_len(const char* s) {
    return s ? static_cast<i32>(std::strlen(s)) : 0;
}

} // namespace

// ---------------------------------------------------------------------------
// Буферные хелперы
// ---------------------------------------------------------------------------

i32 text_vformat(char* dst, i32 cap, const char* fmt, va_list ap) {
    if (!dst || cap <= 0) return 0;
    dst[0] = '\0';
    if (!fmt) return 0;
    const i32 n = std::vsnprintf(dst, static_cast<size_t>(cap), fmt, ap);
    if (n < 0) { dst[0] = '\0'; return 0; }
    return n > cap - 1 ? cap - 1 : n; // vsnprintf уже поставил NUL при обрезке
}

i32 text_format(char* dst, i32 cap, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const i32 n = text_vformat(dst, cap, fmt, ap);
    va_end(ap);
    return n;
}

i32 text_append(char* dst, i32 cap, i32 len, const char* src) {
    if (!dst || cap <= 0) return 0;
    // Не доверяем len больше фактического конца строки: иначе вернули бы
    // длину, не совпадающую с содержимым буфера.
    i32 end = 0;
    while (end < cap - 1 && dst[end]) ++end;
    i32 n = clamp_i32(len, 0, end);
    if (src)
        for (const char* p = src; *p && n < cap - 1; ++p) dst[n++] = *p;
    dst[n] = '\0';
    return n;
}

i32 text_appendf(char* dst, i32 cap, i32 len, const char* fmt, ...) {
    if (!dst || cap <= 0) return 0;
    i32 end = 0;
    while (end < cap - 1 && dst[end]) ++end;
    const i32 base = clamp_i32(len, 0, end);
    va_list ap;
    va_start(ap, fmt);
    const i32 n = std::vsnprintf(dst + base, static_cast<size_t>(cap - base), fmt, ap);
    va_end(ap);
    if (n < 0) { dst[base] = '\0'; return base; }
    const i32 room = cap - 1 - base;
    return base + (n > room ? room : n);
}

void text_buf_init(TextBuf* b, char* data, i32 cap) {
    if (!b) return;
    b->data = data;
    b->cap = cap > 0 ? cap : 0;
    b->len = 0;
    if (b->data && b->cap > 0) b->data[0] = '\0';
}

void text_buf_clear(TextBuf* b) {
    if (!b || !b->data || b->cap <= 0) return;
    b->len = 0;
    b->data[0] = '\0';
}

i32 text_buf_printf(TextBuf* b, const char* fmt, ...) {
    if (!b || !b->data || b->cap <= 0) return 0;
    va_list ap;
    va_start(ap, fmt);
    b->len = text_vformat(b->data, b->cap, fmt, ap);
    va_end(ap);
    return b->len;
}

i32 text_buf_appendf(TextBuf* b, const char* fmt, ...) {
    if (!b || !b->data || b->cap <= 0) return 0;
    va_list ap;
    va_start(ap, fmt);
    const i32 n = std::vsnprintf(b->data + b->len, static_cast<size_t>(b->cap - b->len),
                                fmt, ap);
    va_end(ap);
    if (n < 0) { b->data[b->len] = '\0'; return b->len; }
    const i32 room = b->cap - 1 - b->len;
    b->len += n > room ? room : n;
    return b->len;
}

const char* text_buf_cstr(const TextBuf* b) {
    return (b && b->data) ? b->data : "";
}

// ---------------------------------------------------------------------------
// Числа с единицами
// ---------------------------------------------------------------------------

const char* text_unit_ascii(TextUnit u) {
    switch (u) {
        case TEXT_UNIT_PERCENT:   return "%";
        case TEXT_UNIT_DEG_PER_S: return "D/S";
        case TEXT_UNIT_DEG:       return "DEG";
        case TEXT_UNIT_MPS:       return "M/S";
        case TEXT_UNIT_VOLT:      return "V";
        case TEXT_UNIT_HZ:        return "HZ";
        case TEXT_UNIT_METER:     return "M";
        case TEXT_UNIT_AMP:       return "A";
        default:                  return "";
    }
}

const char* text_unit_suffix(TextUnit u) {
    switch (u) {
        case TEXT_UNIT_PERCENT:   return "%";
        case TEXT_UNIT_DEG_PER_S: return "°/с";
        case TEXT_UNIT_DEG:       return "°";
        case TEXT_UNIT_MPS:       return "м/с";
        case TEXT_UNIT_VOLT:      return "В";
        case TEXT_UNIT_HZ:        return "Гц";
        case TEXT_UNIT_METER:     return "м";
        case TEXT_UNIT_AMP:       return "А";
        default:                  return "";
    }
}

i32 text_num(char* dst, i32 cap, f32 v, const TextNumSpec& spec) {
    if (!dst || cap <= 0) return 0;
    dst[0] = '\0';

    const i32 prec = clamp_i32(spec.precision, 0, 6);
    const i32 width = spec.width > 0 ? spec.width : 0;
    const char pad = spec.pad == '0' ? '0' : ' ';

    // 1. Тело числа: цифры с '.', либо маркер особого значения.
    char body[40];
    i32 bn = 0;
    const bool neg = v < 0.0f; // -0.0 сюда не попадает: печатается как 0
    if (v != v) { // NaN
        body[bn++] = 'N'; body[bn++] = 'A'; body[bn++] = 'N';
    } else if (v > FLT_MAX || v < -FLT_MAX) { // ±Inf
        body[bn++] = 'I'; body[bn++] = 'N'; body[bn++] = 'F';
    } else {
        const f32 av = neg ? -v : v;
        if (av >= NUM_MAX) {
            body[bn++] = 'O'; body[bn++] = 'V'; body[bn++] = 'F';
        } else {
            // Округление половины от нуля без %f: фиксированная точка в i64.
            const i64 scale = POW10[prec];
            const i64 scaled = static_cast<i64>(av * static_cast<f32>(scale) + 0.5f);
            const i64 ip = scaled / scale;
            const i64 fp = scaled % scale;
            bn = u64_to_dec(body, static_cast<u64>(ip));
            if (prec > 0) {
                body[bn++] = '.';
                i64 div = scale / 10;
                for (i32 d = 0; d < prec; ++d) {
                    body[bn++] = static_cast<char>('0' + static_cast<i32>((fp / div) % 10));
                    div /= 10;
                }
            }
        }
    }

    // 2. Знак и выравнивание числового поля (единица в ширину не входит).
    const bool sign = neg || spec.always_sign;
    const i32 num_len = bn + (sign ? 1 : 0);
    const bool numeric = body[0] >= '0' && body[0] <= '9';
    i32 zeros = 0, spaces = 0;
    if (width > num_len) {
        if (pad == '0' && numeric) zeros = width - num_len;
        else spaces = width - num_len;
    }

    const char* unit = spec.utf8_unit ? text_unit_suffix(spec.unit)
                                      : text_unit_ascii(spec.unit);
    const bool unit_sep = spec.unit != TEXT_UNIT_NONE && spec.unit != TEXT_UNIT_PERCENT;

    // 3. Сборка: [пробелы][знак][нули][цифры][единица]; хвост обрезается по cap.
    i32 o = 0;
    auto put = [&](char c) { if (o < cap - 1) dst[o++] = c; };
    for (i32 i = 0; i < spaces; ++i) put(' ');
    if (sign) put(neg ? '-' : '+');
    for (i32 i = 0; i < zeros; ++i) put('0');
    for (i32 i = 0; i < bn; ++i) put(body[i]);
    if (unit_sep) put(' ');
    for (const char* p = unit; p && *p; ++p) put(*p);
    dst[o] = '\0';
    return o;
}

i32 text_num_unit(char* dst, i32 cap, f32 v, i32 precision, TextUnit unit) {
    const TextNumSpec spec = {precision, 0, ' ', false, unit, false};
    return text_num(dst, cap, v, spec);
}

i32 text_percent(char* dst, i32 cap, f32 frac, i32 precision) {
    const TextNumSpec spec = {precision, 0, ' ', false, TEXT_UNIT_PERCENT, false};
    return text_num(dst, cap, frac * 100.0f, spec);
}

// ---------------------------------------------------------------------------
// Метрики, выравнивание, перенос, обрезка
// ---------------------------------------------------------------------------

i32 text_width(const char* s) { return str_len(s) * TEXT_ADVANCE; }

i32 text_width_n(const char* s, i32 n) {
    if (!s || n <= 0) return 0;
    i32 len = 0;
    while (len < n && s[len]) ++len;
    return len * TEXT_ADVANCE;
}

i32 text_chars_for_width(i32 width_px) {
    return width_px > 0 ? width_px / TEXT_ADVANCE : 0;
}

f32 text_align_offset(f32 width_px, f32 text_px, TextAlign a) {
    f32 off = 0.0f;
    if (a == TEXT_ALIGN_CENTER) off = (width_px - text_px) * 0.5f;
    else if (a == TEXT_ALIGN_RIGHT) off = width_px - text_px;
    return off > 0.0f ? off : 0.0f;
}

f32 text_align_x(f32 x, f32 width_px, const char* s, TextAlign a) {
    return x + text_align_offset(width_px, static_cast<f32>(text_width(s)), a);
}

i32 text_copy_span(char* dst, i32 cap, const char* begin, i32 len) {
    if (!dst || cap <= 0) return 0;
    i32 n = 0;
    if (begin)
        for (i32 i = 0; i < len && begin[i] && n < cap - 1; ++i) dst[n++] = begin[i];
    dst[n] = '\0';
    return n;
}

i32 text_ellipsis(char* dst, i32 cap, const char* src, i32 width_px) {
    if (!dst || cap <= 0) return 0;
    dst[0] = '\0';
    if (!src) return 0;
    i32 slen = 0;
    while (src[slen] && src[slen] != '\n') ++slen;
    const i32 maxc = text_chars_for_width(width_px);
    if (maxc <= 0) return 0;
    if (slen <= maxc) return text_copy_span(dst, cap, src, slen);
    const i32 dots = maxc >= 3 ? 3 : maxc;
    const i32 keep = maxc - dots;
    i32 n = text_copy_span(dst, cap, src, keep);
    for (i32 i = 0; i < dots && n < cap - 1; ++i) dst[n++] = '.';
    dst[n] = '\0';
    return n;
}

i32 text_truncate(char* dst, i32 cap, const char* src, i32 max_chars) {
    if (!dst || cap <= 0) return 0;
    dst[0] = '\0';
    if (!src || max_chars <= 0) return 0;
    i32 slen = 0;
    while (src[slen] && src[slen] != '\n' && slen < max_chars) ++slen;
    return text_copy_span(dst, cap, src, slen);
}

i32 text_pad(char* dst, i32 cap, const char* src, i32 width, TextAlign align, char pad) {
    if (!dst || cap <= 0) return 0;
    const i32 slen = str_len(src);
    const i32 total = width > slen ? width : slen;
    i32 left = 0;
    if (total > slen) {
        if (align == TEXT_ALIGN_RIGHT) left = total - slen;
        else if (align == TEXT_ALIGN_CENTER) left = (total - slen) / 2;
    }
    i32 n = 0;
    for (i32 i = 0; i < left && n < cap - 1; ++i) dst[n++] = pad;
    if (src)
        for (i32 i = 0; i < slen && n < cap - 1; ++i) dst[n++] = src[i];
    for (i32 i = 0; i < total - slen - left && n < cap - 1; ++i) dst[n++] = pad;
    dst[n] = '\0';
    return n;
}

void text_wrap_begin(TextWrap* w, const char* src, i32 width_px) {
    if (!w) return;
    w->src = src;
    // width_px <= 0 отключает перенос; иначе минимум один символ в строке.
    const i32 cw = text_chars_for_width(width_px);
    w->width_chars = width_px > 0 ? (cw > 0 ? cw : 1) : 0;
    w->pos = 0;
}

bool text_wrap_next(TextWrap* w, const char** begin, i32* len) {
    if (begin) *begin = nullptr;
    if (len) *len = 0;
    if (!w || !w->src) return false;

    const char* s = w->src;
    i32 pos = w->pos;
    // Пропускаем пробелы, переводы строк (в т.ч. CRLF) и пустые строки.
    for (;;) {
        while (s[pos] == ' ' || s[pos] == '\r') ++pos;
        if (s[pos] == '\n') { ++pos; continue; }
        break;
    }
    if (!s[pos]) { w->pos = pos; return false; }

    i32 end = pos;
    while (s[end] && s[end] != '\n') ++end;
    i32 line_end = end;
    while (line_end > pos && (s[line_end - 1] == ' ' || s[line_end - 1] == '\r')) --line_end;

    if (w->width_chars > 0 && line_end - pos > w->width_chars) {
        // Ищем последний пробел в пределах ширины; иначе жёсткий разрыв.
        const i32 cut = pos + w->width_chars;
        i32 brk = -1;
        for (i32 i = cut; i > pos; --i)
            if (s[i] == ' ') { brk = i; break; }
        if (brk > pos) {
            line_end = brk;
            w->pos = brk + 1;
        } else {
            line_end = cut;
            w->pos = cut;
        }
        while (line_end > pos && s[line_end - 1] == ' ') --line_end;
    } else {
        w->pos = s[end] ? end + 1 : end;
    }

    if (begin) *begin = s + pos;
    if (len) *len = line_end - pos;
    return true;
}

void text_block_begin(TextBlock* b, const char* src, f32 x, f32 y, i32 width_px,
                      i32 line_h, TextAlign align) {
    if (!b) return;
    text_wrap_begin(&b->wrap, src, width_px);
    b->x = x;
    b->y = y;
    b->width_px = width_px > 0 ? width_px : 0;
    b->line_h = line_h > 0 ? line_h : TEXT_LINE_H;
    b->align = align;
    b->line = 0;
}

bool text_block_next(TextBlock* b, TextLineSpan* out) {
    if (!b || !out) return false;
    const char* begin = nullptr;
    i32 len = 0;
    if (!text_wrap_next(&b->wrap, &begin, &len)) return false;
    out->text = begin;
    out->len = len;
    out->y = b->y + static_cast<f32>(b->line) * static_cast<f32>(b->line_h);
    const f32 tw = static_cast<f32>(len * TEXT_ADVANCE);
    out->x = b->x + text_align_offset(static_cast<f32>(b->width_px), tw, b->align);
    ++b->line;
    return true;
}

// ---------------------------------------------------------------------------
// Поля в стиле Betaflight
// ---------------------------------------------------------------------------

i32 text_field(char* dst, i32 cap, const char* label, const char* value) {
    return text_format(dst, cap, "%s: %s", label ? label : "", value ? value : "");
}

i32 text_field_num(char* dst, i32 cap, const char* label, f32 v, const TextNumSpec& spec) {
    char val[64];
    text_num(val, sizeof(val), v, spec);
    return text_field(dst, cap, label, val);
}

i32 text_pid(char* dst, i32 cap, const char* axis, f32 p, f32 i, f32 d, i32 precision) {
    const TextNumSpec spec = {precision, 0, ' ', false, TEXT_UNIT_NONE, false};
    char bp[32], bi[32], bd[32];
    text_num(bp, sizeof(bp), p, spec);
    text_num(bi, sizeof(bi), i, spec);
    text_num(bd, sizeof(bd), d, spec);
    return text_format(dst, cap, "%s P%s I%s D%s", axis ? axis : "", bp, bi, bd);
}

i32 text_rates(char* dst, i32 cap, f32 rc_rate, f32 rate, f32 expo) {
    const TextNumSpec spec = {2, 0, ' ', false, TEXT_UNIT_NONE, false};
    char a[32], b[32], c[32];
    text_num(a, sizeof(a), rc_rate, spec);
    text_num(b, sizeof(b), rate, spec);
    text_num(c, sizeof(c), expo, spec);
    return text_format(dst, cap, "RC %s RATE %s EXPO %s", a, b, c);
}

const char* text_arm_state(bool armed) { return armed ? "ARMED" : "DISARMED"; }
const char* text_link_state(bool connected) { return connected ? "CONNECTED" : "OFFLINE"; }

const char* text_bool(bool v, const char* on, const char* off) {
    if (v) return on ? on : "ON";
    return off ? off : "OFF";
}

} // namespace fs
