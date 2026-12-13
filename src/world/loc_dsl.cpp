#include "world/loc_dsl.h"
#include "world/texture_gen.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// ── Лексер ────────────────────────────────────────────────────────────
// Рукописный, без regex и без аллокаций: токены ссылаются на исходный
// текст (span), значения копируются в фиксированные буферы парсера.

enum TokKind : u32 {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_NUMBER,
    TOK_HEX,
    TOK_COLOR,
    TOK_STRING,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_COMMA
};

struct Token {
    TokKind kind;
    u32 line, col;
    const char* text;
    u32 len;
    f32 num;
    u32 hex;
    i64 int_value;    // точное целое, если is_integer
    bool is_integer;  // запись без '.' и экспоненты и влезает в i64
};

struct Lexer {
    const char* text;
    u32 len;
    u32 pos;
    u32 line;
    u32 col;
};

bool is_space_ch(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
bool is_digit_ch(char c) { return c >= '0' && c <= '9'; }
bool is_hex_ch(char c) {
    return is_digit_ch(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
bool is_ident_start_ch(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool is_ident_ch(char c) { return is_ident_start_ch(c) || is_digit_ch(c); }

u32 hex_value(char c) {
    if (c >= '0' && c <= '9') return static_cast<u32>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<u32>(c - 'a') + 10u;
    return static_cast<u32>(c - 'A') + 10u;
}

void lex_init(Lexer& lx, const char* text, u32 len) {
    lx.text = text;
    lx.len = len;
    lx.pos = 0;
    lx.line = 1;
    lx.col = 1;
}

char lex_peek(const Lexer& lx) {
    return lx.pos < lx.len ? lx.text[lx.pos] : '\0';
}
char lex_peek2(const Lexer& lx) {
    return lx.pos + 1 < lx.len ? lx.text[lx.pos + 1] : '\0';
}

void lex_advance(Lexer& lx) {
    if (lx.pos >= lx.len) return;
    if (lx.text[lx.pos] == '\n') {
        ++lx.line;
        lx.col = 1;
    } else {
        ++lx.col;
    }
    ++lx.pos;
}

// '#RRGGBB' распознаётся только когда дальше разделитель; иначе '#' —
// комментарий до конца строки (документированное правило).
bool looks_like_color(const Lexer& lx) {
    if (lx.pos + 6 >= lx.len) return false;
    for (u32 i = 1; i <= 6; ++i)
        if (!is_hex_ch(lx.text[lx.pos + i])) return false;
    const u32 after = lx.pos + 7;
    if (after >= lx.len) return true;
    const char c = lx.text[after];
    return is_space_ch(c) || c == '}' || c == '{' || c == ',' ||
           c == ']' || c == '[' || c == ')' || c == '(';
}

// Детерминированный разбор десятичного числа без locale/strtod.
f32 parse_decimal(const char* s, u32 n) {
    u32 i = 0;
    bool neg = false;
    if (i < n && (s[i] == '-' || s[i] == '+')) {
        neg = (s[i] == '-');
        ++i;
    }
    f64 v = 0.0;
    while (i < n && is_digit_ch(s[i])) {
        v = v * 10.0 + static_cast<f64>(s[i] - '0');
        ++i;
    }
    if (i < n && s[i] == '.') {
        ++i;
        f64 scale = 0.1;
        while (i < n && is_digit_ch(s[i])) {
            v += static_cast<f64>(s[i] - '0') * scale;
            scale *= 0.1;
            ++i;
        }
    }
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        bool eneg = false;
        if (i < n && (s[i] == '-' || s[i] == '+')) {
            eneg = (s[i] == '-');
            ++i;
        }
        i32 e = 0;
        while (i < n && is_digit_ch(s[i])) {
            e = e * 10 + (s[i] - '0');
            ++i;
        }
        f64 p = 1.0;
        for (i32 k = 0; k < e; ++k) p *= 10.0;
        v = eneg ? v / p : v * p;
    }
    return static_cast<f32>(neg ? -v : v);
}

// Точное целое из span числа: принимается только запись без '.' и
// экспоненты, влезающая в i64. Иначе is_integer остаётся false, и
// целочисленные читатели вернут RANGE вместо молчаливого округления f32.
void lex_exact_integer(const char* s, u32 n, Token& t) {
    u32 i = 0;
    bool neg = false;
    if (i < n && (s[i] == '-' || s[i] == '+')) {
        neg = (s[i] == '-');
        ++i;
    }
    u64 acc = 0;
    for (; i < n; ++i) {
        if (!is_digit_ch(s[i])) return;   // дробь/экспонента
        const u32 dig = static_cast<u32>(s[i] - '0');
        if (acc > (0xFFFFFFFFFFFFFFFFull - dig) / 10) return;
        acc = acc * 10 + dig;
    }
    if (acc > 0x7FFFFFFFFFFFFFFFull) return;
    t.is_integer = true;
    t.int_value = neg ? -static_cast<i64>(acc) : static_cast<i64>(acc);
}

bool lex_next(Lexer& lx, Token& t, LocError& err) {
    // Пробелы и комментарии.
    for (;;) {
        while (lx.pos < lx.len && is_space_ch(lx.text[lx.pos])) lex_advance(lx);
        if (lx.pos < lx.len && lx.text[lx.pos] == '#' && !looks_like_color(lx)) {
            while (lx.pos < lx.len && lx.text[lx.pos] != '\n') lex_advance(lx);
            continue;
        }
        break;
    }

    t.line = lx.line;
    t.col = lx.col;
    t.text = lx.text + lx.pos;
    t.len = 0;
    t.num = 0.0f;
    t.hex = 0;
    t.int_value = 0;
    t.is_integer = false;

    if (lx.pos >= lx.len) {
        t.kind = TOK_EOF;
        return true;
    }

    const char c = lx.text[lx.pos];

    // Односимвольные разделители.
    switch (c) {
        case '{': t.kind = TOK_LBRACE;   lex_advance(lx); return true;
        case '}': t.kind = TOK_RBRACE;   lex_advance(lx); return true;
        case '(': t.kind = TOK_LPAREN;   lex_advance(lx); return true;
        case ')': t.kind = TOK_RPAREN;   lex_advance(lx); return true;
        case '[': t.kind = TOK_LBRACKET; lex_advance(lx); return true;
        case ']': t.kind = TOK_RBRACKET; lex_advance(lx); return true;
        case ',': t.kind = TOK_COMMA;    lex_advance(lx); return true;
        default: break;
    }

    // Цвет #RRGGBB (валидность проверена looks_like_color).
    if (c == '#') {
        u32 v = 0;
        lex_advance(lx);
        for (u32 i = 0; i < 6; ++i) {
            v = (v << 4) | hex_value(lx.text[lx.pos]);
            lex_advance(lx);
        }
        t.kind = TOK_COLOR;
        t.hex = v;
        t.len = 7;
        return true;
    }

    // Строка "…" (span без кавычек; escape-последовательности сохраняются).
    if (c == '"') {
        lex_advance(lx);
        const u32 start = lx.pos;
        while (lx.pos < lx.len && lx.text[lx.pos] != '"') {
            if (lx.text[lx.pos] == '\n') {
                err.code = LOC_ERR_SYNTAX;
                err.line = t.line;
                err.col = t.col;
                std::snprintf(err.message, LOC_MSG_MAX, "незакрытая строка");
                return false;
            }
            if (lx.text[lx.pos] == '\\' && lx.pos + 1 < lx.len) lex_advance(lx);
            lex_advance(lx);
        }
        if (lx.pos >= lx.len) {
            err.code = LOC_ERR_SYNTAX;
            err.line = t.line;
            err.col = t.col;
            std::snprintf(err.message, LOC_MSG_MAX, "незакрытая строка");
            return false;
        }
        t.kind = TOK_STRING;
        t.text = lx.text + start;
        t.len = lx.pos - start;
        lex_advance(lx);   // закрывающая кавычка
        return true;
    }

    // Число/hex.
    if (is_digit_ch(c) || c == '-' || c == '+') {
        const u32 start = lx.pos;
        const bool has_sign = (c == '-' || c == '+');
        if (has_sign) lex_advance(lx);
        if (!is_digit_ch(lex_peek(lx))) {
            err.code = LOC_ERR_SYNTAX;
            err.line = t.line;
            err.col = t.col;
            std::snprintf(err.message, LOC_MSG_MAX, "некорректное число");
            return false;
        }
        // Hex только без знака: 0x…
        if (!has_sign && lex_peek(lx) == '0' &&
            (lex_peek2(lx) == 'x' || lex_peek2(lx) == 'X') &&
            lx.pos + 2 < lx.len && is_hex_ch(lx.text[lx.pos + 2])) {
            lex_advance(lx);   // 0
            lex_advance(lx);   // x
            u32 v = 0;
            bool over = false;
            while (is_hex_ch(lex_peek(lx))) {
                const u32 dig = hex_value(lex_peek(lx));
                if (v > (0xFFFFFFFFu - dig) / 16) over = true;
                else v = (v << 4) | dig;
                lex_advance(lx);
            }
            if (over) {
                err.code = LOC_ERR_RANGE;
                err.line = t.line;
                err.col = t.col;
                std::snprintf(err.message, LOC_MSG_MAX,
                              "hex-число больше 32 бит (без молчаливого обрезания)");
                return false;
            }
            t.kind = TOK_HEX;
            t.hex = v;
            t.len = lx.pos - start;
            return true;
        }
        while (is_digit_ch(lex_peek(lx))) lex_advance(lx);
        if (lex_peek(lx) == '.') {
            lex_advance(lx);
            while (is_digit_ch(lex_peek(lx))) lex_advance(lx);
        }
        if (lex_peek(lx) == 'e' || lex_peek(lx) == 'E') {
            const u32 save_pos = lx.pos;
            const u32 save_col = lx.col;
            lex_advance(lx);
            if (lex_peek(lx) == '-' || lex_peek(lx) == '+') lex_advance(lx);
            if (is_digit_ch(lex_peek(lx))) {
                while (is_digit_ch(lex_peek(lx))) lex_advance(lx);
            } else {
                lx.pos = save_pos;
                lx.col = save_col;
            }
        }
        t.kind = TOK_NUMBER;
        t.len = lx.pos - start;
        t.num = parse_decimal(lx.text + start, t.len);
        lex_exact_integer(lx.text + start, t.len, t);
        return true;
    }

    // Идентификатор.
    if (is_ident_start_ch(c)) {
        const u32 start = lx.pos;
        while (is_ident_ch(lex_peek(lx))) lex_advance(lx);
        t.kind = TOK_IDENT;
        t.text = lx.text + start;
        t.len = lx.pos - start;
        return true;
    }

    err.code = LOC_ERR_SYNTAX;
    err.line = t.line;
    err.col = t.col;
    std::snprintf(err.message, LOC_MSG_MAX, "недопустимый символ '%c'", c);
    return false;
}

// ── Парсер ────────────────────────────────────────────────────────────
struct Parser {
    Lexer lx;
    Token tok;
    LocError* err;
    bool failed;
};

bool tok_is(const Token& t, const char* s) {
    if (t.kind != TOK_IDENT) return false;
    u32 n = 0;
    while (s[n]) ++n;
    return n == t.len && std::memcmp(t.text, s, n) == 0;
}

void format_msg(char* dst, u32 cap, const char* fmt, va_list ap) {
    std::vsnprintf(dst, cap, fmt, ap);
}

bool failf(Parser& p, LocErrorCode code, u32 line, u32 col, const char* fmt, ...) {
    // Ошибка лексера уже зафиксирована в p.err: не перезаписываем её
    // вторичным «ожидалось …».
    if (p.failed) return false;
    p.failed = true;
    p.err->code = code;
    p.err->line = line;
    p.err->col = col;
    va_list ap;
    va_start(ap, fmt);
    format_msg(p.err->message, LOC_MSG_MAX, fmt, ap);
    va_end(ap);
    return false;
}

void advance(Parser& p) {
    if (p.failed) return;
    LocError lex_err;
    lex_err.code = LOC_ERR_NONE;
    lex_err.line = 0;
    lex_err.col = 0;
    lex_err.file[0] = 0;
    lex_err.message[0] = 0;
    if (!lex_next(p.lx, p.tok, lex_err)) {
        p.failed = true;
        *p.err = lex_err;
    }
}

bool expect(Parser& p, TokKind k, const char* what) {
    if (p.failed) return false;
    if (p.tok.kind == k) {
        advance(p);
        return true;
    }
    if (p.tok.kind == TOK_EOF)
        return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                     "неожиданный конец файла: ожидалось %s", what);
    return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                 "ожидалось %s", what);
}

bool accept(Parser& p, TokKind k) {
    if (p.tok.kind != k) return false;
    advance(p);
    return true;
}

void join_names(const char* const* names, u32 n, char* dst, u32 cap) {
    u32 off = 0;
    dst[0] = 0;
    for (u32 i = 0; i < n && off + 1 < cap; ++i) {
        const int w = std::snprintf(dst + off, cap - off, "%s%s",
                                    i ? ", " : "", names[i]);
        if (w > 0) off += static_cast<u32>(w);
    }
}

bool unknown_key(Parser& p, const char* block, const char* const* keys, u32 n) {
    char allowed[LOC_MSG_MAX];
    join_names(keys, n, allowed, LOC_MSG_MAX);
    return failf(p, LOC_ERR_UNKNOWN_KEY, p.tok.line, p.tok.col,
                 "неизвестный ключ '%.*s' в блоке %s (допустимо: %s)",
                 static_cast<int>(p.tok.len), p.tok.text, block, allowed);
}

i32 find_key(const Token& t, const char* const* keys, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (tok_is(t, keys[i])) return static_cast<i32>(i);
    return -1;
}

// ── Чтение значений ──────────────────────────────────────────────────

bool read_num(Parser& p, f32& out, const char* field) {
    if (p.tok.kind != TOK_NUMBER)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось число для '%s'", field);
    const f32 v = p.tok.num;
    if (!std::isfinite(v) || std::fabs(v) > LOC_NUM_MAX)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' вне допустимого диапазона ±%g: %g", field,
                     static_cast<double>(LOC_NUM_MAX), static_cast<double>(v));
    out = v;
    advance(p);
    return true;
}

