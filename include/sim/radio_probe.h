#pragma once
#include "core/types.h"
#include "platform/hid.h"
#include <cstdio>

namespace fs {

// ── A4-20: интерактивная проверка реального пульта ─────────────────────
// ace.exe --radio-probe [--probe-out=FILE] [--probe-sec=2]
//
// Режим не запускает симуляцию: открывает реальный HID
// (hid_create_native → fallback, без клавиатурного эмулятора), ведёт
// человека по шагам (центр, стики по осям, тумблеры, кнопка, покой),
// собирает сырые каналы StickSample.ch[0..7] и пишет Markdown-лог
// (docs/features/radio-probe.md), по которому агенты 5c/6/9 определяют
// маппинг, инверсию, тумблеры и deadband.
//
// Разбор аргументов и анализ вынесены в чистые функции: тест
// tests/test_radio_probe.cpp гоняет их на синтетическом потоке образцов
// без реального устройства.

constexpr u32 RADIO_PROBE_CHANNELS = 8;   // StickSample.ch[]: CH1..CH8

struct RadioProbeOptions {
    bool enabled;         // найден --radio-probe
    const char* out_path; // --probe-out=FILE (по умолчанию radio_probe.log)
    u32 seconds;          // --probe-sec=N (по умолчанию 2, допустимо 1..60)
};

// Чистый разбор аргументов. enabled=false, если --radio-probe не задан
// (остальные поля остаются значениями по умолчанию). false = ошибка,
// причина в err. Дубли флагов, пустые значения и --probe-out/--probe-sec
// без --radio-probe считаются ошибкой; прочие аргументы не трогаются.
bool radio_probe_parse(int argc, char** argv, RadioProbeOptions& out,
                       char* err, u32 cap);

// Запуск интерактивного режима. Exit code: 0 = лог записан,
// 2 = пульт не найден, 1 = ошибка (лог не записан).
int radio_probe_run(const RadioProbeOptions& o);

// ── чистая часть: захват и анализ (тестируется без устройства) ─────────

enum ProbeStep {
    PROBE_STEP_CENTER = 0,   // оба стика в центре
    PROBE_STEP_LEFT_H,       // левый стик влево-вправо  -> YAW
    PROBE_STEP_LEFT_V,       // левый стик вверх-вниз    -> THROTTLE
    PROBE_STEP_RIGHT_H,      // правый стик влево-вправо -> ROLL
    PROBE_STEP_RIGHT_V,      // правый стик вверх-вниз   -> PITCH
    PROBE_STEP_SWITCHES,     // тумблеры
    PROBE_STEP_BUTTON,       // momentary-кнопка
    PROBE_STEP_REST,         // покой: шум/дрейф/deadband
    PROBE_STEP_COUNT
};

constexpr u32 PROBE_STEPS = PROBE_STEP_COUNT;

const char* probe_step_name(ProbeStep step);

// Число байт битсета значений 1000..2000 (1001 бит).
constexpr u32 PROBE_SEEN_BYTES = 126;

// A4-20: длина raw-отчёта хранится до 64 байт (ТЗ §2.8 HID_REPORT_SIZE).
constexpr u32 PROBE_RAW_MAX = 64;

// Статистика одного захваченного шага: по каждому каналу min/max/avg/
// distinct/max|delta|/направление первого отклонения + кнопки + сырые
// отчёты (для диагностики layout, ресерч A7-12).
struct ProbeStepData {
    u32 samples;
    i16 ch_min[RADIO_PROBE_CHANNELS];
    i16 ch_max[RADIO_PROBE_CHANNELS];
    i16 ch_first[RADIO_PROBE_CHANNELS];
    i16 ch_last[RADIO_PROBE_CHANNELS];
    i32 ch_sum[RADIO_PROBE_CHANNELS];
    i16 ch_max_delta[RADIO_PROBE_CHANNELS];
    i8  ch_dir[RADIO_PROBE_CHANNELS];  // +1/-1: первое отклонение от first, 0 = нет
    u32 ch_distinct[RADIO_PROBE_CHANNELS];
    u8  ch_seen[RADIO_PROBE_CHANNELS][PROBE_SEEN_BYTES];
    u32 btn_first, btn_last, btn_min, btn_max, btn_or, btn_diff;
    u32 btn_changes;
    // Сырые отчёты: фактическая длина, первый/последний отчёт и
    // по-байтовые min/max (по ним видно, какие позиции меняются на шаге).
    u32 raw_count;
    u32 raw_len_min, raw_len_max;
    u32 raw_first_len, raw_last_len;
    u8  raw_first[PROBE_RAW_MAX];
    u8  raw_last[PROBE_RAW_MAX];
    u8  raw_min[PROBE_RAW_MAX];
    u8  raw_max[PROBE_RAW_MAX];
};

void probe_step_reset(ProbeStepData& s);
void probe_step_feed(ProbeStepData& s, const StickSample& sample);
// Сырой input-отчёт (до разбора): копится параллельно probe_step_feed.
void probe_step_feed_raw(ProbeStepData& s, const u8* data, u32 len);
i16  probe_step_span(const ProbeStepData& s, u32 ch);   // max - min (0 без образцов)

enum ProbeAxis {
    PROBE_AXIS_ROLL = 0,
    PROBE_AXIS_PITCH,
    PROBE_AXIS_THROTTLE,
    PROBE_AXIS_YAW,
    PROBE_AXIS_COUNT
};

const char* probe_axis_name(ProbeAxis a);
u32 probe_axis_channel(ProbeAxis a);   // ожидаемый CH Mode 2 (1-based)

struct ProbeAxisResult {
    int channel;     // 1..8, 0 = не найден
    i16 min, max;
    bool invert;     // направление против ожидаемого (вправо/вверх -> 2000)
    bool moved;
    bool unipolar;   // газ: в шаге «центр» стоит у 1000, а не у 1500
    // A4-20 доп.: байты, которые менялись на шаге оси (1-based, 0 = нет),
    // сырое u16 LE по этой оси в шаге «центр» и номер u16 в отчёте
    // (1-based, гипотеза layout).
    u8  byte_first, byte_last;
    i16 raw_center;
    u8  raw_index;
};

struct ProbeSwitchResult {
    int channel;       // 1..8, 0 = нет
    u32 positions;     // число различимых значений (2/3, больше = аналог)
    bool momentary;    // вернулся в исходное после отклонения
    i16 rest;          // значение в покое (первое)
    i16 pressed;       // значение на краю
    bool pressed_high; // край = 2000 (иначе 1000)
};

constexpr u32 PROBE_WARN_MAX = 12;
constexpr u32 PROBE_SWITCH_MAX = 4;

struct ProbeAnalysis {
    ProbeAxisResult axes[PROBE_AXIS_COUNT];
    ProbeSwitchResult switches[PROBE_SWITCH_MAX];
    u32 switch_count;
    bool has_button;
    u32 button_mask;          // биты, которые менялись (StickSample v2: до 32)
    bool button_pressed_high;  // нажатие = бит в 1 (иначе в 0)
    int deadband_us;          // рекомендация по шуму шага «покой»
    char warnings[PROBE_WARN_MAX][160];
    u32 warning_count;
    char mapping[256];
    // A4-20 доп.: гипотезы layout по сырым байтам (A7-12).
    char raw_center[200];      // center=1024 vs 2048
    char raw_layout[200];      // 19-byte classic vs 64-byte, выравнивание осей
    char raw_channels[200];    // какой канал на какие байты приходится
};

// Анализ захваченных шагов steps[0..PROBE_STEPS-1] (индекс = ProbeStep).
ProbeAnalysis probe_analyze(const ProbeStepData* steps);

// Метаданные шапки лога. В тесте фиксированные → лог детерминирован.
struct ProbeLogMeta {
    char date[32];
    char device[96];
    char product[64];
    char serial[32];
    u32 seconds;
    u32 report_length;   // объявленная длина input-отчёта (0 = неизвестна)
};

// Сводка «## Итог» (используется и в консоли, и в логе).
void probe_write_summary(std::FILE* f, const ProbeAnalysis& analysis);

// Markdown-лог целиком (формат из docs/features/radio-probe.md).
void probe_write_log(std::FILE* f, const ProbeLogMeta& meta,
                     const ProbeStepData* steps, const ProbeAnalysis& analysis);

} // namespace fs
