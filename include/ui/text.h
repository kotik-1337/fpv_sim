#pragma once
// A5-21: текстовые хелперы под HUD-шрифт 5×7 (глиф 5 px, шаг пера 6 px).
//
// HUD-шрифт (src/render/hud.cpp) знает только заглавные A-Z, цифры и
// '.', '-', ':', '%', '+', '/'; 'J' и 'X' в нём отсутствуют, строчных букв
// нет. Поэтому всё, что пойдёт в HUD, должно быть ASCII в верхнем регистре.
// UTF-8-суффиксы единиц ("°/с", "м/с", "В", "Гц") предусмотрены для меню и
// будущего Unicode-шрифта, но текущий HUD их не отрисует — для него есть
// ASCII-суффиксы ("D/S", "M/S", "V", "HZ").
//
// Геометрия: один символ занимает TEXT_ADVANCE = 6 px по горизонтали
// (5 px глиф + 1 px зазор), высота глифа TEXT_GLYPH_H = 7 px. Ширина строки
// в px считается как число символов * 6 — так же, как text_w() в ui.cpp.
//
// Соглашение о ширине:
//   - layout-функции (выравнивание, перенос, ellipsis) принимают width_px;
//   - буферные функции (числа, поля, padding) принимают ширину в символах.
//
// Всё без heap: результат пишется в буфер вызывающего. Функции возвращают
// фактическую длину строки без NUL. Числа форматируются вручную (целая и
// дробная части), поэтому вывод не зависит от локали: разделитель всегда '.'.

#include "core/types.h"
#include <cstdarg>

