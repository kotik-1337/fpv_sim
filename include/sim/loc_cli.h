#pragma once
#include "core/types.h"

namespace fs {

struct LocationDesc;

// ── A4-13: CLI превью локаций `.loc` ──────────────────────────────────
// Разбор аргументов вынесен из main.cpp в чистую функцию, чтобы тест
// (tests/test_loc_cli.cpp) не открывал окно и не зависел от SDL.
//
//   --loc=<file>                                сводка + валидация, выход
//   --loc=<file> --loc-watch                    запуск приложения + hot reload
//   --loc-check=<dir|file>                      проверить все .loc и выйти
//   --loc-export=<file> --loc-export-out=<txt>  выгрузить нормализованное описание
//
// Общие опции (--bench/--hud/--record/--replay/--no-vsync) функция не
// разбирает и не считает ошибкой: их обрабатывает main.cpp как раньше.

struct LocCliOptions {
    const char* loc_file;     // --loc=<file>
    const char* check_path;   // --loc-check=<dir|file>
    const char* export_file;  // --loc-export=<file>
    const char* export_out;   // --loc-export-out=<txt>
    bool watch;               // --loc-watch
};

// true = успех. При ошибке (неизвестная --loc-опция, пустое значение,
// конфликт режимов) причина пишется в err.
bool loc_cli_parse(int argc, char** argv, LocCliOptions& out, char* err, u32 cap);

// true = приложение не запускается: --loc без --loc-watch, --loc-check,
// --loc-export (у watch другая семантика).
bool loc_cli_headless(const LocCliOptions& o);

// Выполнение headless-режимов; exit code: 0 успех, 1 ошибка.
int loc_cli_run(const LocCliOptions& o);

// Разбор файла и печать сводки. false = ошибка уже напечатана как
// «файл:строка: причина» (out может быть частично заполнен).
bool loc_cli_summary_file(const char* path, LocationDesc& out);

// Печать сводки уже разобранного описания.
void loc_cli_print_summary(const LocationDesc& d, const char* path);

// Нормализованная выгрузка описания в текстовый файл.
bool loc_cli_export_txt(const LocationDesc& d, const char* path);

} // namespace fs
