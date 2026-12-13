#pragma once
#include "core/types.h"
#include "fc/fc_api.h"
#include "platform/hid.h"

namespace fs {

// Immediate-mode UI: состояние на один кадр и draw list примитивов.
// UI ничего не знает про OpenGL: HUD (Agent 3) отрисовывает элементы списка.
// Координаты — пиксели окна, origin в левом верхнем углу (как у SDL-мыши).

// A5-14: клавиши навигации UI (edge-события кадра, см. UiInput::key).
enum UiKey : u8 {
    UI_KEY_NONE = 0,
    UI_KEY_UP,
    UI_KEY_DOWN,
    UI_KEY_LEFT,
    UI_KEY_RIGHT,
    UI_KEY_ENTER,
    UI_KEY_ESC,
    UI_KEY_TAB
};

// Ввод мыши и клавиш на кадр.
struct UiInput {
    f32 mx;       // позиция курсора
    f32 my;
    bool down;    // кнопка зажата
    bool clicked; // фронт нажатия в этом кадре
    f32 wheel;    // колесо за кадр (ядро не использует, для меню)
    u8 key;       // UiKey: нажатие клавиши в этом кадре (edge), иначе UI_KEY_NONE
};

// Примитив draw list.
enum UiItemKind : u8 {
    UI_ITEM_RECT = 0,
    UI_ITEM_TEXT = 1
};

struct UiDrawItem {
    u8 kind;           // UiItemKind
    u8 r, g, b, a;     // цвет
    f32 x, y, w, h;    // rect: прямоугольник; text: x,y позиция, w,h = 0
    const char* text;  // UI_ITEM_TEXT: строка для HUD-шрифта (живёт до ui_begin)
};

// A5-14: экраны UI. Стек ограничен UI_SCREEN_STACK_MAX.
enum UiScreen : u8 {
    UI_SCREEN_NONE = 0,
    UI_SCREEN_MAIN,
    UI_SCREEN_RADIO,
    UI_SCREEN_PID,
    UI_SCREEN_RATES
};

constexpr i32 UI_SCREEN_STACK_MAX = 8;

// Данные для экранов-каркасов: заполняет цикл (PID из fc_get_config,
// каналы из StickSample). nullptr-поля экран показывает как «нет данных».
struct UiContext {
    const FCConfig* fc;       // текущий конфиг FC
    const StickSample* stick; // живой сырой семпл пульта (8 каналов)
    const char* radio_name;   // имя HID-устройства (IHid::name) или nullptr
    bool radio_connected;
    bool armed;
    f32 vbat;
};

// Кадр: сбрасывает draw list и арену текста, запоминает ввод и размер экрана.
void ui_begin(UiInput in, i32 w, i32 h);
// Конец кадра: снимает захват при отпущенной кнопке. Draw list остаётся валиден
// до следующего ui_begin (HUD читает его после ui_end).
void ui_end();

// Виджеты. id должен быть стабильным между кадрами и ненулевым (см. ui_id).

// Панель: фон, рамка и заголовок. Пока не интерактивна.
void ui_panel(u32 id, f32 x, f32 y, f32 w, f32 h, const char* title);

// Кнопка: срабатывает на отпускании внутри. *pressed = нажата в этом кадре.
bool ui_button(u32 id, const char* label, f32 x, f32 y, f32 w, f32 h, bool* pressed);

// A5-14: кнопка с disabled-состоянием: не реагирует ни на мышь, ни на клавиатуру,
// рисуется приглушённо. Disabled-виджеты пропускаются при навигации фокуса.
bool ui_button_ex(u32 id, const char* label, f32 x, f32 y, f32 w, f32 h,
                  bool enabled, bool* pressed);

// Слайдер: захват по нажатию, значение тянется за мышью (в т.ч. за пределами),
// clamp в [min, max] и квантование по step (step <= 0 — без шага).
bool ui_slider(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
               f32 min, f32 max, f32 step);

// A5-14: слайдер с disabled-состоянием; в фокусе стрелки ←/→ меняют значение.
bool ui_slider_ex(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
                  f32 min, f32 max, f32 step, bool enabled);

// Чекбокс: клик по строке переключает значение (срабатывает на отпускании внутри).
bool ui_toggle(u32 id, const char* label, f32 x, f32 y, bool* value);

// Draw list последнего кадра.
const UiDrawItem* ui_draw_list();
i32 ui_draw_count();

// Хеш строки в стабильный ненулевой id (FNV-1a).
u32 ui_id(const char* s);

// A5-14: стек экранов. ui_push_screen кладёт экран поверх, ui_pop_screen
// снимает верхний (false, если стек пуст), ui_clear_screens закрывает всё.
void ui_push_screen(UiScreen screen);
bool ui_pop_screen();
void ui_clear_screens();
UiScreen ui_top_screen();
bool ui_has_screen();

// A5-14: фокус текущего экрана (индекс в порядке вызова виджетов).
i32 ui_focus();
// Прямоугольник виджета с фокусом из последнего кадра (для тестов/отладки).
bool ui_focus_rect(f32* x, f32* y, f32* w, f32* h);

// A5-14: рисует верхний экран стека (каркасы Main/Radio/PID/Rates).
// Вызывать между ui_begin/ui_end.
void ui_draw_screens(const UiContext& ctx);

// Запрошен выход из приложения (пункт QUIT главного экрана).
bool ui_quit_requested();

// A5-14: масштабирование координат мыши из пикселей окна в пространство UI
// (UI рисуется в HUD-текстуре фиксированного размера и растягивается на окно).
void ui_scale_input(UiInput& in, i32 win_w, i32 win_h, i32 ui_w, i32 ui_h);

} // namespace fs