bool read_int(Parser& p, u32& out, const char* field) {
    if (p.tok.kind != TOK_NUMBER)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось целое число для '%s'", field);
    if (!p.tok.is_integer)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' должно быть целым без точки/экспоненты", field);
    if (p.tok.int_value < 0 || p.tok.int_value > 0xFFFFFFFFll)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' вне диапазона u32: %lld", field,
                     static_cast<long long>(p.tok.int_value));
    out = static_cast<u32>(p.tok.int_value);
    advance(p);
    return true;
}

bool read_i32_range(Parser& p, i32& out, const char* field, i32 lo, i32 hi) {
    if (p.tok.kind != TOK_NUMBER)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось целое число для '%s'", field);
    if (!p.tok.is_integer)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' должно быть целым без точки/экспоненты", field);
    const i64 v = p.tok.int_value;
    const u32 line = p.tok.line;
    const u32 col = p.tok.col;
    advance(p);
    if (v < static_cast<i64>(lo) || v > static_cast<i64>(hi))
        return failf(p, LOC_ERR_RANGE, line, col,
                     "'%s' вне диапазона [%d, %d]: %lld", field, lo, hi,
                     static_cast<long long>(v));
    out = static_cast<i32>(v);
    return true;
}

bool read_num_range(Parser& p, f32& out, const char* field, f32 lo, f32 hi) {
    if (p.tok.kind != TOK_NUMBER)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось число для '%s'", field);
    const f32 v = p.tok.num;
    const u32 line = p.tok.line;
    const u32 col = p.tok.col;
    out = v;
    advance(p);
    if (!(v >= lo && v <= hi))
        return failf(p, LOC_ERR_RANGE, line, col,
                     "'%s' вне диапазона [%g, %g]: %g", field,
                     static_cast<double>(lo), static_cast<double>(hi),
                     static_cast<double>(v));
    return true;
}

bool read_int_range(Parser& p, u32& out, const char* field, u32 lo, u32 hi) {
    if (p.tok.kind != TOK_NUMBER)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось целое число для '%s'", field);
    if (!p.tok.is_integer)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' должно быть целым без точки/экспоненты", field);
    if (p.tok.int_value < 0 || p.tok.int_value > 0xFFFFFFFFll)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "'%s' вне диапазона u32: %lld", field,
                     static_cast<long long>(p.tok.int_value));
    const u32 v = static_cast<u32>(p.tok.int_value);
    const u32 line = p.tok.line;
    const u32 col = p.tok.col;
    advance(p);
    if (v < lo || v > hi)
        return failf(p, LOC_ERR_RANGE, line, col,
                     "'%s' вне диапазона [%u, %u]: %u", field, lo, hi, v);
    out = v;
    return true;
}

bool read_hex_u32(Parser& p, u32& out, const char* field) {
    if (p.tok.kind == TOK_HEX) {
        out = p.tok.hex;
        advance(p);
        return true;
    }
    return read_int(p, out, field);
}

bool read_color(Parser& p, Vec3& out, const char* field) {
    if (p.tok.kind != TOK_COLOR)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидался цвет #RRGGBB для '%s'", field);
    const u32 v = p.tok.hex;
    out = Vec3{static_cast<f32>((v >> 16) & 0xFFu) / 255.0f,
               static_cast<f32>((v >> 8) & 0xFFu) / 255.0f,
               static_cast<f32>(v & 0xFFu) / 255.0f};
    advance(p);
    return true;
}

bool read_ident_text(Parser& p, char* dst, u32 cap, const char* field) {
    if (p.tok.kind != TOK_IDENT && p.tok.kind != TOK_STRING)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось имя или строка для '%s'", field);
    if (p.tok.len + 1 > cap)
        return failf(p, LOC_ERR_RANGE, p.tok.line, p.tok.col,
                     "слишком длинное значение '%s' (макс %u)", field, cap - 1);
    u32 w = 0;
    for (u32 i = 0; i < p.tok.len; ++i) {
        char c = p.tok.text[i];
        if (c == '\\' && i + 1 < p.tok.len) {
            ++i;
            c = p.tok.text[i];
            if (c == 'n') c = ' ';
        }
        dst[w++] = c;
    }
    dst[w] = 0;
    advance(p);
    return true;
}

bool read_bool(Parser& p, u32& out, const char* field) {
    if (p.tok.kind == TOK_NUMBER && p.tok.is_integer &&
        (p.tok.int_value == 0 || p.tok.int_value == 1)) {
        out = static_cast<u32>(p.tok.int_value);
        advance(p);
        return true;
    }
    if (tok_is(p.tok, "true") || tok_is(p.tok, "on")) {
        out = 1;
        advance(p);
        return true;
    }
    if (tok_is(p.tok, "false") || tok_is(p.tok, "off")) {
        out = 0;
        advance(p);
        return true;
    }
    return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                 "ожидалось 0/1 (true/false) для '%s'", field);
}

bool read_enum(Parser& p, const char* field, const char* const* names, u32 n,
               u32& out) {
    if (p.tok.kind != TOK_IDENT)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось значение '%s' (идентификатор)", field);
    for (u32 i = 0; i < n; ++i) {
        if (tok_is(p.tok, names[i])) {
            out = i;
            advance(p);
            return true;
        }
    }
    char allowed[LOC_MSG_MAX];
    join_names(names, n, allowed, LOC_MSG_MAX);
    return failf(p, LOC_ERR_ENUM, p.tok.line, p.tok.col,
                 "недопустимое значение '%.*s' для '%s' (допустимо: %s)",
                 static_cast<int>(p.tok.len), p.tok.text, field, allowed);
}

bool read_vec3(Parser& p, Vec3& out, const char* field) {
    f32 x = 0.0f, y = 0.0f, z = 0.0f;
    if (!read_num(p, x, field)) return false;
    if (!read_num(p, y, field)) return false;
    if (!read_num(p, z, field)) return false;
    out = Vec3{x, y, z};
    return true;
}

bool read_paren_vec3(Parser& p, Vec3& out, const char* field) {
    if (!expect(p, TOK_LPAREN, "'('")) return false;
    f32 c[3] = {0.0f, 0.0f, 0.0f};
    for (u32 i = 0; i < 3; ++i) {
        if (i) accept(p, TOK_COMMA);   // запятые необязательны
        if (!read_num(p, c[i], field)) return false;
    }
    if (!expect(p, TOK_RPAREN, "')'")) return false;
    out = Vec3{c[0], c[1], c[2]};
    return true;
}

// ── Таблицы ключей и enum-имён ────────────────────────────────────────

const char* const ARCH_NAMES[LOC_ARCH_COUNT] = {"open", "garage", "stadium"};
const char* const TERRAIN_MODE_NAMES[LOC_TERRAIN_MODE_COUNT] = {
    "flat", "heightfield", "bowl", "levels"};
const char* const LIGHT_MODE_NAMES[LOC_LIGHT_MODE_COUNT] = {
    "outdoor_day", "outdoor_dusk", "interior", "night_stadium"};
const char* const PLACE_NAMES[LOC_PLACE_COUNT] = {
    "floor", "ceiling", "wall", "grid", "bay",
    "stand", "ridge", "corner", "track", "platform"};
// Таксономия ворот v2 (docs/features/world-locations.md §3, A3-32).
const char* const GATE_TYPE_NAMES[13] = {
    "square", "champ", "hex", "ring", "arch", "lite", "micro",
    "dive", "launch", "flags", "start", "ladder", "check"};
// Модульные киты верхнего уровня (дефолты архетипов, loc_defaults).
const char* const KIT_NAMES[LOC_KIT_NAME_COUNT] = {
    "open_rocks_v1", "garage_concrete_v1", "stadium_modular_v1"};
// Имена WorldMaterial в его порядке (world/texture_gen.h, владелец 3e).
const char* const MATERIAL_NAMES[LOC_MATERIAL_NAME_COUNT] = {
    "ground", "ground_rock", "track", "concrete", "brick", "metal",
    "gate", "gate_flag", "tunnel", "obstacle", "rock", "wood",
    "foliage", "drone", "marker", "hazard"};
static_assert(WORLD_MAT_TILE_COUNT == LOC_MATERIAL_NAME_COUNT,
              "реестр имён материалов должен совпадать с WorldMaterial");

const char* const TERRAIN_KEYS[8] = {
    "mode", "cell", "height_max", "base",
    "corridor_flat_in", "corridor_flat_out", "floor_z", "ceiling_z"};
const char* const PALETTE_KEYS[9] = {
    "ground", "rock", "track", "accent", "glow",
    "sky", "fog", "foliage", "metal"};
const char* const LIGHTING_KEYS[5] = {
    "mode", "key_dir", "key", "ambient", "fog_density"};
const char* const ZONE_KEYS[8] = {
    "rect", "circle", "ring", "floor", "ceiling", "theme", "tag", "overlap"};
const char* const RULE_KEYS[11] = {
    "kit", "count", "place", "zone", "grid", "jitter",
    "scale_min", "scale_max", "material", "cluster", "clearance"};
