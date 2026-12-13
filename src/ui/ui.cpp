#include "ui/ui.h"
#include "core/math.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>

namespace fs {

namespace {

constexpr i32 MAX_ITEMS  = 512; // ёмкость draw list
constexpr i32 TEXT_SLOTS = 64;  // арена форматированных строк
constexpr i32 TEXT_LEN   = 32;

constexpr f32 LABEL_H   = 10.0f; // строка подписи слайдера
constexpr f32 TRACK_H   = 8.0f;  // высота трека слайдера
constexpr f32 TOGGLE_BOX = 14.0f;

// Палитра HUD-виджетов (RGBA).
struct Col { u8 r, g, b, a; };
constexpr Col COL_PANEL_BG    = {10, 18, 28, 205};
constexpr Col COL_PANEL_HEAD  = {22, 42, 58, 230};
constexpr Col COL_PANEL_EDGE  = {70, 150, 190, 255};
constexpr Col COL_TITLE      = {170, 235, 255, 255};
constexpr Col COL_TEXT       = {215, 240, 255, 255};
constexpr Col COL_TEXT_DIM   = {120, 200, 230, 255};
constexpr Col COL_BTN        = {30, 55, 75, 230};
constexpr Col COL_BTN_HOT    = {45, 85, 115, 240};
constexpr Col COL_BTN_DOWN   = {70, 130, 170, 255};
constexpr Col COL_BTN_EDGE   = {60, 110, 140, 255};
constexpr Col COL_TRACK      = {20, 35, 48, 255};
constexpr Col COL_TRACK_EDGE = {50, 90, 115, 255};
constexpr Col COL_FILL       = {60, 160, 210, 255};
constexpr Col COL_KNOB       = {255, 210, 60, 255};
constexpr Col COL_ON         = {80, 200, 120, 255};
constexpr Col COL_OFF        = {55, 65, 75, 255};

struct UiState {
    UiInput in;
    i32 w, h;
    u32 hot;    // виджет под курсором в этом кадре
    u32 active; // захваченный виджет (0 — нет)
    UiDrawItem items[MAX_ITEMS];
    i32 count;
    char text[TEXT_SLOTS][TEXT_LEN];
    i32 text_n;
};

UiState g_ui;

bool hit_rect(f32 x, f32 y, f32 w, f32 h) {
    const f32 mx = g_ui.in.mx, my = g_ui.in.my;
    if (mx < 0.0f || my < 0.0f || mx >= static_cast<f32>(g_ui.w) ||
        my >= static_cast<f32>(g_ui.h)) return false;
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

void push_rect(f32 x, f32 y, f32 w, f32 h, Col c) {
    if (g_ui.count >= MAX_ITEMS || w <= 0.0f || h <= 0.0f) return;
    UiDrawItem& it = g_ui.items[g_ui.count++];
    it.kind = UI_ITEM_RECT;
    it.r = c.r; it.g = c.g; it.b = c.b; it.a = c.a;
    it.x = x; it.y = y; it.w = w; it.h = h;
    it.text = nullptr;
}

void push_text(f32 x, f32 y, const char* s, Col c) {
    if (!s || !*s || g_ui.count >= MAX_ITEMS) return;
    UiDrawItem& it = g_ui.items[g_ui.count++];
    it.kind = UI_ITEM_TEXT;
    it.r = c.r; it.g = c.g; it.b = c.b; it.a = c.a;
    it.x = x; it.y = y; it.w = 0.0f; it.h = 0.0f;
    it.text = s;
}

void rect_outline(f32 x, f32 y, f32 w, f32 h, Col c) {
    push_rect(x, y, w, 1.0f, c);
    push_rect(x, y + h - 1.0f, w, 1.0f, c);
    push_rect(x, y, 1.0f, h, c);
    push_rect(x + w - 1.0f, y, 1.0f, h, c);
}

// Ширина строки шрифтом HUD: глиф 5 px + 1 px шаг.
i32 text_w(const char* s) {
    return s ? static_cast<i32>(std::strlen(s)) * 6 : 0;
}

// Форматирование в арену кадра: строки живут до следующего ui_begin.
const char* fmt_text(const char* fmt, ...) {
    if (g_ui.text_n >= TEXT_SLOTS) return "";
    char* dst = g_ui.text[g_ui.text_n++];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(dst, TEXT_LEN, fmt, ap);
    va_end(ap);
    return dst;
}

// Общая логика кнопки/тумблера: захват по нажатию, срабатывание на отпускании
// строго внутри. Возвращает true в кадр срабатывания.
bool click_release(u32 id, bool hovered) {
    if (hovered && g_ui.in.clicked && g_ui.active == 0) g_ui.active = id;
    bool fired = false;
    if (g_ui.active == id && !g_ui.in.down) {
        fired = hovered;
        g_ui.active = 0;
    }
    return fired;
}

bool held(u32 id) {
    return g_ui.active == id && g_ui.in.down;
}

} // namespace

void ui_begin(UiInput in, i32 w, i32 h) {
    g_ui.in = in;
    g_ui.w = w > 0 ? w : 0;
    g_ui.h = h > 0 ? h : 0;
    g_ui.hot = 0;
    g_ui.count = 0;
    g_ui.text_n = 0;
}

void ui_end() {
    // Если кнопку отпустили, а виджет в этом кадре не вызвался — снимаем захват.
    if (!g_ui.in.down) g_ui.active = 0;
    g_ui.hot = 0;
}

void ui_panel(u32 id, f32 x, f32 y, f32 w, f32 h, const char* title) {
    (void)id; // панель пока не интерактивна
    push_rect(x, y, w, h, COL_PANEL_BG);
    if (title) {
        push_rect(x + 1.0f, y + 1.0f, w - 2.0f, 14.0f, COL_PANEL_HEAD);
        push_text(x + 5.0f, y + 4.0f, title, COL_TITLE);
    }
    rect_outline(x, y, w, h, COL_PANEL_EDGE);
}

bool ui_button(u32 id, const char* label, f32 x, f32 y, f32 w, f32 h, bool* pressed) {
    if (pressed) *pressed = false;
    const bool hovered = hit_rect(x, y, w, h);
    if (hovered) g_ui.hot = id;

    const bool fired = click_release(id, hovered);
    if (fired && pressed) *pressed = true;

    const Col bg = (fired || held(id)) ? COL_BTN_DOWN : hovered ? COL_BTN_HOT : COL_BTN;
    push_rect(x, y, w, h, bg);
    rect_outline(x, y, w, h, hovered ? COL_PANEL_EDGE : COL_BTN_EDGE);
    if (label) {
        const f32 tw = static_cast<f32>(text_w(label));
        push_text(x + (w - tw) * 0.5f, y + (h - 7.0f) * 0.5f, label, COL_TEXT);
    }
    return fired;
}

bool ui_slider(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
               f32 min, f32 max, f32 step) {
    if (!value || max <= min || w <= 0.0f) return false;

    const f32 track_y = y + LABEL_H + 2.0f;
    const f32 zone_h  = LABEL_H + TRACK_H + 4.0f;
    const bool hovered = hit_rect(x, y, w, zone_h);
    if (hovered) g_ui.hot = id;

    if (hovered && g_ui.in.clicked && g_ui.active == 0) g_ui.active = id;

    bool changed = false;
    if (g_ui.active == id) {
        if (g_ui.in.down) {
            // Захват: значение следует за мышью даже за пределами виджета.
            const f32 t = clampf((g_ui.in.mx - x) / w, 0.0f, 1.0f);
            f32 v = min + t * (max - min);
            if (step > 0.0f) v = min + std::floor((v - min) / step + 0.5f) * step;
            v = clampf(v, min, max);
            if (v != *value) { *value = v; changed = true; }
        } else {
            // Отпускание где угодно: захват снимается, значение остаётся последним.
            g_ui.active = 0;
        }
    }

    const f32 t = clampf((*value - min) / (max - min), 0.0f, 1.0f);
    push_rect(x, track_y, w, TRACK_H, COL_TRACK);
    push_rect(x, track_y, w * t, TRACK_H, COL_FILL);
    push_rect(x + w * t - 1.0f, track_y - 2.0f, 3.0f, TRACK_H + 4.0f, COL_KNOB);
    rect_outline(x, track_y, w, TRACK_H, hovered ? COL_PANEL_EDGE : COL_TRACK_EDGE);
    if (label) push_text(x, y, label, COL_TEXT_DIM);
    push_text(x + w - 24.0f, y, fmt_text(step < 1.0f ? "%.2f" : "%.0f", *value), COL_TEXT);
    return changed;
}

bool ui_toggle(u32 id, const char* label, f32 x, f32 y, bool* value) {
    if (!value) return false;
    const f32 w = TOGGLE_BOX + (label ? static_cast<f32>(text_w(label)) + 6.0f : 0.0f);
    const bool hovered = hit_rect(x, y, w, TOGGLE_BOX);
    if (hovered) g_ui.hot = id;

    const bool fired = click_release(id, hovered);
    if (fired) *value = !*value;

    push_rect(x, y, TOGGLE_BOX, TOGGLE_BOX, *value ? COL_ON : COL_OFF);
    rect_outline(x, y, TOGGLE_BOX, TOGGLE_BOX, hovered ? COL_PANEL_EDGE : COL_TRACK_EDGE);
    if (*value) push_rect(x + 4.0f, y + 4.0f, TOGGLE_BOX - 8.0f, TOGGLE_BOX - 8.0f, COL_TEXT);
    if (label) push_text(x + TOGGLE_BOX + 6.0f, y + 4.0f, label, COL_TEXT);
    return fired;
}

const UiDrawItem* ui_draw_list() { return g_ui.items; }
i32 ui_draw_count() { return g_ui.count; }

u32 ui_id(const char* s) {
    u32 h = 2166136261u; // FNV-1a offset basis
    if (s)
        for (const char* p = s; *p; ++p) { h ^= static_cast<u8>(*p); h *= 16777619u; }
    return h ? h : 1u; // 0 зарезервирован под «нет виджета»
}

} // namespace fs
