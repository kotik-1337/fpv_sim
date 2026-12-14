// A5-08: тест логики immediate-mode UI без рендера (hit-test, клик, слайдер, toggle).
#include "ui/ui.h"
#include "ui/radio.h"
#include "config/drone_profile.h"
#include "config/radio_calibration.h"
#include "core/constants.h"
#include "fc/fc_config.h"
#include <cstdio>
#include <cmath>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static UiInput input(f32 mx, f32 my, bool down, bool clicked) {
    UiInput in{};
    in.mx = mx; in.my = my;
    in.down = down; in.clicked = clicked;
    return in;
}

static bool button_frame(UiInput in, bool* pressed) {
    ui_begin(in, 640, 480);
    const bool r = ui_button(1, "TEST", 10.0f, 10.0f, 80.0f, 20.0f, pressed);
    ui_end();
    return r;
}

static bool slider_frame(UiInput in, f32* value, f32 min, f32 max, f32 step) {
    ui_begin(in, 640, 480);
    const bool r = ui_slider(2, "GAIN", 10.0f, 50.0f, 100.0f, value, min, max, step);
    ui_end();
    return r;
}

static bool toggle_frame(UiInput in, bool* value) {
    ui_begin(in, 640, 480);
    const bool r = ui_toggle(3, "ARM", 10.0f, 100.0f, value);
    ui_end();
    return r;
}

// A5-14: контекст экранов-каркасов для тестов без FC/рендера.
static UiContext screen_ctx() {
    static FCConfig cfg;
    static StickSample sample{};
    static bool sample_init = false;
    if (!sample_init) {
        sample.ch[0] = sample.ch[1] = sample.ch[3] = 1500;
        sample.ch[2] = 1000;
        for (u32 i = 4; i < 8; ++i) sample.ch[i] = 1500;
        sample_init = true;
    }
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.p[0] = cfg.p[1] = cfg.p[2] = 40.0f;
    cfg.i[0] = cfg.i[1] = cfg.i[2] = 40.0f;
    cfg.d[0] = cfg.d[1] = cfg.d[2] = 30.0f;
    cfg.f[0] = cfg.f[1] = cfg.f[2] = 60.0f;
    cfg.rates[0] = cfg.rates[1] = cfg.rates[2] = 670.0f;
    cfg.rc_expo[0] = cfg.rc_expo[1] = cfg.rc_expo[2] = 0.3f;
    cfg.rc_center[0] = cfg.rc_center[1] = cfg.rc_center[2] = 0.2f;
    cfg.gyro_lpf_hz = 100.0f;
    cfg.dterm_lpf_hz = 110.0f;
    UiContext c{};
    c.fc = &cfg;
    c.stick = &sample;
    c.radio_name = "TEST RADIO";
    c.radio_connected = true;
    c.armed = false;
    c.vbat = 16.8f;
    return c;
}

static void screen_frame(u8 key, f32 mx = 0.0f, f32 my = 0.0f,
                         bool down = false, bool clicked = false) {
    UiInput in{};
    in.mx = mx; in.my = my; in.down = down; in.clicked = clicked; in.key = key;
    ui_begin(in, 512, 256);
    if (ui_has_screen()) ui_draw_screens(screen_ctx());
    ui_end();
}

static void test_button() {
    bool pressed = true;
    // ховер без клика ничего не нажимает
    CHECK(!button_frame(input(50, 20, false, false), &pressed));
    CHECK(!pressed);

    // нажатие захватывает кнопку, срабатывание — на отпускании внутри
    CHECK(!button_frame(input(50, 20, true, true), &pressed));
    CHECK(!pressed);
    CHECK(button_frame(input(50, 20, false, false), &pressed));
    CHECK(pressed);

    // клик вне виджета не захватывается
    pressed = true;
    CHECK(!button_frame(input(200, 200, true, true), &pressed));
    CHECK(!button_frame(input(200, 200, false, false), &pressed));
    CHECK(!pressed);

    // отпускание вне кнопки отменяет нажатие
    pressed = true;
    CHECK(!button_frame(input(50, 20, true, true), &pressed));
    CHECK(!button_frame(input(300, 300, false, false), &pressed));
    CHECK(!pressed);

    // после отмены кнопка снова работает
    CHECK(!button_frame(input(50, 20, true, true), &pressed));
    CHECK(button_frame(input(50, 20, false, false), &pressed));
    CHECK(pressed);
}

