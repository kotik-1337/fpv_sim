// A4-20: интерактивная проверка реального пульта (--radio-probe).
// Режим не запускает симуляцию: открывает HID, ведёт человека по шагам,
// собирает сырые каналы StickSample.ch[0..7] и сырые байты отчёта
// (диагностика layout, ресерч A7-12), пишет Markdown-лог.
// Разбор аргументов и анализ вынесены в чистые функции и тестируются без
// устройства (tests/test_radio_probe.cpp).
#include "sim/radio_probe.h"
#include "platform/hid_hotplug.h"
#include "core/timer.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#if defined(_WIN32)
#include <conio.h>
#include <io.h>
#elif !defined(__EMSCRIPTEN__)
#include <sys/select.h>
#include <unistd.h>
#endif

#if !defined(__EMSCRIPTEN__)
#include <SDL.h>
#endif

namespace fs {

namespace {

// Пороги анализа (raw µs 1000..2000).
constexpr i16 PROBE_MOVE_MIN_US = 150;      // «стик реально двигали»
constexpr i16 PROBE_DIR_MIN_US = 100;       // первое значимое отклонение от старта
constexpr i16 PROBE_SWITCH_MIN_US = 300;    // «это тумблер/кнопка, а не шум»
constexpr i16 PROBE_IDLE_SPAN_US = 8;       // шум покоя
constexpr i16 PROBE_DRIFT_MIN_US = 20;      // дрейф/шум в шаге «покой»
constexpr u32 PROBE_AXIS_MIN_DISTINCT = 4;  // >= 4 значений = аналоговая ось
constexpr u32 PROBE_CENTER_TOL = 128;       // допуск гипотезы центра 1024/2048
constexpr u64 PROBE_READY_US = 1500000;     // «приготовься» перед захватом

u16 le16(const u8* p) {
    return static_cast<u16>(p[0] | (static_cast<u16>(p[1]) << 8));
}

bool set_err(char* err, u32 cap, const char* msg) {
    if (err && cap) std::snprintf(err, cap, "%s", msg);
    return false;
}

void add_warning(ProbeAnalysis& a, const char* fmt, ...) {
    if (a.warning_count >= PROBE_WARN_MAX) return;
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(a.warnings[a.warning_count], sizeof(a.warnings[0]), fmt, ap);
    va_end(ap);
    ++a.warning_count;
}

int round_up_5(int v) { return ((v + 4) / 5) * 5; }

const char* inv_word(bool inv) { return inv ? "yes" : "no"; }

// Тип канала по статистике шага: UNUSED/CONST/IDLE/SWITCH_2/SWITCH_3/
// MOMENTARY/PROPORTIONAL/NOISY.
const char* channel_type(const ProbeStepData& s, u32 ch) {
    const i16 span = probe_step_span(s, ch);
    const u32 d = s.ch_distinct[ch];
    if (d == 0) return "-";
    if (d == 1) return s.ch_max[ch] == 1500 ? "UNUSED" : "CONST";
    if (span <= PROBE_IDLE_SPAN_US) return "IDLE";
    if (d <= 3) {
        if (s.ch_last[ch] == s.ch_first[ch] && span >= PROBE_SWITCH_MIN_US)
            return "MOMENTARY";
        return d == 2 ? "SWITCH_2" : "SWITCH_3";
    }
    if (span >= 20) return "PROPORTIONAL";
    return "NOISY";
}

// Лучший кандидат в ось: максимальный ход среди каналов с >= 4 значениями
// (тумблер с 2-3 положениями осью не считается).
int best_axis_channel(const ProbeStepData& s, i16& span_out) {
    int best = 0;
    i16 best_span = 0;
    for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
        if (s.ch_distinct[ch] < PROBE_AXIS_MIN_DISTINCT) continue;
        const i16 span = probe_step_span(s, ch);
        if (span > best_span) {
            best_span = span;
            best = static_cast<int>(ch) + 1;
        }
    }
    span_out = best_span;
    return best;
}

void axis_token(const ProbeAxisResult& r, char* out, u32 cap) {
    if (!r.moved) std::snprintf(out, cap, "?");
    else std::snprintf(out, cap, "CH%d(inv %s)", r.channel, inv_word(r.invert));
}

// ── консоль ───────────────────────────────────────────────────────────

bool console_available() {
#if defined(__EMSCRIPTEN__)
    return false;
#elif defined(_WIN32)
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(0) != 0;
#endif
}

// Enter нажат с прошлой проверки? Не блокирует.
bool console_poll_enter() {
#if defined(__EMSCRIPTEN__)
    return false;
#elif defined(_WIN32)
    bool hit = false;
    while (_kbhit()) {
        const int c = _getch();
        if (c == '\r' || c == '\n') hit = true;
    }
    return hit;
#else
    fd_set set;
    FD_ZERO(&set);
    FD_SET(0, &set);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    if (select(1, &set, nullptr, nullptr, &tv) <= 0) return false;
    char buf[64];
    if (!std::fgets(buf, sizeof(buf), stdin)) return false;
    return std::strchr(buf, '\n') != nullptr;
#endif
}

void probe_delay_ms(u32 ms) {
#if defined(__EMSCRIPTEN__)
    (void)ms;
#else
    SDL_Delay(ms);
#endif
}

// ── захват шага ───────────────────────────────────────────────────────

ProbeStepData* g_capture = nullptr;   // текущий шаг для raw-sink

void probe_raw_sink(const u8* data, u32 len, void*) {
    if (g_capture) probe_step_feed_raw(*g_capture, data, len);
}

// Захват одного шага: сначала 1.5 с «приготовься» (Enter = пропустить шаг),
// затем --probe-sec секунд опроса HID (Enter = закончить раньше).
void capture_step(IHid* h, ProbeStepData& out, u32 seconds, bool interactive) {
    if (interactive) {
        std::printf("      приготовься (Enter = пропустить шаг)...");
        std::fflush(stdout);
        const u64 ready_until = timer_now_us() + PROBE_READY_US;
        while (timer_now_us() < ready_until) {
            if (console_poll_enter()) {
                std::printf("\n      шаг пропущен\n");
                return;
            }
            probe_delay_ms(10);
        }
        std::printf("\n      захват %u с: ", seconds);
        std::fflush(stdout);
    }
    g_capture = &out;
    StickSample s{};
    const u64 t0 = timer_now_us();
    const u64 limit = static_cast<u64>(seconds) * 1000000ull;
    u64 next_dot = 250000ull;
    while (timer_now_us() - t0 < limit) {
        if (interactive && console_poll_enter()) break;
        if (h->poll(s)) probe_step_feed(out, s);
        else probe_delay_ms(1);
        if (interactive) {
            const u64 elapsed = timer_now_us() - t0;
            while (elapsed >= next_dot) {
                std::printf(".");
                std::fflush(stdout);
                next_dot += 250000ull;
            }
        }
    }
    g_capture = nullptr;
    if (interactive) std::printf("\n");
}

// Краткая строка в консоль: до 3 самых активных каналов шага.
void print_step_brief(const ProbeStepData& s) {
    if (s.samples == 0) {
        std::printf("      нет образцов\n");
        return;
    }
    std::printf("      %u образцов:", s.samples);
    bool used[RADIO_PROBE_CHANNELS] = {false};
    for (u32 k = 0; k < 3; ++k) {
        int best = -1;
        i16 best_span = 0;
        for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
            if (used[ch]) continue;
            const i16 span = probe_step_span(s, ch);
            if (span > best_span) {
                best_span = span;
                best = static_cast<int>(ch);
            }
        }
        if (best < 0 || best_span < PROBE_IDLE_SPAN_US) break;
        used[best] = true;
        std::printf(" CH%d %d..%d", best + 1,
                    static_cast<int>(s.ch_min[best]),
                    static_cast<int>(s.ch_max[best]));
    }
    if (s.btn_diff) std::printf(" buttons 0x%04X", s.btn_diff);
    std::printf("\n");
}

