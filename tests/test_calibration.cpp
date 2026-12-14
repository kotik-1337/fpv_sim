// A5-22: тест чистой логики калибровки пульта (без HID-драйвера и UI).
// Покрывает: min/max/center, deadband, trim, endpoints, reverse, clamp,
// NaN-защиту, захват окна (выбросы, «стик не двигался»), round-trip и газ отдельно.
// A5-26: классификация тумблеров, устойчивый захват центра, пошаговый
// автодетект осей (неожиданный канал, инверсия, шум, конфликты) и заполнение
// StickCalibration.
#include "ui/calibration.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
#define CHECK_NEAR(expr, expect, eps) do { \
    const f32 _got = (expr); const f32 _exp = (expect); \
    if (!(std::fabs(_got - _exp) <= (eps))) { \
        std::printf("FAIL %s:%d: %s ~= %s (%.6f vs %.6f)\n", __FILE__, __LINE__, \
                    #expr, #expect, static_cast<double>(_got), static_cast<double>(_exp)); \
        ++failures; } } while (0)

static StickSample make_sample(i16 roll, i16 pitch, i16 thr, i16 yaw) {
    StickSample s{};
    s.ch[CAL_ROLL] = roll;
    s.ch[CAL_PITCH] = pitch;
    s.ch[CAL_THROTTLE] = thr;
    s.ch[CAL_YAW] = yaw;
    for (u32 i = CAL_AXES; i < CAL_CHANNELS; ++i) s.ch[i] = 1500;
    return s;
}

// Пресет по умолчанию и Reset.
static void test_default_reset() {
    const StickCalibration c = cal_default();
    CHECK(c.version == CAL_VERSION);
    CHECK(c.reverse_mask == 0);
    for (u32 a = 0; a < CAL_AXES; ++a) {
        CHECK(c.min[a] == 1000);
        CHECK(c.max[a] == 2000);
        CHECK(c.center[a] == 1500);
        CHECK(c.trim[a] == 0);
        CHECK(c.deadband[a] == 0);
        CHECK(c.endpoint_lo[a] == 1000);
        CHECK(c.endpoint_hi[a] == 2000);
    }
    CHECK(cal_validate(c));

    StickCalibration d = c;
    d.center[0] = 1234;
    d.reverse_mask = 0x0F;
    cal_reset(d);
    CHECK(d.center[0] == 1500);
    CHECK(d.reverse_mask == 0);
}

// Валидация структуры: версия, диапазоны, порядок, trim/deadband/mask.
static void test_validate() {
    StickCalibration c = cal_default();
    CHECK(cal_validate(c));

    c.version = CAL_VERSION + 1;
    CHECK(!cal_validate(c));
    c.version = CAL_VERSION;

    c.min[0] = 2000;                 // min не меньше center
    CHECK(!cal_validate(c));
    c.min[0] = 1000;

    c.center[0] = 2001;              // center вне max
    CHECK(!cal_validate(c));
    c.center[0] = 1500;

    c.max[2] = 700;                  // ниже допустимой границы
    CHECK(!cal_validate(c));
    c.max[2] = 2000;

    c.endpoint_hi[1] = 900;          // endpoint_hi ниже center
    CHECK(!cal_validate(c));
    c.endpoint_hi[1] = 2000;

    c.trim[2] = 500;                 // trim за пределом
    CHECK(!cal_validate(c));
    c.trim[2] = 0;

    c.deadband[3] = -1;              // отрицательная мёртвая зона
    CHECK(!cal_validate(c));
    c.deadband[3] = 0;

    c.reverse_mask = 0x10;           // бит несуществующей оси
    CHECK(!cal_validate(c));
    c.reverse_mask = 0;

    CHECK(cal_validate(c));
}

// Центр и полный ход: raw 1000..2000 → [-1,1].
static void test_center_full_scale() {
    const StickCalibration c = cal_default();
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1500.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1000.0f), -1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1750.0f), 0.5f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1250.0f), -0.5f, 1e-6f);

    // Применение к семплу: порядок осей Mode 2 без перестановок.
    StickSample s = make_sample(2000, 1000, 1500, 1500);
    f32 out[CAL_AXES];
    cal_apply(c, s, out);
    CHECK_NEAR(out[0], 1.0f, 1e-6f);
    CHECK_NEAR(out[1], -1.0f, 1e-6f);
    CHECK_NEAR(out[2], 0.5f, 1e-6f);
    CHECK_NEAR(out[3], 0.0f, 1e-6f);

    const i16 raw[CAL_AXES] = {1000, 2000, 2000, 1000};
    cal_apply_raw(c, raw, out);
    CHECK_NEAR(out[0], -1.0f, 1e-6f);
    CHECK_NEAR(out[1], 1.0f, 1e-6f);
    CHECK_NEAR(out[2], 1.0f, 1e-6f);
    CHECK_NEAR(out[3], -1.0f, 1e-6f);
}

// Асимметричный центр: стороны нормализуются независимо.
static void test_asymmetric_center() {
    StickCalibration c = cal_default();
    c.center[CAL_ROLL] = 1600;
    CHECK(cal_validate(c));
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1600.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1000.0f), -1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1800.0f), 0.5f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1300.0f), -0.5f, 1e-6f);
}

// Мёртвая зона вокруг центра с рескейлом: полный ход по-прежнему ±1.
static void test_deadband() {
    StickCalibration c = cal_default();
    c.deadband[CAL_ROLL] = 20;
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1510.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1490.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1520.0f), 0.0f, 1e-6f);   // ровно граница
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1530.0f), 10.0f / 480.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1470.0f), -10.0f / 480.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1000.0f), -1.0f, 1e-6f);

    // Огромная мёртвая зона не ломает арифметику и остаётся в допуске.
    c.deadband[CAL_ROLL] = 500;
    const f32 v = cal_apply_axis(c, CAL_ROLL, 2000.0f);
    CHECK(v >= 0.0f && v <= 1.0f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1500.0f), 0.0f, 1e-6f);
}

// Trim сдвигает центр центрированных осей.
static void test_trim() {
    StickCalibration c = cal_default();
    c.trim[CAL_ROLL] = 50;
    CHECK(cal_validate(c));
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1550.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1500.0f), -50.0f / 550.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2000.0f), 1.0f, 1e-6f);

    // У газа trim сдвигает idle.
    c = cal_default();
    c.trim[CAL_THROTTLE] = 50;
    CHECK(cal_validate(c));
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1050.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1000.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1525.0f), 0.5f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 2000.0f), 1.0f, 1e-6f);
}