static void test_slider() {
    f32 v = 5.0f;
    // нажатие на 75% трека: 7.5 при шаге 1 квантуется в 8
    CHECK(slider_frame(input(85, 55, true, true), &v, 0, 10, 1));
    CHECK(std::fabs(v - 8.0f) < 1e-4f);

    // протяжка за правую границу: clamp по max
    slider_frame(input(500, 55, true, false), &v, 0, 10, 1);
    CHECK(std::fabs(v - 10.0f) < 1e-4f);

    // протяжка за левую границу: clamp по min
    slider_frame(input(-50, 55, true, false), &v, 0, 10, 1);
    CHECK(std::fabs(v - 0.0f) < 1e-4f);

    // отпускание вне элемента снимает захват, значение не прыгает
    v = 4.0f;
    slider_frame(input(85, 55, true, true), &v, 0, 10, 1); // захват -> 8
    CHECK(std::fabs(v - 8.0f) < 1e-4f);
    slider_frame(input(590, 400, false, false), &v, 0, 10, 1); // отпускание снаружи
    CHECK(std::fabs(v - 8.0f) < 1e-4f);
    // после отпускания движение мыши значение не тянет
    slider_frame(input(20, 55, false, false), &v, 0, 10, 1);
    CHECK(std::fabs(v - 8.0f) < 1e-4f);

    // шаг 0.5: t=0.33 -> 3.3 -> 3.5
    v = 0.0f;
    slider_frame(input(43, 55, true, true), &v, 0, 10, 0.5f);
    CHECK(std::fabs(v - 3.5f) < 1e-4f);
    slider_frame(input(43, 55, false, false), &v, 0, 10, 0.5f);

    // без шага значение непрерывное
    v = 0.0f;
    slider_frame(input(43, 55, true, true), &v, 0, 10, 0);
    CHECK(std::fabs(v - 3.3f) < 1e-3f);
    slider_frame(input(43, 55, false, false), &v, 0, 10, 0);
}

static void test_toggle() {
    bool on = false;
    // переключение только на отпускании внутри
    CHECK(!toggle_frame(input(20, 105, true, true), &on));
    CHECK(!on);
    CHECK(toggle_frame(input(20, 105, false, false), &on));
    CHECK(on);

    // отпускание снаружи не переключает
    CHECK(!toggle_frame(input(20, 105, true, true), &on));
    CHECK(!toggle_frame(input(400, 400, false, false), &on));
    CHECK(on);

    // обратное переключение
    CHECK(!toggle_frame(input(20, 105, true, true), &on));
    CHECK(toggle_frame(input(20, 105, false, false), &on));
    CHECK(!on);
}

static void test_draw_list_and_ids() {
    bool pressed = false;
    button_frame(input(50, 20, false, false), &pressed);
    CHECK(ui_draw_count() > 0);
    bool has_rect = false, has_text = false;
    for (i32 i = 0; i < ui_draw_count(); ++i) {
        const UiDrawItem& it = ui_draw_list()[i];
        if (it.kind == UI_ITEM_RECT) has_rect = true;
        if (it.kind == UI_ITEM_TEXT && it.text && std::strcmp(it.text, "TEST") == 0)
            has_text = true;
    }
    CHECK(has_rect);
    CHECK(has_text);

    // панель добавляет фон, рамку и заголовок
    ui_begin(input(0, 0, false, false), 640, 480);
    ui_panel(7, 200, 200, 120, 80, "MENU");
    ui_end();
    CHECK(ui_draw_count() > 0);

    // id стабильны и ненулевые
    CHECK(ui_id("ARM") == ui_id("ARM"));
    CHECK(ui_id("ARM") != ui_id("DISARM"));
    CHECK(ui_id(nullptr) != 0);
}

// A5-14: стек экранов.
static void test_screen_stack() {
    ui_clear_screens();
    CHECK(!ui_has_screen());
    CHECK(ui_top_screen() == UI_SCREEN_NONE);
    CHECK(!ui_pop_screen());

    ui_push_screen(UI_SCREEN_MAIN);
    CHECK(ui_has_screen());
    CHECK(ui_top_screen() == UI_SCREEN_MAIN);
    ui_push_screen(UI_SCREEN_RADIO);
    CHECK(ui_top_screen() == UI_SCREEN_RADIO);
    CHECK(ui_pop_screen());
    CHECK(ui_top_screen() == UI_SCREEN_MAIN);

    ui_clear_screens();
    CHECK(!ui_has_screen());
}