namespace fs {

// Метрики HUD-шрифта 5×7. Масштабированием/темой занимается ui/theme (Agent 5a).
constexpr i32 TEXT_GLYPH_W = 5;  // ширина глифа в px
constexpr i32 TEXT_GLYPH_H = 7;  // высота глифа в px
constexpr i32 TEXT_ADVANCE = 6;  // шаг пера: глиф + 1 px зазор
constexpr i32 TEXT_LINE_H  = 9;  // компактный межстрочный шаг (7 + 2)

// ---------------------------------------------------------------------------
// A5-21d: буферные хелперы без heap
// ---------------------------------------------------------------------------

// Безопасный vsnprintf: при cap > 0 строка всегда NUL-терминирована и запись
// не выходит за границу. Возвращает фактическую длину (может быть обрезана
// до cap-1). Фиксированный буфер без heap.
i32 text_vformat(char* dst, i32 cap, const char* fmt, va_list ap);
i32 text_format(char* dst, i32 cap, const char* fmt, ...);

// Дописывают в конец строки длиной len. len больше фактической длины
// обрезается до неё, так что возвращаемая длина всегда согласована с
// содержимым буфера. Возвращают новую фактическую длину (<= cap-1).
// Удобно для цепочек: n = text_format(...); n = text_appendf(dst, cap, n, ...);
i32 text_append(char* dst, i32 cap, i32 len, const char* src);
i32 text_appendf(char* dst, i32 cap, i32 len, const char* fmt, ...);

// Живой буфер поверх хранилища вызывающего (без heap): всегда NUL-терминирован.
struct TextBuf {
    char* data; // хранилище вызывающего
    i32 cap;    // ёмкость вместе с NUL
    i32 len;    // текущая длина без NUL
};

void text_buf_init(TextBuf* b, char* data, i32 cap);
void text_buf_clear(TextBuf* b);
// Перезаписывает содержимое с начала.
i32 text_buf_printf(TextBuf* b, const char* fmt, ...);
// Дописывает в конец.
i32 text_buf_appendf(TextBuf* b, const char* fmt, ...);
// Строка буфера ("" для пустого/неинициализированного).
const char* text_buf_cstr(const TextBuf* b);

// ---------------------------------------------------------------------------
// A5-21: числа с единицами
// ---------------------------------------------------------------------------

// Единицы HUD-значений. ASCII-суффикс рассчитан на шрифт 5×7 (без '°'
// и кириллицы), UTF-8-суффикс — для меню/будущего Unicode-шрифта.
enum TextUnit : u8 {
    TEXT_UNIT_NONE = 0,
    TEXT_UNIT_PERCENT,    // %     / %
    TEXT_UNIT_DEG_PER_S,  // D/S   / °/с  (угловая скорость)
    TEXT_UNIT_DEG,        // DEG   / °    (угол)
    TEXT_UNIT_MPS,        // M/S   / м/с  (скорость)
    TEXT_UNIT_VOLT,       // V     / В
    TEXT_UNIT_HZ,         // HZ    / Гц
    TEXT_UNIT_METER,      // M     / м
    TEXT_UNIT_AMP,        // A     / А
    TEXT_UNIT_COUNT
};

// Суффикс единицы без ведущего пробела. Форматтер сам ставит пробел между
// числом и единицей, кроме процента ("97.3%").
const char* text_unit_ascii(TextUnit u);
const char* text_unit_suffix(TextUnit u);

// Спецификация числа. Агрегатная инициализация:
//   const TextNumSpec s = {1, 0, ' ', false, TEXT_UNIT_MPS, false};
struct TextNumSpec {
    i32 precision;    // знаков после '.', clamp 0..6
    i32 width;        // мин. ширина числового поля в символах (0 = без выравнивания)
    char pad;         // ' '  — выравнивание вправо пробелами,
                      // '0'  — нули после знака (как %06.1f)
    bool always_sign; // true: всегда '+'/'-' перед числом
    TextUnit unit;    // единица (см. TextUnit)
    bool utf8_unit;   // true: UTF-8-суффикс, false: ASCII для HUD-шрифта
};

// Число с единицей в буфер: детерминированно, без локали и %f.
//   text_num(..., 12.34f, {1, 0, ' ', false, TEXT_UNIT_MPS, false}) -> "12.3 M/S"
//   text_num(...,  -1.5f, {1, 6, '0', false, TEXT_UNIT_VOLT, false}) -> "-001.5 V"
// Особые значения: NaN -> "NAN", ±Inf -> "INF"/"-INF", |v| >= 9e12 -> "OVF".
// width учитывает только число (знак, цифры, '.'), единица дописывается после.
i32 text_num(char* dst, i32 cap, f32 v, const TextNumSpec& spec);

// Обёртка без фиксированной ширины и принудительного знака.
i32 text_num_unit(char* dst, i32 cap, f32 v, i32 precision, TextUnit unit);

// Процент из доли 0..1: text_percent(dst, cap, 0.973f, 1) -> "97.3%".
i32 text_percent(char* dst, i32 cap, f32 frac, i32 precision);

// ---------------------------------------------------------------------------
// A5-21b: метрики, выравнивание, перенос, обрезка
// ---------------------------------------------------------------------------

// Ширина строки в px (шаг 6 px на символ, как text_w() в ui.cpp).
i32 text_width(const char* s);
i32 text_width_n(const char* s, i32 n);
// Сколько символов влезает в width_px.
i32 text_chars_for_width(i32 width_px);

enum TextAlign : u8 {
    TEXT_ALIGN_LEFT = 0,
    TEXT_ALIGN_CENTER,
    TEXT_ALIGN_RIGHT
};

// Смещение пера внутри поля width_px для текста шириной text_px.
// Отрицательное смещение (текст шире поля) прижимается к 0.
f32 text_align_offset(f32 width_px, f32 text_px, TextAlign a);
// x пера для строки s в поле [x, x + width_px] с выравниванием a.
f32 text_align_x(f32 x, f32 width_px, const char* s, TextAlign a);

// Копирует span [begin, begin+len) в dst с NUL. Возвращает фактическую длину.
// Нужен для многострочных блоков: TextLineSpan не NUL-терминирован.
i32 text_copy_span(char* dst, i32 cap, const char* begin, i32 len);

// Обрезка с ellipsis: если строка шире width_px, остаётся префикс и "...",
// чтобы результат был не шире width_px. Останавливается на '\n'.
i32 text_ellipsis(char* dst, i32 cap, const char* src, i32 width_px);
// Обрезка без ellipsis до max_chars символов (до '\n').
i32 text_truncate(char* dst, i32 cap, const char* src, i32 max_chars);

// Фиксированная ширина: дополняет src до width символов символом pad.
i32 text_pad(char* dst, i32 cap, const char* src, i32 width, TextAlign align, char pad);

// Перенос по словам: итератор без heap. width_px <= 0 отключает перенос.
// Строки выдаются без '\n' и хвостовых пробелов; пустые строки пропускаются;
// слово длиннее строки режется жёстко по ширине.
struct TextWrap {
    const char* src;
    i32 width_chars; // сколько символов помещается в строку
    i32 pos;         // текущая позиция в src
};

void text_wrap_begin(TextWrap* w, const char* src, i32 width_px);
// Очередная строка [*begin, *begin + *len) или false, когда всё выдано.
bool text_wrap_next(TextWrap* w, const char** begin, i32* len);

// Одна строка разложенного блока: span + позиция отрисовки.
struct TextLineSpan {
    const char* text; // не NUL-терминирована; копируйте через text_copy_span
    i32 len;
    f32 x;
    f32 y;
};

// Многострочный блок: перенос по ширине + выравнивание каждой строки
// в поле [x, x + width_px]; y растёт на line_h.
struct TextBlock {
    TextWrap wrap;
    f32 x, y;
    i32 width_px;
    i32 line_h;
    TextAlign align;
    i32 line;
};

void text_block_begin(TextBlock* b, const char* src, f32 x, f32 y, i32 width_px,
                      i32 line_h, TextAlign align);
bool text_block_next(TextBlock* b, TextLineSpan* out);

// ---------------------------------------------------------------------------
// A5-21c: поля в стиле Betaflight
// ---------------------------------------------------------------------------

// "LABEL: VALUE". Подпись передавайте заглавными: строчные HUD не рисует.
i32 text_field(char* dst, i32 cap, const char* label, const char* value);
// "LABEL: 12.3 M/S".
i32 text_field_num(char* dst, i32 cap, const char* label, f32 v, const TextNumSpec& spec);

// Строка PID: "ROLL P45 I80 D40" (precision по умолчанию 0).
i32 text_pid(char* dst, i32 cap, const char* axis, f32 p, f32 i, f32 d,
             i32 precision = 0);

// Строка rates: "RC 1.00 RATE 0.70 EXPO 0.30".
i32 text_rates(char* dst, i32 cap, f32 rc_rate, f32 rate, f32 expo);

// Состояния для HUD: "ARMED"/"DISARMED", "CONNECTED"/"OFFLINE".
const char* text_arm_state(bool armed);
const char* text_link_state(bool connected);
// Выбор из двух готовых строк: on при v == true, иначе off.
const char* text_bool(bool v, const char* on, const char* off);

} // namespace fs