// Reverse: центрированные оси инвертируют знак, газ инвертирует [0,1].
static void test_reverse() {
    StickCalibration c = cal_default();
    c.reverse_mask = 0x01;   // Roll
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2000.0f), -1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1500.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_PITCH, 2000.0f), 1.0f, 1e-6f);   // Pitch не тронут

    c.reverse_mask = 0x04;   // Throttle
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 2000.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1500.0f), 0.5f, 1e-6f);
}

// Clamp за пределами endpoints.
static void test_clamp() {
    const StickCalibration c = cal_default();
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 2500.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 500.0f), -1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 3000.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, -100.0f), 0.0f, 1e-6f);
}

// NaN/Inf и мусорная калибровка не проходят в выход.
static void test_nan_inf() {
    const StickCalibration c = cal_default();
    CHECK(cal_apply_axis(c, CAL_ROLL, NAN) == 0.0f);
    CHECK(cal_apply_axis(c, CAL_THROTTLE, NAN) == 0.0f);
    CHECK(cal_apply_axis(c, CAL_AXES, 1500.0f) == 0.0f);          // неверная ось
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, INFINITY), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, -INFINITY), -1.0f, 1e-6f);

    // Битые endpoints (перепутаны местами) → нейтраль, без деления на 0.
    StickCalibration bad = cal_default();
    bad.endpoint_hi[CAL_ROLL] = bad.endpoint_lo[CAL_ROLL] + 10;
    CHECK(cal_apply_axis(bad, CAL_ROLL, 1500.0f) == 0.0f);
    bad.endpoint_hi[CAL_THROTTLE] = bad.endpoint_lo[CAL_THROTTLE];
    CHECK(cal_apply_axis(bad, CAL_THROTTLE, 1500.0f) == 0.0f);
}

// Газ отдельно: [0,1], мёртвая зона у низкого края, а не в центре.
static void test_throttle() {
    StickCalibration c = cal_default();
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1000.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1500.0f), 0.5f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 2000.0f), 1.0f, 1e-6f);

    c.deadband[CAL_THROTTLE] = 30;
    CHECK(cal_apply_axis(c, CAL_THROTTLE, 1029.0f) == 0.0f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1030.0f), 0.0f, 1e-6f);
    CHECK(cal_apply_axis(c, CAL_THROTTLE, 1515.0f) > 0.4f);        // центр не гасится
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 2000.0f), 1.0f, 1e-6f);
}

// Захват окна: робастные min/max/center, выброс отброшен, все оси двигались.
static void test_capture() {
    CalCapture cap;
    cal_capture_begin(cap, 400);
    CHECK(!cal_capture_full(cap));

    for (u32 i = 0; i < 400; ++i) {
        i16 r = static_cast<i16>(1500 + static_cast<i16>(i % 5) - 2);
        i16 p = static_cast<i16>(1500 - static_cast<i16>(i % 3));
        i16 t = static_cast<i16>(1000 + static_cast<i16>(i % 3));
        i16 y = 1500;
        if (i % 4 == 0) t = 2000;   // 100 отсчётов на максимуме газа
        if (i % 10 == 0) r = 1004;   // 40 отсчётов у минимума
        if (i % 10 == 5) r = 1996;   // 40 у максимума
        if (i == 100) r = 2600;      // одиночный выброс
        if (i % 8 == 0) p = 1010;
        if (i % 8 == 4) p = 1990;
        if (i % 6 == 0) y = 1020;
        if (i % 6 == 3) y = 1980;
        CHECK(cal_capture_push(cap, make_sample(r, p, t, y)));
    }
    CHECK(cal_capture_full(cap));
    CHECK(!cal_capture_push(cap, make_sample(1500, 1500, 1500, 1500)));  // окно полно

    CalCaptureResult res;
    CHECK(cal_capture_finish(cap, res));
    CHECK(res.complete);
    CHECK(res.moved_mask == 0x0F);

    // Выброс 2600 отброшен, крайние значения — реальные отсчёты.
    CHECK(res.min[CAL_ROLL] == 1004);
    CHECK(res.max[CAL_ROLL] == 1996);
    CHECK(std::abs(res.center[CAL_ROLL] - 1500) <= 2);
    CHECK(res.min[CAL_PITCH] == 1010);
    CHECK(res.max[CAL_PITCH] == 1990);
    CHECK(std::abs(res.center[CAL_PITCH] - 1500) <= 2);
    CHECK(res.min[CAL_THROTTLE] == 1000);
    CHECK(res.max[CAL_THROTTLE] == 2000);
    CHECK(res.center[CAL_THROTTLE] == 1500);   // у газа центр = середина
    CHECK(res.min[CAL_YAW] == 1020);
    CHECK(res.max[CAL_YAW] == 1980);
    CHECK(res.center[CAL_YAW] == 1500);

    // Применение: endpoints = снятые min/max, полный ход → ±1.
    StickCalibration c = cal_default();
    c.reverse_mask = 0x01;   // reverse должен пережить калибровку
    CHECK(cal_capture_apply(cap, c));
    CHECK(c.min[CAL_ROLL] == 1004);
    CHECK(c.max[CAL_ROLL] == 1996);
    CHECK(c.endpoint_lo[CAL_ROLL] == 1004);
    CHECK(c.endpoint_hi[CAL_ROLL] == 1996);
    CHECK(c.reverse_mask == 0x01);
    CHECK(cal_validate(c));
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1004.0f), 1.0f, 1e-5f);   // reverse
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1996.0f), -1.0f, 1e-5f);
}

// «Стик не двигался»: захват не перезаписывает калибровку.
static void test_capture_not_moved() {
    CalCapture cap;
    cal_capture_begin(cap, 128);
    for (u32 i = 0; i < 128; ++i) {
        const i16 jitter = static_cast<i16>(static_cast<i16>(i % 3) - 1);
        CHECK(cal_capture_push(cap, make_sample(static_cast<i16>(1500 + jitter), 1500, 1000, 1500)));
    }

    CalCaptureResult res;
    CHECK(cal_capture_finish(cap, res));
    CHECK(res.complete);
    CHECK(res.moved_mask == 0);   // джиттер меньше CAL_MOVE_MIN

    StickCalibration c = cal_default();
    c.center[CAL_ROLL] = 1490;    // маркер: apply не должен это тронуть
    CHECK(!cal_capture_apply(cap, c));
    CHECK(c.center[CAL_ROLL] == 1490);
    CHECK(c.min[CAL_ROLL] == 1000);
    CHECK(c.endpoint_hi[CAL_YAW] == 2000);
}

// Неполное окно: finish/apply отказывают, калибровка не меняется.
static void test_capture_incomplete() {
    CalCapture cap;
    cal_capture_begin(cap, 200);
    for (u32 i = 0; i < 100; ++i) {
        const i16 v = (i % 2 == 0) ? 1200 : 1800;
        CHECK(cal_capture_push(cap, make_sample(v, v, v, v)));
    }

    CalCaptureResult res;
    CHECK(!cal_capture_finish(cap, res));
    CHECK(!res.complete);

    StickCalibration c = cal_default();
    CHECK(!cal_capture_apply(cap, c));
    CHECK(c.min[CAL_ROLL] == 1000);
    CHECK(c.center[CAL_ROLL] == 1500);
}