const char* const ANCHOR_KEYS[3] = {"pos", "normal", "up"};
const char* const SECTOR_KEYS[4] = {"from", "to", "style", "palette"};
const char* const GATE_KEYS[5] = {"at", "height", "size", "angle", "anchor"};
const char* const CONSTRAINT_KEYS[8] = {
    "corridor_clear", "gate_clear", "max_verts", "max_gates",
    "min_gate_spacing", "max_turn_deg", "climb_max_deg", "track_length"};

i32 find_cstr(const char* s, const char* const* names, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (std::strcmp(s, names[i]) == 0) return static_cast<i32>(i);
    return -1;
}

// Проверка значения по реестру имён: пусто разрешено флагом allow_empty.
bool check_registry(Parser& p, const char* value, const char* field,
                    const char* const* names, u32 n, bool allow_empty,
                    u32 line) {
    if (!value[0]) {
        if (allow_empty) return true;
        return failf(p, LOC_ERR_REQUIRED, line, 0,
                     "'%s' не может быть пустым", field);
    }
    if (find_cstr(value, names, n) >= 0) return true;
    char allowed[LOC_MSG_MAX];
    join_names(names, n, allowed, LOC_MSG_MAX);
    return failf(p, LOC_ERR_ENUM, line, 0,
                 "недопустимое значение '%s' для '%s' (допустимо: %s)",
                 value, field, allowed);
}

// ── Блоки ────────────────────────────────────────────────────────────

bool check_capacity(Parser& p, u32 used, u32 max, const char* what) {
    if (used < max) return true;
    return failf(p, LOC_ERR_CAPACITY, p.tok.line, p.tok.col,
                 "превышен лимит %s: %u", what, max);
}

bool parse_terrain(Parser& p, LocationDesc& d) {
    if (!expect(p, TOK_LBRACE, "'{' после 'terrain'")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока terrain");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке terrain");
        const i32 k = find_key(p.tok, TERRAIN_KEYS, 8);
        if (k < 0) return unknown_key(p, "terrain", TERRAIN_KEYS, 8);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке terrain", TERRAIN_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0:
                if (!read_enum(p, "mode", TERRAIN_MODE_NAMES,
                               LOC_TERRAIN_MODE_COUNT, d.terrain_mode)) return false;
                break;
            case 1: if (!read_num_range(p, d.terrain_cell, "cell", 0.25f, 32.0f)) return false; break;
            case 2: if (!read_num_range(p, d.terrain_height_max, "height_max", 0.0f, 200.0f)) return false; break;
            case 3: if (!read_num_range(p, d.terrain_base, "base", -100.0f, 100.0f)) return false; break;
            case 4: if (!read_num_range(p, d.corridor_flat_in, "corridor_flat_in", 0.0f, 200.0f)) return false; break;
            case 5: if (!read_num_range(p, d.corridor_flat_out, "corridor_flat_out", 0.0f, 200.0f)) return false; break;
            case 6: if (!read_num_range(p, d.floor_z, "floor_z", -100.0f, 100.0f)) return false; break;
            default: if (!read_num_range(p, d.ceiling_z, "ceiling_z", -100.0f, 200.0f)) return false; break;
        }
    }
    advance(p);
    return true;
}

bool parse_palette(Parser& p, LocationDesc& d) {
    if (!expect(p, TOK_LBRACE, "'{' после 'palette'")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока palette");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке palette");
        const i32 k = find_key(p.tok, PALETTE_KEYS, 9);
        if (k < 0) return unknown_key(p, "palette", PALETTE_KEYS, 9);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке palette", PALETTE_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0: if (!read_color(p, d.pal_ground, "ground")) return false; break;
            case 1: if (!read_color(p, d.pal_rock, "rock")) return false; break;
            case 2: if (!read_color(p, d.pal_track, "track")) return false; break;
            case 3: if (!read_color(p, d.pal_accent, "accent")) return false; break;
            case 4: if (!read_color(p, d.pal_glow, "glow")) return false; break;
            case 5: if (!read_color(p, d.pal_sky, "sky")) return false; break;
            case 6: if (!read_num_range(p, d.pal_fog, "fog", 0.0f, 1.0f)) return false; break;
            case 7: if (!read_color(p, d.pal_foliage, "foliage")) return false; break;
            default: if (!read_color(p, d.pal_metal, "metal")) return false; break;
        }
    }
    advance(p);
    return true;
}

bool parse_lighting(Parser& p, LocationDesc& d) {
    if (!expect(p, TOK_LBRACE, "'{' после 'lighting'")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока lighting");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке lighting");
        const i32 k = find_key(p.tok, LIGHTING_KEYS, 5);
        if (k < 0) return unknown_key(p, "lighting", LIGHTING_KEYS, 5);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке lighting", LIGHTING_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0:
                if (!read_enum(p, "mode", LIGHT_MODE_NAMES,
                               LOC_LIGHT_MODE_COUNT, d.light_mode)) return false;
                break;
            case 1: if (!read_vec3(p, d.light_key_dir, "key_dir")) return false; break;
            case 2: if (!read_num_range(p, d.light_key, "key", 0.0f, 100.0f)) return false; break;
            case 3: if (!read_num_range(p, d.light_ambient, "ambient", 0.0f, 100.0f)) return false; break;
            default: if (!read_num_range(p, d.light_fog_density, "fog_density", 0.0f, 10.0f)) return false; break;
        }
    }
    advance(p);
    return true;
}

i32 find_zone(const LocationDesc& d, const char* name) {
    for (u32 i = 0; i < d.zone_count; ++i)
        if (std::strcmp(d.zones[i].name, name) == 0) return static_cast<i32>(i);
    return -1;
}

bool parse_zone(Parser& p, LocationDesc& d) {
    if (!check_capacity(p, d.zone_count, LOC_MAX_ZONES, "зон")) return false;
    LocZone z;
    z = LocZone{};
    z.line = p.tok.line;
    advance(p);
    if (!read_ident_text(p, z.name, LOC_IDENT_MAX, "zone")) return false;
    if (find_zone(d, z.name) >= 0)
        return failf(p, LOC_ERR_DUPLICATE, z.line, 0,
                     "дубль имени зоны '%s'", z.name);
    if (!expect(p, TOK_LBRACE, "'{' после имени зоны")) return false;
    u32 seen = 0;
    u32 has_shape = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока zone");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке zone");
        const i32 k = find_key(p.tok, ZONE_KEYS, 8);
        if (k < 0) return unknown_key(p, "zone", ZONE_KEYS, 8);
        const u32 bit = (k < 3) ? 1u : (1u << static_cast<u32>(k));
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке zone", ZONE_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0:
                z.shape = LOC_ZONE_RECT;
                has_shape = 1;
                for (u32 i = 0; i < 4; ++i)
                    if (!read_num(p, z.p[i], "rect")) return false;
                break;
            case 1:
                z.shape = LOC_ZONE_CIRCLE;
                has_shape = 1;
                for (u32 i = 0; i < 3; ++i)
                    if (!read_num(p, z.p[i], "circle")) return false;
                break;
            case 2:
                z.shape = LOC_ZONE_RING;
                has_shape = 1;
                for (u32 i = 0; i < 2; ++i)
                    if (!read_num(p, z.p[i], "ring")) return false;
                break;
            case 3: if (!read_num_range(p, z.floor, "floor", -1000.0f, 1000.0f)) return false; break;
            case 4: if (!read_num_range(p, z.ceiling, "ceiling", -1000.0f, 1000.0f)) return false; break;
            case 5: if (!read_ident_text(p, z.theme, LOC_TAG_MAX, "theme")) return false; break;
            case 6: if (!read_ident_text(p, z.tag, LOC_TAG_MAX, "tag")) return false; break;
            default: if (!read_bool(p, z.overlap, "overlap")) return false; break;
        }
    }
    advance(p);
    if (!has_shape)
        return failf(p, LOC_ERR_REQUIRED, z.line, 0,
                     "зона '%s': не задана форма (rect | circle | ring)", z.name);
    d.zones[d.zone_count++] = z;
    return true;
}

i32 find_rule(const LocationDesc& d, const char* name) {
    for (u32 i = 0; i < d.rule_count; ++i)
        if (std::strcmp(d.rules[i].name, name) == 0) return static_cast<i32>(i);
    return -1;
}

bool parse_rule(Parser& p, LocationDesc& d) {
    if (!check_capacity(p, d.rule_count, LOC_MAX_RULES, "правил")) return false;
    LocRule r;
    r = LocRule{};
    r.line = p.tok.line;
    r.count = 1;
    r.scale_min = 1.0f;
    r.scale_max = 1.0f;
    advance(p);
    if (!read_ident_text(p, r.name, LOC_IDENT_MAX, "rule")) return false;
    if (find_rule(d, r.name) >= 0)
        return failf(p, LOC_ERR_DUPLICATE, r.line, 0,
                     "дубль имени правила '%s'", r.name);
    if (!expect(p, TOK_LBRACE, "'{' после имени правила")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока rule");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке rule");
        const i32 k = find_key(p.tok, RULE_KEYS, 11);
        if (k < 0) return unknown_key(p, "rule", RULE_KEYS, 11);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке rule", RULE_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0: if (!read_ident_text(p, r.kit, LOC_IDENT_MAX, "kit")) return false; break;
            case 1: if (!read_int_range(p, r.count, "count", 0, LOC_RULE_COUNT_MAX)) return false; break;
            case 2:
                if (!read_enum(p, "place", PLACE_NAMES, LOC_PLACE_COUNT, r.place)) return false;
                break;
            case 3: if (!read_ident_text(p, r.zone, LOC_IDENT_MAX, "zone")) return false; break;
            case 4:
                if (!read_num_range(p, r.grid_dx, "grid", 0.0f, 1000.0f)) return false;
                if (!read_num_range(p, r.grid_dy, "grid", 0.0f, 1000.0f)) return false;
                break;
            case 5: if (!read_num_range(p, r.jitter, "jitter", 0.0f, 1000.0f)) return false; break;
            case 6: if (!read_num_range(p, r.scale_min, "scale_min", 0.001f, 1000.0f)) return false; break;
            case 7: if (!read_num_range(p, r.scale_max, "scale_max", 0.001f, 1000.0f)) return false; break;
            case 8: {
                const u32 line = p.tok.line;
                if (!read_ident_text(p, r.material, LOC_IDENT_MAX, "material")) return false;
                if (!check_registry(p, r.material, "material", MATERIAL_NAMES,
                                    LOC_MATERIAL_NAME_COUNT, true, line)) return false;
                break;
            }
            case 9: if (!read_num_range(p, r.cluster, "cluster", 0.0f, 1000.0f)) return false; break;
            default: if (!read_num_range(p, r.clearance, "clearance", 0.0f, 1000.0f)) return false; break;
        }
    }
    advance(p);
    if (!r.kit[0])
        return failf(p, LOC_ERR_REQUIRED, r.line, 0,
                     "правило '%s': не задан 'kit'", r.name);
    d.rules[d.rule_count++] = r;
    return true;
}

i32 find_anchor(const LocationDesc& d, const char* name) {
    for (u32 i = 0; i < d.anchor_count; ++i)
        if (std::strcmp(d.anchors[i].name, name) == 0) return static_cast<i32>(i);
    return -1;
}

