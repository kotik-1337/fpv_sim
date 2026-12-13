#pragma once
#include "core/types.h"

namespace fs {

// Immediate-mode UI: состояние на один кадр и draw list примитивов.
// UI ничего не знает про OpenGL: HUD (Agent 3) отрисовывает элементы списка.
// Координаты — пиксели окна, origin в левом верхнем углу (как у SDL-мыши).

// Ввод мыши на кадр.
struct UiInput {
    f32 mx;       // позиция курсора
    f32 my;
    bool down;    // кнопка зажата
    bool clicked; // фронт нажатия в этом кадре
    f32 wheel;    // колесо за кадр (ядро не использует, для меню)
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

// Слайдер: захват по нажатию, значение тянется за мышью (в т.ч. за пределами),
// clamp в [min, max] и квантование по step (step <= 0 — без шага).
bool ui_slider(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
               f32 min, f32 max, f32 step);

// Чекбокс: клик по строке переключает значение (срабатывает на отпускании внутри).
bool ui_toggle(u32 id, const char* label, f32 x, f32 y, bool* value);

// Draw list последнего кадра.
const UiDrawItem* ui_draw_list();
i32 ui_draw_count();

// Хеш строки в стабильный ненулевой id (FNV-1a).
u32 ui_id(const char* s);

} // namespace fs