void write_raw16(std::FILE* f, const char* label, const u8* data, u32 len) {
    std::fprintf(f, "raw16 %s:", label);
    for (u32 i = 0; i + 1 < len && i < 32; i += 2)
        std::fprintf(f, " %u", static_cast<unsigned>(le16(data + i)));
    std::fprintf(f, "\n");
}

// Голос за чётность начала u16: серии подряд меняющихся байт длиной >= 2
// начинаются с младшего байта пары. Одиночный байт (менялся только старший)
// голоса не даёт.
void raw_pair_votes(const ProbeStepData& s, u32& even, u32& odd) {
    u32 b = 0;
    while (b < PROBE_RAW_MAX) {
        const bool changed = s.raw_min[b] <= s.raw_max[b] && s.raw_min[b] != s.raw_max[b];
        if (!changed) { ++b; continue; }
        const u32 start = b;
        while (b < PROBE_RAW_MAX && s.raw_min[b] <= s.raw_max[b] &&
               s.raw_min[b] != s.raw_max[b])
            ++b;
        if (b - start >= 2) {
            if (start % 2 == 0) ++even;
            else ++odd;
        }
    }
}

} // namespace

// ── разбор аргументов ────────────────────────────────────────────────

bool radio_probe_parse(int argc, char** argv, RadioProbeOptions& out,
                       char* err, u32 cap) {
    out.enabled = false;
    out.out_path = "radio_probe.log";
    out.seconds = 2;
    if (err && cap) err[0] = 0;
    bool out_set = false;
    bool sec_set = false;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--radio-probe") == 0) {
            if (out.enabled) return set_err(err, cap, "--radio-probe задан дважды");
            out.enabled = true;
        } else if (std::strncmp(a, "--radio-probe", 13) == 0) {
            return set_err(err, cap, "неизвестная опция: ожидалось --radio-probe");
        } else if (std::strncmp(a, "--probe-out=", 12) == 0) {
            if (out_set) return set_err(err, cap, "--probe-out задан дважды");
            if (!a[12]) return set_err(err, cap, "пустое значение --probe-out=<file>");
            out.out_path = a + 12;
            out_set = true;
        } else if (std::strncmp(a, "--probe-sec=", 12) == 0) {
            if (sec_set) return set_err(err, cap, "--probe-sec задан дважды");
            const char* v = a + 12;
            char* end = nullptr;
            const long n = std::strtol(v, &end, 10);
            if (!v[0] || !end || *end || n < 1 || n > 60)
                return set_err(err, cap, "--probe-sec: ожидалось число секунд 1..60");
            out.seconds = static_cast<u32>(n);
            sec_set = true;
        } else if (std::strncmp(a, "--probe", 7) == 0) {
            return set_err(err, cap,
                           "неизвестная опция: ожидалось --probe-out= или --probe-sec=");
        }
    }
    if (!out.enabled && (out_set || sec_set))
        return set_err(err, cap, "--probe-out/--probe-sec требуют --radio-probe");
    return true;
}

// ── чистая часть: имена и захват ──────────────────────────────────────