// Сериализация: round-trip, версия, усечение, мусор.
static void test_serialize() {
    StickCalibration c = cal_default();
    c.center[1] = 1512;
    c.trim[3] = -7;
    c.deadband[0] = 12;
    c.reverse_mask = 0x05;
    c.min[2] = 995;
    c.max[2] = 2005;
    c.endpoint_lo[2] = 990;
    c.endpoint_hi[2] = 2010;
    CHECK(cal_validate(c));

    u8 buf[CAL_BLOB_SIZE];
    CHECK(cal_save(c, buf, CAL_BLOB_SIZE));

    StickCalibration d = cal_default();
    CHECK(cal_load(d, buf, CAL_BLOB_SIZE));
    for (u32 a = 0; a < CAL_AXES; ++a) {
        CHECK(d.min[a] == c.min[a]);
        CHECK(d.max[a] == c.max[a]);
        CHECK(d.center[a] == c.center[a]);
        CHECK(d.trim[a] == c.trim[a]);
        CHECK(d.deadband[a] == c.deadband[a]);
        CHECK(d.endpoint_lo[a] == c.endpoint_lo[a]);
        CHECK(d.endpoint_hi[a] == c.endpoint_hi[a]);
    }
    CHECK(d.reverse_mask == 0x05);
    CHECK(d.version == CAL_VERSION);

    // Усечённый буфер.
    CHECK(!cal_load(d, buf, CAL_BLOB_SIZE - 1));
    // Мусор: неверная версия.
    u8 junk[CAL_BLOB_SIZE];
    std::memset(junk, 0xAB, sizeof(junk));
    CHECK(!cal_load(d, junk, sizeof(junk)));
    // d не изменился после неудачных загрузок.
    CHECK(d.center[1] == 1512);

    // null/короткий буфер при сохранении.
    u8 small[4];
    CHECK(!cal_save(c, nullptr, CAL_BLOB_SIZE));
    CHECK(!cal_save(c, small, sizeof(small)));
    CHECK(!cal_load(d, nullptr, CAL_BLOB_SIZE));
    // Больший буфер допустим.
    u8 big[CAL_BLOB_SIZE + 8];
    CHECK(cal_save(c, big, sizeof(big)));
    // Невалидную калибровку не сохраняем.
    StickCalibration bad = c;
    bad.version = 99;
    CHECK(!cal_save(bad, buf, CAL_BLOB_SIZE));
}

// ── A5-26: классификация, центр, автодетект ───────────────────────────

static void fill_channels(i16 ch[CAL_CHANNELS], i16 v) {
    for (u32 i = 0; i < CAL_CHANNELS; ++i) ch[i] = v;
}

// Классификация каналов по кластерам значений.
static void test_watch_classify() {
    CalChannelWatch w;

    // STATIC: только шум.
    cal_watch_reset(w);
    for (u32 i = 0; i < 60; ++i) cal_watch_push(w, static_cast<i16>(1500 + static_cast<i32>(i % 3) - 1));
    CHECK(cal_watch_kind(w) == CAL_CH_STATIC);

    // PROP: плавный проход по всему ходу.
    cal_watch_reset(w);
    for (i32 v = 1000; v <= 2000; v += 20) cal_watch_push(w, static_cast<i16>(v));
    CHECK(cal_watch_kind(w) == CAL_CH_PROPORTIONAL);
    CHECK(!w.is_switch);

    // 2POS.
    cal_watch_reset(w);
    for (u32 r = 0; r < 4; ++r) {
        for (u32 i = 0; i < 10; ++i) cal_watch_push(w, 1000);
        for (u32 i = 0; i < 10; ++i) cal_watch_push(w, 2000);
    }
    CHECK(cal_watch_kind(w) == CAL_CH_2POS);
    CHECK(w.is_switch);

    // 3POS.
    cal_watch_reset(w);
    const i16 pos3[3] = {1000, 1500, 2000};
    for (u32 r = 0; r < 3; ++r)
        for (u32 p = 0; p < 3; ++p)
            for (u32 i = 0; i < 8; ++i) cal_watch_push(w, pos3[p]);
    CHECK(cal_watch_kind(w) == CAL_CH_3POS);

    // MOMENTARY: покой доминирует, нажатие короткое.
    cal_watch_reset(w);
    for (u32 i = 0; i < 90; ++i) cal_watch_push(w, 1500);
    for (u32 i = 0; i < 5; ++i) cal_watch_push(w, 2000);
    cal_watch_push(w, 1500);
    CHECK(cal_watch_kind(w) == CAL_CH_MOMENTARY);

    // NPOS: 5 позиций.
    cal_watch_reset(w);
    const i16 pos5[5] = {1000, 1250, 1500, 1750, 2000};
    for (u32 r = 0; r < 2; ++r)
        for (u32 p = 0; p < 5; ++p)
            for (u32 i = 0; i < 8; ++i) cal_watch_push(w, pos5[p]);
    CHECK(cal_watch_kind(w) == CAL_CH_NPOS);

    // Одиночный спайк не делает канал тумблером.
    cal_watch_reset(w);
    for (u32 i = 0; i < 50; ++i) cal_watch_push(w, 1500);
    cal_watch_push(w, 2000);
    for (u32 i = 0; i < 50; ++i) cal_watch_push(w, 1500);
    CHECK(!w.is_switch);
}

// «Нажато» = отклонение от базовой линии, а не абсолютное 1000/2000.
static void test_aux_normalize() {
    CalChannelWatch w;
    cal_watch_reset(w);
    for (u32 i = 0; i < 90; ++i) cal_watch_push(w, 1500);
    for (u32 i = 0; i < 10; ++i) cal_watch_push(w, 2000);
    CHECK(cal_aux_baseline(w) == 1500);
    CHECK(!cal_aux_active(w, 1500));
    CHECK(cal_aux_active(w, 2000));

    // Инвертированная полярность: покой 2000.
    cal_watch_reset(w);
    for (u32 i = 0; i < 90; ++i) cal_watch_push(w, 2000);
    for (u32 i = 0; i < 10; ++i) cal_watch_push(w, 1000);
    CHECK(cal_aux_baseline(w) == 2000);
    CHECK(cal_aux_active(w, 1000));
    CHECK(!cal_aux_active(w, 2000));

    // 3POS: позиция по возрастанию уровня.
    cal_watch_reset(w);
    const i16 pos3[3] = {1000, 1500, 2000};
    for (u32 r = 0; r < 3; ++r)
        for (u32 p = 0; p < 3; ++p)
            for (u32 i = 0; i < 8; ++i) cal_watch_push(w, pos3[p]);
    CHECK(cal_aux_position(w, 1000) == 0);
    CHECK(cal_aux_position(w, 1500) == 1);
    CHECK(cal_aux_position(w, 2000) == 2);
    CHECK(cal_aux_position(w, 1600) == 1);
}

