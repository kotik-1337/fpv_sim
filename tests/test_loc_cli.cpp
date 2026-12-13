// A4-13: тесты CLI локаций — чистый разбор аргументов (loc_cli_parse)
// и exit code'ы headless-режимов (loc_cli_run) на временных файлах.
#include "sim/loc_cli.h"
#include "world/loc_dsl.h"
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <direct.h>
#define ACE_MKDIR(p) _mkdir(p)
#define ACE_RMDIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ACE_MKDIR(p) mkdir(p, 0755)
#define ACE_RMDIR(p) rmdir(p)
#endif

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// argv без зависимости от const-корректности строковых литералов.
static bool parse_list(const char* const* args, int n, LocCliOptions& o) {
    char* argv[16];
    CHECK(n <= 16);
    for (int i = 0; i < n && i < 16; ++i) argv[i] = const_cast<char*>(args[i]);
    char err[256] = {0};
    const bool ok = loc_cli_parse(n, argv, o, err, sizeof err);
    if (!ok) std::printf("  parse error: %s\n", err);
    return ok;
}

static bool write_text(const char* path, const char* text) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const size_t n = std::strlen(text);
    const bool ok = std::fwrite(text, 1, n, f) == n;
    std::fclose(f);
    return ok;
}

int main() {
    // ── 1. Значения по умолчанию ─────────────────────────────────────
    {
        const char* a[] = {"ace"};
        LocCliOptions o;
        CHECK(parse_list(a, 1, o));
        CHECK(o.loc_file == nullptr);
        CHECK(o.check_path == nullptr);
        CHECK(o.export_file == nullptr);
        CHECK(o.export_out == nullptr);
        CHECK(!o.watch);
        CHECK(!loc_cli_headless(o));   // обычный запуск
    }

    // ── 2. Каждый флаг по отдельности ────────────────────────────────
    {
        const char* a[] = {"ace", "--loc=locations/open_dune.loc"};
        LocCliOptions o;
        CHECK(parse_list(a, 2, o));
        CHECK(o.loc_file != nullptr && std::strcmp(o.loc_file, "locations/open_dune.loc") == 0);
        CHECK(!o.watch && !o.check_path && !o.export_file && !o.export_out);
        CHECK(loc_cli_headless(o));    // --loc без --loc-watch: сводка и выход
    }
    {
        const char* a[] = {"ace", "--loc-check=locations"};
        LocCliOptions o;
        CHECK(parse_list(a, 2, o));
        CHECK(o.check_path != nullptr && std::strcmp(o.check_path, "locations") == 0);
        CHECK(loc_cli_headless(o));
    }
    {
        const char* a[] = {"ace", "--loc-export=locations/minimal.loc",
                           "--loc-export-out=minimal.txt"};
        LocCliOptions o;
        CHECK(parse_list(a, 3, o));
        CHECK(o.export_file != nullptr && o.export_out != nullptr);
        CHECK(loc_cli_headless(o));
    }
    {
        const char* a[] = {"ace", "--loc=locations/minimal.loc", "--loc-watch"};
        LocCliOptions o;
        CHECK(parse_list(a, 3, o));
        CHECK(o.watch);
        CHECK(!loc_cli_headless(o));   // watch = запуск приложения
    }

    // ── 3. Ошибки разбора ────────────────────────────────────────────
    {
        const char* e1[] = {"ace", "--loc-watch"};                        // без --loc
        const char* e2[] = {"ace", "--loc"};                              // нет '='
        const char* e3[] = {"ace", "--loc="};                             // пусто
        const char* e4[] = {"ace", "--loc-foo=x"};                        // неизвестная
        const char* e5[] = {"ace", "--loc=a.loc", "--loc=b.loc"};         // дубль
        const char* e6[] = {"ace", "--loc=a.loc", "--loc-check=locations"}; // конфликт
        const char* e7[] = {"ace", "--loc-export=a.loc"};                 // нет out
        const char* e8[] = {"ace", "--loc-export-out=o.txt"};             // нет in
        const char* e9[] = {"ace", "--loc-check=locations", "--loc-watch"}; // watch не к check
        const char* const* all[] = {e1, e2, e3, e4, e5, e6, e7, e8, e9};
        const int nargs[] = {2, 2, 2, 2, 3, 3, 2, 2, 3};
        for (u32 i = 0; i < 9; ++i) {
            LocCliOptions o;
            CHECK(!parse_list(all[i], nargs[i], o));
        }
    }

    // ── 4. Не ломает общие опции (--bench/--hud/--record/--replay) ───
    {
        const char* a[] = {"ace", "--no-vsync", "--bench=60", "--hud=0",
                           "--record=r.bin", "--replay=p.bin",
                           "--loc=locations/minimal.loc"};
        LocCliOptions o;
        CHECK(parse_list(a, 7, o));
        CHECK(o.loc_file != nullptr && std::strcmp(o.loc_file, "locations/minimal.loc") == 0);
        CHECK(!o.watch);
    }

    // ── 5. Exit code'ы headless-режимов ──────────────────────────────
    const char* good = "loc_cli_tmp_good.loc";
    const char* bad  = "loc_cli_tmp_bad.loc";
    CHECK(write_text(good, "location \"Good\" {\n  schema 1\n}\n"));
    CHECK(write_text(bad,  "location \"Bad\" {\n  bogus 1\n}\n"));

    {
        LocCliOptions o{};
        o.check_path = good;
        CHECK(loc_cli_run(o) == 0);
    }
    {
        LocCliOptions o{};
        o.check_path = bad;
        CHECK(loc_cli_run(o) == 1);
    }
    {
        LocCliOptions o{};
        o.check_path = "loc_cli_tmp_missing.loc";
        CHECK(loc_cli_run(o) == 1);
    }
    {
        LocCliOptions o{};
        o.loc_file = good;             // без watch: сводка, exit 0
        CHECK(loc_cli_run(o) == 0);
    }
    {
        LocCliOptions o{};
        o.loc_file = bad;
        CHECK(loc_cli_run(o) == 1);
    }

    // Экспорт нормализованного описания.
    {
        const char* out = "loc_cli_tmp_out.txt";
        std::remove(out);
        LocCliOptions o{};
        o.export_file = good;
        o.export_out = out;
        CHECK(loc_cli_run(o) == 0);
        std::FILE* f = std::fopen(out, "rb");
        CHECK(f != nullptr);
        if (f) {
            char buf[4096] = {0};
            const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
            std::fclose(f);
            CHECK(n > 0);
            CHECK(std::strstr(buf, "location \"Good\"") != nullptr);
            CHECK(std::strstr(buf, "hash 0x") != nullptr);
        }
        std::remove(out);
        o.export_out = "loc_cli_tmp_no_dir/out.txt";
        CHECK(loc_cli_run(o) == 1);
    }

    // Сводка по файлу напрямую.
    {
        static LocationDesc d;
        CHECK(loc_cli_summary_file(good, d));
        CHECK(std::strcmp(d.name, "Good") == 0);
        CHECK(!loc_cli_summary_file("loc_cli_tmp_missing.loc", d));
    }

    // ── 6. Обход каталога: 0 при чистом, 1 при любой ошибке ─────────
    {
        const char* dir = "loc_cli_tmp_dir";
        ACE_MKDIR(dir);
        char p1[128], p2[128];
        std::snprintf(p1, sizeof p1, "%s/good.loc", dir);
        std::snprintf(p2, sizeof p2, "%s/bad.loc", dir);
        std::remove(p1);
        std::remove(p2);
        CHECK(write_text(p1, "location \"G\" {\n  schema 1\n}\n"));
        {
            LocCliOptions o{};
            o.check_path = dir;
            CHECK(loc_cli_run(o) == 0);   // один валидный
        }
        CHECK(write_text(p2, "location \"B\" {\n  nope 1\n}\n"));
        {
            LocCliOptions o{};
            o.check_path = dir;
            CHECK(loc_cli_run(o) == 1);   // валидный + битый
        }
        std::remove(p1);
        std::remove(p2);
        ACE_RMDIR(dir);
    }

    std::remove(good);
    std::remove(bad);

    if (failures) {
        std::printf("test_loc_cli: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_loc_cli: PASS\n");
    return 0;
}