// A5-14: навигация клавиатурой, Enter-активация и Esc-назад.
static void test_screen_navigation() {
    ui_clear_screens();
    ui_push_screen(UI_SCREEN_MAIN);
    screen_frame(UI_KEY_NONE);            // раскладка -> фокус-порядок
    CHECK(ui_focus() == 0);               // CONTINUE
    screen_frame(UI_KEY_DOWN);
    CHECK(ui_focus() == 1);               // RADIO
    screen_frame(UI_KEY_UP);
    CHECK(ui_focus() == 0);
    screen_frame(UI_KEY_UP);              // wrap вверх -> QUIT
    CHECK(ui_focus() == 5);
    screen_frame(UI_KEY_DOWN);            // wrap вниз -> CONTINUE
    CHECK(ui_focus() == 0);

    screen_frame(UI_KEY_DOWN);            // RADIO
    screen_frame(UI_KEY_ENTER);           // открыть RADIO
    CHECK(ui_top_screen() == UI_SCREEN_RADIO);
    screen_frame(UI_KEY_ESC);             // назад в Main
    CHECK(ui_top_screen() == UI_SCREEN_MAIN);
    screen_frame(UI_KEY_ENTER);           // CONTINUE закрывает меню
    CHECK(!ui_has_screen());
}

// A5-14: пункт QUIT и экранные подписи в draw list.
static void test_quit_item_and_title() {
    ui_clear_screens();
    ui_push_screen(UI_SCREEN_MAIN);
    screen_frame(UI_KEY_NONE);
    bool has_title = false;
    for (i32 i = 0; i < ui_draw_count(); ++i) {
        const UiDrawItem& it = ui_draw_list()[i];
        if (it.kind == UI_ITEM_TEXT && it.text && std::strcmp(it.text, "ACE FPV") == 0)
            has_title = true;
    }
    CHECK(has_title);

    for (i32 i = 0; i < 5; ++i) screen_frame(UI_KEY_DOWN);   // фокус на QUIT
    CHECK(ui_focus() == 5);
    screen_frame(UI_KEY_ENTER);
    CHECK(ui_quit_requested());
    CHECK(ui_has_screen());   // QUIT не закрывает экран сам
    ui_clear_screens();
}

// A5-14: клик мышью по виджету с фокусом.
static void test_screen_mouse_click() {
    ui_clear_screens();
    ui_push_screen(UI_SCREEN_MAIN);
    screen_frame(UI_KEY_NONE);
    f32 x = 0, y = 0, w = 0, h = 0;
    CHECK(ui_focus_rect(&x, &y, &w, &h));    // CONTINUE
    const f32 cx = x + w * 0.5f, cy = y + h * 0.5f;
    screen_frame(UI_KEY_NONE, cx, cy, true, true);    // нажатие
    screen_frame(UI_KEY_NONE, cx, cy, false, false);  // отпускание -> срабатывание
    CHECK(!ui_has_screen());
}

// A5-14: disabled-виджеты не реагируют ни на мышь, ни на Enter.
static void test_disabled() {
    bool pressed = true;
    UiInput in = input(50, 20, true, true);
    ui_begin(in, 640, 480);
    ui_button_ex(9, "OFF", 10, 10, 80, 20, false, &pressed);
    ui_end();
    CHECK(!pressed);

    ui_begin(input(50, 20, false, false), 640, 480);
    ui_button_ex(9, "OFF", 10, 10, 80, 20, false, &pressed);
    ui_end();
    CHECK(!pressed);

    in = input(50, 20, false, false);
    in.key = UI_KEY_ENTER;
    ui_begin(in, 640, 480);
    ui_button_ex(9, "OFF", 10, 10, 80, 20, false, &pressed);
    ui_end();
    CHECK(!pressed);

    // disabled-слайдер не тянется мышью
    f32 v = 0.5f;
    ui_begin(input(50, 55, true, true), 640, 480);
    ui_slider_ex(10, "S", 10, 50, 100, &v, 0, 10, 1, false);
    ui_end();
    CHECK(v == 0.5f);
}