static i16 noise8(u32 i) { return (i & 1u) ? static_cast<i16>(8) : static_cast<i16>(-8); }

// Центр фиксируется по устойчивости, спайк сбрасывает серию.
static void test_center_stable() {
    CalCenter cc;
    cal_center_begin(cc, CAL_CENTER_HOLD);
    CHECK(!cal_center_done(cc));
    CHECK(cal_center_progress(cc) == 0.0f);

    for (u32 i = 0; i < 20; ++i) {
        const i16 n = noise8(i);
        CHECK(cal_center_push(cc, make_sample(static_cast<i16>(1500 + n),
                                              static_cast<i16>(1500 - n),
                                              static_cast<i16>(1000 + n), 1500)));
    }
    CHECK(cal_center_push(cc, make_sample(1650, 1500, 1000, 1500)));   // спайк
    CHECK(!cal_center_done(cc));
    CHECK(cal_center_progress(cc) < 1.0f);

    for (u32 i = 0; i < CAL_CENTER_HOLD + 10; ++i) {
        const i16 n = noise8(i);
        cal_center_push(cc, make_sample(static_cast<i16>(1500 + n),
                                        static_cast<i16>(1500 - n),
                                        static_cast<i16>(1000 + n), 1500));
    }
    CHECK(cal_center_done(cc));
    CHECK_NEAR(cal_center_progress(cc), 1.0f, 1e-6f);
    CHECK(!cal_center_push(cc, make_sample(1500, 1500, 1000, 1500)));  // захват закрыт

    CalCenterResult r;
    CHECK(cal_center_finish(cc, r));
    CHECK(r.done);
    CHECK(r.switch_mask == 0);
    CHECK(r.ignore_mask == 0);
    CHECK(r.prop_mask == 0xFFFF);   // A5-35: 16 профильных каналов
    CHECK(std::abs(r.center[CAL_ROLL] - 1500) <= 10);
    CHECK(std::abs(r.center[CAL_PITCH] - 1500) <= 10);
    CHECK(std::abs(r.center[CAL_THROTTLE] - 1000) <= 10);
    CHECK(std::abs(r.center[CAL_YAW] - 1500) <= 10);
}

// Тумблер CH5 не блокирует захват центра и попадает в switch_mask.
static void test_center_switch_ignored() {
    CalCenter cc;
    cal_center_begin(cc, CAL_CENTER_HOLD);
    for (u32 i = 0; i < 10; ++i) {
        StickSample s = make_sample(1500, 1500, 1000, 1500);
        s.ch[4] = ((i / 5) % 2) ? 2000 : 1000;   // CH5 переключается
        CHECK(cal_center_push(cc, s));
    }
    CHECK((cal_center_switch_mask(cc) & 0x10u) != 0);
    CHECK((cal_center_prop_mask(cc) & 0x10u) == 0);
    CHECK(cal_center_progress(cc) > 0.25f);   // тумблер не тормозит остальных

    for (u32 i = 0; i < CAL_CENTER_HOLD; ++i) {
        StickSample s = make_sample(1500, 1500, 1000, 1500);
        s.ch[4] = ((i / 5) % 2) ? 1000 : 2000;
        cal_center_push(cc, s);
    }
    CHECK(cal_center_done(cc));
    CalCenterResult r;
    CHECK(cal_center_finish(cc, r));
    CHECK((r.switch_mask & 0x10u) != 0);
    CHECK((r.prop_mask & 0x10u) == 0);
}

// Газ не участвует в захвате центра (не центрирующийся стик).
static void test_center_ignore() {
    CalCenter cc;
    cal_center_begin(cc, CAL_CENTER_HOLD);
    cal_center_ignore(cc, 1u << CAL_THROTTLE);
    for (u32 i = 0; i < CAL_CENTER_HOLD + 5; ++i) {
        const i16 thr = static_cast<i16>(1000 + static_cast<i32>(i) * 10);   // газ едет
        cal_center_push(cc, make_sample(1500, 1500, thr, 1500));
    }
    CHECK(cal_center_done(cc));
    CalCenterResult r;
    CHECK(cal_center_finish(cc, r));
    CHECK((r.ignore_mask & (1u << CAL_THROTTLE)) != 0);
    CHECK((r.prop_mask & (1u << CAL_THROTTLE)) == 0);
    CHECK(!(r.switch_mask & (1u << CAL_THROTTLE)));
}

// Дрейф не даёт серии устойчивости: центр не фиксируется с мусором.
static void test_center_drift_not_captured() {
    CalCenter cc;
    cal_center_begin(cc, CAL_CENTER_HOLD);
    for (u32 i = 0; i < 500; ++i) {
        const i16 drift = static_cast<i16>(1500 + static_cast<i32>(i % 100) * 4);
        CHECK(cal_center_push(cc, make_sample(drift, 1500, 1000, 1500)));
    }
    CHECK(!cal_center_done(cc));
    CHECK(cal_center_progress(cc) < 1.0f);
    CalCenterResult r;
    CHECK(!cal_center_finish(cc, r));
    CHECK(!r.done);
}

// Захват диапазона: игнорируемая ось не перезаписывается, частичный
// результат не применяется.
static void test_capture_ignore_and_complete() {
    CalCapture cap;
    cal_capture_begin(cap, 128);
    cal_capture_ignore(cap, 0x02);   // Pitch - тумблер
    for (u32 i = 0; i < 128; ++i) {
        const i16 roll = static_cast<i16>(1200 + static_cast<i32>(i % 200));
        const i16 pitch = (i & 1u) ? 2000 : 1000;
        const i16 thr = (i & 1u) ? 2000 : 1000;
        const i16 yaw = static_cast<i16>(1800 - static_cast<i32>(i % 200));
        CHECK(cal_capture_push(cap, make_sample(roll, pitch, thr, yaw)));
    }
    CalCaptureResult r;
    CHECK(cal_capture_finish(cap, r));
    CHECK((r.moved_mask & 0x02u) == 0);
    CHECK((r.moved_mask & 0x0Du) == 0x0D);
    CHECK(r.max[CAL_PITCH] - r.min[CAL_PITCH] == 0);

    StickCalibration c = cal_default();
    c.center[CAL_PITCH] = 1490;
    CHECK(cal_capture_apply_complete(cap, c));
    CHECK(c.center[CAL_PITCH] == 1490);   // не перезаписана
    CHECK(c.min[CAL_ROLL] != CAL_RAW_MIN);

    // Частичный захват (ось стояла) не применяется политикой мастера.
    CalCapture part;
    cal_capture_begin(part, 64);
    for (u32 i = 0; i < 64; ++i) {
        CHECK(cal_capture_push(part, make_sample(static_cast<i16>(1200 + static_cast<i32>(i % 100)),
                                                1500, 1500, 1500)));
    }
    StickCalibration before = cal_default();
    CHECK(!cal_capture_apply_complete(part, before));
    CHECK(before.min[CAL_ROLL] == CAL_RAW_MIN);
}

