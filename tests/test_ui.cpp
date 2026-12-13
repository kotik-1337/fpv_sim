// A5-08: тест логики immediate-mode UI без рендера (hit-test, клик, слайдер, toggle).
#include "ui/ui.h"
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
    static i16 ch[8] = {1500, 1500, 1000, 1500, 1500, 1500, 1500, 1500};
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
    c.ch = ch;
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
    CHECK(ui_focus() == 4);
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

    for (i32 i = 0; i < 4; ++i) screen_frame(UI_KEY_DOWN);   // фокус на QUIT
    CHECK(ui_focus() == 4);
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
    test_scale_input();
    if (failures) {
        std::printf("test_ui: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_ui: PASS\n");
    return 0;
}
