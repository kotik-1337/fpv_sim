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

int main() {
    test_button();
    test_slider();
    test_toggle();
    test_draw_list_and_ids();
    if (failures) {
        std::printf("test_ui: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_ui: PASS\n");
    return 0;
}
