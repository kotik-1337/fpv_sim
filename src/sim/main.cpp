#include "sim/loop.h"
#include "sim/loc_cli.h"
#include "sim/radio_probe.h"
#include "world/loc_dsl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    // A4-20: --radio-probe — интерактивная проверка пульта без окна и
    // симуляции. Разбор чистый, запуск открывает HID.
    fs::RadioProbeOptions probe{};
    char probe_err[256] = {0};
    if (!fs::radio_probe_parse(argc, argv, probe, probe_err, sizeof probe_err)) {
        std::fprintf(stderr, "ace: %s\n", probe_err);
        std::fprintf(stderr,
            "usage: ace --radio-probe [--probe-out=FILE] [--probe-sec=2]\n");
        return 1;
    }
    if (probe.enabled) return fs::radio_probe_run(probe);

    // A4-13: опции локаций разбирает чистая функция (тестируется без SDL).
    fs::LocCliOptions loc{};
    char loc_err[256] = {0};
    if (!fs::loc_cli_parse(argc, argv, loc, loc_err, sizeof loc_err)) {
        std::fprintf(stderr, "ace: %s\n", loc_err);
        std::fprintf(stderr,
            "usage: ace [--loc=<file> [--loc-watch]] [--loc-check=<dir|file>]\n"
            "           [--loc-export=<file> --loc-export-out=<txt>]\n");
        return 1;
    }
    // Headless-режимы (--loc-check, --loc-export, --loc без --loc-watch)
    // не открывают окно. --loc-watch сначала печатает сводку и валидирует
    // файл, и только затем запускает приложение.
    if (loc.check_path || loc.export_file) return fs::loc_cli_run(loc);
    if (loc.loc_file) {
        static fs::LocationDesc desc;
        if (!fs::loc_cli_summary_file(loc.loc_file, desc)) return 1;
        if (!loc.watch) return 0;
        fs::sim_set_location(loc.loc_file, true);
    }

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--no-vsync") == 0) {
            fs::sim_set_vsync(false);
        } else if (std::strncmp(argv[i], "--bench=", 8) == 0) {
            fs::sim_set_bench_seconds(static_cast<fs::u32>(std::atoi(argv[i] + 8)));
        } else if (std::strcmp(argv[i], "--hud=0") == 0) {
            fs::sim_set_hud(false);
        } else if (std::strncmp(argv[i], "--record=", 9) == 0) {
            fs::sim_set_replay(argv[i] + 9, true);   // TASK-15r
        } else if (std::strncmp(argv[i], "--replay=", 9) == 0) {
            fs::sim_set_replay(argv[i] + 9, false);  // TASK-15r
        }
    }
    fs::sim_run();
    return 0;
}
