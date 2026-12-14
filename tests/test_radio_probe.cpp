// A4-20: тесты radio probe - чистый разбор флагов и анализ синтетического
// потока StickSample/raw-отчётов. Реальное устройство не нужно.
#include "sim/radio_probe.h"
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool parse_list(const char* const* args, int n, RadioProbeOptions& o) {
    char* argv[16];
    CHECK(n <= 16);
    for (int i = 0; i < n && i < 16; ++i) argv[i] = const_cast<char*>(args[i]);
    char err[256] = {0};
    return radio_probe_parse(n, argv, o, err, sizeof err);
}

static void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFF);
    p[1] = static_cast<u8>(v >> 8);
}

static StickSample neutral_sample() {
    StickSample s{};
    for (u32 i = 0; i < RADIO_PROBE_CHANNELS; ++i) s.ch[i] = 1500;
    return s;
}

static void reset_steps(ProbeStepData* steps) {
    for (u32 i = 0; i < PROBE_STEPS; ++i) probe_step_reset(steps[i]);
}

// Поток по каналу: a -> b -> a, n точек на половину (много различимых
// значений = «аналоговая ось»). Первый образец задаёт направление.
static void feed_sweep(ProbeStepData& d, u32 ch, i16 a, i16 b, u32 n) {
    StickSample s = neutral_sample();
    s.ch[ch] = a;
    probe_step_feed(d, s);
    for (u32 i = 1; i <= n; ++i) {
        s.ch[ch] = static_cast<i16>(a + (b - a) * static_cast<int>(i) / static_cast<int>(n));
        probe_step_feed(d, s);
    }
    for (u32 i = 1; i <= n; ++i) {
        s.ch[ch] = static_cast<i16>(b + (a - b) * static_cast<int>(i) / static_cast<int>(n));
        probe_step_feed(d, s);
    }
}

// Сырой 19-байтный отчёт: оси 1..8 в центре 1024, в byte0 кладётся
// чередование va/vb.
static void feed_raw_pair(ProbeStepData& d, u32 byte0, u16 va, u16 vb, u32 n) {
    u8 rep[19];
    std::memset(rep, 0, sizeof(rep));
    for (u32 i = 0; i + 1 < 16; i += 2) put_u16(rep + i, 1024);
    for (u32 k = 0; k < n; ++k) {
        put_u16(rep + byte0, (k & 1u) ? vb : va);
        probe_step_feed_raw(d, rep, sizeof(rep));
    }
}

static bool has_warning(const ProbeAnalysis& a, const char* needle) {
    for (u32 i = 0; i < a.warning_count; ++i)
        if (std::strstr(a.warnings[i], needle)) return true;
    return false;
}

static bool has_switch(const ProbeAnalysis& a, int channel, bool momentary,
                       bool pressed_high) {
    for (u32 i = 0; i < a.switch_count; ++i) {
        const ProbeSwitchResult& r = a.switches[i];
        if (r.channel == channel && r.momentary == momentary &&
            r.pressed_high == pressed_high)
            return true;
    }
    return false;
}