// A5-12: кадр экрана PID с тем же снимком FC, что видит цикл (fc_get_config).
static void pid_frame(u8 key, f32 mx = 0.0f, f32 my = 0.0f,
                      bool down = false, bool clicked = false) {
    FCConfig cfg;
    fc_get_config(&cfg);
    UiContext c = screen_ctx();
    c.fc = &cfg;
    UiInput in{};
    in.mx = mx; in.my = my; in.down = down; in.clicked = clicked; in.key = key;
    ui_begin(in, 512, 256);
    ui_draw_screens(c);
    ui_end();
}

// A5-12: довести фокус до виджета target стрелками DOWN (с защитой от цикла).
static void pid_focus_down(i32 target) {
    for (i32 guard = 0; guard < 32 && ui_focus() != target; ++guard) pid_frame(UI_KEY_DOWN);
}

// A5-12: PID Tuning - правка слайдера, clamp, Reset и Apply в FC.
static void test_pid_tuning() {
    FCConfig def = fc_config_default();
    fc_init(&def);
    ui_clear_screens();
    ui_push_screen(UI_SCREEN_PID);
    pid_frame(UI_KEY_NONE);                 // раскладка: фокус на первом слайдере

    f32 x = 0, y = 0, w = 0, h = 0;
    CHECK(ui_focus_rect(&x, &y, &w, &h));
    const f32 ty = y + 16.0f;               // середина трека слайдера

    // Клавиатура: RIGHT/LEFT меняют значение в фокусе на шаг 1 (P ROL 40 -> 41).
    pid_frame(UI_KEY_RIGHT);
    bool shown_41 = false;
    for (i32 i = 0; i < ui_draw_count(); ++i) {
        const UiDrawItem& it = ui_draw_list()[i];
        if (it.kind == UI_ITEM_TEXT && it.text && std::strcmp(it.text, "41") == 0)
            shown_41 = true;
    }
    CHECK(shown_41);
    pid_frame(UI_KEY_LEFT);

    // Протяжка мышью к 70% трека: 0.7 * 150 = 105.
    pid_frame(UI_KEY_NONE, x + w * 0.7f, ty, true, true);
    pid_frame(UI_KEY_NONE, x + w * 0.7f, ty, true, false);
    pid_frame(UI_KEY_NONE, x + w * 0.7f, ty, false, false);

    // APPLY: 12 слайдеров, затем кнопка APPLY (индекс 12), Enter.
    pid_focus_down(12);
    pid_frame(UI_KEY_ENTER);

    FCConfig cfg;
    fc_get_config(&cfg);
    CHECK(std::fabs(cfg.p[0] - 105.0f * BF_PTERM_SCALE) < 1e-3f);
    CHECK(cfg.p[1] == def.p[1]);            // остальные оси не тронуты
    CHECK(cfg.i[0] == def.i[0]);

    // Clamp: захват на треке, протяжка за правую границу -> максимум 150.
    pid_frame(UI_KEY_NONE, x + w * 0.5f, ty, true, true);
    pid_frame(UI_KEY_NONE, x + w + 40.0f, ty, true, false);
    pid_frame(UI_KEY_NONE, 500.0f, 250.0f, false, false);   // отпускание вне виджетов
    pid_focus_down(12);
    pid_frame(UI_KEY_ENTER);
    fc_get_config(&cfg);
    CHECK(std::fabs(cfg.p[0] - 150.0f * BF_PTERM_SCALE) < 1e-3f);

    // RESET грузит дефолты только в слайдеры, в FC ничего не пишет.
    pid_frame(UI_KEY_DOWN);                // APPLY -> RESET
    pid_frame(UI_KEY_ENTER);
    fc_get_config(&cfg);
    CHECK(std::fabs(cfg.p[0] - 150.0f * BF_PTERM_SCALE) < 1e-3f);

    // APPLY после Reset возвращает дефолты P40/I40/D30/FF120.
    pid_frame(UI_KEY_UP);                  // RESET -> APPLY
    pid_frame(UI_KEY_ENTER);
    fc_get_config(&cfg);
    CHECK(std::fabs(cfg.p[0] - def.p[0]) < 1e-4f);
    CHECK(std::fabs(cfg.i[0] - def.i[0]) < 1e-4f);
    CHECK(std::fabs(cfg.d[0] - def.d[0]) < 1e-4f);
    CHECK(std::fabs(cfg.f[0] - def.f[0]) < 1e-4f);

    ui_clear_screens();
}

// --- A5-25: экран Radio, мастер калибровки и гейт ввода ----------------------

