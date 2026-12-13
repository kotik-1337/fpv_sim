// A6-20: golden-тесты DSL локаций `.loc`.
//  1) эталонные хэши всех locations/*.loc (детерминизм + сообщение при изменении файла);
//  2) каталог ошибок: каждый LocErrorCode достижим и несёт верную строку;
//  3) границы лимитов (зоны/правила/якоря/пины/секторы/ворота, seed, heading, palette, hex);
//  4) канонический порядок хэша (zone/anchor/pin — по имени, rule/gate — по порядку);
//  5) lint всех примеров и устойчивость к мусору/обрезкам;
//  6) round-trip экспорта A4-13 (--loc-export): экспорт → парс → тот же hash.
#include "world/loc_dsl.h"
#include "sim/loc_cli.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// ── Общие помощники ──────────────────────────────────────────────────

static bool parse_text(const char* text, LocationDesc& d, LocError& e) {
    return loc_parse(text, static_cast<u32>(std::strlen(text)), d, e);
}

static bool parse_ok(const char* text, LocationDesc& d) {
    LocError e;
    if (parse_text(text, d, e)) return true;
    char buf[LOC_PATH_MAX + LOC_MSG_MAX];
    std::printf("  parse error: %s\n", loc_error_string(e, buf, sizeof buf));
    return false;
}

static bool parse_fails(const char* text, LocErrorCode code, u32 line) {
    static LocationDesc d;
    LocError e;
    if (parse_text(text, d, e)) {
        std::printf("  ожидалась ошибка %s, разбор прошёл\n", loc_error_code_name(code));
        return false;
    }
    if (e.code != code) {
        char buf[LOC_PATH_MAX + LOC_MSG_MAX];
        std::printf("  ожидался код %s, получено %s\n", loc_error_code_name(code),
                    loc_error_string(e, buf, sizeof buf));
        return false;
    }
    if (line != 0 && e.line != line) {
        std::printf("  ожидалась строка %u, получено %u (%s)\n", line, e.line,
                    loc_error_code_name(e.code));
        return false;
    }
    return true;
}

// Детерминированный LCG для фаззинга (без rand() и времени).
static u32 lcg_next(u32& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}

static const char* ALPHABET =
    "location \"X\" { } schema 1 seed 0x zone rule gate anchor pin route sector "
    "terrain palette lighting constraints kit #[],().-+eE@;\n\t";

// Чтение файла целиком в статический буфер (текст примера для обрезков).
static bool read_text_file(const char* path, char* buf, u32 cap, u32& len) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    len = static_cast<u32>(std::fread(buf, 1, cap - 1, f));
    std::fclose(f);
    buf[len] = 0;
    return true;
}

static bool find_example(const char* name, char* out, u32 cap) {
    const char* prefixes[3] = {"locations/", "../locations/", "../../locations/"};
    for (u32 k = 0; k < 3; ++k) {
        std::snprintf(out, cap, "%s%s", prefixes[k], name);
        std::FILE* f = std::fopen(out, "rb");
        if (f) {
            std::fclose(f);
            return true;
        }
    }
    out[0] = 0;
    return false;
}

// Накопительный буфер текста локации (генерация граничных входов).
struct Buf {
    char* text;
    u32 cap;
    u32 len;
    void add(const char* fmt, ...) {
        if (len + 1 >= cap) return;
        va_list ap;
        va_start(ap, fmt);
        const int n = std::vsnprintf(text + len, cap - len, fmt, ap);
        va_end(ap);
        if (n > 0) len += static_cast<u32>(n);
    }
};

// ── 1. Golden-хэши поставляемых примеров ────────────────────────────
// Эталон снят с origin/main e64deab. Менять только вместе с осознанным
// изменением мира и ревью диффа locations/*.loc: иначе это регрессия.
struct Golden {
    const char* file;
    u64 hash;
};
static const Golden GOLDEN[] = {
    {"minimal.loc",   0x77D5FE8CEE8C91B2ull},
    {"open_dune.loc", 0x17784D515109029Cull},
    {"parking.loc",   0xD67CDFF8C07D2531ull},
    {"stadium.loc",   0x5E84251A49C9916Aull},
};
static const u32 GOLDEN_COUNT = sizeof(GOLDEN) / sizeof(GOLDEN[0]);

