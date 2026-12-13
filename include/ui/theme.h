#pragma once
#include "core/types.h"

namespace fs {

// A5-20: тема UI — палитра, метрики, масштабирование, измерение текста и
// layout-хелперы. Модуль без состояния виджетов: только константы и чистые
// функции. Agent 5 использует его в ui.cpp, экраны (Radio/PID/Rates) — для
// раскладки.
//
// Единицы. Базовые метрики заданы в пикселях HUD-canvas 512×256: там глиф
// шрифта HUD равен 5×7 px с шагом 6 px. Координаты ui.cpp — пиксели окна,
// поэтому метрики пересчитываются:
//   const f32 s = ui_scale_for(win_w, win_h);
//   const UiMetrics m = ui_metrics_scaled(s);

// RGBA-цвет (8 бит на канал) — те же поля, что у UiDrawItem.
struct UiColor { u8 r, g, b, a; };

// Палитра UI в стиле HUD: тёмно-синяя панель, голубые рамки и текст, жёлтый
// акцент, зелёный/красный статус. Согласована с render/hud.cpp и ui.cpp.
struct UiPalette {
    UiColor panel_bg;        // фон панели (полупрозрачный)
    UiColor panel_head;      // плашка заголовка панели
    UiColor border;          // рамка панели / активного виджета
    UiColor border_dim;      // рамка неактивного виджета
    UiColor text;            // основной текст
    UiColor text_dim;        // подписи и вторичный текст
    UiColor text_disabled;   // недоступный текст
    UiColor title;           // заголовок панели
    UiColor button;          // кнопка в покое
    UiColor button_hover;    // кнопка под курсором
    UiColor button_active;   // кнопка нажата
    UiColor button_disabled; // кнопка недоступна
    UiColor track;           // трек слайдера
    UiColor fill;            // заполненная часть слайдера
    UiColor knob;            // бегунок слайдера
    UiColor toggle_on;       // тумблер включён
    UiColor toggle_off;      // тумблер выключен
    UiColor success;         // зелёный статус (ARMED, OK)
    UiColor warn;            // жёлтый статус (внимание)
    UiColor danger;          // красный статус (DISARMED, ошибка)
    UiColor focus;           // обводка фокуса (клавиатурная навигация)
    UiColor overlay;         // затемнение под модальным окном
};

// Единственная палитра проекта (статические данные, без аллокаций).
const UiPalette& ui_palette();

// Шрифт HUD: глиф 5×7, шаг 6 px. Поддерживаются A-Z, 0-9 и - . : % + /;
// остальные символы (включая строчные буквы) рисуются пустыми — учитывать
// при составлении подписей.
constexpr i32 UI_GLYPH_W   = 5; // ширина глифа
constexpr i32 UI_GLYPH_H   = 7; // высота глифа
constexpr i32 UI_FONT_STEP = 6; // шаг между глифами по X (5 + 1)
constexpr i32 UI_LINE_H    = 9; // шаг строк текста (7 + 2)

// Базовое разрешение HUD-canvas и эталонное окно.
constexpr f32 UI_CANVAS_W = 512.0f;
constexpr f32 UI_CANVAS_H = 256.0f;
constexpr f32 UI_REF_W    = 1280.0f;
constexpr f32 UI_REF_H    = 720.0f;

// Границы масштаба, чтобы UI оставался читаемым и не становился гигантским.
constexpr f32 UI_SCALE_MIN = 0.5f;
constexpr f32 UI_SCALE_MAX = 4.0f;

// Масштаб из единиц canvas в пиксели окна w×h: равномерный, по min осей
// (w/512, h/256), с clamp в [UI_SCALE_MIN, UI_SCALE_MAX]. На 1280×720 даёт
// 2.5 — точное горизонтальное растяжение HUD-canvas 512→1280; на 512×256 — 1.
// Некорректный размер (<= 0) → 1.
f32 ui_scale_for(f32 w, f32 h);

// Метрики виджетов в единицах canvas (до масштабирования).
struct UiMetrics {
    f32 pad;            // внутренний отступ панели/виджета
    f32 gap;            // зазор между элементами
    f32 row_h;          // высота строки списка/таблицы
    f32 header_h;       // высота заголовка панели
    f32 button_h;       // высота кнопки
    f32 slider_h;       // высота слайдера вместе с подписью
    f32 slider_track_h; // высота трека слайдера
    f32 toggle_box;     // сторона квадрата тумблера
    f32 panel_w;        // ширина панели по умолчанию
    f32 knob_w;         // ширина бегунка слайдера
    f32 border;         // толщина рамки
    f32 radius;         // радиус скругления (0 — прямые углы в стиле HUD)
};

// Базовые метрики (масштаб 1, canvas 512×256).
const UiMetrics& ui_metrics();
// Те же метрики, умноженные на масштаб s (см. ui_scale_for).
UiMetrics ui_metrics_scaled(f32 s);
// Удобная связка: ui_metrics_scaled(ui_scale_for(w, h)).
UiMetrics ui_metrics_for(f32 w, f32 h);

// Ширина строки шрифтом HUD в единицах canvas: strlen(s) * UI_FONT_STEP.
// nullptr и пустая строка → 0. Строка трактуется побайтово (ASCII).
i32 ui_text_width(const char* s);

// Выравнивание текста внутри отрезка [x, x + w].
enum UiAlign : u8 {
    UI_ALIGN_LEFT   = 0,
    UI_ALIGN_CENTER = 1,
    UI_ALIGN_RIGHT  = 2
};

// X-координата начала текста шириной text_w при выравнивании align в [x, x+w].
f32 ui_align_x(f32 x, f32 w, i32 text_w, UiAlign align);

// Сколько символов строки влезает в max_w (в единицах canvas), без обрезки.
i32 ui_text_fit(const char* s, i32 max_w);

// Обрезка с ellipsis ("..."): пишет в out не более cap-1 символов + '\0'.
// Если строка влезает в max_w целиком — копируется как есть; иначе остаётся
// префикс и дописывается "...", если для них есть место (иначе out пустая).
// cap ограничивает буфер независимо от max_w. Возвращает strlen(out).
i32 ui_text_ellipsis(char* out, i32 cap, const char* s, i32 max_w);

// Прямоугольник UI (координаты вызывающего: canvas или окно).
struct UiRect { f32 x, y, w, h; };

// Вложенный прямоугольник (отступ внутрь со всех сторон; w/h не меньше 0).
UiRect ui_rect_inset(UiRect r, f32 pad);

// Точка внутри прямоугольника (как hit-test ui.cpp, но без состояния ввода).
bool ui_rect_contains(UiRect r, f32 px, f32 py);

// Ячейка index из count по горизонтали (строка) или вертикали (колонка)
// с зазором gap. index вне [0, count) → пустой прямоугольник в начале area.
UiRect ui_row_cell(UiRect area, i32 index, i32 count, f32 gap);
UiRect ui_col_cell(UiRect area, i32 index, i32 count, f32 gap);

// Ячейка сетки cols×rows (слева-вправо, сверху вниз), index = row*cols + col.
UiRect ui_grid_cell(UiRect area, i32 index, i32 cols, i32 rows, f32 gap_x, f32 gap_y);

// --- Вертикальный список с прокруткой ---
// Чистые функции: состояние (offset) хранит вызывающий экран.
// Строка i занимает row_h, между строками gap; stride = row_h + gap.

// Полная высота контента из count строк.
f32 ui_list_content_h(i32 count, f32 row_h, f32 gap);

// Максимальное смещение прокрутки (0, если контент влезает в окно).
f32 ui_scroll_max(f32 content_h, f32 view_h);

// Clamp смещения в [0, ui_scroll_max].
f32 ui_scroll_clamp(f32 offset, f32 content_h, f32 view_h);

// Прокрутка колесом: offset - wheel * step (колесо от себя/положительное
// листает вверх), затем clamp.
f32 ui_scroll_wheel(f32 offset, f32 wheel, f32 content_h, f32 view_h, f32 step);

// Минимально довести прокрутку, чтобы строка index была видна целиком;
// результат clamp в [0, ui_scroll_max(content_h, view_h)].
f32 ui_scroll_ensure(f32 offset, i32 index, f32 row_h, f32 gap,
                     f32 view_h, f32 content_h);

// Индекс первой строки, задевающей верх окна (для ленивой отрисовки).
i32 ui_list_first(f32 offset, f32 row_h, f32 gap);

// Сколько строк задевает окно высотой view_h при данном смещении.
i32 ui_list_visible(f32 view_h, f32 offset, f32 row_h, f32 gap);

// Прямоугольник i-й строки, обрезанный по окну view. *visible (может быть
// nullptr) = строка задела окно; невидимая строка → w/h = 0.
UiRect ui_list_item(UiRect view, f32 offset, f32 row_h, f32 gap, i32 index,
                    bool* visible);

// Индекс строки под точкой py (клик) или -1: вне окна, между строками,
// за пределами count.
i32 ui_list_hit(UiRect view, f32 offset, f32 row_h, f32 gap, f32 py, i32 count);

} // namespace fs