bool parse_anchor(Parser& p, LocationDesc& d) {
    if (!check_capacity(p, d.anchor_count, LOC_MAX_ANCHORS, "якорей")) return false;
    LocAnchor a;
    a = LocAnchor{};
    a.line = p.tok.line;
    a.normal = Vec3{0.0f, 0.0f, 1.0f};
    a.up = 1;
    advance(p);
    if (!read_ident_text(p, a.name, LOC_IDENT_MAX, "anchor")) return false;
    if (find_anchor(d, a.name) >= 0)
        return failf(p, LOC_ERR_DUPLICATE, a.line, 0,
                     "дубль имени якоря '%s'", a.name);
    if (!expect(p, TOK_LBRACE, "'{' после имени якоря")) return false;
    u32 seen = 0;
    u32 has_pos = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока anchor");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке anchor");
        const i32 k = find_key(p.tok, ANCHOR_KEYS, 3);
        if (k < 0) return unknown_key(p, "anchor", ANCHOR_KEYS, 3);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке anchor", ANCHOR_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0:
                if (!read_vec3(p, a.pos, "pos")) return false;
                has_pos = 1;
                break;
            case 1: if (!read_vec3(p, a.normal, "normal")) return false; break;
            default: if (!read_bool(p, a.up, "up")) return false; break;
        }
    }
    advance(p);
    if (!has_pos)
        return failf(p, LOC_ERR_REQUIRED, a.line, 0,
                     "якорь '%s': не задан 'pos'", a.name);
    d.anchors[d.anchor_count++] = a;
    return true;
}

bool parse_sector_block(Parser& p, LocSector& s) {
    if (!expect(p, TOK_LBRACE, "'{' после имени сектора")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока sector");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке sector");
        const i32 k = find_key(p.tok, SECTOR_KEYS, 4);
        if (k < 0) return unknown_key(p, "sector", SECTOR_KEYS, 4);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке sector", SECTOR_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0: if (!read_num(p, s.from, "from")) return false; break;
            case 1: if (!read_num(p, s.to, "to")) return false; break;
            case 2: {
                const u32 line = p.tok.line;
                if (!read_ident_text(p, s.style, LOC_IDENT_MAX, "style")) return false;
                if (!check_registry(p, s.style, "style", GATE_TYPE_NAMES, 13,
                                    true, line)) return false;
                break;
            }
            default: {
                if (!read_i32_range(p, s.palette, "palette", -1,
                                    static_cast<i32>(LOC_SECTOR_THEME_MAX) - 1))
                    return false;
                break;
            }
        }
    }
    advance(p);
    if (s.from >= s.to)
        return failf(p, LOC_ERR_SEMANTIC, s.line, 0,
                     "сектор '%s': from (%g) должен быть меньше to (%g)",
                     s.name, static_cast<double>(s.from), static_cast<double>(s.to));
    if (s.from < 0.0f || s.to > 1.0f)
        return failf(p, LOC_ERR_RANGE, s.line, 0,
                     "сектор '%s': диапазон [%g, %g] вне [0,1]",
                     s.name, static_cast<double>(s.from), static_cast<double>(s.to));
    return true;
}

bool parse_gate_block(Parser& p, LocGate& g) {
    if (!expect(p, TOK_LBRACE, "'{' после типа ворот")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока gate");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке gate");
        const i32 k = find_key(p.tok, GATE_KEYS, 5);
        if (k < 0) return unknown_key(p, "gate", GATE_KEYS, 5);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке gate", GATE_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0: if (!read_num_range(p, g.at, "at", 0.0f, 1000000.0f)) return false; break;
            case 1: if (!read_num_range(p, g.height, "height", 0.0f, 100.0f)) return false; break;
            case 2:
                if (!read_num_range(p, g.size_w, "size", 0.01f, 100.0f)) return false;
                if (!read_num_range(p, g.size_h, "size", 0.01f, 100.0f)) return false;
                break;
            case 3: if (!read_num_range(p, g.angle, "angle", -90.0f, 90.0f)) return false; break;
            default: if (!read_ident_text(p, g.anchor, LOC_IDENT_MAX, "anchor")) return false; break;
        }
    }
    advance(p);
    return true;
}

bool parse_start_item(Parser& p, LocationDesc& d) {
    if (d.route_has_start)
        return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                     "дубль 'start' в route");
    advance(p);
    if (!read_paren_vec3(p, d.route_start, "start")) return false;
    if (!tok_is(p.tok, "heading"))
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось 'heading' после start (...)");
    advance(p);
    if (!read_num_range(p, d.route_heading, "heading", -360.0f, 360.0f)) return false;
    d.route_has_start = 1;
    return true;
}

bool parse_route(Parser& p, LocationDesc& d) {
    if (!expect(p, TOK_LBRACE, "'{' после 'route'")) return false;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока route");
        if (tok_is(p.tok, "start")) {
            if (!parse_start_item(p, d)) return false;
        } else if (tok_is(p.tok, "sector")) {
            if (!check_capacity(p, d.sector_count, LOC_MAX_SECTORS, "секторов")) return false;
            LocSector s;
            s = LocSector{};
            s.line = p.tok.line;
            s.palette = -1;
            advance(p);
            if (!read_ident_text(p, s.name, LOC_IDENT_MAX, "sector")) return false;
            for (u32 i = 0; i < d.sector_count; ++i)
                if (std::strcmp(d.sectors[i].name, s.name) == 0)
                    return failf(p, LOC_ERR_DUPLICATE, s.line, 0,
                                 "дубль имени сектора '%s'", s.name);
            if (!parse_sector_block(p, s)) return false;
            d.sectors[d.sector_count++] = s;
        } else if (tok_is(p.tok, "gate")) {
            if (!check_capacity(p, d.gate_count, LOC_MAX_GATES, "ворот")) return false;
            LocGate g;
            g = LocGate{};
            g.line = p.tok.line;
            g.height = 1.5f;
            g.size_w = 2.0f;
            g.size_h = 2.0f;
            advance(p);
            if (!read_ident_text(p, g.type, LOC_IDENT_MAX, "gate")) return false;
            if (!parse_gate_block(p, g)) return false;
            d.gates[d.gate_count++] = g;
        } else {
            return failf(p, LOC_ERR_UNKNOWN_KEY, p.tok.line, p.tok.col,
                         "неизвестный элемент '%.*s' в route (допустимо: start, sector, gate)",
                         static_cast<int>(p.tok.len), p.tok.text);
        }
    }
    advance(p);
    return true;
}

bool parse_constraints(Parser& p, LocationDesc& d) {
    if (!expect(p, TOK_LBRACE, "'{' после 'constraints'")) return false;
    u32 seen = 0;
    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' блока constraints");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось имя ключа в блоке constraints");
        const i32 k = find_key(p.tok, CONSTRAINT_KEYS, 8);
        if (k < 0) return unknown_key(p, "constraints", CONSTRAINT_KEYS, 8);
        const u32 bit = 1u << static_cast<u32>(k);
        if (seen & bit)
            return failf(p, LOC_ERR_DUPLICATE, p.tok.line, p.tok.col,
                         "дубль ключа '%s' в блоке constraints", CONSTRAINT_KEYS[k]);
        seen |= bit;
        advance(p);
        switch (k) {
            case 0: if (!read_num_range(p, d.corridor_clear, "corridor_clear", 0.0f, 100.0f)) return false; break;
            case 1: if (!read_num_range(p, d.gate_clear, "gate_clear", 0.0f, 100.0f)) return false; break;
            case 2: if (!read_int_range(p, d.max_verts, "max_verts", 1, 200000)) return false; break;
            case 3: if (!read_int_range(p, d.max_gates, "max_gates", 0, 100)) return false; break;
            case 4: if (!read_num_range(p, d.min_gate_spacing, "min_gate_spacing", 0.0f, 500.0f)) return false; break;
            case 5: if (!read_num_range(p, d.max_turn_deg, "max_turn_deg", 0.0f, 180.0f)) return false; break;
            case 6: if (!read_num_range(p, d.climb_max_deg, "climb_max_deg", 0.0f, 90.0f)) return false; break;
            default: if (!read_num_range(p, d.track_length, "track_length", 0.0f, 100000.0f)) return false; break;
        }
    }
    advance(p);
    return true;
}

i32 find_pin(const LocationDesc& d, const char* name) {
    for (u32 i = 0; i < d.pin_count; ++i)
        if (std::strcmp(d.pins[i].name, name) == 0) return static_cast<i32>(i);
    return -1;
}

bool parse_pin(Parser& p, LocationDesc& d) {
    if (!check_capacity(p, d.pin_count, LOC_MAX_PINS, "pin")) return false;
    LocPin pin;
    pin = LocPin{};
    pin.line = p.tok.line;
    advance(p);
    if (!read_ident_text(p, pin.name, LOC_IDENT_MAX, "pin")) return false;
    if (find_pin(d, pin.name) >= 0)
        return failf(p, LOC_ERR_DUPLICATE, pin.line, 0,
                     "дубль имени pin '%s'", pin.name);
    if (!read_paren_vec3(p, pin.pos, "pin")) return false;
    d.pins[d.pin_count++] = pin;
    return true;
}

// Предварительный проход: архетип применяет дефолты до разбора секций,
// независимо от того, где `archetype` объявлен в файле.
i32 scan_archetype(const char* text, u32 len) {
    Lexer lx;
    lex_init(lx, text, len);
    Token t;
    LocError e;
    e.code = LOC_ERR_NONE;
    e.line = 0;
    e.col = 0;
    e.file[0] = 0;
    e.message[0] = 0;
    u32 depth = 0;
    for (;;) {
        if (!lex_next(lx, t, e)) return -1;
        if (t.kind == TOK_EOF) return -1;
        if (t.kind == TOK_LBRACE) {
            ++depth;
        } else if (t.kind == TOK_RBRACE) {
            if (depth) --depth;
        } else if (depth == 1 && tok_is(t, "archetype")) {
            if (!lex_next(lx, t, e) || t.kind != TOK_IDENT) return -1;
            for (u32 i = 0; i < LOC_ARCH_COUNT; ++i)
                if (tok_is(t, ARCH_NAMES[i])) return static_cast<i32>(i);
            return -1;
        }
    }
}