// Направленный ход стика: 5 семплов у края, 25 на переход, 5 у другого края.
// Покрытие хода высокое, поэтому канал остаётся пропорциональным.
static void drive_axis(CalDetect& d, const i16 base[CAL_CHANNELS], u32 ch, i16 lo, i16 hi) {
    const i32 span = static_cast<i32>(hi) - lo;
    for (u32 i = 0; i < 120; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
        const u32 ph = i % 60;
        i32 v;
        if (ph < 5) v = lo;
        else if (ph < 30) v = lo + span * static_cast<i32>(ph - 5) / 25;
        else if (ph < 35) v = hi;
        else v = hi - span * static_cast<i32>(ph - 35) / 25;
        s[ch] = static_cast<i16>(v);
        cal_detect_push(d, s);
    }
}

// Ось находится на «неожиданном» канале CH6.
static void test_detect_unexpected_channel() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    base[CAL_THROTTLE] = 1000;
    cal_detect_begin(d, CAL_ROLL, base);
    drive_axis(d, base, 5, 1100, 1900);
    const CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 5);
    CHECK(!r.inverted);
    CHECK(r.travel >= 700);
    CHECK(cal_detect_commit(d));
    CHECK(d.assigned[CAL_ROLL] == 6);   // канал + 1
}

// Инверсия: движение оси против ожидаемого направления.
static void test_detect_inversion() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    cal_detect_begin(d, CAL_PITCH, base);
    drive_axis(d, base, 1, 1100, 1600);   // вниз больше, чем вверх
    const CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 1);
    CHECK(r.inverted);
}

// Нет движения (только шум) -> RETRY; затем реальный ход -> FOUND.
static void test_detect_no_movement() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    base[CAL_THROTTLE] = 1000;
    cal_detect_begin(d, CAL_YAW, base);
    for (u32 i = 0; i < 100; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = static_cast<i16>(base[c] + static_cast<i32>(i % 3) - 1);
        CHECK(cal_detect_push(d, s));
    }
    CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_RETRY);
    CHECK(r.channel == 0xFF);

    // Повтор шага: пользователь двигает стик.
    cal_detect_begin(d, CAL_YAW, base);
    drive_axis(d, base, 3, 1100, 1900);
    r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 3);
}

// Два канала двигаются одинаково -> неоднозначность, нужно подтверждение.
static void test_detect_ambiguous() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    cal_detect_begin(d, CAL_ROLL, base);
    const i32 span = 800;
    for (u32 i = 0; i < 120; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
        const u32 ph = i % 60;
        i32 v;
        if (ph < 5) v = 0;
        else if (ph < 30) v = span * static_cast<i32>(ph - 5) / 25;
        else if (ph < 35) v = span;
        else v = span - span * static_cast<i32>(ph - 35) / 25;
        s[0] = static_cast<i16>(1100 + v);
        s[2] = static_cast<i16>(1900 - v);
        cal_detect_push(d, s);
    }
    const CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_CONFLICT);
    CHECK(r.rival != 0xFF);
    CHECK(!cal_detect_commit(d));            // без подтверждения нельзя
    CHECK(cal_detect_commit(d, true));       // подтвердили - берём лучший
}

// Один канал не может быть двумя осями без подтверждения.
static void test_detect_duplicate_channel() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    cal_detect_begin(d, CAL_ROLL, base);
    drive_axis(d, base, 0, 1100, 1900);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_PITCH, base);
    drive_axis(d, base, 0, 1100, 1900);
    const CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_CONFLICT);
    CHECK(r.conflict_axis == CAL_ROLL);
    CHECK(!cal_detect_commit(d));
    CHECK(cal_detect_commit(d, true));       // явное подтверждение
    CHECK(d.assigned[CAL_PITCH] == 1);
}

// Тумблер не назначается осью: ни по классификации, ни по маске из центра.
static void test_detect_switch_rejected() {
    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    base[CAL_THROTTLE] = 1000;

    cal_detect_begin(d, CAL_YAW, base);
    for (u32 i = 0; i < 80; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
        s[4] = ((i / 5) % 2) ? 2000 : 1000;   // CH5-тумблер
        cal_detect_push(d, s);
    }
    CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_RETRY);
    CHECK(r.channel == 0xFF);

    // Маска тумблеров из захвата центра тоже исключает канал.
    cal_detect_reset(d);
    cal_detect_ignore_switches(d, 0x01);
    cal_detect_begin(d, CAL_ROLL, base);
    drive_axis(d, base, 0, 1100, 1900);
    r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_RETRY);
}

// Первый шаг: полный диапазон по всем каналам, тумблеры исключены.
static void test_range_capture() {
    CalRange r;
    cal_range_begin(r);
    for (u32 i = 0; i < 120; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        const u32 ph = i % 60;
        i32 k;
        if (ph < 5) k = 0;
        else if (ph < 30) k = static_cast<i32>(ph - 5) * 1000 / 25;
        else if (ph < 35) k = 1000;
        else k = 1000 - static_cast<i32>(ph - 35) * 1000 / 25;
        ch[CAL_ROLL] = static_cast<i16>(1000 + k);
        ch[CAL_PITCH] = static_cast<i16>(2000 - k);
        ch[CAL_THROTTLE] = static_cast<i16>(1000 + k);
        ch[CAL_YAW] = static_cast<i16>(1000 + k);
        ch[4] = ((i / 10) % 2) ? 2000 : 1000;   // CH5-тумблер
        CHECK(cal_range_push(r, ch));          // окно не ограничено
    }
    CalRangeResult rr;
    cal_range_finish(r, rr);
    CHECK((rr.switch_mask & 0x10u) != 0);
    CHECK((rr.moved_mask & 0x0Fu) == 0x0F);
    CHECK(rr.complete);
    CHECK(rr.moved_count >= CAL_AXES);
    CHECK(std::abs(rr.min[CAL_ROLL] - 1000) <= 25);
    CHECK(std::abs(rr.max[CAL_ROLL] - 2000) <= 25);
    CHECK(std::abs(rr.max[CAL_THROTTLE] - 2000) <= 25);

    // Неполный диапазон: двигались только две оси.
    CalRange part;
    cal_range_begin(part);
    for (u32 i = 0; i < 60; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        ch[CAL_ROLL] = static_cast<i16>(1000 + static_cast<i32>(i % 60) * 16);
        ch[CAL_PITCH] = static_cast<i16>(2000 - static_cast<i32>(i % 60) * 16);
        cal_range_push(part, ch);
    }
    CalRangeResult pr;
    cal_range_finish(part, pr);
    CHECK(!pr.complete);
    CHECK(pr.moved_count == 2);
}