const char* probe_step_name(ProbeStep step) {
    switch (step) {
        case PROBE_STEP_CENTER:   return "CENTER";
        case PROBE_STEP_LEFT_H:   return "LEFT_H";
        case PROBE_STEP_LEFT_V:   return "LEFT_V";
        case PROBE_STEP_RIGHT_H:  return "RIGHT_H";
        case PROBE_STEP_RIGHT_V:  return "RIGHT_V";
        case PROBE_STEP_SWITCHES: return "SWITCHES";
        case PROBE_STEP_BUTTON:   return "BUTTON";
        case PROBE_STEP_REST:     return "REST";
        default:                 return "?";
    }
}

const char* probe_axis_name(ProbeAxis a) {
    switch (a) {
        case PROBE_AXIS_ROLL:     return "ROLL";
        case PROBE_AXIS_PITCH:    return "PITCH";
        case PROBE_AXIS_THROTTLE: return "THROTTLE";
        case PROBE_AXIS_YAW:      return "YAW";
        default:                 return "?";
    }
}

u32 probe_axis_channel(ProbeAxis a) {
    switch (a) {
        case PROBE_AXIS_ROLL:     return 1;
        case PROBE_AXIS_PITCH:    return 2;
        case PROBE_AXIS_THROTTLE: return 3;
        case PROBE_AXIS_YAW:      return 4;
        default:                 return 0;
    }
}

void probe_step_reset(ProbeStepData& s) {
    std::memset(&s, 0, sizeof(s));
}

void probe_step_feed(ProbeStepData& s, const StickSample& sample) {
    const bool first = s.samples == 0;
    for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
        const i16 v = sample.ch[ch];
        if (first) {
            s.ch_min[ch] = s.ch_max[ch] = s.ch_first[ch] = s.ch_last[ch] = v;
            s.ch_sum[ch] = v;
            s.ch_max_delta[ch] = 0;
            s.ch_dir[ch] = 0;
            s.ch_distinct[ch] = 0;
            std::memset(s.ch_seen[ch], 0, sizeof(s.ch_seen[ch]));
        } else {
            if (v < s.ch_min[ch]) s.ch_min[ch] = v;
            if (v > s.ch_max[ch]) s.ch_max[ch] = v;
            s.ch_sum[ch] += v;
            const i16 d = static_cast<i16>(
                v > s.ch_last[ch] ? v - s.ch_last[ch] : s.ch_last[ch] - v);
            if (d > s.ch_max_delta[ch]) s.ch_max_delta[ch] = d;
            if (s.ch_dir[ch] == 0) {
                const i16 dev = static_cast<i16>(v > s.ch_first[ch]
                                                     ? v - s.ch_first[ch]
                                                     : s.ch_first[ch] - v);
                if (dev >= PROBE_DIR_MIN_US)
                    s.ch_dir[ch] = v > s.ch_first[ch] ? 1 : -1;
            }
            s.ch_last[ch] = v;
        }
        // Битсет значений 1000..2000: distinct точный, вне диапазона клампится.
        i32 idx = v;
        if (idx < 1000) idx = 1000;
        if (idx > 2000) idx = 2000;
        const u32 k = static_cast<u32>(idx - 1000);
        u8& byte = s.ch_seen[ch][k >> 3];
        const u8 bit = static_cast<u8>(1u << (k & 7u));
        if (!(byte & bit)) {
            byte |= bit;
            ++s.ch_distinct[ch];
        }
    }
    if (first) {
        s.btn_first = s.btn_last = s.btn_min = s.btn_max = sample.buttons;
        s.btn_or = sample.buttons;
        s.btn_diff = 0;
        s.btn_changes = 0;
    } else {
        if (sample.buttons < s.btn_min) s.btn_min = sample.buttons;
        if (sample.buttons > s.btn_max) s.btn_max = sample.buttons;
        s.btn_or |= sample.buttons;
        s.btn_diff |= sample.buttons ^ s.btn_last;
        if (sample.buttons != s.btn_last) ++s.btn_changes;
        s.btn_last = sample.buttons;
    }
    ++s.samples;
}

void probe_step_feed_raw(ProbeStepData& s, const u8* data, u32 len) {
    if (!data || len == 0) return;
    u32 n = len;
    if (n > PROBE_RAW_MAX) n = PROBE_RAW_MAX;
    if (s.raw_count == 0) {
        std::memset(s.raw_min, 0xFF, sizeof(s.raw_min));
        std::memset(s.raw_max, 0, sizeof(s.raw_max));
        s.raw_len_min = s.raw_len_max = n;
        s.raw_first_len = n;
        std::memcpy(s.raw_first, data, n);
    } else {
        if (n < s.raw_len_min) s.raw_len_min = n;
        if (n > s.raw_len_max) s.raw_len_max = n;
    }
    for (u32 i = 0; i < n; ++i) {
        if (data[i] < s.raw_min[i]) s.raw_min[i] = data[i];
        if (data[i] > s.raw_max[i]) s.raw_max[i] = data[i];
    }
    std::memcpy(s.raw_last, data, n);
    s.raw_last_len = n;
    ++s.raw_count;
}

i16 probe_step_span(const ProbeStepData& s, u32 ch) {
    if (ch >= RADIO_PROBE_CHANNELS || s.samples == 0) return 0;
    return static_cast<i16>(s.ch_max[ch] - s.ch_min[ch]);
}

// ── анализ ───────────────────────────────────────────────────────────