static StickSample radio_sample(i16 roll, i16 pitch, i16 thr, i16 yaw) {
    StickSample s{};
    s.ch[CAL_ROLL] = roll;
    s.ch[CAL_PITCH] = pitch;
    s.ch[CAL_THROTTLE] = thr;
    s.ch[CAL_YAW] = yaw;
    for (u32 i = CAL_AXES; i < 8; ++i) s.ch[i] = 1500;
    return s;
}

static StickSample radio_center() { return radio_sample(1500, 1500, 1000, 1500); }

// Кадр экрана Radio с живым семплом пульта.
static void radio_frame(const StickSample* s, u8 key = UI_KEY_NONE) {
    UiInput in{};
    in.key = key;
    ui_begin(in, 512, 256);
    UiContext c{};
    c.stick = s;
    c.radio_name = "TEST RADIO";
    c.radio_connected = true;
    ui_draw_screens(c);
    ui_end();
}

// Довести фокус до виджета target стрелками DOWN (с защитой от цикла).
static void radio_focus_to(i32 target, const StickSample* s) {
    for (i32 guard = 0; guard < 24 && ui_focus() != target; ++guard)
        radio_frame(s, UI_KEY_DOWN);
}

// Подать серию семплов, двигая один канал треугольником lo -> hi -> lo.
static void radio_sweep_channel(StickSample& cur, u32 ch, i16 lo, i16 hi) {
    constexpr u32 N = 40;
    for (u32 i = 0; i < N; ++i) {
        const i32 half = static_cast<i32>(N / 2);
        const i32 t = static_cast<i32>(i);
        const i32 v = t < half ? lo + (hi - lo) * t / half
                              : hi - (hi - lo) * (t - half) / half;
        cur.ch[ch] = static_cast<i16>(v);
        radio_frame(&cur);
    }
    cur.ch[ch] = 1500;
    radio_frame(&cur);
}

// Шаг RANGE: полный ход всех стиков + CH5 как тумблер.
static void radio_range_sweep(StickSample& cur) {
    for (u32 i = 0; i < 64; ++i) {
        const i32 t = static_cast<i32>(i % 32);
        const i16 up = static_cast<i16>(1000 + t * 1000 / 31);
        const i16 dn = static_cast<i16>(2000 - t * 1000 / 31);
        cur = radio_sample(up, dn, up, dn);
        radio_frame(&cur);
    }
    // CH5 - двухпозиционный тумблер: два устойчивых кластера.
    for (u32 k = 0; k < 4; ++k) { cur.ch[4] = 1000; radio_frame(&cur); }
    for (u32 k = 0; k < 4; ++k) { cur.ch[4] = 2000; radio_frame(&cur); }
    for (u32 k = 0; k < 4; ++k) { cur.ch[4] = 1000; radio_frame(&cur); }
    cur = radio_sample(1500, 1500, 1000, 1500);
    radio_frame(&cur);
}

