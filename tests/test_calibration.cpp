// A5-22: тест чистой логики калибровки пульта (без HID-драйвера и UI).
// Покрывает: min/max/center, deadband, trim, endpoints, reverse, clamp,
// NaN-защиту, захват окна (выбросы, «стик не двигался»), round-trip и газ отдельно.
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
    for (u32 i = CAL_AXES; i < 8; ++i) s.ch[i] = 1500;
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
    if (failures) {
        std::printf("test_calibration: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_calibration: PASS\n");
    return 0;
}