// Порядок мастера: диапазон (все оси) -> по одной оси -> заполнение.
// Заполняется только полный результат: все 4 оси и полные диапазоны.
static void test_detect_fill() {
    CalRange range;
    cal_range_begin(range);
    for (u32 i = 0; i < 120; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        const u32 ph = i % 60;
        i32 k;
        if (ph < 5) k = 0;
        else if (ph < 30) k = static_cast<i32>(ph - 5) * 1000 / 25;
        else if (ph < 35) k = 1000;
        else k = 1000 - static_cast<i32>(ph - 35) * 1000 / 25;
        ch[CAL_ROLL] = static_cast<i16>(1000 + k);
        ch[CAL_PITCH] = static_cast<i16>(2000 - k);
        ch[CAL_THROTTLE] = static_cast<i16>(1000 + k);
        ch[CAL_YAW] = static_cast<i16>(1000 + k);
        cal_range_push(range, ch);
    }
    CalRangeResult rr;
    cal_range_finish(range, rr);
    CHECK(rr.complete);

    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    base[CAL_THROTTLE] = 1000;

    cal_detect_begin(d, CAL_YAW, base);       // порядок подсказок мастера
    drive_axis(d, base, 3, 1100, 1900);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_THROTTLE, base);
    drive_axis(d, base, 2, 1000, 2000);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_ROLL, base);
    drive_axis(d, base, 0, 1100, 1900);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_PITCH, base);
    drive_axis(d, base, 1, 1100, 1600);       // вниз доминирует -> инверсия
    CHECK(cal_detect_commit(d));

    CHECK(d.assigned[CAL_YAW] == 4);
    CHECK(d.assigned[CAL_THROTTLE] == 3);
    CHECK(d.assigned[CAL_ROLL] == 1);
    CHECK(d.assigned[CAL_PITCH] == 2);

    StickCalibration cal = cal_default();
    CHECK(cal_detect_fill(d, rr, cal));
    CHECK(cal_validate(cal));
    CHECK(cal.reverse_mask == (1u << CAL_PITCH));
    // Endpoints - из полного диапазона.
    CHECK(std::abs(cal.min[CAL_ROLL] - 1000) <= 25);
    CHECK(std::abs(cal.max[CAL_ROLL] - 2000) <= 25);
    CHECK(std::abs(cal.center[CAL_ROLL] - 1500) <= 10);
    CHECK(cal.deadband[CAL_ROLL] >= 5);
    CHECK(cal.endpoint_lo[CAL_THROTTLE] >= 975 && cal.endpoint_lo[CAL_THROTTLE] <= 1025);
    CHECK(cal.endpoint_hi[CAL_THROTTLE] >= 1975 && cal.endpoint_hi[CAL_THROTTLE] <= 2025);
    CHECK(cal_apply_axis(cal, CAL_THROTTLE, 1000.0f) <= 0.03f);
    CHECK(cal_apply_axis(cal, CAL_THROTTLE, 2000.0f) >= 0.95f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_ROLL, 2000.0f), 1.0f, 0.05f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_ROLL, 1000.0f), -1.0f, 0.05f);
    // Pitch инвертирован: вниз -> +1, вверх -> -1.
    CHECK_NEAR(cal_apply_axis(cal, CAL_PITCH, 1000.0f), 1.0f, 0.05f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_PITCH, 2000.0f), -1.0f, 0.05f);

    // Частичный результат не применяется.
    StickCalibration keep = cal_default();
    CalDetect partial = d;
    partial.solved_mask = static_cast<u8>(partial.solved_mask & ~(1u << CAL_YAW));
    CHECK(!cal_detect_fill(partial, rr, keep));
    CHECK(keep.min[CAL_ROLL] == CAL_RAW_MIN);
    // A5-35: неполный, но невырожденный ход теперь принимается.
    CalRangeResult narrow = rr;
    narrow.min[CAL_ROLL] = 1400;
    narrow.max[CAL_ROLL] = 1600;
    CalDetect one = d;
    one.assigned_p5[CAL_ROLL] = 1400;
    one.assigned_p95[CAL_ROLL] = 1600;
    StickCalibration partial_cal = cal_default();
    CHECK(cal_detect_fill(one, narrow, partial_cal));
    CHECK(cal_can_save(partial_cal));

    // Вырожденный/шумовой диапазон (span 10 us) - непригоден для оси.
    CalRangeResult degenerate = rr;
    degenerate.min[CAL_ROLL] = 1495;
    degenerate.max[CAL_ROLL] = 1505;
    CalDetect noisy = d;
    noisy.assigned_p5[CAL_ROLL] = 1495;
    noisy.assigned_p95[CAL_ROLL] = 1505;
    StickCalibration refuse = cal_default();
    CHECK(!cal_detect_fill(noisy, degenerate, refuse));
    CHECK(refuse.min[CAL_ROLL] == CAL_RAW_MIN);
}

// ── A5-35: 16 каналов, неполный ход, назначение по направленному движению ──

// Треугольный проход lo -> hi -> lo за 60 шагов: плавный ход с покрытием.
static i16 triangle(u32 i, i16 lo, i16 hi) {
    const i32 span = static_cast<i32>(hi) - lo;
    const u32 ph = i % 60;
    if (ph < 5) return lo;
    if (ph < 30) return static_cast<i16>(lo + span * static_cast<i32>(ph - 5) / 25);
    if (ph < 35) return hi;
    return static_cast<i16>(hi - span * static_cast<i32>(ph - 35) / 25);
}

static void push_one(CalDetect& d, const i16 base[CAL_CHANNELS], u32 ch, i16 v) {
    i16 s[CAL_CHANNELS];
    for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
    s[ch] = v;
    cal_detect_push(d, s);
}