ProbeAnalysis probe_analyze(const ProbeStepData* steps) {
    ProbeAnalysis a;
    std::memset(&a, 0, sizeof(a));
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) a.axes[i].channel = 0;

    // Шаг стика -> ось Mode 2. Ожидание: вправо/вверх -> 2000.
    struct AxisStep {
        ProbeStep step;
        ProbeAxis axis;
        bool horizontal;
        const char* hint;
    };
    static const AxisStep kAxisSteps[PROBE_AXIS_COUNT] = {
        {PROBE_STEP_LEFT_H,  PROBE_AXIS_YAW,      true,  "left stick horizontal"},
        {PROBE_STEP_LEFT_V,  PROBE_AXIS_THROTTLE, false, "left stick vertical"},
        {PROBE_STEP_RIGHT_H, PROBE_AXIS_ROLL,     true,  "right stick horizontal"},
        {PROBE_STEP_RIGHT_V, PROBE_AXIS_PITCH,    false, "right stick vertical"},
    };

    // 1. Оси: на шаге выигрывает канал с максимальным ходом среди
    //    «аналоговых» (>= 4 значений) — тумблеры отсекаются.
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
        const AxisStep& as = kAxisSteps[i];
        const ProbeStepData& s = steps[as.step];
        i16 span = 0;
        const int ch = best_axis_channel(s, span);
        ProbeAxisResult& r = a.axes[as.axis];
        if (ch == 0 || span < PROBE_MOVE_MIN_US) {
            add_warning(a, "no movement: %s (%s, expected CH%u) - retry?",
                        probe_axis_name(as.axis), as.hint,
                        static_cast<unsigned>(probe_axis_channel(as.axis)));
            continue;
        }
        r.channel = ch;
        r.moved = true;
        r.min = s.ch_min[ch - 1];
        r.max = s.ch_max[ch - 1];
        r.invert = s.ch_dir[ch - 1] < 0;
        if (r.invert)
            add_warning(a, "%s inverted (expected %s -> 2000)",
                        probe_axis_name(as.axis),
                        as.horizontal ? "right" : "up");
        if (ch > 4)
            add_warning(a, "%s on CH%d (expected CH%u)", probe_axis_name(as.axis),
                        ch, static_cast<unsigned>(probe_axis_channel(as.axis)));
        if (as.axis == PROBE_AXIS_THROTTLE) {
            const ProbeStepData& c = steps[PROBE_STEP_CENTER];
            const i16 center = c.samples
                ? static_cast<i16>(c.ch_sum[ch - 1] / static_cast<i32>(c.samples))
                : static_cast<i16>(1500);
            r.unipolar = center <= 1200;
        }
        // Тумблер, который дёрнули на шаге стика: в ось не попал (мало
        // различимых значений), но полезно сказать об этом в логе.
        for (u32 k = 0; k < RADIO_PROBE_CHANNELS; ++k) {
            if (k + 1 == static_cast<u32>(ch)) continue;
            if (probe_step_span(s, k) >= PROBE_SWITCH_MIN_US &&
                s.ch_distinct[k] <= 3)
                add_warning(a, "CH%u looks like a switch during %s step (ignored)",
                            k + 1, probe_axis_name(as.axis));
        }
    }

    // 2. Конфликт: один канал выбран для двух осей.
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
        if (!a.axes[i].moved) continue;
        for (u32 j = i + 1; j < PROBE_AXIS_COUNT; ++j) {
            if (!a.axes[j].moved) continue;
            if (a.axes[i].channel != a.axes[j].channel) continue;
            add_warning(a, "conflict: CH%d selected for %s and %s",
                        a.axes[i].channel,
                        probe_axis_name(static_cast<ProbeAxis>(i)),
                        probe_axis_name(static_cast<ProbeAxis>(j)));
        }
    }

    // 3. Тумблеры из шага SWITCHES.
    const ProbeStepData& sw = steps[PROBE_STEP_SWITCHES];
    if (sw.samples > 0) {
        for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS && a.switch_count < PROBE_SWITCH_MAX; ++ch) {
            const i16 span = probe_step_span(sw, ch);
            if (span < PROBE_SWITCH_MIN_US || sw.ch_distinct[ch] < 2) continue;
            ProbeSwitchResult& r = a.switches[a.switch_count++];
            r.channel = static_cast<int>(ch) + 1;
            r.positions = sw.ch_distinct[ch];
            r.rest = sw.ch_first[ch];
            r.momentary = r.positions <= 3 && sw.ch_last[ch] == r.rest;
            const i16 lo = sw.ch_min[ch];
            const i16 hi = sw.ch_max[ch];
            r.pressed = (hi - r.rest >= r.rest - lo) ? hi : lo;
            r.pressed_high = r.pressed > r.rest;
            if (ch < 4) add_warning(a, "switch on CH%u - check channel mapping", ch + 1);
        }
        if (a.switch_count == 0)
            add_warning(a, "no switches moved on switch step");
    }

    // 4. Momentary-кнопка может быть каналом, а не битом buttons.
    const ProbeStepData& bt = steps[PROBE_STEP_BUTTON];
    if (bt.samples > 0) {
        for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
            const i16 span = probe_step_span(bt, ch);
            if (span < PROBE_SWITCH_MIN_US) continue;
            if (bt.ch_distinct[ch] < 2 || bt.ch_distinct[ch] > 3) continue;
            if (bt.ch_last[ch] != bt.ch_first[ch]) continue;   // не вернулся
            ProbeSwitchResult* r = nullptr;
            for (u32 i = 0; i < a.switch_count; ++i)
                if (a.switches[i].channel == static_cast<int>(ch) + 1) r = &a.switches[i];
            if (!r && a.switch_count < PROBE_SWITCH_MAX) {
                r = &a.switches[a.switch_count++];
                *r = ProbeSwitchResult{};
                r->channel = static_cast<int>(ch) + 1;
                r->positions = bt.ch_distinct[ch];
                r->rest = bt.ch_first[ch];
            }
            if (r) {
                r->momentary = true;
                const i16 lo = bt.ch_min[ch];
                const i16 hi = bt.ch_max[ch];
                r->pressed = (hi - r->rest >= r->rest - lo) ? hi : lo;
                r->pressed_high = r->pressed > r->rest;
            }
        }
        if (bt.btn_diff) {
            a.has_button = true;
            a.button_mask = bt.btn_diff;
            a.button_pressed_high = (bt.btn_first & bt.btn_diff) == 0;
        }
    }

    // 5. Шум покоя -> deadband.
    const ProbeStepData& rest = steps[PROBE_STEP_REST];
    i16 noise = 0;
    for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
        const i16 span = probe_step_span(rest, ch);
        if (span > noise) noise = span;
        if (span > PROBE_DRIFT_MIN_US)
            add_warning(a, "noise/drift on CH%u during rest: span %d", ch + 1,
                        static_cast<int>(span));
    }
    a.deadband_us = round_up_5(noise);
    if (a.deadband_us < 2) a.deadband_us = 2;

    // 6. Рекомендованный Mode 2 маппинг.
    char tok[PROBE_AXIS_COUNT][40];
    axis_token(a.axes[PROBE_AXIS_ROLL], tok[0], sizeof(tok[0]));
    axis_token(a.axes[PROBE_AXIS_PITCH], tok[1], sizeof(tok[1]));
    axis_token(a.axes[PROBE_AXIS_THROTTLE], tok[2], sizeof(tok[2]));
    axis_token(a.axes[PROBE_AXIS_YAW], tok[3], sizeof(tok[3]));
    std::snprintf(a.mapping, sizeof(a.mapping),
                  "AETR / Mode 2 -> ROLL=%s PITCH=%s THROTTLE=%s YAW=%s",
                  tok[0], tok[1], tok[2], tok[3]);

    // 7. Диагностика сырых байт (ресерч A7-12): длины, выравнивание осей,
    //    гипотеза центра 1024 vs 2048, карта канал -> байты.
    u32 raw_len_min = 0, raw_len_max = 0;
    bool have_raw = false;
    u32 axis_first = PROBE_RAW_MAX, axis_last = 0;
    u32 even_pairs = 0, odd_pairs = 0;
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
        const AxisStep& as = kAxisSteps[i];
        const ProbeStepData& s = steps[as.step];
        if (s.raw_count) {
            if (!have_raw) {
                raw_len_min = s.raw_len_min;
                raw_len_max = s.raw_len_max;
                have_raw = true;
            } else {
                if (s.raw_len_min < raw_len_min) raw_len_min = s.raw_len_min;
                if (s.raw_len_max > raw_len_max) raw_len_max = s.raw_len_max;
            }
            raw_pair_votes(s, even_pairs, odd_pairs);
        }
        ProbeAxisResult& r = a.axes[as.axis];
        if (!r.moved) continue;
        for (u32 b = 0; b < PROBE_RAW_MAX; ++b) {
            if (s.raw_min[b] > s.raw_max[b] || s.raw_min[b] == s.raw_max[b]) continue;
            if (b < axis_first) axis_first = b;
            if (b > axis_last) axis_last = b;
            if (r.byte_first == 0) r.byte_first = static_cast<u8>(b + 1);
            r.byte_last = static_cast<u8>(b + 1);
        }
    }
    // База осей: если серии меняющихся байт чаще стартуют с нечётного —
    // перед осями есть префикс (например, 3 байта кнопок); иначе считаем,
    // что блок осей начинается с байта 0 (axes-first).
    u32 axis_base = 0;
    if (axis_first < PROBE_RAW_MAX && odd_pairs > even_pairs) axis_base = axis_first;
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
        ProbeAxisResult& r = a.axes[kAxisSteps[i].axis];
        if (!r.moved || r.byte_first == 0) continue;
        const u32 lo = static_cast<u32>(r.byte_first) - 1;
        u32 off = lo;
        u32 idx = 0;
        if (lo >= axis_base) {
            idx = (lo - axis_base) / 2;
            off = axis_base + idx * 2;
        }
        r.raw_index = static_cast<u8>(idx + 1);
        const ProbeStepData& c = steps[PROBE_STEP_CENTER];
        if (c.raw_count && off + 1 < c.raw_first_len)
            r.raw_center = static_cast<i16>(le16(c.raw_first + off));
    }

    {
        u32 tested = 0, c1024 = 0, c2048 = 0;
        int first1024 = 0, first2048 = 0;
        for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
            const ProbeAxisResult& r = a.axes[kAxisSteps[i].axis];
            if (!r.moved || r.raw_center == 0) continue;
            ++tested;
            const int v = r.raw_center;
            if (v >= 1024 - static_cast<int>(PROBE_CENTER_TOL) &&
                v <= 1024 + static_cast<int>(PROBE_CENTER_TOL)) {
                ++c1024;
                if (!first1024) first1024 = r.channel;
            } else if (v >= 2048 - static_cast<int>(PROBE_CENTER_TOL) &&
                       v <= 2048 + static_cast<int>(PROBE_CENTER_TOL)) {
                ++c2048;
                if (!first2048) first2048 = r.channel;
            }
        }
        if (tested == 0)
            std::snprintf(a.raw_center, sizeof(a.raw_center),
                          "unknown (нет сырых данных шага CENTER)");
        else if (c1024 > c2048)
            std::snprintf(a.raw_center, sizeof(a.raw_center),
                          "1024 (11-bit): парсер ждёт центр 2048 и сдвигает ось к 2000 (CH%d и ещё %u из %u)",
                          first1024, static_cast<unsigned>(c1024 - 1),
                          static_cast<unsigned>(tested));
        else if (c2048 > c1024)
            std::snprintf(a.raw_center, sizeof(a.raw_center),
                          "2048 (12-bit): масштаб парсера согласован (CH%d, %u из %u)",
                          first2048, static_cast<unsigned>(c2048),
                          static_cast<unsigned>(tested));
        else
            std::snprintf(a.raw_center, sizeof(a.raw_center),
                          "mixed: 1024 на %u каналах, 2048 на %u (из %u)",
                          static_cast<unsigned>(c1024),
                          static_cast<unsigned>(c2048),
                          static_cast<unsigned>(tested));
    }

    {
        const char* kind = "custom";
        if (raw_len_max == 19) kind = "19-byte classic (8x u16 + 3 buttons?)";
        else if (raw_len_max == 64) kind = "64-byte extended";
        if (!have_raw)
            std::snprintf(a.raw_layout, sizeof(a.raw_layout),
                          "unknown (нет сырых отчётов)");
        else if (axis_first == PROBE_RAW_MAX)
            std::snprintf(a.raw_layout, sizeof(a.raw_layout),
                          "actual %u..%u -> %s; оси не двигали (нет данных)",
                          static_cast<unsigned>(raw_len_min),
                          static_cast<unsigned>(raw_len_max), kind);
        else if (axis_base == 0)
            std::snprintf(a.raw_layout, sizeof(a.raw_layout),
                          "actual %u..%u -> %s; оси на чётных u16 от байта 0 (axes-first), менялись байты %u..%u, пар чёт/нечёт %u/%u",
                          static_cast<unsigned>(raw_len_min),
                          static_cast<unsigned>(raw_len_max), kind,
                          static_cast<unsigned>(axis_first),
                          static_cast<unsigned>(axis_last),
                          static_cast<unsigned>(even_pairs),
                          static_cast<unsigned>(odd_pairs));
        else
            std::snprintf(a.raw_layout, sizeof(a.raw_layout),
                          "actual %u..%u -> %s; менялись байты %u..%u, оси с нечётного байта %u -> перед осями %u байт (кнопки первыми?), пар чёт/нечёт %u/%u",
                          static_cast<unsigned>(raw_len_min),
                          static_cast<unsigned>(raw_len_max), kind,
                          static_cast<unsigned>(axis_first),
                          static_cast<unsigned>(axis_last),
                          static_cast<unsigned>(axis_base),
                          static_cast<unsigned>(axis_base),
                          static_cast<unsigned>(even_pairs),
                          static_cast<unsigned>(odd_pairs));
    }

    {
        char* p = a.raw_channels;
        const u32 cap = sizeof(a.raw_channels);
        u32 used = 0;
        for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
            const ProbeAxis ax = kAxisSteps[i].axis;
            const ProbeAxisResult& r = a.axes[ax];
            if (!r.moved || r.byte_first == 0) continue;
            const int n = std::snprintf(p + used, cap - used, "%s%s %u-%u(raw CH%u)",
                                        used ? " " : "", probe_axis_name(ax),
                                        static_cast<unsigned>(r.byte_first),
                                        static_cast<unsigned>(r.byte_last),
                                        static_cast<unsigned>(r.raw_index));
            if (n <= 0 || static_cast<u32>(n) >= cap - used) break;
            used += static_cast<u32>(n);
        }
        if (used == 0)
            std::snprintf(a.raw_channels, sizeof(a.raw_channels),
                          "unknown (оси не двигались)");
    }

    return a;
}