// ── 2. Каталог ошибок: один вход на каждый LocErrorCode ─────────────
struct ErrCase {
    LocErrorCode code;
    const char* name;
    const char* text;
    u32 line;
};
static const ErrCase ERR_CASES[] = {
    {LOC_ERR_SYNTAX, "SYNTAX", "@", 1},
    {LOC_ERR_UNEXPECTED, "UNEXPECTED",
     "location \"X\" {\n  schema 1\n}\nextra\n", 4},
    {LOC_ERR_UNKNOWN_KEY, "UNKNOWN_KEY",
     "location \"X\" {\n  schema 1\n  bogus 1\n}\n", 3},
    {LOC_ERR_DUPLICATE, "DUPLICATE",
     "location \"X\" {\n  schema 1\n  schema 1\n}\n", 3},
    {LOC_ERR_RANGE, "RANGE",
     "location \"X\" {\n  schema 1\n  palette { fog 1.5 }\n}\n", 3},
    {LOC_ERR_ENUM, "ENUM",
     "location \"X\" {\n  schema 1\n  terrain { mode swamp }\n}\n", 3},
    {LOC_ERR_REQUIRED, "REQUIRED",
     "location \"X\" {\n  schema 1\n  zone z { floor 0 }\n}\n", 3},
    {LOC_ERR_SCHEMA, "SCHEMA",
     "location \"X\" {\n  schema 2\n}\n", 2},
    {LOC_ERR_TRUNCATED, "TRUNCATED",
     "location \"X\" {\n  schema 1\n", 3},
    {LOC_ERR_SEMANTIC, "SEMANTIC",
     "location \"X\" {\n  schema 1\n  route {\n"
     "    sector \"a\" { from 0.5 to 0.5 }\n  }\n}\n", 4},
};
static const u32 ERR_CASE_COUNT = sizeof(ERR_CASES) / sizeof(ERR_CASES[0]);