bool parse_document(Parser& p, LocationDesc& d) {
    if (p.failed) return false;
    if (!tok_is(p.tok, "location")) {
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "пустой файл: ожидалось 'location \"Имя\" {'");
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "ожидалось 'location \"Имя\" {'");
    }
    advance(p);
    if (!read_ident_text(p, d.name, LOC_NAME_MAX, "location")) return false;
    if (!expect(p, TOK_LBRACE, "'{' после имени локации")) return false;

    // Битовая маска обязательных/уникальных верхнеуровневых секций.
    enum : u32 {
        SEEN_SCHEMA = 1u << 0,
        SEEN_SEED = 1u << 1,
        SEEN_ARCH = 1u << 2,
        SEEN_TERRAIN = 1u << 3,
        SEEN_PALETTE = 1u << 4,
        SEEN_LIGHT = 1u << 5,
        SEEN_KIT = 1u << 6,
        SEEN_ROUTE = 1u << 7,
        SEEN_CONSTRAINTS = 1u << 8
    };
    u32 seen = 0;

    while (p.tok.kind != TOK_RBRACE) {
        if (p.failed) return false;
        if (p.tok.kind == TOK_EOF)
            return failf(p, LOC_ERR_TRUNCATED, p.tok.line, p.tok.col,
                         "неожиданный конец файла: ожидалось '}' в конце location");
        if (p.tok.kind != TOK_IDENT)
            return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                         "ожидалось объявление или '}'");

        const u32 line = p.tok.line;
        u32 bit = 0;
        if (tok_is(p.tok, "schema")) bit = SEEN_SCHEMA;
        else if (tok_is(p.tok, "seed")) bit = SEEN_SEED;
        else if (tok_is(p.tok, "archetype")) bit = SEEN_ARCH;
        else if (tok_is(p.tok, "terrain")) bit = SEEN_TERRAIN;
        else if (tok_is(p.tok, "palette")) bit = SEEN_PALETTE;
        else if (tok_is(p.tok, "lighting")) bit = SEEN_LIGHT;
        else if (tok_is(p.tok, "kit")) bit = SEEN_KIT;
        else if (tok_is(p.tok, "route")) bit = SEEN_ROUTE;
        else if (tok_is(p.tok, "constraints")) bit = SEEN_CONSTRAINTS;

        if (bit) {
            if (seen & bit)
                return failf(p, LOC_ERR_DUPLICATE, line, 0,
                             "дубль секции '%.*s'", static_cast<int>(p.tok.len), p.tok.text);
            seen |= bit;
            advance(p);
            if (bit == SEEN_SCHEMA) {
                if (!read_int(p, d.schema, "schema")) return false;
                if (d.schema != LOC_SCHEMA_VERSION)
                    return failf(p, LOC_ERR_SCHEMA, line, 0,
                                 "неподдерживаемая версия схемы %u (поддерживается %u)",
                                 d.schema, LOC_SCHEMA_VERSION);
            } else if (bit == SEEN_SEED) {
                if (!read_hex_u32(p, d.seed, "seed")) return false;
            } else if (bit == SEEN_ARCH) {
                if (!read_enum(p, "archetype", ARCH_NAMES, LOC_ARCH_COUNT, d.archetype))
                    return false;
            } else if (bit == SEEN_TERRAIN) {
                if (!parse_terrain(p, d)) return false;
            } else if (bit == SEEN_PALETTE) {
                if (!parse_palette(p, d)) return false;
            } else if (bit == SEEN_LIGHT) {
                if (!parse_lighting(p, d)) return false;
            } else if (bit == SEEN_KIT) {
                if (!read_ident_text(p, d.kit, LOC_KIT_MAX, "kit")) return false;
                if (!check_registry(p, d.kit, "kit", KIT_NAMES, LOC_KIT_NAME_COUNT,
                                    false, line)) return false;
            } else if (bit == SEEN_ROUTE) {
                if (!parse_route(p, d)) return false;
            } else {
                if (!parse_constraints(p, d)) return false;
            }
            continue;
        }

        if (tok_is(p.tok, "zone")) {
            if (!parse_zone(p, d)) return false;
        } else if (tok_is(p.tok, "rule")) {
            if (!parse_rule(p, d)) return false;
        } else if (tok_is(p.tok, "anchor")) {
            if (!parse_anchor(p, d)) return false;
        } else if (tok_is(p.tok, "pin")) {
            if (!parse_pin(p, d)) return false;
        } else {
            return failf(p, LOC_ERR_UNKNOWN_KEY, line, 0,
                         "неизвестное объявление '%.*s' (допустимо: schema, seed, archetype, "
                         "terrain, palette, lighting, kit, zone, rule, anchor, route, constraints, pin)",
                         static_cast<int>(p.tok.len), p.tok.text);
        }
    }
    advance(p);
    if (p.tok.kind != TOK_EOF)
        return failf(p, LOC_ERR_UNEXPECTED, p.tok.line, p.tok.col,
                     "лишний текст после '}': ожидался конец файла");
    if (!(seen & SEEN_SCHEMA))
        return failf(p, LOC_ERR_REQUIRED, 1, 1,
                     "обязательное поле 'schema' не задано");
    d.source_lines = p.tok.line;
    return true;
}

// ── Генераторы мира ─────────────────────────────────────────────────
// Строковые копии и цветовые константы дефолтов.