// ── вывод ────────────────────────────────────────────────────────────

void probe_write_summary(std::FILE* f, const ProbeAnalysis& a) {
    if (!f) return;
    static const ProbeAxis kOrder[PROBE_AXIS_COUNT] = {
        PROBE_AXIS_YAW, PROBE_AXIS_THROTTLE, PROBE_AXIS_ROLL, PROBE_AXIS_PITCH};
    for (u32 i = 0; i < PROBE_AXIS_COUNT; ++i) {
        const ProbeAxis ax = kOrder[i];
        const ProbeAxisResult& r = a.axes[ax];
        std::fprintf(f, "%s%s -> ",
                     i == 0 ? "axis detection: " : "                ",
                     probe_axis_name(ax));
        if (!r.moved) {
            std::fprintf(f, "none (no movement, expected CH%u)\n",
                         static_cast<unsigned>(probe_axis_channel(ax)));
        } else {
            std::fprintf(f, "CH%d (min %d max %d invert %s", r.channel,
                         static_cast<int>(r.min), static_cast<int>(r.max),
                         inv_word(r.invert));
            if (ax == PROBE_AXIS_THROTTLE)
                std::fprintf(f, ", %s", r.unipolar ? "unipolar" : "bipolar");
            std::fprintf(f, ")\n");
        }
    }
    std::fprintf(f, "expected Mode 2: ROLL=CH1 PITCH=CH2 THROTTLE=CH3 YAW=CH4\n");
    std::fprintf(f, "switches: ");
    if (a.switch_count == 0) {
        std::fprintf(f, "none\n");
    } else {
        for (u32 i = 0; i < a.switch_count; ++i) {
            const ProbeSwitchResult& r = a.switches[i];
            const char* kind = r.momentary
                ? "MOMENTARY"
                : (r.positions == 2 ? "SWITCH_2"
                                   : (r.positions == 3 ? "SWITCH_3" : "ANALOG"));
            std::fprintf(f, "%sCH%d = %s (rest %d, pressed %d)", i ? ", " : "",
                         r.channel, kind, static_cast<int>(r.rest),
                         static_cast<int>(r.pressed));
        }
        std::fprintf(f, "\n");
    }
    std::fprintf(f, "buttons: ");
    if (!a.has_button) {
        std::fprintf(f, "none\n");
    } else {
        std::fprintf(f, "mask 0x%04X, pressed=%u (%s)\n",
                     static_cast<unsigned>(a.button_mask),
                     a.button_pressed_high ? 1u : 0u,
                     a.button_pressed_high ? "high" : "low");
    }
    std::fprintf(f, "deadband: %d us\n", a.deadband_us);
    std::fprintf(f, "warnings: ");
    if (a.warning_count == 0) {
        std::fprintf(f, "none\n");
    } else {
        for (u32 i = 0; i < a.warning_count; ++i)
            std::fprintf(f, "%s%s", i ? "; " : "", a.warnings[i]);
        std::fprintf(f, "\n");
    }
    std::fprintf(f, "mapping: %s\n", a.mapping);
    std::fprintf(f, "center hypothesis: %s\n", a.raw_center);
    std::fprintf(f, "layout hypothesis: %s\n", a.raw_layout);
    std::fprintf(f, "channel bytes: %s\n", a.raw_channels);
}