// Направленное движение одного канала: покой -> target -> покой (2 цикла).
// Покой даёт точный центр, а доминирующее отклонение - полярность.
static void drive_dir(CalDetect& d, const i16 base[CAL_CHANNELS], u32 ch, i16 target) {
    const i32 b = base[ch];
    const i32 delta = static_cast<i32>(target) - b;
    for (u32 rep = 0; rep < 2; ++rep) {
        for (u32 i = 0; i < 10; ++i) push_one(d, base, ch, base[ch]);
        for (u32 i = 1; i <= 20; ++i)
            push_one(d, base, ch, static_cast<i16>(b + delta * static_cast<i32>(i) / 20));
        for (u32 i = 0; i < 10; ++i) push_one(d, base, ch, target);
        for (u32 i = 19; i >= 1; --i)
            push_one(d, base, ch, static_cast<i16>(b + delta * static_cast<i32>(i) / 20));
        for (u32 i = 0; i < 10; ++i) push_one(d, base, ch, base[ch]);
    }
}

// Сценарий реального пульта: CH3 roll, CH4 pitch, CH5 throttle, CH6 yaw,
// CH9/CH10 - кнопки; ход неполный 1200..1800; часть осей инвертирована.
static void test_user_scenario_16ch() {
    CalRange range;
    cal_range_begin(range);
    for (u32 i = 0; i < 120; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        ch[2] = triangle(i, 1200, 1800);   // roll = CH3
        ch[3] = triangle(i, 1200, 1800);   // pitch = CH4
        ch[4] = triangle(i, 1200, 1800);   // throttle = CH5
        ch[5] = triangle(i, 1200, 1800);   // yaw = CH6
        ch[6] = static_cast<i16>(1500 + static_cast<i32>(i % 3) - 1);   // шум
        ch[8] = ((i / 8) % 2) ? 2000 : 1000;    // CH9-кнопка
        ch[9] = ((i / 10) % 2) ? 2000 : 1000;   // CH10-кнопка
        CHECK(cal_range_push(range, ch));
    }
    CalRangeResult rr;
    cal_range_finish(range, rr);

    // Кандидаты - только 4 плавных стика; кнопки/шум/статик исключены.
    for (u32 ch = 2; ch <= 5; ++ch) {
        CHECK((rr.candidate_mask & (1u << ch)) != 0);
        CHECK((rr.switch_mask & (1u << ch)) == 0);
        CHECK(std::abs(rr.min[ch] - 1200) <= 25);
        CHECK(std::abs(rr.max[ch] - 1800) <= 25);
        CHECK(std::abs(rr.center[ch] - 1500) <= 25);
        CHECK(rr.travel[ch] >= 550);
    }
    CHECK(rr.candidate_count == 4);
    CHECK((rr.candidate_mask & (1u << 6)) == 0);    // шум не кандидат
    CHECK((rr.candidate_mask & (1u << 8)) == 0);    // CH9-кнопка не ось
    CHECK((rr.candidate_mask & (1u << 9)) == 0);    // CH10-кнопка не ось
    CHECK((rr.switch_mask & (1u << 8)) != 0);
    CHECK((rr.switch_mask & (1u << 9)) != 0);

    // Направленные шаги: ожидаемые +: roll вправо, pitch вверх, throttle
    // вверх, yaw вправо. Движение против ожидаемого = inverted.
    CalDetect d;
    cal_detect_reset(d);
    cal_detect_ignore_switches(d, rr.switch_mask);
    cal_detect_set_candidates(d, rr.candidate_mask);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    base[4] = 1200;   // газ не центрируется, покой - нижний край неполного хода

    cal_detect_begin(d, CAL_YAW, base);          // CH6 вниз -> inverted
    drive_dir(d, base, 5, 1200);
    CalDetectResult r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 5);
    CHECK(r.inverted);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_THROTTLE, base);     // CH5 вверх -> прямой
    drive_dir(d, base, 4, 1800);
    r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 4);
    CHECK(!r.inverted);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_ROLL, base);         // CH3 вправо -> прямой
    drive_dir(d, base, 2, 1800);
    r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 2);
    CHECK(!r.inverted);
    CHECK(cal_detect_commit(d));

    cal_detect_begin(d, CAL_PITCH, base);        // CH4 вниз -> inverted
    drive_dir(d, base, 3, 1200);
    r = cal_detect_result(d);
    CHECK(r.status == CAL_DETECT_FOUND);
    CHECK(r.channel == 3);
    CHECK(r.inverted);
    CHECK(cal_detect_commit(d));

    CHECK(d.assigned[CAL_YAW] == 6);      // канал + 1
    CHECK(d.assigned[CAL_THROTTLE] == 5);
    CHECK(d.assigned[CAL_ROLL] == 3);
    CHECK(d.assigned[CAL_PITCH] == 4);

    // Заполнение калибровки: неполный ход сохранён, оси/инверсия на месте.
    StickCalibration cal = cal_default();
    CHECK(cal_detect_fill(d, rr, cal));
    CHECK(cal_validate(cal));
    CHECK(cal_can_save(cal));
    CHECK(cal.source_ch[CAL_ROLL] == 2);
    CHECK(cal.source_ch[CAL_PITCH] == 3);
    CHECK(cal.source_ch[CAL_THROTTLE] == 4);
    CHECK(cal.source_ch[CAL_YAW] == 5);
    CHECK(cal.reverse_mask == ((1u << CAL_PITCH) | (1u << CAL_YAW)));
    for (u32 a = 0; a < CAL_AXES; ++a) {
        CHECK(std::abs(cal.endpoint_lo[a] - 1200) <= 25);
        CHECK(std::abs(cal.endpoint_hi[a] - 1800) <= 25);
    }
    CHECK(std::abs(cal.center[CAL_ROLL] - 1500) <= 25);
    CHECK(std::abs(cal.center[CAL_PITCH] - 1500) <= 25);
    CHECK(std::abs(cal.center[CAL_YAW] - 1500) <= 25);
    CHECK(std::abs(cal.center[CAL_THROTTLE] - 1500) <= 25);

    // Края снятого диапазона дают полные -1..+1 (а не 0.5 из-за неполного хода).
    CHECK_NEAR(cal_apply_axis(cal, CAL_ROLL, static_cast<f32>(cal.endpoint_lo[CAL_ROLL])), -1.0f, 1e-4f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_ROLL, static_cast<f32>(cal.endpoint_hi[CAL_ROLL])), 1.0f, 1e-4f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_PITCH, static_cast<f32>(cal.endpoint_hi[CAL_PITCH])), -1.0f, 1e-4f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_YAW, static_cast<f32>(cal.endpoint_lo[CAL_YAW])), 1.0f, 1e-4f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_THROTTLE, static_cast<f32>(cal.endpoint_lo[CAL_THROTTLE])), 0.0f, 1e-4f);
    CHECK_NEAR(cal_apply_axis(cal, CAL_THROTTLE, static_cast<f32>(cal.endpoint_hi[CAL_THROTTLE])), 1.0f, 1e-4f);

    // Полный путь как в loop.cpp: физический отчёт -> hid_axis_map -> cal_apply.
    HidAxisMap map{};
    for (u32 a = 0; a < CAL_AXES; ++a) map.source_ch[a] = cal.source_ch[a];
    StickSample physical{};
    for (u32 i = 0; i < CAL_CHANNELS; ++i) physical.ch[i] = 1500;
    physical.ch[2] = cal.endpoint_hi[CAL_ROLL];    // вправо
    physical.ch[3] = cal.endpoint_hi[CAL_PITCH];   // вверх, но ось инвертирована
    physical.ch[4] = cal.endpoint_lo[CAL_THROTTLE];// idle
    physical.ch[5] = cal.endpoint_lo[CAL_YAW];     // вправо, но ось инвертирована
    StickSample logical{};
    CHECK(hid_axis_map_apply(map, physical, logical));
    f32 out[CAL_AXES];
    cal_apply(cal, logical, out);
    CHECK_NEAR(out[CAL_ROLL], 1.0f, 1e-4f);
    CHECK_NEAR(out[CAL_PITCH], -1.0f, 1e-4f);
    CHECK_NEAR(out[CAL_THROTTLE], 0.0f, 1e-4f);
    CHECK_NEAR(out[CAL_YAW], 1.0f, 1e-4f);
}