void copy_cstr(char* dst, u32 cap, const char* src) {
    u32 i = 0;
    while (src[i] && i + 1 < cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

Vec3 loc_rgb(u32 hex) {
    return Vec3{static_cast<f32>((hex >> 16) & 0xFFu) / 255.0f,
                static_cast<f32>((hex >> 8) & 0xFFu) / 255.0f,
                static_cast<f32>(hex & 0xFFu) / 255.0f};
}

// ── Хэш ──────────────────────────────────────────────────────────────
constexpr u64 HASH_OFFSET = 14695981039346656037ULL;
constexpr u64 HASH_PRIME = 1099511628211ULL;

void hash_u32(u64& h, u32 v) {
    for (u32 i = 0; i < 4; ++i) {
        h ^= static_cast<u64>((v >> (8 * i)) & 0xFFu);
        h *= HASH_PRIME;
    }
}
void hash_f32(u64& h, f32 v) {
    u32 bits = 0;
    static_assert(sizeof(bits) == sizeof(v), "f32 должен быть 32-битным");
    std::memcpy(&bits, &v, sizeof(bits));
    hash_u32(h, bits);
}
void hash_str(u64& h, const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    hash_u32(h, n);
    for (u32 i = 0; i < n; ++i) {
        h ^= static_cast<u64>(static_cast<u8>(s[i]));
        h *= HASH_PRIME;
    }
}
void hash_vec3(u64& h, Vec3 v) {
    hash_f32(h, v.x);
    hash_f32(h, v.y);
    hash_f32(h, v.z);
}

// ── Ошибки ──────────────────────────────────────────────────────────
void error_clear(LocError& err) {
    err.code = LOC_ERR_NONE;
    err.line = 0;
    err.col = 0;
    err.file[0] = 0;
    err.message[0] = 0;
}

void set_file(LocError& err, const char* path) {
    if (!path) return;
    copy_cstr(err.file, LOC_PATH_MAX, path);
}

bool verr(LocError& err, LocErrorCode code, u32 line, const char* fmt, ...) {
    err.code = code;
    err.line = line;
    err.col = 0;
    va_list ap;
    va_start(ap, fmt);
    format_msg(err.message, LOC_MSG_MAX, fmt, ap);
    va_end(ap);
    return false;
}

bool finite3(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool gate_type_known(const char* type) {
    for (u32 i = 0; i < 13; ++i)
        if (std::strcmp(type, GATE_TYPE_NAMES[i]) == 0) return true;
    return false;
}

} // namespace

// ── Публичный API ────────────────────────────────────────────────────

const char* loc_archetype_name(u32 archetype) {
    return archetype < LOC_ARCH_COUNT ? ARCH_NAMES[archetype] : "?";
}
const char* loc_terrain_mode_name(u32 mode) {
    return mode < LOC_TERRAIN_MODE_COUNT ? TERRAIN_MODE_NAMES[mode] : "?";
}
const char* loc_lighting_mode_name(u32 mode) {
    return mode < LOC_LIGHT_MODE_COUNT ? LIGHT_MODE_NAMES[mode] : "?";
}
const char* loc_place_name(u32 place) {
    return place < LOC_PLACE_COUNT ? PLACE_NAMES[place] : "?";
}
const char* loc_material_name(u32 index) {
    return index < LOC_MATERIAL_NAME_COUNT ? MATERIAL_NAMES[index] : nullptr;
}
const char* loc_kit_name(u32 index) {
    return index < LOC_KIT_NAME_COUNT ? KIT_NAMES[index] : nullptr;
}

void loc_defaults(LocationDesc& out, u32 archetype) {
    out = LocationDesc{};
    out.schema = LOC_SCHEMA_VERSION;
    out.seed = 0;
    out.archetype = archetype < LOC_ARCH_COUNT ? archetype : LOC_ARCH_OPEN;
    copy_cstr(out.name, LOC_NAME_MAX, loc_archetype_name(out.archetype));

    out.terrain_mode = LOC_TERRAIN_HEIGHTFIELD;
    out.terrain_cell = 2.0f;          // TERRAIN_CELL_M (§2.6)
    out.terrain_height_max = 25.0f;   // TERRAIN_HEIGHT_MAX
    out.terrain_base = -1.0f;
    out.corridor_flat_in = 10.0f;     // TERRAIN_FLAT_IN
    out.corridor_flat_out = 20.0f;    // TERRAIN_FLAT_OUT
    out.floor_z = 0.0f;
    out.ceiling_z = 30.0f;

    out.pal_ground = loc_rgb(0x8a7a52);
    out.pal_rock = loc_rgb(0x6b5f4c);
    out.pal_track = loc_rgb(0xa08a5e);
    out.pal_accent = loc_rgb(0xe8b23a);
    out.pal_glow = loc_rgb(0xffd25a);
    out.pal_sky = loc_rgb(0x7fa7c9);
    out.pal_foliage = loc_rgb(0x5c7a3a);
    out.pal_metal = loc_rgb(0x8c8c8c);
    out.pal_fog = 0.25f;

    out.light_mode = LOC_LIGHT_OUTDOOR_DAY;
    out.light_key_dir = Vec3{0.4f, 0.3f, -0.85f};
    out.light_key = 1.0f;
    out.light_ambient = 0.45f;
    out.light_fog_density = 0.0f;

    copy_cstr(out.kit, LOC_KIT_MAX, "open_rocks_v1");

    out.route_heading = 0.0f;

    out.corridor_clear = 2.0f;
    out.gate_clear = 4.0f;
    out.max_verts = 180000;
    out.max_gates = 36;
    out.min_gate_spacing = 8.0f;
    out.max_turn_deg = 70.0f;
    out.climb_max_deg = 30.0f;
    out.track_length = 0.0f;   // неизвестна: сверка gate.at отключена

    switch (out.archetype) {
        case LOC_ARCH_GARAGE:
            out.terrain_mode = LOC_TERRAIN_LEVELS;
            out.terrain_height_max = 0.0f;
            out.terrain_base = 0.0f;
            out.corridor_flat_in = 2.0f;
            out.corridor_flat_out = 4.0f;
            out.floor_z = 0.0f;
            out.ceiling_z = 3.2f;
            out.pal_ground = loc_rgb(0x4a4a4c);
            out.pal_rock = loc_rgb(0x555555);
            out.pal_track = loc_rgb(0x3c3c3e);
            out.pal_accent = loc_rgb(0xffcc33);
            out.pal_glow = loc_rgb(0x33ddff);
            out.pal_sky = loc_rgb(0x101014);
            out.pal_foliage = loc_rgb(0x223322);
            out.pal_metal = loc_rgb(0x9a9a9a);
            out.pal_fog = 0.60f;
            out.light_mode = LOC_LIGHT_INTERIOR;
            out.light_key_dir = Vec3{0.0f, 0.0f, -1.0f};
            out.light_key = 0.5f;
            out.light_ambient = 0.15f;
            out.light_fog_density = 0.02f;
            copy_cstr(out.kit, LOC_KIT_MAX, "garage_concrete_v1");
            out.max_gates = 30;
            out.max_turn_deg = 90.0f;
            out.climb_max_deg = 25.0f;
            break;
        case LOC_ARCH_STADIUM:
            out.terrain_mode = LOC_TERRAIN_BOWL;
            out.terrain_height_max = 12.0f;
            out.terrain_base = 0.0f;
            out.corridor_flat_in = 8.0f;
            out.corridor_flat_out = 14.0f;
            out.floor_z = 0.0f;
            out.ceiling_z = 24.0f;
            out.pal_ground = loc_rgb(0x3f7a2e);
            out.pal_rock = loc_rgb(0x8a8a8a);
            out.pal_track = loc_rgb(0xc02a2a);
            out.pal_accent = loc_rgb(0xf0f0f0);
            out.pal_glow = loc_rgb(0xfff2b0);
            out.pal_sky = loc_rgb(0x1a2030);
            out.pal_foliage = loc_rgb(0x2e5a22);
            out.pal_metal = loc_rgb(0xb0b0b0);
            out.pal_fog = 0.30f;
            out.light_mode = LOC_LIGHT_NIGHT_STADIUM;
            out.light_key_dir = Vec3{0.0f, 0.3f, -0.95f};
            out.light_key = 1.2f;
            out.light_ambient = 0.20f;
            out.light_fog_density = 0.01f;
            copy_cstr(out.kit, LOC_KIT_MAX, "stadium_modular_v1");
            out.max_gates = 34;
            out.max_turn_deg = 90.0f;
            out.climb_max_deg = 35.0f;
            break;
        default:
            break;
    }
}

bool loc_parse(const char* text, u32 len, LocationDesc& out, LocError& err) {
    error_clear(err);
    if (!text) {
        return verr(err, LOC_ERR_SYNTAX, 0, "пустой указатель текста");
    }
    const i32 arch = scan_archetype(text, len);
    loc_defaults(out, arch >= 0 ? static_cast<u32>(arch) : LOC_ARCH_OPEN);

    Parser p;
    p.err = &err;
    p.failed = false;
    lex_init(p.lx, text, len);
    p.tok.kind = TOK_EOF;
    p.tok.line = 1;
    p.tok.col = 1;
    p.tok.text = text;
    p.tok.len = 0;
    p.tok.num = 0.0f;
    p.tok.hex = 0;
    advance(p);

    if (!parse_document(p, out)) return false;
    return loc_validate(out, err);
}

bool loc_parse_file(const char* path, LocationDesc& out, LocError& err) {
    error_clear(err);
    if (!path) return verr(err, LOC_ERR_IO, 0, "не задан путь к файлу");
    set_file(err, path);

    static char buffer[LOC_FILE_MAX_BYTES];   // однопоточный разбор (старт/ reload)
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return verr(err, LOC_ERR_IO, 0, "не удалось открыть файл");
    const size_t n = std::fread(buffer, 1, LOC_FILE_MAX_BYTES, f);
    const bool more = std::fgetc(f) != EOF;
    std::fclose(f);
    if (more)
        return verr(err, LOC_ERR_CAPACITY, 0, "файл больше %u байт",
                    static_cast<unsigned>(LOC_FILE_MAX_BYTES));

    LocError local;
    if (!loc_parse(buffer, static_cast<u32>(n), out, local)) {
        err = local;
        set_file(err, path);
        return false;
    }
    return true;
}

namespace {

// ── Геометрия зон для валидации пересечений (A3-31b) ──────────────────
// ring всегда центрирован в (0,0): в грамматике у него нет центра.

f32 rect_dist_min(f32 x, f32 y, const LocZone& r) {
    const f32 dx = (x < r.p[0]) ? r.p[0] - x : ((x > r.p[2]) ? x - r.p[2] : 0.0f);
    const f32 dy = (y < r.p[1]) ? r.p[1] - y : ((y > r.p[3]) ? y - r.p[3] : 0.0f);
    return std::sqrt(dx * dx + dy * dy);
}

f32 rect_dist_max_from_origin(const LocZone& r) {
    const f32 xs[2] = {r.p[0], r.p[2]};
    const f32 ys[2] = {r.p[1], r.p[3]};
    f32 m = 0.0f;
    for (u32 i = 0; i < 2; ++i)
        for (u32 j = 0; j < 2; ++j) {
            const f32 dd = std::sqrt(xs[i] * xs[i] + ys[j] * ys[j]);
            if (dd > m) m = dd;
        }
    return m;
}

// Пересечение следов зон в плане; касание границ не считается.
bool zone_footprints_overlap(const LocZone& a, const LocZone& b) {
    if (a.shape == LOC_ZONE_RECT && b.shape == LOC_ZONE_RECT)
        return a.p[0] < b.p[2] && b.p[0] < a.p[2] &&
               a.p[1] < b.p[3] && b.p[1] < a.p[3];
    if (a.shape == LOC_ZONE_CIRCLE && b.shape == LOC_ZONE_CIRCLE) {
        const f32 dx = a.p[0] - b.p[0];
        const f32 dy = a.p[1] - b.p[1];
        const f32 rr = a.p[2] + b.p[2];
        return dx * dx + dy * dy < rr * rr;
    }
    if (a.shape == LOC_ZONE_RING && b.shape == LOC_ZONE_RING)
        return a.p[0] < b.p[1] && b.p[0] < a.p[1];
    if (a.shape == LOC_ZONE_RECT && b.shape == LOC_ZONE_CIRCLE)
        return rect_dist_min(b.p[0], b.p[1], a) < b.p[2];
    if (a.shape == LOC_ZONE_CIRCLE && b.shape == LOC_ZONE_RECT)
        return rect_dist_min(a.p[0], a.p[1], b) < a.p[2];
    if (a.shape == LOC_ZONE_RECT && b.shape == LOC_ZONE_RING) {
        const f32 dmin = rect_dist_min(0.0f, 0.0f, a);
        const f32 dmax = rect_dist_max_from_origin(a);
        return dmax > b.p[0] && dmin < b.p[1];
    }
    if (a.shape == LOC_ZONE_RING && b.shape == LOC_ZONE_RECT)
        return zone_footprints_overlap(b, a);
    if (a.shape == LOC_ZONE_RING && b.shape == LOC_ZONE_CIRCLE) {
        const f32 dist = std::sqrt(b.p[0] * b.p[0] + b.p[1] * b.p[1]);
        const f32 lo = dist > b.p[2] ? dist - b.p[2] : 0.0f;
        const f32 hi = dist + b.p[2];
        return hi > a.p[0] && lo < a.p[1];
    }
    if (a.shape == LOC_ZONE_CIRCLE && b.shape == LOC_ZONE_RING)
        return zone_footprints_overlap(b, a);
    return false;
}

// Вырожденная по высоте зона (floor == ceiling) проверяется только в 2D.
bool zone_vertical_overlap(const LocZone& a, const LocZone& b) {
    const bool a_vol = a.ceiling > a.floor;
    const bool b_vol = b.ceiling > b.floor;
    if (!a_vol || !b_vol) return true;
    return a.floor < b.ceiling && b.floor < a.ceiling;
}

} // namespace

bool loc_validate(const LocationDesc& d, LocError& err) {
    error_clear(err);

    // ── Схема и общее ──
    if (d.schema != LOC_SCHEMA_VERSION)
        return verr(err, LOC_ERR_SCHEMA, 0,
                    "неподдерживаемая версия схемы %u (поддерживается %u)",
                    d.schema, LOC_SCHEMA_VERSION);
    if (!d.name[0])
        return verr(err, LOC_ERR_REQUIRED, 0, "не задано имя локации");
    if (d.archetype >= LOC_ARCH_COUNT)
        return verr(err, LOC_ERR_ENUM, 0, "недопустимый архетип %u", d.archetype);

    // ── Terrain ──
    if (d.terrain_mode >= LOC_TERRAIN_MODE_COUNT)
        return verr(err, LOC_ERR_ENUM, 0, "недопустимый terrain mode %u", d.terrain_mode);
    if (!std::isfinite(d.terrain_cell) || d.terrain_cell < 0.25f || d.terrain_cell > 32.0f)
        return verr(err, LOC_ERR_RANGE, 0, "terrain cell %g вне [0.25, 32]",
                    static_cast<double>(d.terrain_cell));
    if (!std::isfinite(d.terrain_height_max) || d.terrain_height_max < 0.0f ||
        d.terrain_height_max > 200.0f)
        return verr(err, LOC_ERR_RANGE, 0, "terrain height_max %g вне [0, 200]",
                    static_cast<double>(d.terrain_height_max));
    if (!std::isfinite(d.terrain_base) || d.terrain_base < -100.0f || d.terrain_base > 100.0f)
        return verr(err, LOC_ERR_RANGE, 0, "terrain base %g вне [-100, 100]",
                    static_cast<double>(d.terrain_base));
    if (!std::isfinite(d.corridor_flat_in) || !std::isfinite(d.corridor_flat_out) ||
        d.corridor_flat_in < 0.0f || d.corridor_flat_out < 0.0f ||
        d.corridor_flat_in > 200.0f || d.corridor_flat_out > 200.0f)
        return verr(err, LOC_ERR_RANGE, 0, "terrain corridor_flat_in/out вне [0, 200]");
    if (d.corridor_flat_out > 0.0f && d.corridor_flat_in > d.corridor_flat_out)
        return verr(err, LOC_ERR_SEMANTIC, 0,
                    "corridor_flat_in (%g) больше corridor_flat_out (%g)",
                    static_cast<double>(d.corridor_flat_in),
                    static_cast<double>(d.corridor_flat_out));
    if (!std::isfinite(d.floor_z) || !std::isfinite(d.ceiling_z) || d.ceiling_z <= d.floor_z)
        return verr(err, LOC_ERR_SEMANTIC, 0,
                    "ceiling_z (%g) должен быть больше floor_z (%g)",
                    static_cast<double>(d.ceiling_z), static_cast<double>(d.floor_z));
    if (d.terrain_mode == LOC_TERRAIN_LEVELS && d.terrain_height_max > 0.0f)
        return verr(err, LOC_ERR_SEMANTIC, 0,
                    "terrain mode levels не использует height_max");

    // ── Palette ──
    const Vec3 colors[8] = {d.pal_ground, d.pal_rock, d.pal_track, d.pal_accent,
                            d.pal_glow, d.pal_sky, d.pal_foliage, d.pal_metal};
    for (u32 i = 0; i < 8; ++i) {
        if (!finite3(colors[i]) || colors[i].x < 0.0f || colors[i].x > 1.0f ||
            colors[i].y < 0.0f || colors[i].y > 1.0f ||
            colors[i].z < 0.0f || colors[i].z > 1.0f)
            return verr(err, LOC_ERR_RANGE, 0, "palette[%u]: цвет вне [0,1]", i);
    }
    if (!std::isfinite(d.pal_fog) || d.pal_fog < 0.0f || d.pal_fog > 1.0f)
        return verr(err, LOC_ERR_RANGE, 0, "palette fog %g вне [0, 1]",
                    static_cast<double>(d.pal_fog));

    // ── Lighting ──
    if (d.light_mode >= LOC_LIGHT_MODE_COUNT)
        return verr(err, LOC_ERR_ENUM, 0, "недопустимый lighting mode %u", d.light_mode);
    if (!finite3(d.light_key_dir) ||
        (d.light_key_dir.x * d.light_key_dir.x +
         d.light_key_dir.y * d.light_key_dir.y +
         d.light_key_dir.z * d.light_key_dir.z) < 1e-6f)
        return verr(err, LOC_ERR_SEMANTIC, 0, "lighting key_dir нулевой/нечисловой");
    if (!std::isfinite(d.light_key) || d.light_key < 0.0f || d.light_key > 100.0f)
        return verr(err, LOC_ERR_RANGE, 0, "lighting key %g вне [0, 100]",
                    static_cast<double>(d.light_key));
    if (!std::isfinite(d.light_ambient) || d.light_ambient < 0.0f || d.light_ambient > 100.0f)
        return verr(err, LOC_ERR_RANGE, 0, "lighting ambient %g вне [0, 100]",
                    static_cast<double>(d.light_ambient));
    if (!std::isfinite(d.light_fog_density) || d.light_fog_density < 0.0f ||
        d.light_fog_density > 10.0f)
        return verr(err, LOC_ERR_RANGE, 0, "lighting fog_density %g вне [0, 10]",
                    static_cast<double>(d.light_fog_density));

    // ── Zones ──
    for (u32 i = 0; i < d.zone_count; ++i) {
        const LocZone& z = d.zones[i];
        if (!z.name[0]) return verr(err, LOC_ERR_REQUIRED, z.line, "зона без имени");
        for (u32 j = 0; j < i; ++j)
            if (std::strcmp(z.name, d.zones[j].name) == 0)
                return verr(err, LOC_ERR_DUPLICATE, z.line,
                            "дубль имени зоны '%s'", z.name);
        if (z.shape > LOC_ZONE_RING)
            return verr(err, LOC_ERR_ENUM, z.line,
                        "зона '%s': недопустимая форма %u", z.name, z.shape);
        if (z.shape == LOC_ZONE_RECT &&
            (z.p[2] < z.p[0] || z.p[3] < z.p[1]))
            return verr(err, LOC_ERR_SEMANTIC, z.line,
                        "зона '%s': rect требует x1 >= x0 и y1 >= y0", z.name);
        if (z.shape == LOC_ZONE_CIRCLE && z.p[2] <= 0.0f)
            return verr(err, LOC_ERR_SEMANTIC, z.line,
                        "зона '%s': радиус circle должен быть > 0", z.name);
        if (z.shape == LOC_ZONE_RING && (z.p[0] < 0.0f || z.p[1] <= z.p[0]))
            return verr(err, LOC_ERR_SEMANTIC, z.line,
                        "зона '%s': ring требует 0 <= r0 < r1", z.name);
        if (z.ceiling < z.floor)
            return verr(err, LOC_ERR_SEMANTIC, z.line,
                        "зона '%s': ceiling меньше floor", z.name);
        if (z.floor < d.floor_z || z.ceiling > d.ceiling_z)
            return verr(err, LOC_ERR_SEMANTIC, z.line,
                        "зона '%s' [%g, %g] выходит за пределы мира [%g, %g]",
                        z.name, static_cast<double>(z.floor),
                        static_cast<double>(z.ceiling),
                        static_cast<double>(d.floor_z),
                        static_cast<double>(d.ceiling_z));
        for (u32 j = 0; j < i; ++j) {
            const LocZone& o = d.zones[j];
            if (z.overlap || o.overlap) continue;
            if (zone_footprints_overlap(z, o) && zone_vertical_overlap(z, o))
                return verr(err, LOC_ERR_SEMANTIC, z.line,
                            "зона '%s' пересекается с '%s' (разреши явно: overlap 1)",
                            z.name, o.name);
        }
    }

    // ── Rules ──
    u32 props = 0;
    for (u32 i = 0; i < d.rule_count; ++i) {
        const LocRule& r = d.rules[i];
        if (!r.name[0]) return verr(err, LOC_ERR_REQUIRED, r.line, "правило без имени");
        for (u32 j = 0; j < i; ++j)
            if (std::strcmp(r.name, d.rules[j].name) == 0)
                return verr(err, LOC_ERR_DUPLICATE, r.line,
                            "дубль имени правила '%s'", r.name);
        if (!r.kit[0])
            return verr(err, LOC_ERR_REQUIRED, r.line,
                        "правило '%s': не задан kit", r.name);
        if (r.count > LOC_RULE_COUNT_MAX)
            return verr(err, LOC_ERR_RANGE, r.line,
                        "правило '%s': count %u больше бюджета %u",
                        r.name, r.count, LOC_RULE_COUNT_MAX);
        props += r.count;
        if (props > LOC_RULE_COUNT_MAX)
            return verr(err, LOC_ERR_RANGE, r.line,
                        "правило '%s': суммарно пропсов %u больше бюджета %u",
                        r.name, props, LOC_RULE_COUNT_MAX);
        if (r.place >= LOC_PLACE_COUNT)
            return verr(err, LOC_ERR_ENUM, r.line,
                        "правило '%s': недопустимый place %u", r.name, r.place);
        if (r.material[0] &&
            find_cstr(r.material, MATERIAL_NAMES, LOC_MATERIAL_NAME_COUNT) < 0)
            return verr(err, LOC_ERR_ENUM, r.line,
                        "правило '%s': неизвестный материал '%s'", r.name, r.material);
        if (r.zone[0] && find_zone(d, r.zone) < 0)
            return verr(err, LOC_ERR_SEMANTIC, r.line,
                        "правило '%s' ссылается на неизвестную зону '%s'",
                        r.name, r.zone);
        if (!std::isfinite(r.scale_min) || !std::isfinite(r.scale_max) ||
            r.scale_min <= 0.0f || r.scale_min > r.scale_max)
            return verr(err, LOC_ERR_SEMANTIC, r.line,
                        "правило '%s': нужно 0 < scale_min <= scale_max", r.name);
        if (r.clearance < 0.0f || r.cluster < 0.0f || r.grid_dx < 0.0f || r.grid_dy < 0.0f)
            return verr(err, LOC_ERR_RANGE, r.line,
                        "правило '%s': отрицательные clearance/cluster/grid", r.name);
    }

    // ── Anchors ──
    for (u32 i = 0; i < d.anchor_count; ++i) {
        const LocAnchor& a = d.anchors[i];
        if (!a.name[0]) return verr(err, LOC_ERR_REQUIRED, a.line, "якорь без имени");
        for (u32 j = 0; j < i; ++j)
            if (std::strcmp(a.name, d.anchors[j].name) == 0)
                return verr(err, LOC_ERR_DUPLICATE, a.line,
                            "дубль имени якоря '%s'", a.name);
        if (!finite3(a.pos))
            return verr(err, LOC_ERR_RANGE, a.line,
                        "якорь '%s': нечисловая позиция", a.name);
        if (!finite3(a.normal) ||
            (a.normal.x * a.normal.x + a.normal.y * a.normal.y +
             a.normal.z * a.normal.z) < 1e-6f)
            return verr(err, LOC_ERR_SEMANTIC, a.line,
                        "якорь '%s': нулевая нормаль", a.name);
    }

    // ── Route: старт ──
    if (d.route_has_start) {
        if (!finite3(d.route_start))
            return verr(err, LOC_ERR_RANGE, 0, "route start: нечисловая позиция");
        if (!std::isfinite(d.route_heading) ||
            d.route_heading < -360.0f || d.route_heading > 360.0f)
            return verr(err, LOC_ERR_RANGE, 0, "route heading %g вне [-360, 360]",
                        static_cast<double>(d.route_heading));
    }

    // ── Route: секторы покрывают [0,1] непрерывно ──
    for (u32 i = 0; i < d.sector_count; ++i) {
        const LocSector& s = d.sectors[i];
        if (!s.name[0]) return verr(err, LOC_ERR_REQUIRED, s.line, "сектор без имени");
        for (u32 j = 0; j < i; ++j)
            if (std::strcmp(s.name, d.sectors[j].name) == 0)
                return verr(err, LOC_ERR_DUPLICATE, s.line,
                            "дубль имени сектора '%s'", s.name);
        if (s.from >= s.to || s.from < 0.0f || s.to > 1.0f)
            return verr(err, LOC_ERR_SEMANTIC, s.line,
                        "сектор '%s': нужен 0 <= from < to <= 1 (%g..%g)", s.name,
                        static_cast<double>(s.from), static_cast<double>(s.to));
        if (s.style[0] && find_cstr(s.style, GATE_TYPE_NAMES, 13) < 0)
            return verr(err, LOC_ERR_ENUM, s.line,
                        "сектор '%s': неизвестный style '%s'", s.name, s.style);
        if (s.palette < -1 || s.palette >= static_cast<i32>(LOC_SECTOR_THEME_MAX))
            return verr(err, LOC_ERR_RANGE, s.line,
                        "сектор '%s': palette %d вне [-1, %u)", s.name, s.palette,
                        LOC_SECTOR_THEME_MAX);
        if (i == 0) {
            if (s.from > 1e-4f)
                return verr(err, LOC_ERR_SEMANTIC, s.line,
                            "секторы должны начинаться с from 0 (у '%s' %g)",
                            s.name, static_cast<double>(s.from));
        } else {
            const f32 prev = d.sectors[i - 1].to;
            if (std::fabs(s.from - prev) > 1e-4f)
                return verr(err, LOC_ERR_SEMANTIC, s.line,
                            "разрыв секторов: '%s' начинается с %g, предыдущий кончился на %g",
                            s.name, static_cast<double>(s.from), static_cast<double>(prev));
        }
    }
    if (d.sector_count > 0 &&
        std::fabs(d.sectors[d.sector_count - 1].to - 1.0f) > 1e-4f)
        return verr(err, LOC_ERR_SEMANTIC, d.sectors[d.sector_count - 1].line,
                    "секторы должны покрывать [0,1] (последний to %g)",
                    static_cast<double>(d.sectors[d.sector_count - 1].to));

    // ── Route: ворота ──
    if (d.gate_count > 0 && !d.route_has_start)
        return verr(err, LOC_ERR_SEMANTIC, d.gates[0].line,
                    "ворота заданы, но нет 'start' в route");
    if (d.max_gates > 0 && d.gate_count > d.max_gates)
        return verr(err, LOC_ERR_SEMANTIC, d.gates[d.max_gates].line,
                    "ворот %u больше max_gates %u", d.gate_count, d.max_gates);
    for (u32 i = 0; i < d.gate_count; ++i) {
        const LocGate& g = d.gates[i];
        if (!g.type[0] || !gate_type_known(g.type))
            return verr(err, LOC_ERR_ENUM, g.line,
                        "неизвестный тип ворот '%s'", g.type);
        if (!std::isfinite(g.at) || g.at < 0.0f)
            return verr(err, LOC_ERR_RANGE, g.line,
                        "ворота '%s': at должен быть >= 0", g.type);
        if (d.track_length > 0.0f && g.at > d.track_length)
            return verr(err, LOC_ERR_RANGE, g.line,
                        "ворота '%s': at %g больше длины трассы %g", g.type,
                        static_cast<double>(g.at),
                        static_cast<double>(d.track_length));
        if (!std::isfinite(g.height) || g.height < 0.0f || g.height > 100.0f)
            return verr(err, LOC_ERR_RANGE, g.line,
                        "ворота '%s': height %g вне [0, 100]", g.type,
                        static_cast<double>(g.height));
        if (!std::isfinite(g.size_w) || !std::isfinite(g.size_h) ||
            g.size_w <= 0.0f || g.size_h <= 0.0f)
            return verr(err, LOC_ERR_RANGE, g.line,
                        "ворота '%s': size должен быть > 0", g.type);
        {
            const f32 bottom = d.floor_z + g.height - g.size_h * 0.5f;
            const f32 top = d.floor_z + g.height + g.size_h * 0.5f;
            if (bottom < d.floor_z - 1e-3f)
                return verr(err, LOC_ERR_SEMANTIC, g.line,
                            "ворота '%s': низ проёма %g ниже пола мира %g", g.type,
                            static_cast<double>(bottom), static_cast<double>(d.floor_z));
            if (top > d.ceiling_z + 1e-3f)
                return verr(err, LOC_ERR_SEMANTIC, g.line,
                            "ворота '%s': верх проёма %g выше потолка мира %g", g.type,
                            static_cast<double>(top), static_cast<double>(d.ceiling_z));
        }
        if (std::strcmp(g.type, "dive") == 0) {
            if (g.angle < 20.0f || g.angle > 40.0f)
                return verr(err, LOC_ERR_SEMANTIC, g.line,
                            "ворота dive: angle %g вне [20, 40]°",
                            static_cast<double>(g.angle));
        } else if (g.angle != 0.0f) {
            return verr(err, LOC_ERR_SEMANTIC, g.line,
                        "ворота '%s': angle допустим только для dive", g.type);
        }
        if (g.anchor[0] && find_anchor(d, g.anchor) < 0)
            return verr(err, LOC_ERR_SEMANTIC, g.line,
                        "ворота '%s' ссылаются на неизвестный якорь '%s'",
                        g.type, g.anchor);
        if (i > 0) {
            const LocGate& prev = d.gates[i - 1];
            if (g.at < prev.at)
                return verr(err, LOC_ERR_SEMANTIC, g.line,
                            "ворота '%s': at %g меньше предыдущего %g (должны быть монотонны)",
                            g.type, static_cast<double>(g.at),
                            static_cast<double>(prev.at));
            if (d.min_gate_spacing > 0.0f && g.at - prev.at < d.min_gate_spacing)
                return verr(err, LOC_ERR_SEMANTIC, g.line,
                            "ворота '%s': дистанция %g меньше min_gate_spacing %g",
                            g.type, static_cast<double>(g.at - prev.at),
                            static_cast<double>(d.min_gate_spacing));
        }
    }

    // ── Pins ──
    for (u32 i = 0; i < d.pin_count; ++i) {
        const LocPin& pin = d.pins[i];
        if (!pin.name[0]) return verr(err, LOC_ERR_REQUIRED, pin.line, "pin без имени");
        for (u32 j = 0; j < i; ++j)
            if (std::strcmp(pin.name, d.pins[j].name) == 0)
                return verr(err, LOC_ERR_DUPLICATE, pin.line,
                            "дубль имени pin '%s'", pin.name);
        if (!finite3(pin.pos))
            return verr(err, LOC_ERR_RANGE, pin.line,
                        "pin '%s': нечисловая позиция", pin.name);
    }

    // ── Constraints ──
    if (!std::isfinite(d.corridor_clear) || d.corridor_clear < 0.0f ||
        d.corridor_clear > 100.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints corridor_clear вне [0, 100]");
    if (!std::isfinite(d.gate_clear) || d.gate_clear < 0.0f || d.gate_clear > 100.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints gate_clear вне [0, 100]");
    if (d.max_verts < 1 || d.max_verts > 200000)
        return verr(err, LOC_ERR_RANGE, 0, "constraints max_verts %u вне [1, 200000]",
                    d.max_verts);
    if (d.max_gates > 100)
        return verr(err, LOC_ERR_RANGE, 0, "constraints max_gates %u больше 100",
                    d.max_gates);
    if (!std::isfinite(d.min_gate_spacing) || d.min_gate_spacing < 0.0f ||
        d.min_gate_spacing > 500.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints min_gate_spacing вне [0, 500]");
    if (!std::isfinite(d.max_turn_deg) || d.max_turn_deg < 0.0f || d.max_turn_deg > 180.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints max_turn_deg вне [0, 180]");
    if (!std::isfinite(d.climb_max_deg) || d.climb_max_deg < 0.0f || d.climb_max_deg > 90.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints climb_max_deg вне [0, 90]");
    if (!std::isfinite(d.track_length) || d.track_length < 0.0f || d.track_length > 100000.0f)
        return verr(err, LOC_ERR_RANGE, 0, "constraints track_length вне [0, 100000]");

    return true;
}

namespace {

// Канонический порядок именованного множества: индексы по возрастанию имени.
// Имена уникальны (валидатор), поэтому порядок однозначен.
void canonical_order(const char* const* names, u32 n, u32* order) {
    for (u32 i = 0; i < n; ++i) order[i] = i;
    for (u32 i = 1; i < n; ++i) {
        const u32 key = order[i];
        u32 j = i;
        while (j > 0 && std::strcmp(names[order[j - 1]], names[key]) > 0) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = key;
    }
}

} // namespace

u64 loc_hash(const LocationDesc& d) {
    u64 h = HASH_OFFSET;
    hash_u32(h, 0x4C4F4331u);   // домен "LOC1"
    hash_u32(h, d.schema);
    hash_u32(h, d.seed);
    hash_u32(h, d.archetype);
    hash_str(h, d.name);

    hash_u32(h, d.terrain_mode);
    hash_f32(h, d.terrain_cell);
    hash_f32(h, d.terrain_height_max);
    hash_f32(h, d.terrain_base);
    hash_f32(h, d.corridor_flat_in);
    hash_f32(h, d.corridor_flat_out);
    hash_f32(h, d.floor_z);
    hash_f32(h, d.ceiling_z);

    hash_vec3(h, d.pal_ground);
    hash_vec3(h, d.pal_rock);
    hash_vec3(h, d.pal_track);
    hash_vec3(h, d.pal_accent);
    hash_vec3(h, d.pal_glow);
    hash_vec3(h, d.pal_sky);
    hash_vec3(h, d.pal_foliage);
    hash_vec3(h, d.pal_metal);
    hash_f32(h, d.pal_fog);

    hash_u32(h, d.light_mode);
    hash_vec3(h, d.light_key_dir);
    hash_f32(h, d.light_key);
    hash_f32(h, d.light_ambient);
    hash_f32(h, d.light_fog_density);

    hash_str(h, d.kit);

    hash_u32(h, d.zone_count);
    {
        // Именованное множество: порядок объявления не влияет.
        const char* names[LOC_MAX_ZONES];
        u32 order[LOC_MAX_ZONES];
        for (u32 i = 0; i < d.zone_count; ++i) names[i] = d.zones[i].name;
        canonical_order(names, d.zone_count, order);
        for (u32 n = 0; n < d.zone_count; ++n) {
            const LocZone& z = d.zones[order[n]];
            hash_str(h, z.name);
            hash_u32(h, z.shape);
            for (u32 k = 0; k < 4; ++k) hash_f32(h, z.p[k]);
            hash_f32(h, z.floor);
            hash_f32(h, z.ceiling);
            hash_u32(h, z.overlap);
            hash_str(h, z.theme);
            hash_str(h, z.tag);
        }
    }

    hash_u32(h, d.rule_count);
    for (u32 i = 0; i < d.rule_count; ++i) {
        const LocRule& r = d.rules[i];
        hash_str(h, r.name);
        hash_str(h, r.kit);
        hash_u32(h, r.count);
        hash_u32(h, r.place);
        hash_str(h, r.zone);
        hash_f32(h, r.grid_dx);
        hash_f32(h, r.grid_dy);
        hash_f32(h, r.jitter);
        hash_f32(h, r.scale_min);
        hash_f32(h, r.scale_max);
        hash_str(h, r.material);
        hash_f32(h, r.cluster);
        hash_f32(h, r.clearance);
    }

    hash_u32(h, d.anchor_count);
    {
        // Именованное множество: порядок объявления не влияет.
        const char* names[LOC_MAX_ANCHORS];
        u32 order[LOC_MAX_ANCHORS];
        for (u32 i = 0; i < d.anchor_count; ++i) names[i] = d.anchors[i].name;
        canonical_order(names, d.anchor_count, order);
        for (u32 n = 0; n < d.anchor_count; ++n) {
            const LocAnchor& a = d.anchors[order[n]];
            hash_str(h, a.name);
            hash_vec3(h, a.pos);
            hash_vec3(h, a.normal);
            hash_u32(h, a.up);
        }
    }

    hash_u32(h, d.route_has_start);
    hash_vec3(h, d.route_start);
    hash_f32(h, d.route_heading);

    hash_u32(h, d.sector_count);
    for (u32 i = 0; i < d.sector_count; ++i) {
        const LocSector& s = d.sectors[i];
        hash_str(h, s.name);
        hash_f32(h, s.from);
        hash_f32(h, s.to);
        hash_str(h, s.style);
        hash_u32(h, static_cast<u32>(s.palette));
    }

    hash_u32(h, d.gate_count);
    for (u32 i = 0; i < d.gate_count; ++i) {
        const LocGate& g = d.gates[i];
        hash_str(h, g.type);
        hash_f32(h, g.at);
        hash_f32(h, g.height);
        hash_f32(h, g.size_w);
        hash_f32(h, g.size_h);
        hash_f32(h, g.angle);
        hash_str(h, g.anchor);
    }

    hash_u32(h, d.pin_count);
    {
        // Именованное множество: порядок объявления не влияет.
        const char* names[LOC_MAX_PINS];
        u32 order[LOC_MAX_PINS];
        for (u32 i = 0; i < d.pin_count; ++i) names[i] = d.pins[i].name;
        canonical_order(names, d.pin_count, order);
        for (u32 n = 0; n < d.pin_count; ++n) {
            hash_str(h, d.pins[order[n]].name);
            hash_vec3(h, d.pins[order[n]].pos);
        }
    }

    hash_f32(h, d.corridor_clear);
    hash_f32(h, d.gate_clear);
    hash_u32(h, d.max_verts);
    hash_u32(h, d.max_gates);
    hash_f32(h, d.min_gate_spacing);
    hash_f32(h, d.max_turn_deg);
    hash_f32(h, d.climb_max_deg);
    hash_f32(h, d.track_length);
    return h;
}

const char* loc_error_code_name(LocErrorCode code) {
    switch (code) {
        case LOC_ERR_NONE: return "NONE";
        case LOC_ERR_IO: return "IO";
        case LOC_ERR_SYNTAX: return "SYNTAX";
        case LOC_ERR_UNEXPECTED: return "UNEXPECTED";
        case LOC_ERR_UNKNOWN_KEY: return "UNKNOWN_KEY";
        case LOC_ERR_DUPLICATE: return "DUPLICATE";
        case LOC_ERR_RANGE: return "RANGE";
        case LOC_ERR_ENUM: return "ENUM";
        case LOC_ERR_REQUIRED: return "REQUIRED";
        case LOC_ERR_SCHEMA: return "SCHEMA";
        case LOC_ERR_TRUNCATED: return "TRUNCATED";
        case LOC_ERR_CAPACITY: return "CAPACITY";
        case LOC_ERR_SEMANTIC: return "SEMANTIC";
        default: return "?";
    }
}

const char* loc_error_string(const LocError& err, char* buf, u32 cap) {
    const char* file = err.file[0] ? err.file : "<loc>";
    if (err.line > 0)
        std::snprintf(buf, cap, "%s:%u: %s", file, err.line, err.message);
    else
        std::snprintf(buf, cap, "%s: %s", file, err.message);
    return buf;
}

void loc_lint(const LocationDesc& d, LocLint& out) {
    out = LocLint{};
    // Локальный помощник: C++14 без лямбда-захвата в POD-стиле.
    struct LintAdd {
        LocLint& out;
        void add(u32 level, u32 line, const char* fmt, ...) {
            if (out.count >= LOC_MAX_LINT) {
                ++out.overflow;
                return;
            }
            LocLintItem& it = out.items[out.count++];
            it.level = level;
            it.line = line;
            va_list ap;
            va_start(ap, fmt);
            format_msg(it.message, LOC_MSG_MAX, fmt, ap);
            va_end(ap);
        }
    } lint{out};

    if (!d.kit[0])
        lint.add(LOC_LINT_WARN, 0, "не задан kit: архетипные дефолты не применятся");
    if (d.gate_count == 0)
        lint.add(LOC_LINT_WARN, 0, "в route нет ворот");
    if (d.gate_count > 8 && d.anchor_count == 0)
        lint.add(LOC_LINT_WARN, 0, "много ворот без якорей: проверьте привязку к лендмаркам");
    if (d.pal_fog > 0.8f)
        lint.add(LOC_LINT_WARN, 0, "туман %g > 0.8: горизонт и ворота могут пропасть",
                 static_cast<double>(d.pal_fog));
    if (d.pal_accent.x == d.pal_glow.x && d.pal_accent.y == d.pal_glow.y &&
        d.pal_accent.z == d.pal_glow.z)
        lint.add(LOC_LINT_WARN, 0, "accent и glow совпадают: фокус не выделяется");
    if (d.archetype == LOC_ARCH_OPEN && d.terrain_mode == LOC_TERRAIN_FLAT)
        lint.add(LOC_LINT_INFO, 0, "open space с плоским рельефом: нет ведущих линий");

    for (u32 i = 0; i < d.zone_count; ++i) {
        bool used = false;
        for (u32 r = 0; r < d.rule_count && !used; ++r)
            if (std::strcmp(d.rules[r].zone, d.zones[i].name) == 0) used = true;
        if (!used)
            lint.add(LOC_LINT_INFO, d.zones[i].line,
                     "зона '%s' не используется правилами", d.zones[i].name);
    }
}

} // namespace fs