void probe_write_log(std::FILE* f, const ProbeLogMeta& meta,
                     const ProbeStepData* steps, const ProbeAnalysis& a) {
    if (!f || !steps) return;
    std::fprintf(f, "# ACE Radio Probe\n\n");
    std::fprintf(f, "date: %s\n", meta.date);
    std::fprintf(f, "device: %s\n", meta.device);
    if (meta.product[0]) std::fprintf(f, "product: %s\n", meta.product);
    if (meta.serial[0]) std::fprintf(f, "serial: %s\n", meta.serial);
    std::fprintf(f, "probe: %u s per step\n", meta.seconds);
    std::fprintf(f, "channels: CH1..CH8 (StickSample) + buttons bitmask\n");

    // Фактическая длина отчёта и hex последнего raw-отчёта (A4-20 доп.).
    u32 len_min = 0, len_max = 0;
    const ProbeStepData* last_raw = nullptr;
    for (u32 i = 0; i < PROBE_STEPS; ++i) {
        const ProbeStepData& s = steps[i];
        if (!s.raw_count) continue;
        if (!last_raw) {
            len_min = s.raw_len_min;
            len_max = s.raw_len_max;
        } else {
            if (s.raw_len_min < len_min) len_min = s.raw_len_min;
            if (s.raw_len_max > len_max) len_max = s.raw_len_max;
        }
        last_raw = &s;
    }
    std::fprintf(f, "report_length: declared %u", meta.report_length);
    if (last_raw) {
        std::fprintf(f, ", actual %u..%u\n", len_min, len_max);
        std::fprintf(f, "raw last: %u bytes:", last_raw->raw_last_len);
        const u32 show = last_raw->raw_last_len < 32 ? last_raw->raw_last_len : 32;
        for (u32 i = 0; i < show; ++i)
            std::fprintf(f, " %02X", static_cast<unsigned>(last_raw->raw_last[i]));
        std::fprintf(f, "\n");
    } else {
        std::fprintf(f, ", actual unknown (источник не отдаёт сырые отчёты)\n");
    }
    // A4-21: раскладка из HID report descriptor (если бэкенд её определил).
    const HidReportDesc& rd = hid_report_desc();
    if (rd.layout == HID_LAYOUT_UNKNOWN) {
        std::fprintf(f, "descriptor: unavailable (layout by report length)\n");
    } else {
        std::fprintf(f, "descriptor: layout=%s axes=%u buttons=%uB prefix=%u\n",
                     rd.layout == HID_LAYOUT_CLASSIC ? "classic" : "advanced",
                     static_cast<unsigned>(rd.axis_count),
                     static_cast<unsigned>(rd.button_bytes),
                     static_cast<unsigned>(rd.prefix_bytes));
    }
    std::fprintf(f, "\n");

    for (u32 i = 0; i < PROBE_STEPS; ++i) {
        const ProbeStepData& s = steps[i];
        std::fprintf(f, "## Step %u: %s\n\n", i + 1,
                     probe_step_name(static_cast<ProbeStep>(i)));
        if (s.samples == 0) {
            std::fprintf(f, "_шаг пропущен: нет образцов_\n\n");
            continue;
        }
        std::fprintf(f, "| CH | min | max | avg | distinct | delta | type |\n");
        std::fprintf(f, "|----|-----|-----|-----|----------|-------|------|\n");
        for (u32 ch = 0; ch < RADIO_PROBE_CHANNELS; ++ch) {
            const i32 avg = s.ch_sum[ch] / static_cast<i32>(s.samples);
            std::fprintf(f, "| CH%u | %d | %d | %d | %u | %d | %s |\n", ch + 1,
                         static_cast<int>(s.ch_min[ch]),
                         static_cast<int>(s.ch_max[ch]), static_cast<int>(avg),
                         static_cast<unsigned>(s.ch_distinct[ch]),
                         static_cast<int>(s.ch_max_delta[ch]),
                         channel_type(s, ch));
        }
        if (s.btn_diff || s.btn_or) {
            std::fprintf(f, "\nbuttons: min 0x%04X max 0x%04X changed 0x%04X (%u changes)\n",
                         static_cast<unsigned>(s.btn_min),
                         static_cast<unsigned>(s.btn_max),
                         static_cast<unsigned>(s.btn_diff),
                         static_cast<unsigned>(s.btn_changes));
        }
        if (s.raw_count) {
            std::fprintf(f, "\nraw: %u..%u bytes, %u reports\n",
                         s.raw_len_min, s.raw_len_max, s.raw_count);
            write_raw16(f, "first", s.raw_first, s.raw_first_len);
            if (s.raw_last_len != s.raw_first_len ||
                std::memcmp(s.raw_first, s.raw_last, s.raw_last_len) != 0)
                write_raw16(f, "last ", s.raw_last, s.raw_last_len);
            std::fprintf(f, "raw diff:");
            bool any = false;
            for (u32 b = 0; b < PROBE_RAW_MAX; ++b) {
                if (s.raw_min[b] > s.raw_max[b] || s.raw_min[b] == s.raw_max[b]) continue;
                std::fprintf(f, " %02X:%02X..%02X", b,
                             static_cast<unsigned>(s.raw_min[b]),
                             static_cast<unsigned>(s.raw_max[b]));
                any = true;
            }
            if (!any) std::fprintf(f, " none");
            std::fprintf(f, "\n");
        }
        std::fprintf(f, "\n");
    }

    std::fprintf(f, "## Итог\n\n");
    probe_write_summary(f, a);
}