int main() {
    // ── 1. Разбор флагов ─────────────────────────────────────────────
    {
        const char* a[] = {"ace"};
        RadioProbeOptions o;
        CHECK(parse_list(a, 1, o));
        CHECK(!o.enabled);
        CHECK(std::strcmp(o.out_path, "radio_probe.log") == 0);
        CHECK(o.seconds == 2);
    }
    {
        const char* a[] = {"ace", "--radio-probe"};
        RadioProbeOptions o;
        CHECK(parse_list(a, 2, o));
        CHECK(o.enabled);
        CHECK(std::strcmp(o.out_path, "radio_probe.log") == 0);
        CHECK(o.seconds == 2);
    }
    {
        const char* a[] = {"ace", "--bench=1", "--hud=0", "--radio-probe",
                           "--probe-out=f.log", "--probe-sec=5"};
        RadioProbeOptions o;
        CHECK(parse_list(a, 6, o));
        CHECK(o.enabled);
        CHECK(std::strcmp(o.out_path, "f.log") == 0);
        CHECK(o.seconds == 5);
    }
    {
        const char* e1[] = {"ace", "--probe-sec=0"};
        const char* e2[] = {"ace", "--probe-sec=abc"};
        const char* e3[] = {"ace", "--probe-sec="};
        const char* e4[] = {"ace", "--probe-out="};
        const char* e5[] = {"ace", "--radio-probe", "--probe-sec=1", "--probe-sec=2"};
        const char* e6[] = {"ace", "--probe-out=x.log"};        // без --radio-probe
        const char* e7[] = {"ace", "--radio-probe=1"};          // неизвестная форма
        const char* e8[] = {"ace", "--radio-probe", "--probe-sec=61"};
        const char* e9[] = {"ace", "--radio-probe", "--probe-out"};  // без '='
        const char* const* all[] = {e1, e2, e3, e4, e5, e6, e7, e8, e9};
        const int nargs[] = {2, 2, 2, 2, 4, 2, 2, 3, 3};
        for (u32 i = 0; i < 9; ++i) {
            RadioProbeOptions o;
            CHECK(!parse_list(all[i], nargs[i], o));
        }
    }

    // ── 2. Ось на неожиданном канале ─────────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_LEFT_H], 1, 1500, 2000, 20);   // CH2 вместо CH4
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_YAW].moved);
        CHECK(a.axes[PROBE_AXIS_YAW].channel == 2);
        CHECK(!a.axes[PROBE_AXIS_YAW].invert);
    }

    // ── 3. Тумблер CH5 отвергнут как ось ─────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_LEFT_H], 3, 1500, 1900, 20);   // YAW на CH4
        StickSample s = neutral_sample();
        for (u32 i = 0; i < 10; ++i) {                              // CH5 дергается
            s.ch[4] = (i & 1u) ? 2000 : 1000;
            probe_step_feed(steps[PROBE_STEP_LEFT_H], s);
        }
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_YAW].channel == 4);   // не CH5, хоть ход и больше
        CHECK(has_warning(a, "CH5"));
    }

    // ── 4. Инверсия ─────────────────────────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_RIGHT_H], 0, 1500, 1000, 20);   // первое движение вниз
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_ROLL].channel == 1);
        CHECK(a.axes[PROBE_AXIS_ROLL].invert);
        CHECK(has_warning(a, "inverted"));
    }

    // ── 5. Нет движения ─────────────────────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        StickSample s = neutral_sample();
        for (u32 i = 0; i < 20; ++i) probe_step_feed(steps[PROBE_STEP_LEFT_V], s);
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(!a.axes[PROBE_AXIS_THROTTLE].moved);
        CHECK(a.axes[PROBE_AXIS_THROTTLE].channel == 0);
        CHECK(has_warning(a, "no movement"));
    }

    // ── 6. Шум покоя -> deadband и предупреждение о дрейфе ───────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_RIGHT_H], 0, 1500, 2000, 20);   // ROLL на CH1
        StickSample s = neutral_sample();
        for (u32 i = 0; i < 40; ++i) {                              // шум ±3
            s.ch[0] = static_cast<i16>(1497 + (i % 7));
            probe_step_feed(steps[PROBE_STEP_REST], s);
        }
        ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_ROLL].channel == 1);
        CHECK(a.deadband_us == 10);                 // span 6 -> округление до 5
        CHECK(!has_warning(a, "noise/drift"));

        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_RIGHT_H], 0, 1500, 2000, 20);
        for (u32 i = 0; i < 40; ++i) {                              // дрейф 30
            s.ch[0] = static_cast<i16>(1470 + (i % 31));
            probe_step_feed(steps[PROBE_STEP_REST], s);
        }
        a = probe_analyze(steps);
        CHECK(a.deadband_us >= 30);
        CHECK(has_warning(a, "noise/drift on CH1"));
    }

    // ── 7. Конфликт «один канал на две оси» ─────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_sweep(steps[PROBE_STEP_LEFT_H], 3, 1500, 2000, 20);
        feed_sweep(steps[PROBE_STEP_LEFT_V], 3, 1500, 2000, 20);
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_YAW].channel == 4);
        CHECK(a.axes[PROBE_AXIS_THROTTLE].channel == 4);
        CHECK(has_warning(a, "conflict"));
    }

    // ── 8. Тумблеры, momentary и кнопки ─────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        StickSample s = neutral_sample();
        s.ch[4] = 1000;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_SWITCHES], s);
        s.ch[4] = 1500;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_SWITCHES], s);
        s.ch[4] = 2000;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_SWITCHES], s);

        s = neutral_sample();
        s.ch[5] = 1500;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_BUTTON], s);
        s.ch[5] = 2000;
        s.buttons = 0x0004;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_BUTTON], s);
        s.ch[5] = 1500;
        s.buttons = 0;
        for (u32 i = 0; i < 5; ++i) probe_step_feed(steps[PROBE_STEP_BUTTON], s);

        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.switch_count >= 2);
        CHECK(a.switches[0].channel == 5);          // CH5 = SWITCH_3
        CHECK(a.switches[0].positions == 3);
        CHECK(!a.switches[0].momentary);
        CHECK(has_switch(a, 6, true, true));        // CH6 momentary, pressed=2000
        CHECK(a.has_button);
        CHECK(a.button_mask == 0x0004);
        CHECK(a.button_pressed_high);
    }

    // ── 9. Газ: unipolar по шагу CENTER ─────────────────────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        StickSample s = neutral_sample();
        s.ch[2] = 1000;
        for (u32 i = 0; i < 10; ++i) probe_step_feed(steps[PROBE_STEP_CENTER], s);
        feed_sweep(steps[PROBE_STEP_LEFT_V], 2, 1000, 2000, 20);
        ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_THROTTLE].moved);
        CHECK(a.axes[PROBE_AXIS_THROTTLE].unipolar);

        reset_steps(steps);
        s = neutral_sample();
        s.ch[2] = 1500;
        for (u32 i = 0; i < 10; ++i) probe_step_feed(steps[PROBE_STEP_CENTER], s);
        feed_sweep(steps[PROBE_STEP_LEFT_V], 2, 1000, 2000, 20);
        a = probe_analyze(steps);
        CHECK(!a.axes[PROBE_AXIS_THROTTLE].unipolar);
    }

    // ── 10. Диагностика сырых байт: center 1024, layout 19, оси 6-7 ──
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        // CENTER: оси в 1024, стики в 1500.
        for (u32 i = 0; i < 10; ++i) {
            u8 rep[19];
            std::memset(rep, 0, sizeof(rep));
            for (u32 b = 0; b + 1 < 16; b += 2) put_u16(rep + b, 1024);
            probe_step_feed_raw(steps[PROBE_STEP_CENTER], rep, sizeof(rep));
            probe_step_feed(steps[PROBE_STEP_CENTER], neutral_sample());
        }
        // LEFT_H: меняются байты 6-7 (сырой «CH4»), стик CH4 ходит.
        feed_raw_pair(steps[PROBE_STEP_LEFT_H], 6, 1024, 2047, 20);
        feed_sweep(steps[PROBE_STEP_LEFT_H], 3, 1500, 2000, 20);

        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_YAW].channel == 4);
        CHECK(a.axes[PROBE_AXIS_YAW].byte_first == 7);   // 1-based
        CHECK(a.axes[PROBE_AXIS_YAW].byte_last == 8);
        CHECK(a.axes[PROBE_AXIS_YAW].raw_center == 1024);
        CHECK(std::strstr(a.raw_center, "1024") != nullptr);
        CHECK(std::strstr(a.raw_layout, "19-byte classic") != nullptr);
        CHECK(std::strstr(a.raw_layout, "axes-first") != nullptr);
        CHECK(std::strstr(a.raw_channels, "YAW 7-8") != nullptr);

        // Лог: шапка (длина + hex последнего raw), таблицы, raw diff, итог.
        ProbeLogMeta meta;
        std::memset(&meta, 0, sizeof(meta));
        std::snprintf(meta.date, sizeof(meta.date), "2026-01-01 00:00:00");
        std::snprintf(meta.device, sizeof(meta.device), "test-hid 1209:4F54");
        meta.seconds = 2;
        meta.report_length = 64;
        const char* path = "radio_probe_tmp.log";
        std::FILE* f = std::fopen(path, "wb");
        CHECK(f != nullptr);
        if (f) {
            probe_write_log(f, meta, steps, a);
            std::fclose(f);
            static char buf[32768];
            f = std::fopen(path, "rb");
            CHECK(f != nullptr);
            if (f) {
                const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
                buf[n] = 0;
                std::fclose(f);
                CHECK(std::strstr(buf, "# ACE Radio Probe") != nullptr);
                CHECK(std::strstr(buf, "date: 2026-01-01 00:00:00") != nullptr);
                CHECK(std::strstr(buf, "report_length: declared 64, actual 19..19") != nullptr);
                CHECK(std::strstr(buf, "raw last: 19 bytes:") != nullptr);
                CHECK(std::strstr(buf, "## Step 1: CENTER") != nullptr);
                CHECK(std::strstr(buf, "## Step 8: REST") != nullptr);
                CHECK(std::strstr(buf, "raw16 first:") != nullptr);
                CHECK(std::strstr(buf, "raw diff: 06:") != nullptr);
                CHECK(std::strstr(buf, "## Итог") != nullptr);
                CHECK(std::strstr(buf, "axis detection:") != nullptr);
                CHECK(std::strstr(buf, "mapping: AETR / Mode 2") != nullptr);
                CHECK(std::strstr(buf, "center hypothesis:") != nullptr);
                CHECK(std::strstr(buf, "layout hypothesis:") != nullptr);
            }
            std::remove(path);
        }
    }

    // ── 11. Нечётное выравнивание осей (префикс кнопок) ─────────────
    {
        ProbeStepData steps[PROBE_STEPS];
        reset_steps(steps);
        feed_raw_pair(steps[PROBE_STEP_LEFT_H], 3, 1024, 2047, 20);  // оси с байта 3
        feed_sweep(steps[PROBE_STEP_LEFT_H], 3, 1500, 2000, 20);
        const ProbeAnalysis a = probe_analyze(steps);
        CHECK(a.axes[PROBE_AXIS_YAW].byte_first == 4);
        CHECK(std::strstr(a.raw_layout, "нечётного байта 3") != nullptr);
    }

    if (failures) {
        std::printf("test_radio_probe: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_radio_probe: PASS\n");
    return 0;
}