int main() {
    // ── 1. Golden: два прогона дают одинаковый hash; файл не менялся ──
    {
        std::printf("golden-таблица locations/*.loc:\n");
        for (u32 i = 0; i < GOLDEN_COUNT; ++i) {
            char path[LOC_PATH_MAX];
            if (!find_example(GOLDEN[i].file, path, sizeof path)) {
                std::printf("FAIL golden: %s не найден (ctest должен бежать из build/)\n",
                            GOLDEN[i].file);
                ++failures;
                continue;
            }
            static LocationDesc d1, d2;
            LocError e;
            if (!loc_parse_file(path, d1, e) || !loc_parse_file(path, d2, e)) {
                char buf[LOC_PATH_MAX + LOC_MSG_MAX];
                std::printf("FAIL golden: %s не парсится: %s\n", path,
                            loc_error_string(e, buf, sizeof buf));
                ++failures;
                continue;
            }
            const u64 h1 = loc_hash(d1);
            const u64 h2 = loc_hash(d2);
            std::printf("  %-18s 0x%016llX\n", GOLDEN[i].file,
                        static_cast<unsigned long long>(h1));
            if (h1 != h2) {
                std::printf("FAIL golden: %s нестабилен между прогонами: "
                            "0x%016llX != 0x%016llX\n", GOLDEN[i].file,
                            static_cast<unsigned long long>(h1),
                            static_cast<unsigned long long>(h2));
                ++failures;
            }
            if (h1 != GOLDEN[i].hash) {
                std::printf("FAIL golden: %s: loc_hash 0x%016llX, эталон 0x%016llX.\n"
                            "     Файл изменился? Если да — обнови эталон в "
                            "tests/test_loc_golden.cpp только после ревью мира.\n",
                            GOLDEN[i].file, static_cast<unsigned long long>(h1),
                            static_cast<unsigned long long>(GOLDEN[i].hash));
                ++failures;
            }

            // Чувствительность: любая правка файла обязана ломать golden.
            static char text[LOC_FILE_MAX_BYTES];
            u32 len = 0;
            if (read_text_file(path, text, sizeof text, len)) {
                static char mutated[LOC_FILE_MAX_BYTES];
                std::memcpy(mutated, text, len + 1);
                // Вставляем pin перед финальной '}': валидное изменение.
                i32 close = static_cast<i32>(len) - 1;
                while (close >= 0 && mutated[close] != '}') --close;
                bool inserted = false;
                const char* ins = "  pin golden_probe (1, 2, 3)\n";
                const u32 ins_len = static_cast<u32>(std::strlen(ins));
                if (close >= 0 && len + ins_len + 1 <= sizeof mutated) {
                    std::memmove(mutated + close + ins_len, mutated + close,
                                 len - static_cast<u32>(close) + 1);
                    std::memcpy(mutated + close, ins, std::strlen(ins));
                    inserted = true;
                }
                CHECK(inserted);
                if (inserted) {
                    static LocationDesc dm;
                    CHECK(parse_text(mutated, dm, e));
                    if (loc_hash(dm) == GOLDEN[i].hash) {
                        std::printf("FAIL golden: %s: правка файла не изменила hash "
                                    "0x%016llX — golden слеп\n", GOLDEN[i].file,
                                    static_cast<unsigned long long>(GOLDEN[i].hash));
                        ++failures;
                    }
                }
            }
        }
    }

    // ── 2. Каталог ошибок: IO через файловый API, остальное через текст ──
    {
        u32 covered = 0;   // битовая маска покрытых кодов
        // IO: несуществующий файл.
        {
            static LocationDesc d;
            LocError e;
            const char* missing = "loc_golden_no_such_file.loc";
            CHECK(!loc_parse_file(missing, d, e));
            CHECK(e.code == LOC_ERR_IO);
            CHECK(e.line == 0);
            CHECK(std::strcmp(e.file, missing) == 0);
            CHECK(std::strcmp(loc_error_code_name(e.code), "IO") == 0);
            covered |= 1u << LOC_ERR_IO;
            // IO: пустой путь.
            CHECK(!loc_parse_file(nullptr, d, e));
            CHECK(e.code == LOC_ERR_IO);
        }
        // CAPACITY: 17-й pin не влезает в LOC_MAX_PINS.
        {
            static char text[1024];
            Buf b{text, sizeof text, 0};
            b.add("location \"X\" {\n  schema 1\n");
            for (u32 i = 0; i <= LOC_MAX_PINS; ++i) b.add("  pin p%u (0, 0, 0)\n", i);
            b.add("}\n");
            static LocationDesc d;
            LocError e;
            CHECK(!loc_parse(text, b.len, d, e));
            CHECK(e.code == LOC_ERR_CAPACITY);
            CHECK(e.line == 3 + LOC_MAX_PINS);
            CHECK(std::strcmp(loc_error_code_name(e.code), "CAPACITY") == 0);
            covered |= 1u << LOC_ERR_CAPACITY;
        }
        for (u32 i = 0; i < ERR_CASE_COUNT; ++i) {
            const ErrCase& c = ERR_CASES[i];
            static LocationDesc d;
            LocError e;
            if (parse_text(c.text, d, e)) {
                std::printf("FAIL catalog: %s: ожидалась ошибка, разбор прошёл\n", c.name);
                ++failures;
                continue;
            }
            if (e.code != c.code) {
                std::printf("FAIL catalog: %s: получен %s: %s\n", c.name,
                            loc_error_code_name(e.code), e.message);
                ++failures;
            }
            if (e.line != c.line) {
                std::printf("FAIL catalog: %s: строка %u, ожидалась %u\n", c.name,
                            e.line, c.line);
                ++failures;
            }
            if (std::strcmp(loc_error_code_name(c.code), c.name) != 0) {
                std::printf("FAIL catalog: имя кода '%s', ожидалось '%s'\n",
                            loc_error_code_name(c.code), c.name);
                ++failures;
            }
            char buf[LOC_PATH_MAX + LOC_MSG_MAX];
            loc_error_string(e, buf, sizeof buf);
            if (e.line > 0 && std::strstr(buf, ":") == nullptr) {
                std::printf("FAIL catalog: %s: формат ошибки без файла:строки: %s\n",
                            c.name, buf);
                ++failures;
            }
            covered |= 1u << c.code;
        }
        // Покрытие: все коды, кроме NONE и COUNT, достигнуты.
        u32 expected = 0;
        for (u32 c = LOC_ERR_IO; c < LOC_ERR_COUNT; ++c) expected |= 1u << c;
        if (covered != expected) {
            std::printf("FAIL catalog: покрыты не все коды: 0x%08X из 0x%08X\n",
                        covered, expected);
            ++failures;
        }
        // Имена кодов уникальны и не "?".
        for (u32 c = 0; c < LOC_ERR_COUNT; ++c) {
            const char* n = loc_error_code_name(static_cast<LocErrorCode>(c));
            CHECK(n != nullptr && n[0] && n[0] != '?');
            for (u32 k = 0; k < c; ++k)
                CHECK(std::strcmp(n, loc_error_code_name(
                          static_cast<LocErrorCode>(k))) != 0);
        }
        std::printf("каталог ошибок: покрыто %u/%u кодов\n",
                    static_cast<unsigned>(ERR_CASE_COUNT + 2),
                    static_cast<unsigned>(LOC_ERR_COUNT - 1));
    }

    // ── 3. Границы статических лимитов и числовых полей ──────────────
    {
        static LocationDesc d;
        static char big[65536];
        const u32 cap = sizeof big;

        // 3.1 Зоны: 16 OK / 17 → CAPACITY.
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i < LOC_MAX_ZONES; ++i)
                b.add("  zone z%u { circle 0 0 5 overlap 1 }\n", i);
            b.add("}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.zone_count == LOC_MAX_ZONES);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i <= LOC_MAX_ZONES; ++i)
                b.add("  zone z%u { circle 0 0 5 overlap 1 }\n", i);
            b.add("}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 3 + LOC_MAX_ZONES));
        }

        // 3.2 Правила: 24 OK / 25 → CAPACITY.
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i < LOC_MAX_RULES; ++i) b.add("  rule r%u { kit k }\n", i);
            b.add("}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.rule_count == LOC_MAX_RULES);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i <= LOC_MAX_RULES; ++i) b.add("  rule r%u { kit k }\n", i);
            b.add("}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 0));
        }

        // 3.3 Якоря: 16 OK / 17 → CAPACITY.
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i < LOC_MAX_ANCHORS; ++i) b.add("  anchor a%u { pos 0 0 1 }\n", i);
            b.add("}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.anchor_count == LOC_MAX_ANCHORS);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i <= LOC_MAX_ANCHORS; ++i) b.add("  anchor a%u { pos 0 0 1 }\n", i);
            b.add("}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 0));
        }

        // 3.4 Pin: 16 OK / 17 → CAPACITY.
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i < LOC_MAX_PINS; ++i) b.add("  pin p%u (0, 0, 0)\n", i);
            b.add("}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.pin_count == LOC_MAX_PINS);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n");
            for (u32 i = 0; i <= LOC_MAX_PINS; ++i) b.add("  pin p%u (0, 0, 0)\n", i);
            b.add("}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 0));
        }

        // 3.5 Секторы: 8 OK / 9 → CAPACITY (8 покрывают [0,1]).
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n  route {\n");
            for (u32 i = 0; i < LOC_MAX_SECTORS; ++i)
                b.add("    sector \"s%u\" { from %.3f to %.3f }\n", i,
                      static_cast<double>(i) / LOC_MAX_SECTORS,
                      static_cast<double>(i + 1) / LOC_MAX_SECTORS);
            b.add("  }\n}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.sector_count == LOC_MAX_SECTORS);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n  route {\n");
            for (u32 i = 0; i <= LOC_MAX_SECTORS; ++i)
                b.add("    sector \"s%u\" { from %.3f to %.3f }\n", i,
                      static_cast<double>(i) / (LOC_MAX_SECTORS + 1),
                      static_cast<double>(i + 1) / (LOC_MAX_SECTORS + 1));
            b.add("  }\n}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 0));
        }

        // 3.6 Ворота: 100 OK / 101 → CAPACITY.
        {
            Buf b{big, cap, 0};
            b.add("location \"Lim\" {\n  schema 1\n  constraints { max_gates 100 }\n"
                  "  route {\n    start (0, 0, 0) heading 0\n");
            for (u32 i = 0; i < LOC_MAX_GATES; ++i)
                b.add("    gate square { at %u }\n", i * 10);
            b.add("  }\n}\n");
            CHECK(parse_ok(big, d));
            CHECK(d.gate_count == LOC_MAX_GATES);

            b.len = 0;
            b.add("location \"Lim\" {\n  schema 1\n  constraints { max_gates 100 }\n"
                  "  route {\n    start (0, 0, 0) heading 0\n");
            for (u32 i = 0; i <= LOC_MAX_GATES; ++i)
                b.add("    gate square { at %u }\n", i * 10);
            b.add("  }\n}\n");
            CHECK(parse_fails(big, LOC_ERR_CAPACITY, 0));
        }

        // 3.7 seed: 2^24+1 точное целое, полный u32, > u32 и hex > 32 бит.
        {
            CHECK(parse_ok("location \"H\" { schema 1 seed 16777217 }", d));
            CHECK(d.seed == 16777217u);   // f32 округлил бы до 16777216
            CHECK(parse_ok("location \"H\" { schema 1 seed 4294967295 }", d));
            CHECK(d.seed == 4294967295u);
            CHECK(parse_ok("location \"H\" { schema 1 seed 0xFFFFFFFF }", d));
            CHECK(d.seed == 4294967295u);
            CHECK(parse_fails("location \"H\" { schema 1 seed 4294967296 }",
                              LOC_ERR_RANGE, 1));
            CHECK(parse_fails("location \"H\" { schema 1 seed 0x1FFFFFFFF }",
                              LOC_ERR_RANGE, 1));
        }

        // 3.8 heading: ±360 включительно, дальше RANGE.
        {
            CHECK(parse_ok("location \"H\" { schema 1 route { start (0,0,0) heading 360 } }", d));
            CHECK(parse_ok("location \"H\" { schema 1 route { start (0,0,0) heading -360 } }", d));
            CHECK(parse_fails("location \"H\" { schema 1 route { start (0,0,0) heading 360.5 } }",
                              LOC_ERR_RANGE, 1));
            CHECK(parse_fails("location \"H\" { schema 1 route { start (0,0,0) heading -360.5 } }",
                              LOC_ERR_RANGE, 1));
        }

        // 3.9 palette: -1 (наследовать) и верхняя граница OK, больше → RANGE.
        {
            CHECK(parse_ok("location \"H\" { schema 1 route { "
                           "sector \"a\" { from 0 to 1 palette -1 } } }", d));
            CHECK(d.sectors[0].palette == -1);
            CHECK(parse_ok("location \"H\" { schema 1 route { "
                           "sector \"a\" { from 0 to 1 palette 3 } } }", d));
            CHECK(d.sectors[0].palette == 3);
            CHECK(parse_fails("location \"H\" { schema 1 route { "
                              "sector \"a\" { from 0 to 1 palette 4 } } }",
                              LOC_ERR_RANGE, 1));
        }
    }

    // ── 4. Канонический хэш: множество по имени vs последовательность ──
    {
        static LocationDesc h1, h2;

        // zone: порядок не важен.
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  zone a { circle 0 0 5 }\n  zone b { circle 20 0 5 }\n}\n", h1));
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  zone b { circle 20 0 5 }\n  zone a { circle 0 0 5 }\n}\n", h2));
        CHECK(loc_hash(h1) == loc_hash(h2));

        // anchor: порядок не важен.
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  anchor a { pos 0 0 1 }\n  anchor b { pos 10 0 1 }\n}\n", h1));
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  anchor b { pos 10 0 1 }\n  anchor a { pos 0 0 1 }\n}\n", h2));
        CHECK(loc_hash(h1) == loc_hash(h2));

        // pin: порядок не важен.
        CHECK(parse_ok("location \"H\" { schema 1 pin a (0,0,0) pin b (10,0,0) }", h1));
        CHECK(parse_ok("location \"H\" { schema 1 pin b (10,0,0) pin a (0,0,0) }", h2));
        CHECK(loc_hash(h1) == loc_hash(h2));

        // rule: порядок ВАЖЕН (порядок применения).
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  rule a { kit k1 }\n  rule b { kit k2 }\n}\n", h1));
        CHECK(parse_ok("location \"H\" {\n  schema 1\n"
                       "  rule b { kit k2 }\n  rule a { kit k1 }\n}\n", h2));
        CHECK(loc_hash(h1) != loc_hash(h2));

        // gate: порядок ВАЖЕН (порядок маршрута), оба порядка валидны.
        CHECK(parse_ok("location \"H\" {\n  schema 1\n  constraints { min_gate_spacing 0 }\n"
                       "  route {\n    start (0,0,0) heading 0\n"
                       "    gate square { at 10 }\n    gate hex { at 10 height 2 }\n  }\n}\n",
                       h1));
        CHECK(parse_ok("location \"H\" {\n  schema 1\n  constraints { min_gate_spacing 0 }\n"
                       "  route {\n    start (0,0,0) heading 0\n"
                       "    gate hex { at 10 height 2 }\n    gate square { at 10 }\n  }\n}\n",
                       h2));
        CHECK(loc_hash(h1) != loc_hash(h2));

        // Значения полей тоже входят в хэш (не только имена).
        CHECK(parse_ok("location \"H\" { schema 1 pin a (1,2,3) }", h1));
        CHECK(parse_ok("location \"H\" { schema 1 pin a (1,2,4) }", h2));
        CHECK(loc_hash(h1) != loc_hash(h2));
    }

    // ── 5a. Lint всех примеров: без overflow и падений ───────────────
    // Эталон: у minimal единственный WARN «в route нет ворот» (так задумано),
    // у остальных только INFO о зонах, не использованных правилами.
    struct LintGolden {
        const char* file;
        u32 items;
        u32 warn;
    };
    static const LintGolden LINT_GOLDEN[] = {
        {"minimal.loc", 1, 1},
        {"open_dune.loc", 1, 0},
        {"parking.loc", 1, 0},
        {"stadium.loc", 1, 0},
    };
    {
        for (u32 i = 0; i < GOLDEN_COUNT; ++i) {
            char path[LOC_PATH_MAX];
            if (!find_example(GOLDEN[i].file, path, sizeof path)) { CHECK(false); continue; }
            static LocationDesc d;
            LocError e;
            CHECK(loc_parse_file(path, d, e));
            LocLint l;
            loc_lint(d, l);
            CHECK(l.overflow == 0);
            CHECK(l.count <= LOC_MAX_LINT);
            u32 warn = 0;
            for (u32 k = 0; k < l.count; ++k) {
                CHECK(l.items[k].message[0] != 0);
                CHECK(l.items[k].level == LOC_LINT_INFO || l.items[k].level == LOC_LINT_WARN);
                if (l.items[k].level == LOC_LINT_WARN) ++warn;
            }
            std::printf("lint %-18s %u items (%u warn)\n", GOLDEN[i].file,
                        l.count, warn);
            if (l.count != LINT_GOLDEN[i].items || warn != LINT_GOLDEN[i].warn) {
                std::printf("FAIL lint: %s: %u items (%u warn), эталон %u (%u warn)\n",
                            GOLDEN[i].file, l.count, warn, LINT_GOLDEN[i].items,
                            LINT_GOLDEN[i].warn);
                ++failures;
            }
        }
    }

    // ── 5b. Мусор и обрезанный ввод не падают ─────────────────────────
    {
        static LocationDesc d;
        LocError e;
        CHECK(!parse_text("", d, e));
        CHECK(e.code == LOC_ERR_TRUNCATED);
        CHECK(!parse_text("@@@", d, e));
        CHECK(e.code == LOC_ERR_SYNTAX);
        CHECK(!parse_text("location \"X { schema 1 }", d, e));
        CHECK(e.code == LOC_ERR_SYNTAX);

        char big[2048];
        std::memset(big, 'a', sizeof big - 1);
        big[sizeof big - 1] = 0;
        CHECK(!parse_text(big, d, e));

        // Каждый префикс валидного файла: без краха; полный текст валиден,
        // любой отказ несёт код ошибки.
        static char text[LOC_FILE_MAX_BYTES];
        u32 len = 0;
        char path[LOC_PATH_MAX];
        if (find_example("open_dune.loc", path, sizeof path) &&
            read_text_file(path, text, sizeof text, len)) {
            u32 ok_count = 0;
            for (u32 k = 0; k <= len; ++k) {
                if (loc_parse(text, k, d, e)) {
                    ++ok_count;
                } else {
                    CHECK(e.code != LOC_ERR_NONE && e.code < LOC_ERR_COUNT);
                }
            }
            CHECK(ok_count >= 1);   // полный текст обязан парситься
        } else {
            CHECK(false);
        }

        // Детерминированный фаззинг: случайные строки из алфавита DSL.
        u32 state = 0xA6A6A6A6u;
        char fuzz[257];
        for (u32 iter = 0; iter < 200; ++iter) {
            const u32 n = lcg_next(state) % 256;
            const u32 alpha = static_cast<u32>(std::strlen(ALPHABET));
            for (u32 i = 0; i < n; ++i) fuzz[i] = ALPHABET[lcg_next(state) % alpha];
            fuzz[n] = 0;
            if (!loc_parse(fuzz, n, d, e)) CHECK(e.code != LOC_ERR_NONE && e.code < LOC_ERR_COUNT);
        }
    }

    // ── 6. Round-trip экспорта A4-13: экспорт → парс → тот же hash ────
    // A6-20-1: сейчас экспорт не является входом парсера (нет '{' после имени,
    // '-' вместо пустых имён, лишние числа у circle/ring, 'hash' в конце и
    // потерянный track_length). Кейс документируется как XFAIL и станет
    // строгим автоматически, когда владелец A4-13 починит экспорт.
    {
        const char* out_path = "loc_golden_tmp_export.txt";
        static char text[LOC_FILE_MAX_BYTES];
        u32 known_roundtrip = 0;
        for (u32 i = 0; i < GOLDEN_COUNT; ++i) {
            char path[LOC_PATH_MAX];
            if (!find_example(GOLDEN[i].file, path, sizeof path)) { CHECK(false); continue; }
            static LocationDesc d;
            LocError e;
            CHECK(loc_parse_file(path, d, e));
            std::remove(out_path);
            CHECK(loc_cli_export_txt(d, out_path));

            u32 len = 0;
            const bool read_ok = read_text_file(out_path, text, sizeof text, len);
            CHECK(read_ok);
            std::remove(out_path);
            if (!read_ok) continue;

            // Поле hash в экспорте обязано совпадать уже сейчас.
            char expect_hash[32];
            std::snprintf(expect_hash, sizeof expect_hash, "hash 0x%016llX",
                          static_cast<unsigned long long>(loc_hash(d)));
            CHECK(std::strstr(text, expect_hash) != nullptr);

            static LocationDesc rt;
            LocError rte;
            const bool parsed = loc_parse(text, len, rt, rte);
            if (!parsed) {
                std::printf("XFAIL round-trip %-18s: экспорт не парсится: %s:%u: %s "
                            "(finding A6-20-1)\n", GOLDEN[i].file,
                            rte.file[0] ? rte.file : "<loc>", rte.line, rte.message);
                ++known_roundtrip;
            } else {
                CHECK(loc_hash(rt) == loc_hash(d));
            }
        }
        std::printf("round-trip: %u известных провалов (A6-20-1)\n", known_roundtrip);
    }

    if (failures) {
        std::printf("test_loc_golden: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_loc_golden: PASS\n");
    return 0;
}