// ── интерактивный режим ──────────────────────────────────────────────

int radio_probe_run(const RadioProbeOptions& o) {
    // 1. Реальный HID: native -> fallback; клавиатурный эмулятор не берём.
    IHid* h = nullptr;
    bool native_open = false;
#if !defined(__EMSCRIPTEN__)
    h = hid_create_native();
    if (h) {
        if (h->open()) native_open = true;
        else { delete h; h = nullptr; }
    }
#endif
    if (!h) {
        h = hid_create_fallback();
        if (h && !h->open()) { delete h; h = nullptr; }
    }
    if (!h) {
        std::fprintf(stderr, "ace: пульт не найден (HID 1209:4F54 или SDL gamepad)\n");
        return 2;
    }

    ProbeLogMeta meta;
    std::memset(&meta, 0, sizeof(meta));
    {
        const std::time_t now = std::time(nullptr);
        const std::tm* tm = std::localtime(&now);
        if (tm) std::strftime(meta.date, sizeof(meta.date), "%Y-%m-%d %H:%M:%S", tm);
    }
    std::snprintf(meta.device, sizeof(meta.device), "%s", h->name());
    meta.seconds = o.seconds;
    if (native_open) {
        // Описание устройства (VID/PID/product/serial) и объявленная длина
        // отчёта; открытого пульта это не трогает.
        hid_hotplug_init();
        HidDeviceInfo list[HID_DEVICES_MAX];
        const u32 n = hid_enumerate(list, HID_DEVICES_MAX);
        if (n > 0) {
            std::snprintf(meta.product, sizeof(meta.product), "%s", list[0].product);
            std::snprintf(meta.serial, sizeof(meta.serial), "%s", list[0].serial);
        }
        hid_hotplug_shutdown();
        meta.report_length = hid_input_report_length();
    }

    hid_set_raw_sink(probe_raw_sink, nullptr);

    const bool interactive = console_available();
    std::printf("ACE Radio Probe: интерактивная проверка пульта\n");
    std::printf("устройство: %s\n", meta.device);
    if (meta.product[0]) std::printf("продукт: %s\n", meta.product);
    if (meta.serial[0]) std::printf("серийник: %s\n", meta.serial);
    if (meta.report_length)
        std::printf("длина отчёта (объявленная): %u\n", meta.report_length);
    std::printf("каналы: CH1..CH8 + buttons; захват %u с на шаг; лог: %s\n",
                o.seconds, o.out_path);
    std::printf("Шаг 0: Disarm на пульте, газ в минимум.\n");
    if (interactive)
        std::printf("Enter: во время отсчёта - пропустить шаг, во время захвата - закончить раньше.\n");
    std::printf("\n");
    std::fflush(stdout);

    static const char* const kPrompts[PROBE_STEPS] = {
        "Поставь ОБА стика в центр и не трогай.",
        "Двигай ЛЕВЫЙ стик только влево-вправо (полный ход 3 раза).",
        "Двигай ЛЕВЫЙ стик только вверх-вниз.",
        "Двигай ПРАВЫЙ стик только влево-вправо.",
        "Двигай ПРАВЫЙ стик только вверх-вниз.",
        "Переключи тумблер ARM в верх / центр / низ (по очереди).",
        "Нажми и отпусти momentary-кнопку (если есть).",
        "Ничего не трогай (проверка дрейфа/шума).",
    };

    ProbeStepData steps[PROBE_STEPS];
    for (u32 i = 0; i < PROBE_STEPS; ++i) {
        probe_step_reset(steps[i]);
        std::printf("[%u/%u] %s\n", i + 1, PROBE_STEPS, kPrompts[i]);
        std::fflush(stdout);
        capture_step(h, steps[i], o.seconds, interactive);
        print_step_brief(steps[i]);
    }

    const ProbeAnalysis analysis = probe_analyze(steps);
    hid_set_raw_sink(nullptr, nullptr);
    h->close();
    delete h;

    std::printf("\n");
    probe_write_summary(stdout, analysis);

    std::FILE* f = std::fopen(o.out_path, "wb");
    if (!f) {
        std::fprintf(stderr, "ace: не удалось открыть %s для записи\n", o.out_path);
        return 1;
    }
    probe_write_log(f, meta, steps, analysis);
    if (std::fclose(f) != 0) {
        std::fprintf(stderr, "ace: ошибка записи %s\n", o.out_path);
        return 1;
    }
    std::printf("\nготово: лог записан в %s\n", o.out_path);
    return 0;
}

} // namespace fs