// cal_apply на неполном диапазоне: центр 1500, края - снятые endpoints.
static void test_partial_range_apply() {
    StickCalibration c = cal_default();
    for (u32 a = 0; a < CAL_AXES; ++a) {
        c.min[a] = 1200;
        c.max[a] = 1800;
        c.center[a] = 1500;
        c.endpoint_lo[a] = 1200;
        c.endpoint_hi[a] = 1800;
        c.deadband[a] = 0;
    }
    CHECK(cal_validate(c));
    CHECK(cal_can_save(c));
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1200.0f), -1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1500.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_ROLL, 1800.0f), 1.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1200.0f), 0.0f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1500.0f), 0.5f, 1e-6f);
    CHECK_NEAR(cal_apply_axis(c, CAL_THROTTLE, 1800.0f), 1.0f, 1e-6f);

    const StickSample s = make_sample(1200, 1800, 1200, 1800);
    f32 out[CAL_AXES];
    cal_apply(c, s, out);
    CHECK_NEAR(out[CAL_ROLL], -1.0f, 1e-6f);
    CHECK_NEAR(out[CAL_PITCH], 1.0f, 1e-6f);
    CHECK_NEAR(out[CAL_THROTTLE], 0.0f, 1e-6f);
    CHECK_NEAR(out[CAL_YAW], 1.0f, 1e-6f);
}

// Вырожденный/шумовой канал: не кандидат, не находится как ось, SAVE не проходит.
static void test_degenerate_noise_axis() {
    CalRange range;
    cal_range_begin(range);
    for (u32 i = 0; i < 100; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        ch[0] = static_cast<i16>(1500 + static_cast<i32>(i % 3) - 1);   // шум +-1
        CHECK(cal_range_push(range, ch));
    }
    CalRangeResult rr;
    cal_range_finish(range, rr);
    CHECK((rr.moved_mask & 0x0001u) == 0);
    CHECK((rr.candidate_mask & 0x0001u) == 0);

    CalDetect d;
    cal_detect_reset(d);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    cal_detect_begin(d, CAL_ROLL, base);
    for (u32 i = 0; i < 100; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
        s[0] = static_cast<i16>(1500 + static_cast<i32>(i % 3) - 1);
        CHECK(cal_detect_push(d, s));
    }
    CHECK(cal_detect_result(d).status == CAL_DETECT_RETRY);

    // Вырожденные endpoints структурно валидны, но SAVE-критерий их отвергает.
    StickCalibration narrow = cal_default();
    narrow.min[CAL_ROLL] = 1490;
    narrow.max[CAL_ROLL] = 1510;
    narrow.center[CAL_ROLL] = 1500;
    narrow.endpoint_lo[CAL_ROLL] = 1495;
    narrow.endpoint_hi[CAL_ROLL] = 1505;
    CHECK(cal_validate(narrow));
    CHECK(!cal_can_save(narrow));
    CHECK(cal_can_save(cal_default()));
}

// CH9/CH10-кнопки видны классификатору, но не становятся осями.
static void test_buttons_not_axes() {
    CalRange range;
    cal_range_begin(range);
    for (u32 i = 0; i < 120; ++i) {
        i16 ch[CAL_CHANNELS];
        fill_channels(ch, 1500);
        ch[0] = triangle(i, 1200, 1800);
        ch[8] = ((i / 6) % 2) ? 2000 : 1000;
        ch[9] = ((i / 7) % 2) ? 2000 : 1000;
        CHECK(cal_range_push(range, ch));
    }
    CalRangeResult rr;
    cal_range_finish(range, rr);
    CHECK((rr.candidate_mask & 0x0001u) != 0);
    CHECK((rr.candidate_mask & (1u << 8)) == 0);
    CHECK((rr.candidate_mask & (1u << 9)) == 0);

    CalDetect d;
    cal_detect_reset(d);
    cal_detect_ignore_switches(d, rr.switch_mask);
    cal_detect_set_candidates(d, rr.candidate_mask);
    i16 base[CAL_CHANNELS];
    fill_channels(base, 1500);
    cal_detect_begin(d, CAL_ROLL, base);
    for (u32 i = 0; i < 80; ++i) {
        i16 s[CAL_CHANNELS];
        for (u32 c = 0; c < CAL_CHANNELS; ++c) s[c] = base[c];
        s[8] = ((i / 5) % 2) ? 2000 : 1000;
        s[9] = ((i / 5) % 2) ? 1000 : 2000;
        cal_detect_push(d, s);
    }
    CHECK(cal_detect_result(d).status == CAL_DETECT_RETRY);
}

int main() {
    test_default_reset();
    test_validate();
    test_center_full_scale();
    test_asymmetric_center();
    test_deadband();
    test_trim();
    test_reverse();
    test_clamp();
    test_nan_inf();
    test_throttle();
    test_capture();
    test_capture_not_moved();
    test_capture_incomplete();
    test_serialize();
    test_watch_classify();
    test_aux_normalize();
    test_center_stable();
    test_center_switch_ignored();
    test_center_ignore();
    test_center_drift_not_captured();
    test_capture_ignore_and_complete();
    test_detect_unexpected_channel();
    test_detect_inversion();
    test_detect_no_movement();
    test_detect_ambiguous();
    test_detect_duplicate_channel();
    test_detect_switch_rejected();
    test_range_capture();
    test_detect_fill();
    test_user_scenario_16ch();
    test_partial_range_apply();
    test_degenerate_noise_axis();
    test_buttons_not_axes();
    if (failures) {
        std::printf("test_calibration: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_calibration: PASS\n");
    return 0;
}