static void test_radio_calibration() {
    // A2-15: калибровка живёт в профиле и в ace_radio.cal; тест на своём пути.
    radio_cal_set_path("test_radio_cal.bin");
    radio_cal_clear();                    // удаляет файл и закрывает гейт
    CHECK(!radio_cal_is_calibrated());
    CHECK(!drone_profile_current().radio_cal_valid);

    // Mapping до сохранения отличается от AETR: SAVE обязан его перезаписать.
    HidAxisMap odd_map{};
    odd_map.source_ch[0] = 3; odd_map.source_ch[1] = 2;
    odd_map.source_ch[2] = 1; odd_map.source_ch[3] = 0;
    hid_set_axis_map(odd_map);

    ui_clear_screens();
    ui_push_screen(UI_SCREEN_RADIO);
    StickSample cur = radio_center();
    radio_frame(&cur);                    // раскладка: фокус на CALIBRATE
    // CH9+ - кнопки из StickSample.buttons (бит 0 = CH9), не оси.
    cur.buttons = 0x0003;
    radio_frame(&cur);
    CHECK(radio_cal_button_pressed(8));
    CHECK(radio_cal_channel_value(8) == 2000);
    CHECK(radio_cal_channel_value(9) == 2000);
    CHECK(radio_cal_channel_value(10) == 1000);
    cur.buttons = 0;
    radio_frame(&cur, UI_KEY_ENTER);       // старт мастера -> RANGE
    CHECK(radio_cal_step() == RADIO_CAL_RANGE);

    // Шаг 1 RANGE: полный ход, CH5 классифицируется как тумблер (не ось).
    radio_range_sweep(cur);
    CHECK(radio_cal_channel_is_switch(4));
    const CalChannelKind ch5 = radio_cal_channel_kind(4);
    CHECK(ch5 == CAL_CH_2POS || ch5 == CAL_CH_3POS || ch5 == CAL_CH_MOMENTARY);
    CHECK(radio_cal_range_progress(0) > 0.5f);
    radio_frame(&cur, UI_KEY_ENTER);       // FINISH -> DETECT
    CHECK(radio_cal_step() == RADIO_CAL_DETECT);
    CHECK(radio_cal_detect_axis() == CAL_YAW);

    // Шаг 2 DETECT x4: YAW, THROTTLE, ROLL, PITCH.
    radio_sweep_channel(cur, 3, 1000, 2000);
    radio_frame(&cur, UI_KEY_ENTER);       // NEXT
    CHECK(radio_cal_axis_channel(CAL_YAW) == 3);
    CHECK(radio_cal_detect_axis() == CAL_THROTTLE);

    radio_sweep_channel(cur, 2, 1000, 2000);
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_axis_channel(CAL_THROTTLE) == 2);
    CHECK(radio_cal_detect_axis() == CAL_ROLL);

    radio_sweep_channel(cur, 0, 1000, 2000);
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_axis_channel(CAL_ROLL) == 0);
    CHECK(radio_cal_detect_axis() == CAL_PITCH);

    radio_sweep_channel(cur, 1, 1000, 2000);
    radio_frame(&cur, UI_KEY_ENTER);       // последняя ось -> REVIEW
    CHECK(radio_cal_step() == RADIO_CAL_REVIEW);
    CHECK(radio_cal_can_save());

    // source_ch заполнен детектом (Mode 2 AETR).
    const StickCalibration& draft = radio_cal_draft();
    CHECK(draft.source_ch[CAL_ROLL] == 0);
    CHECK(draft.source_ch[CAL_PITCH] == 1);
    CHECK(draft.source_ch[CAL_THROTTLE] == 2);
    CHECK(draft.source_ch[CAL_YAW] == 3);

    // Шаг 3 REVIEW: инверсия ROL + deadband, затем SAVE.
    radio_frame(&cur, UI_KEY_ENTER);      // INV ROL (фокус 0)
    CHECK(radio_cal_inverted(CAL_ROLL));
    radio_focus_to(4, &cur);               // deadband-слайдер
    for (i32 i = 0; i < 4; ++i) radio_frame(&cur, UI_KEY_RIGHT);
    CHECK(radio_cal_deadband() > 0.0f);
    radio_focus_to(5, &cur);               // SAVE
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_IDLE);
    CHECK(radio_cal_is_calibrated());
    CHECK(drone_profile_current().radio_cal_valid);
    CHECK(radio_cal_current().reverse_mask == 1u);
    CHECK(radio_cal_current().deadband[CAL_ROLL] > 0);
    CHECK(radio_cal_current().source_ch[CAL_YAW] == 3);
    // Mapping применён к HID сразу после сохранения.
    CHECK(hid_axis_map().source_ch[0] == 0 && hid_axis_map().source_ch[3] == 3);

    // Калибровка применяется так же, как в loop.cpp: центр в мёртвой зоне,
    // инверсия меняет знак, газ в середине ~0.5.
    f32 out[CAL_AXES];
    cal_apply(drone_profile_current().radio_cal, radio_sample(1500, 1500, 1500, 1500), out);
    CHECK(std::fabs(out[CAL_ROLL]) < 1e-3f);
    cal_apply(drone_profile_current().radio_cal, radio_sample(1900, 1500, 1500, 1500), out);
    CHECK(out[CAL_ROLL] < -0.2f);
    cal_apply(drone_profile_current().radio_cal, radio_sample(1500, 1500, 1500, 1500), out);
    CHECK(out[CAL_THROTTLE] > 0.4f && out[CAL_THROTTLE] < 0.6f);

    // A2-15-файл записан: загрузка даёт те же значения, source_ch пережил.
    StickCalibration saved{};
    CHECK(radio_cal_load(saved));
    CHECK(saved.reverse_mask == 1u);
    CHECK(saved.deadband[CAL_ROLL] > 0);
    CHECK(saved.source_ch[CAL_ROLL] == 0 && saved.source_ch[CAL_YAW] == 3);

    // Отмена в RANGE не трогает сохранённую калибровку.
    radio_focus_to(0, &cur);               // CALIBRATE
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_RANGE);
    radio_focus_to(1, &cur);               // CANCEL
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_IDLE);
    CHECK(radio_cal_is_calibrated());
    CHECK(radio_cal_current().reverse_mask == 1u);

    // SKIP/RETRY: без движения RETRY не меняет шаг, SKIP пропускает ось.
    radio_focus_to(0, &cur);
    radio_frame(&cur, UI_KEY_ENTER);       // старт -> RANGE
    radio_range_sweep(cur);
    radio_frame(&cur, UI_KEY_ENTER);       // FINISH -> DETECT (YAW)
    CHECK(radio_cal_detect_axis() == CAL_YAW);
    radio_focus_to(1, &cur);               // RETRY
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_DETECT);
    CHECK(radio_cal_detect_axis() == CAL_YAW);
    radio_focus_to(2, &cur);               // SKIP
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_detect_axis() == CAL_THROTTLE);
    for (i32 i = 0; i < 3; ++i) {          // пропустить остальные оси
        radio_focus_to(2, &cur);
        radio_frame(&cur, UI_KEY_ENTER);
    }
    CHECK(radio_cal_step() == RADIO_CAL_REVIEW);
    CHECK(!radio_cal_can_save());          // неполный маппинг: SAVE недоступен
    radio_focus_to(5, &cur);               // SAVE (disabled)
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_REVIEW);
    radio_focus_to(7, &cur);               // CANCEL
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(radio_cal_step() == RADIO_CAL_IDLE);

    // A5-35: неполный ход шага RANGE не блокирует SAVE - диапазоны осей
    // берутся из направленных шагов DETECT (полнота хода не требуется).
    radio_focus_to(0, &cur);
    radio_frame(&cur, UI_KEY_ENTER);       // старт -> RANGE
    radio_frame(&cur, UI_KEY_ENTER);       // FINISH без движения
    CHECK(radio_cal_step() == RADIO_CAL_DETECT);
    for (u32 ch = 0; ch < CAL_AXES; ++ch) {
        radio_sweep_channel(cur, ch, 1000, 2000);
        radio_frame(&cur, UI_KEY_ENTER);
    }
    CHECK(radio_cal_step() == RADIO_CAL_REVIEW);
    CHECK(radio_cal_can_save());           // оси назначены, диапазоны не вырождены
    radio_focus_to(7, &cur);               // CANCEL
    radio_frame(&cur, UI_KEY_ENTER);

    // Reset закрывает гейт, удаляет файл профиля и возвращает AETR-mapping.
    radio_focus_to(2, &cur);               // RESET
    radio_frame(&cur, UI_KEY_ENTER);
    CHECK(!radio_cal_is_calibrated());
    CHECK(!drone_profile_current().radio_cal_valid);
    CHECK(radio_cal_current().min[CAL_ROLL] == CAL_RAW_MIN);
    CHECK(hid_axis_map().source_ch[0] == 0 && hid_axis_map().source_ch[1] == 1);
    StickCalibration none{};
    CHECK(!radio_cal_load(none));

    radio_cal_set_path(RADIO_CAL_DEFAULT_PATH);
    ui_clear_screens();
}

// A5-14: масштабирование координат мыши окно -> UI-пространство.
static void test_scale_input() {
    UiInput in = input(640, 360, false, false);
    ui_scale_input(in, 1280, 720, 512, 256);
    CHECK(std::fabs(in.mx - 256.0f) < 1e-4f);
    CHECK(std::fabs(in.my - 128.0f) < 1e-4f);

    // нулевой размер окна не ломает координаты
    UiInput in2 = input(10, 10, false, false);
    ui_scale_input(in2, 0, 0, 512, 256);
    CHECK(in2.mx == 10.0f && in2.my == 10.0f);
}

int main() {
    test_button();
    test_slider();
    test_toggle();
    test_draw_list_and_ids();
    test_screen_stack();
    test_screen_navigation();
    test_quit_item_and_title();
    test_screen_mouse_click();
    test_disabled();
    test_pid_tuning();
    test_radio_calibration();
    test_scale_input();
    if (failures) {
        std::printf("test_ui: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_ui: PASS\n");
    return 0;
}
