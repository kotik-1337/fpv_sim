#include "ui/ui.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui/radio.h"
#include "audio/synth.h"
#include "core/constants.h"
#include "core/math.h"
#include "fc/fc_config.h"
#include "sim/autotune.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>

namespace fs {

namespace {

constexpr i32 MAX_ITEMS  = 512; // ёмкость draw list
constexpr i32 TEXT_SLOTS = 64;  // арена форматированных строк
constexpr i32 TEXT_LEN   = 64;  // хватает на длинные строки (LIVE P/I/D/FF)
constexpr i32 MAX_FOCUS  = 64;  // ёмкость фокус-порядка кадра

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
constexpr Col COL_TEXT_OFF   = {90, 100, 110, 255};
constexpr Col COL_BTN        = {30, 55, 75, 230};
constexpr Col COL_BTN_HOT    = {45, 85, 115, 240};
constexpr Col COL_BTN_DOWN   = {70, 130, 170, 255};
constexpr Col COL_BTN_EDGE   = {60, 110, 140, 255};
constexpr Col COL_BTN_OFF    = {28, 34, 40, 220};
constexpr Col COL_EDGE_OFF   = {55, 62, 70, 255};
constexpr Col COL_TRACK      = {20, 35, 48, 255};
constexpr Col COL_TRACK_EDGE = {50, 90, 115, 255};
constexpr Col COL_FILL       = {60, 160, 210, 255};
constexpr Col COL_KNOB       = {255, 210, 60, 255};
constexpr Col COL_ON         = {80, 200, 120, 255};
constexpr Col COL_OFF        = {55, 65, 75, 255};
constexpr Col COL_FOCUS      = {255, 210, 60, 255};

// UiRect берём из ui/theme.h (тот же {x, y, w, h}) — без дублирования типа.

struct UiState {
    UiInput in;
    i32 w, h;
    u32 hot;    // виджет под курсором в этом кадре
    u32 active; // захваченный виджет (0 — нет)
    UiDrawItem items[MAX_ITEMS];
    i32 count;
    char text[TEXT_SLOTS][TEXT_LEN];
    i32 text_n;

    // A5-14: фокус и стек экранов.
    i32 order;                  // индекс следующего виджета в фокус-порядке
    i32 focus;                  // индекс виджета с фокусом
    i32 focus_count;            // число виджетов в прошлом кадре
    bool focus_enabled[MAX_FOCUS];
    UiRect focus_rect[MAX_FOCUS];
    i8 pending_nav;             // отложенная навигация: фокус-порядок кадра ещё неизвестен
    UiScreen screens[UI_SCREEN_STACK_MAX];
    i32 screen_n;
    bool quit;                  // запрошен выход из приложения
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

// A5-14: регистрация виджета в фокус-порядке кадра.
i32 focus_register(bool enabled, f32 x, f32 y, f32 w, f32 h) {
    const i32 idx = g_ui.order++;
    if (idx < MAX_FOCUS) {
        g_ui.focus_enabled[idx] = enabled;
        g_ui.focus_rect[idx] = UiRect{x, y, w, h};
    }
    return idx;
}

// Фокус на виджете: только включённые виджеты получают подсветку и Enter.
bool focus_is(i32 idx, bool enabled) {
    return enabled && idx == g_ui.focus;
}

// Сдвиг фокуса на следующий включённый виджет по кругу (использует
// фокус-порядок прошлого кадра: навигация обрабатывается до отрисовки).
void focus_move(i32 dir) {
    const i32 n = g_ui.focus_count;
    if (n <= 0) return;
    i32 f = g_ui.focus;
    for (i32 k = 0; k < n; ++k) {
        f = (f + dir + n) % n;
        if (f < MAX_FOCUS && g_ui.focus_enabled[f]) { g_ui.focus = f; return; }
    }
}

void focus_outline(f32 x, f32 y, f32 w, f32 h) {
    rect_outline(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, COL_FOCUS);
}

// Экран рисуется панелью по центру доступного пространства.
struct PanelBox { f32 x, y, w, h; f32 row; };

PanelBox screen_panel(f32 w, f32 h, const char* title) {
    PanelBox b;
    b.w = w; b.h = h;
    b.x = (static_cast<f32>(g_ui.w) - w) * 0.5f;
    b.y = (static_cast<f32>(g_ui.h) - h) * 0.5f;
    if (b.x < 4.0f) b.x = 4.0f;
    if (b.y < 4.0f) b.y = 4.0f;
    ui_panel(ui_id(title), b.x, b.y, w, h, title);
    b.row = b.y + 20.0f;
    return b;
}

constexpr f32 ROW_H   = 18.0f;  // высота пункта меню
constexpr f32 ROW_GAP = 4.0f;   // зазор между пунктами

void screen_back_button(const PanelBox& b, u32 id) {
    bool pressed = false;
    // Кнопка BACK прижата к низу панели.
    ui_button_ex(id, "BACK", b.x + 10.0f, b.y + b.h - ROW_H - 8.0f, b.w - 20.0f,
                 ROW_H, true, &pressed);
    if (pressed) ui_pop_screen();
}

// --- A5-12: состояние экрана PID Tuning --------------------------------------
// Слайдеры хранят значения в «конфигураторских» единицах Betaflight, а FCConfig
// внутри FC живёт в своём масштабе BF (BF_*_SCALE в core/constants.h). FF в
// конфиге уже умножен на BF_FF_CONFIG_SCALE = 0.01 (src/fc/fc_config.cpp),
// поэтому для него UI-масштаб = BF_FF_SCALE * 0.01.
constexpr f32 PID_FF_UI_SCALE = BF_FF_SCALE * 0.01f;

constexpr i32 PID_TERMS = 4;  // P, I, D, FF
constexpr i32 PID_AXES  = 3;  // ROL, PIT, YAW

// A8-10: допустимые диапазоны конфигуратора (P 0..150, I 0..150, D 0..100, FF 0..200).
constexpr f32 PID_UI_MAX[PID_TERMS] = {150.0f, 150.0f, 100.0f, 200.0f};

// Подписи статические: draw list держит указатели до следующего ui_begin.
const char* const PID_LABELS[PID_TERMS][PID_AXES] = {
    {"P ROL", "P PIT", "P YAW"},
    {"I ROL", "I PIT", "I YAW"},
    {"D ROL", "D PIT", "D YAW"},
    {"FF ROL", "FF PIT", "FF YAW"},
};

f32 pid_ui_scale(i32 term) {
    switch (term) {
    case 0:  return BF_PTERM_SCALE;
    case 1:  return BF_ITERM_SCALE;
    case 2:  return BF_DTERM_SCALE;
    default: return PID_FF_UI_SCALE;
    }
}

f32 pid_cfg_get(const FCConfig& c, i32 term, i32 axis) {
    switch (term) {
    case 0:  return c.p[axis];
    case 1:  return c.i[axis];
    case 2:  return c.d[axis];
    default: return c.f[axis];
    }
}

void pid_cfg_set(FCConfig& c, i32 term, i32 axis, f32 raw) {
    switch (term) {
    case 0:  c.p[axis] = raw; break;
    case 1:  c.i[axis] = raw; break;
    case 2:  c.d[axis] = raw; break;
    default: c.f[axis] = raw; break;
    }
}

// Значение конфига в единицах конфигуратора, округлённое для HUD-строки.
i32 pid_ui_value(const FCConfig& c, i32 term, i32 axis) {
    const f32 v = pid_cfg_get(c, term, axis) / pid_ui_scale(term);
    return static_cast<i32>(v + (v >= 0.0f ? 0.5f : -0.5f));
}

struct PidEditState {
    f32 v[PID_TERMS][PID_AXES];  // значения слайдеров, единицы конфигуратора
    bool dirty;                 // есть неприменённые правки
    char status[40];            // строка статуса под кнопками
};
PidEditState g_pid_edit;

void pid_edit_load(const FCConfig& cfg) {
    for (i32 t = 0; t < PID_TERMS; ++t)
        for (i32 a = 0; a < PID_AXES; ++a)
            g_pid_edit.v[t][a] = pid_cfg_get(cfg, t, a) / pid_ui_scale(t);
}

// Вход/выход с экрана: следующая отрисовка перечитает значения из FC.
void pid_edit_session_reset() {
    g_pid_edit.dirty = false;
    g_pid_edit.status[0] = '\0';
}

} // namespace

void ui_begin(UiInput in, i32 w, i32 h) {
    g_ui.in = in;
    g_ui.w = w > 0 ? w : 0;
    g_ui.h = h > 0 ? h : 0;
    g_ui.hot = 0;
    g_ui.count = 0;
    g_ui.text_n = 0;
    g_ui.order = 0;
    g_ui.quit = false;

    // Навигация по фокус-порядку прошлого кадра (виджеты текущего ещё не вызваны).
    // Если порядка ещё нет (первый кадр после открытия), событие откладывается до ui_end.
    if (g_ui.focus >= g_ui.focus_count)
        g_ui.focus = g_ui.focus_count > 0 ? g_ui.focus_count - 1 : 0;
    if (g_ui.in.key == UI_KEY_UP || g_ui.in.key == UI_KEY_DOWN) {
        const i32 dir = g_ui.in.key == UI_KEY_DOWN ? 1 : -1;
        if (g_ui.focus_count > 0) focus_move(dir);
        else g_ui.pending_nav = static_cast<i8>(dir);
    }

    // Esc закрывает верхний экран; виджеты этого кадра событие уже не видят.
    if (g_ui.in.key == UI_KEY_ESC && g_ui.screen_n > 0) {
        ui_pop_screen();
        g_ui.in.key = UI_KEY_NONE;
    }
}

void ui_end() {
    // Если кнопку отпустили, а виджет в этом кадре не вызвался — снимаем захват.
    if (!g_ui.in.down) g_ui.active = 0;
    g_ui.hot = 0;

    g_ui.focus_count = g_ui.order < MAX_FOCUS ? g_ui.order : MAX_FOCUS;
    if (g_ui.focus >= g_ui.focus_count)
        g_ui.focus = g_ui.focus_count > 0 ? g_ui.focus_count - 1 : 0;
    // Отложенная навигация: фокус-порядок этого кадра уже известен.
    if (g_ui.pending_nav != 0) {
        if (g_ui.focus_count > 0) focus_move(g_ui.pending_nav);
        g_ui.pending_nav = 0;
    }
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

bool ui_button_ex(u32 id, const char* label, f32 x, f32 y, f32 w, f32 h,
                  bool enabled, bool* pressed) {
    if (pressed) *pressed = false;
    const i32 idx = focus_register(enabled, x, y, w, h);
    const bool hovered = enabled && hit_rect(x, y, w, h);
    if (hovered) { g_ui.hot = id; g_ui.focus = idx; }
    const bool focused = focus_is(idx, enabled);

    bool fired = enabled && click_release(id, hovered);
    if (focused && g_ui.in.key == UI_KEY_ENTER) fired = true;
    if (fired && pressed) *pressed = true;

    Col bg = COL_BTN;
    if (!enabled)            bg = COL_BTN_OFF;
    else if (fired || held(id)) bg = COL_BTN_DOWN;
    else if (hovered || focused) bg = COL_BTN_HOT;
    push_rect(x, y, w, h, bg);
    rect_outline(x, y, w, h,
                 !enabled ? COL_EDGE_OFF : (hovered || focused) ? COL_PANEL_EDGE : COL_BTN_EDGE);
    if (label) {
        const f32 tw = static_cast<f32>(text_w(label));
        push_text(x + (w - tw) * 0.5f, y + (h - 7.0f) * 0.5f, label,
                  enabled ? COL_TEXT : COL_TEXT_OFF);
    }
    if (focused) focus_outline(x, y, w, h);
    return fired;
}

bool ui_button(u32 id, const char* label, f32 x, f32 y, f32 w, f32 h, bool* pressed) {
    return ui_button_ex(id, label, x, y, w, h, true, pressed);
}

bool ui_slider_ex(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
                  f32 min, f32 max, f32 step, bool enabled) {
    if (!value || max <= min || w <= 0.0f) return false;

    const f32 track_y = y + LABEL_H + 2.0f;
    const f32 zone_h  = LABEL_H + TRACK_H + 4.0f;
    const i32 idx = focus_register(enabled, x, y, w, zone_h);
    const bool hovered = enabled && hit_rect(x, y, w, zone_h);
    if (hovered) { g_ui.hot = id; g_ui.focus = idx; }
    const bool focused = focus_is(idx, enabled);

    if (hovered && g_ui.in.clicked && g_ui.active == 0) g_ui.active = id;

    bool changed = false;
    if (enabled && g_ui.active == id) {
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
    } else if (!enabled && g_ui.active == id) {
        g_ui.active = 0;   // виджет выключили во время захвата
    }

    // Клавиатура: ←/→ меняют значение, когда слайдер в фокусе.
    if (focused && (g_ui.in.key == UI_KEY_LEFT || g_ui.in.key == UI_KEY_RIGHT)) {
        const f32 d = step > 0.0f ? step : (max - min) * 0.05f;
        const f32 v = clampf(*value + (g_ui.in.key == UI_KEY_RIGHT ? d : -d), min, max);
        if (v != *value) { *value = v; changed = true; }
    }

    const f32 t = clampf((*value - min) / (max - min), 0.0f, 1.0f);
    push_rect(x, track_y, w, TRACK_H, COL_TRACK);
    push_rect(x, track_y, w * t, TRACK_H, enabled ? COL_FILL : COL_OFF);
    push_rect(x + w * t - 1.0f, track_y - 2.0f, 3.0f, TRACK_H + 4.0f,
              enabled ? COL_KNOB : COL_EDGE_OFF);
    rect_outline(x, track_y, w, TRACK_H,
                 focused ? COL_FOCUS : hovered ? COL_PANEL_EDGE : COL_TRACK_EDGE);
    if (label) push_text(x, y, label, enabled ? COL_TEXT_DIM : COL_TEXT_OFF);
    push_text(x + w - 24.0f, y, fmt_text(step < 1.0f ? "%.2f" : "%.0f", *value),
              enabled ? COL_TEXT : COL_TEXT_OFF);
    if (focused) focus_outline(x, y, w, zone_h);
    return changed;
}

bool ui_slider(u32 id, const char* label, f32 x, f32 y, f32 w, f32* value,
               f32 min, f32 max, f32 step) {
    return ui_slider_ex(id, label, x, y, w, value, min, max, step, true);
}

bool ui_toggle(u32 id, const char* label, f32 x, f32 y, bool* value) {
    if (!value) return false;
    const f32 w = TOGGLE_BOX + (label ? static_cast<f32>(text_w(label)) + 6.0f : 0.0f);
    const i32 idx = focus_register(true, x, y, w, TOGGLE_BOX);
    const bool hovered = hit_rect(x, y, w, TOGGLE_BOX);
    if (hovered) { g_ui.hot = id; g_ui.focus = idx; }
    const bool focused = focus_is(idx, true);

    bool fired = click_release(id, hovered);
    if (focused && g_ui.in.key == UI_KEY_ENTER) fired = true;
    if (fired) *value = !*value;

    push_rect(x, y, TOGGLE_BOX, TOGGLE_BOX, *value ? COL_ON : COL_OFF);
    rect_outline(x, y, TOGGLE_BOX, TOGGLE_BOX,
                 hovered || focused ? COL_PANEL_EDGE : COL_TRACK_EDGE);
    if (*value) push_rect(x + 4.0f, y + 4.0f, TOGGLE_BOX - 8.0f, TOGGLE_BOX - 8.0f, COL_TEXT);
    if (label) push_text(x + TOGGLE_BOX + 6.0f, y + 4.0f, label, COL_TEXT);
    if (focused) focus_outline(x, y, w, TOGGLE_BOX);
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

void ui_push_screen(UiScreen screen) {
    if (g_ui.screen_n < UI_SCREEN_STACK_MAX) {
        g_ui.screens[g_ui.screen_n++] = screen;
        g_ui.focus = 0;
        g_ui.focus_count = 0;
        g_ui.pending_nav = 0;
        pid_edit_session_reset();
    }
}

bool ui_pop_screen() {
    if (g_ui.screen_n <= 0) return false;
    --g_ui.screen_n;
    g_ui.focus = 0;
    g_ui.focus_count = 0;
    g_ui.pending_nav = 0;
    pid_edit_session_reset();
    return true;
}

void ui_clear_screens() {
    if (g_ui.screen_n <= 0) return;
    g_ui.screen_n = 0;
    g_ui.focus = 0;
    g_ui.focus_count = 0;
    g_ui.pending_nav = 0;
    pid_edit_session_reset();
}

UiScreen ui_top_screen() {
    return g_ui.screen_n > 0 ? g_ui.screens[g_ui.screen_n - 1] : UI_SCREEN_NONE;
}

bool ui_has_screen() { return g_ui.screen_n > 0; }
i32 ui_focus() { return g_ui.focus; }

bool ui_focus_rect(f32* x, f32* y, f32* w, f32* h) {
    if (g_ui.focus < 0 || g_ui.focus >= g_ui.focus_count || g_ui.focus >= MAX_FOCUS)
        return false;
    const UiRect& r = g_ui.focus_rect[g_ui.focus];
    if (x) *x = r.x;
    if (y) *y = r.y;
    if (w) *w = r.w;
    if (h) *h = r.h;
    return true;
}

bool ui_quit_requested() { return g_ui.quit; }

void ui_scale_input(UiInput& in, i32 win_w, i32 win_h, i32 ui_w, i32 ui_h) {
    if (win_w <= 0 || win_h <= 0 || ui_w <= 0 || ui_h <= 0) return;
    in.mx *= static_cast<f32>(ui_w) / static_cast<f32>(win_w);
    in.my *= static_cast<f32>(ui_h) / static_cast<f32>(win_h);
}

// --- Экраны-каркасы (A5-14) ---------------------------------------------------

// Раскладка ведётся в координатах UI-пространства (HUD-canvas 512x256).
// Шрифт HUD поддерживает только заглавные латинские буквы, цифры и -.:%+/,
// поэтому подписи пишутся без строчных и без символов вне этого набора.

namespace {

void screen_main() {
    const PanelBox b = screen_panel(220.0f, 160.0f, "ACE FPV");
    // A5-23: звук ворот переключается по кругу NONE -> SWOOSH -> PING.
    const char* sfx = fmt_text("GATE SOUND: %s", audio_gate_sfx_name(audio_gate_sfx()));
    const char* items[] = {"CONTINUE", "RADIO", "PID TUNING", "RATES", sfx, "QUIT"};
    for (i32 i = 0; i < 6; ++i) {
        bool pressed = false;
        // У строки звука стабильный id: подпись меняется, фокус - нет.
        const u32 id = (i == 4) ? ui_id("GATE SOUND") : ui_id(items[i]);
        ui_button(id, items[i], b.x + 10.0f,
                  b.row + static_cast<f32>(i) * (ROW_H + ROW_GAP),
                  b.w - 20.0f, ROW_H, &pressed);
        if (!pressed) continue;
        switch (i) {
        case 0: ui_pop_screen(); break;
        case 1: ui_push_screen(UI_SCREEN_RADIO); break;
        case 2: ui_push_screen(UI_SCREEN_PID); break;
        case 3: ui_push_screen(UI_SCREEN_RATES); break;
        case 4: audio_set_gate_sfx((audio_gate_sfx() + 1u) % GATE_SFX_COUNT); break;
        default: g_ui.quit = true; break;
        }
    }
}

// --- A5-25/A5-32: экран Radio и мастер калибровки пульта -------------------

// HUD-шрифт знает только заглавные: имя HID приводим к верхнему регистру.
void radio_upper(char* dst, i32 cap, const char* src) {
    if (!dst || cap <= 0) return;
    i32 n = 0;
    if (src) {
        for (; src[n] && n < cap - 1; ++n) {
            char c = src[n];
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            dst[n] = c;
        }
    }
    dst[n] = '\0';
}

void radio_progress(f32 x, f32 y, f32 w, f32 t, Col fill) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    push_rect(x, y, w, 8.0f, COL_TRACK);
    push_rect(x, y, w * t, 8.0f, fill);
    rect_outline(x, y, w, 8.0f, COL_TRACK_EDGE);
}

const char* axis_name(u32 a) {
    static const char* const n[CAL_AXES] = {"ROL", "PIT", "THR", "YAW"};
    return a < CAL_AXES ? n[a] : "?";
}

const char* axis_full_name(u32 a) {
    static const char* const n[CAL_AXES] = {"ROLL", "PITCH", "THROTTLE", "YAW"};
    return a < CAL_AXES ? n[a] : "?";
}

// A5-32: подсказка действия для оси (Mode 2, порядок мастера YAW/THR/ROL/PIT).
const char* detect_prompt(u32 axis) {
    switch (axis) {
    case CAL_YAW:      return "MOVE LEFT STICK LEFT-RIGHT";
    case CAL_THROTTLE: return "MOVE LEFT STICK UP-DOWN";
    case CAL_ROLL:     return "MOVE RIGHT STICK LEFT-RIGHT";
    case CAL_PITCH:    return "MOVE RIGHT STICK UP-DOWN";
    default:           return "MOVE STICK";
    }
}

// Тип канала для панели: тумблеры и кнопки не оси.
const char* channel_kind_name(CalChannelKind k) {
    switch (k) {
    case CAL_CH_PROPORTIONAL: return "PROP";
    case CAL_CH_2POS:
    case CAL_CH_3POS:
    case CAL_CH_NPOS:         return "SWITCH";
    case CAL_CH_MOMENTARY:    return "MOMENT";
    case CAL_CH_STATIC:       return "-";
    default:                  return "?";
    }
}

// Компактная строка панели каналов: CHn value type (CH9+ - кнопки).
void radio_channel_line(f32 x, f32 y, u32 ch) {
    const i32 raw = static_cast<i32>(radio_cal_channel_value(ch));
    const char* type = ch < CAL_CHANNELS
                           ? channel_kind_name(radio_cal_channel_kind(ch))
                           : "BTN";
    const bool sw = ch < CAL_CHANNELS && radio_cal_channel_is_switch(ch);
    push_text(x, y, fmt_text("CH%u %4d %s", static_cast<unsigned>(ch + 1), raw, type),
              sw ? COL_KNOB : COL_TEXT_DIM);
}

// Строка шага RANGE: канал, живая полоса хода и тип.
void radio_range_row(f32 x, f32 y, f32 w, u32 ch) {
    const bool sw = radio_cal_channel_is_switch(ch);
    push_text(x, y, fmt_text("CH%u", static_cast<unsigned>(ch + 1)), COL_TEXT_DIM);
    const f32 bx = x + 24.0f;
    const f32 bw = w - 24.0f - 76.0f;
    radio_progress(bx, y, bw, radio_cal_range_progress(ch), sw ? COL_OFF : COL_FILL);
    push_text(x + w - 70.0f, y, fmt_text("%4d", static_cast<int>(radio_cal_channel_value(ch))),
              COL_TEXT);
    push_text(x + w - 34.0f, y, sw ? "SW" : "AXIS", sw ? COL_KNOB : COL_TEXT_DIM);
}

void screen_radio_wizard(const UiContext& ctx) {
    (void)ctx;
    const RadioCalStep step = radio_cal_step();
    const char* title = step == RADIO_CAL_RANGE  ? "CALIBRATE 1/3 RANGE"
                      : step == RADIO_CAL_DETECT ? "CALIBRATE 2/3 DETECT"
                                                : "CALIBRATE 3/3 REVIEW";
    const PanelBox b = screen_panel(480.0f, 216.0f, title);
    const f32 x = b.x + 10.0f, w = b.w - 20.0f;
    const f32 btn_y = b.y + b.h - ROW_H - 8.0f;

    bool save = false, reset_btn = false, cancel = false;

    // Шаг 1: покрутить стики, все 16 каналов, тумблеры не оси. Без таймаута:
    // Enter = закончить; неполный ход допустим (A5-35).
    if (step == RADIO_CAL_RANGE) {
        push_text(x, b.row, radio_cal_status(), COL_TEXT);
        for (u32 ch = 0; ch < CAL_CHANNELS; ++ch)
            radio_range_row(x, b.row + 12.0f + static_cast<f32>(ch) * 13.0f, w, ch);
        push_text(x, b.row + 12.0f + static_cast<f32>(CAL_CHANNELS) * 13.0f + 2.0f,
                  "MOVE ALL STICKS - ENTER TO FINISH", COL_TEXT_OFF);
        const f32 bw = (w - 5.0f) * 0.5f;
        bool finish = false;
        ui_button(ui_id("CAL RANGE OK"), "FINISH", x, btn_y, bw, ROW_H, &finish);
        ui_button(ui_id("CAL CANCEL"), "CANCEL", x + bw + 5.0f, btn_y, bw, ROW_H, &cancel);
        if (finish) radio_cal_range_finish();
        if (cancel) radio_cal_cancel();
        return;
    }

    // Шаг 2: автодетект по одной оси. NEXT фиксирует найденный канал, RETRY
    // начинает шаг заново, SKIP пропускает ось. Без таймаута.
    if (step == RADIO_CAL_DETECT) {
        const u32 axis = radio_cal_detect_axis();
        push_text(x, b.row, radio_cal_status(), COL_TEXT);
        push_text(x, b.row + 12.0f, detect_prompt(axis), COL_TEXT);
        push_text(x, b.row + 24.0f,
                  fmt_text("TARGET %s STEP %u/4", axis_full_name(axis),
                           static_cast<unsigned>(radio_cal_detect_step_no())),
                  COL_TEXT_DIM);

        const u8 st = radio_cal_detect_status();
        const u32 ch = radio_cal_detect_channel();
        const char* line = "NO DATA";
        Col col = COL_TEXT_DIM;
        if (st == CAL_DETECT_FOUND) {
            line = fmt_text("DETECTED CH%u %s %s", static_cast<unsigned>(ch + 1),
                            axis_full_name(axis),
                            radio_cal_detect_inverted() ? "INVERTED" : "DIR +");
            col = COL_ON;
        } else if (st == CAL_DETECT_CONFLICT) {
            line = fmt_text("CONFLICT CH%u - RETRY OR SKIP", static_cast<unsigned>(ch + 1));
            col = COL_KNOB;
        } else if (st == CAL_DETECT_RETRY) {
            line = "NO MOVEMENT - MOVE THE STICK";
            col = COL_KNOB;
        }
        push_text(x, b.row + 38.0f, line, col);

        for (u32 c = 0; c < CAL_CHANNELS; ++c) {
            const f32 cx = x + static_cast<f32>(c % 2) * (w * 0.5f);
            const f32 cy = b.row + 54.0f + static_cast<f32>(c / 2) * 10.0f;
            push_text(cx, cy, fmt_text("CH%u %4d", static_cast<unsigned>(c + 1),
                                      static_cast<int>(radio_cal_channel_value(c))),
                      COL_TEXT_DIM);
        }
        push_text(x, b.row + 98.0f, "NO TIMEOUT - REPEAT UNTIL FOUND", COL_TEXT_OFF);

        const f32 bw = (w - 3.0f * 4.0f) / 4.0f;
        bool next = false, retry = false, skip = false;
        ui_button_ex(ui_id("CAL NEXT"), "NEXT", x, btn_y, bw, ROW_H,
                     st == CAL_DETECT_FOUND, &next);
        ui_button(ui_id("CAL RETRY"), "RETRY", x + bw + 4.0f, btn_y, bw, ROW_H, &retry);
        ui_button(ui_id("CAL SKIP"), "SKIP", x + 2.0f * (bw + 4.0f), btn_y, bw, ROW_H, &skip);
        ui_button(ui_id("CAL CANCEL"), "CANCEL", x + 3.0f * (bw + 4.0f), btn_y, bw, ROW_H,
                  &cancel);
        if (next) radio_cal_detect_next();
        if (retry) radio_cal_detect_retry();
        if (skip) radio_cal_detect_skip();
        if (cancel) radio_cal_cancel();
        return;
    }

    // Шаг 3 REVIEW: таблица осей (канал из детекта), инверсия по осям и общий
    // deadband. SAVE активен при назначенных 4 осях и невырожденных диапазонах
    // (неполный ход не блокирует, A5-35).
    const StickCalibration& d = radio_cal_draft();
    static const char* const inv_ids[CAL_AXES] = {"INV ROL", "INV PIT", "INV THR", "INV YAW"};
    for (u32 a = 0; a < CAL_AXES; ++a) {
        const f32 y = b.row + 10.0f + static_cast<f32>(a) * 17.0f;
        const u32 ch = radio_cal_axis_channel(a);
        const char* chs = ch < CAL_CHANNELS ? fmt_text("%u", static_cast<unsigned>(ch + 1))
                                           : "--";
        push_text(x, y + 3.0f,
                  fmt_text("%s CH%s MIN%4d C%4d MAX%4d", axis_name(a), chs,
                           static_cast<int>(d.min[a]), static_cast<int>(d.center[a]),
                           static_cast<int>(d.max[a])),
                  COL_TEXT);
        bool inv = radio_cal_inverted(a);
        if (ui_toggle(ui_id(inv_ids[a]), nullptr, x + w - TOGGLE_BOX, y, &inv))
            radio_cal_set_invert(a, inv);
    }

    f32 db = radio_cal_deadband();
    if (ui_slider(ui_id("RADIO DEADBAND"), "DEADBAND US", x, b.row + 80.0f, w, &db,
                  0.0f, 200.0f, 5.0f))
        radio_cal_set_deadband(db);

    push_text(x, b.row + 108.0f, radio_cal_status(), COL_TEXT_DIM);

    const f32 bw = (w - 2.0f * 5.0f) / 3.0f;
    ui_button_ex(ui_id("CAL SAVE"), "SAVE", x, btn_y, bw, ROW_H, radio_cal_can_save(), &save);
    ui_button_ex(ui_id("CAL RESET"), "RESET", x + bw + 5.0f, btn_y, bw, ROW_H, true, &reset_btn);
    ui_button_ex(ui_id("CAL CANCEL"), "CANCEL", x + 2.0f * (bw + 5.0f), btn_y, bw, ROW_H,
                 true, &cancel);
    if (save) radio_cal_draft_commit();
    if (reset_btn) radio_cal_draft_reset();
    if (cancel) radio_cal_cancel();
}

void screen_radio(const UiContext& ctx) {
    // Мастер захватывает живой семпл раз в кадр; панель каналов классифицируется
    // и вне мастера (feed работает в любом шаге).
    if (ctx.stick) radio_cal_feed(*ctx.stick);
    if (radio_cal_step() != RADIO_CAL_IDLE) {
        screen_radio_wizard(ctx);
        return;
    }

    const PanelBox b = screen_panel(480.0f, 216.0f, "RADIO");
    const f32 x = b.x + 10.0f, w = b.w - 20.0f;
    const bool connected = ctx.radio_connected;
    const bool ok = radio_cal_is_calibrated();

    char dev[40];
    radio_upper(dev, sizeof(dev), ctx.radio_name ? ctx.radio_name : "NO RADIO");
    push_text(x, b.row, dev, connected ? COL_TEXT : COL_TEXT_OFF);
    const char* link = connected ? "CONNECTED" : "OFFLINE";
    push_text(x + w - static_cast<f32>(text_w(link)), b.row, link,
              connected ? COL_ON : COL_OFF);

    push_text(x, b.row + 9.0f, ok ? "CAL: OK" : "CAL: NOT CALIBRATED",
              ok ? COL_ON : COL_KNOB);
    const char* in_state = !connected ? "INPUT: N/A"
                          : ok        ? "INPUT: LIVE"
                                      : "INPUT: BLOCKED";
    push_text(x + w - static_cast<f32>(text_w(in_state)), b.row + 9.0f, in_state,
              connected && ok ? COL_ON : COL_TEXT_OFF);

    // A5-32: все 16 каналов с типом. CH5+ (тумблеры/кнопки) не участвуют в осях.
    for (u32 i = 0; i < 16; ++i) {
        const f32 cx = x + static_cast<f32>(i / 8) * (w * 0.5f);
        const f32 cy = b.row + 20.0f + static_cast<f32>(i % 8) * 10.0f;
        radio_channel_line(cx, cy, i);
    }
    push_text(x, b.row + 102.0f, "CH5+ SWITCHES ARE NOT AXES", COL_TEXT_OFF);

    const f32 bw = (w - 2.0f * 5.0f) / 3.0f;
    const f32 row_y = b.y + b.h - ROW_H - 8.0f - ROW_H - 4.0f;
    bool cal_btn = false, save = false, reset_btn = false, back = false;
    ui_button_ex(ui_id("RADIO CALIBRATE"), "CALIBRATE", x, row_y, bw, ROW_H,
                 connected, &cal_btn);
    ui_button_ex(ui_id("RADIO SAVE"), "SAVE", x + bw + 5.0f, row_y, bw, ROW_H, true, &save);
    ui_button_ex(ui_id("RADIO RESET"), "RESET", x + 2.0f * (bw + 5.0f), row_y, bw, ROW_H,
                 true, &reset_btn);
    ui_button(ui_id("RADIO BACK"), "BACK", x, b.y + b.h - ROW_H - 8.0f, w, ROW_H, &back);

    if (cal_btn) radio_cal_start();
    if (save) radio_cal_commit(radio_cal_current());
    if (reset_btn) radio_cal_clear();
    if (back) ui_pop_screen();
}

void screen_pid(const UiContext& ctx) {
    const PanelBox b = screen_panel(480.0f, 216.0f, "PID TUNING");
    FCConfig cfg = ctx.fc ? *ctx.fc : fc_config_default();
    // Пока нет неприменённых правок, слайдеры следуют за живым конфигом FC
    // (обратная связь после Apply/Autotune/F4).
    if (!g_pid_edit.dirty) pid_edit_load(cfg);

    const UiMetrics m = ui_metrics_for(static_cast<f32>(g_ui.w), static_cast<f32>(g_ui.h));

    // Применённые значения (реально в FC) в единицах конфигуратора.
    push_text(b.x + 10.0f, b.row,
              fmt_text("LIVE P%d/%d/%d I%d/%d/%d D%d/%d/%d F%d/%d/%d",
                       pid_ui_value(cfg, 0, 0), pid_ui_value(cfg, 0, 1), pid_ui_value(cfg, 0, 2),
                       pid_ui_value(cfg, 1, 0), pid_ui_value(cfg, 1, 1), pid_ui_value(cfg, 1, 2),
                       pid_ui_value(cfg, 2, 0), pid_ui_value(cfg, 2, 1), pid_ui_value(cfg, 2, 2),
                       pid_ui_value(cfg, 3, 0), pid_ui_value(cfg, 3, 1), pid_ui_value(cfg, 3, 2)),
              COL_TEXT_DIM);

    // Сетка 3×4: строки — термы P/I/D/FF, колонки — оси ROL/PIT/YAW.
    const f32 row_stride = m.slider_h + 10.0f;   // зона слайдера 22 + зазор
    const UiRect grid{b.x + 10.0f, b.row + 12.0f, b.w - 20.0f, row_stride * 4.0f};
    for (i32 t = 0; t < PID_TERMS; ++t) {
        for (i32 a = 0; a < PID_AXES; ++a) {
            const UiRect cell = ui_grid_cell(grid, t * PID_AXES + a, PID_AXES, PID_TERMS,
                                             5.0f, 0.0f);
            if (ui_slider_ex(ui_id(PID_LABELS[t][a]), PID_LABELS[t][a], cell.x, cell.y,
                             cell.w, &g_pid_edit.v[t][a], 0.0f, PID_UI_MAX[t], 1.0f, true))
                g_pid_edit.dirty = true;
        }
    }

    const f32 btn_w = (b.w - 20.0f - 2.0f * 5.0f) / 3.0f;
    const f32 by = grid.y + row_stride * 4.0f + 2.0f;
    bool apply = false, reset = false, tune = false;
    // APPLY всегда активна: no-op при неизменённых значениях решает diff внутри,
    // а disabled-состояние ломало бы фокус-порядок на кадр после RESET.
    ui_button_ex(ui_id("PID APPLY"), "APPLY", b.x + 10.0f, by, btn_w, ROW_H,
                 true, &apply);
    ui_button_ex(ui_id("PID RESET"), "RESET", b.x + 10.0f + btn_w + 5.0f, by, btn_w,
                 ROW_H, true, &reset);
    ui_button_ex(ui_id("PID AUTOTUNE"), "AUTOTUNE", b.x + 10.0f + 2.0f * (btn_w + 5.0f),
                 by, btn_w, ROW_H, true, &tune);

    if (apply) {
        // Применяем к живому конфигу (не к кадровому снимку), чтобы не затереть
        // изменения FC за кадр. fc_set_pid переинициализирует PID (A2-10 не готов).
        FCConfig c;
        fc_get_config(&c);
        bool diff = false;
        for (i32 t = 0; t < PID_TERMS; ++t)
            for (i32 a = 0; a < PID_AXES; ++a) {
                const f32 raw = g_pid_edit.v[t][a] * pid_ui_scale(t);
                if (pid_cfg_get(c, t, a) != raw) {
                    pid_cfg_set(c, t, a, raw);
                    diff = true;
                }
            }
        if (diff) fc_set_pid(&c);
        g_pid_edit.dirty = false;
        text_format(g_pid_edit.status, sizeof(g_pid_edit.status),
                    diff ? "APPLIED" : "NO CHANGE");
    }
    if (reset) {
        // Только слайдеры: в FC ничего не пишем до APPLY.
        pid_edit_load(fc_config_default());
        g_pid_edit.dirty = true;
        text_format(g_pid_edit.status, sizeof(g_pid_edit.status), "DEFAULTS LOADED");
    }
    if (tune) {
        // То же действие, что F4: twitch-поиск и fc_set_pid внутри.
        const AutoTuneResult r = autotune_run();
        g_pid_edit.dirty = false;   // слайдеры перечитают результат из FC
        text_format(g_pid_edit.status, sizeof(g_pid_edit.status),
                    r.ok ? "AUTOTUNE OK" : "AUTOTUNE FAIL");
    }

    const char* status = g_pid_edit.status[0]
                             ? g_pid_edit.status
                             : (g_pid_edit.dirty ? "EDITED - PRESS APPLY" : "LIVE VALUES");
    push_text(b.x + 10.0f, by + ROW_H + 4.0f, status,
              g_pid_edit.dirty ? COL_KNOB : COL_TEXT_DIM);

    screen_back_button(b, ui_id("PID BACK"));
}

void screen_rates(const UiContext& ctx) {
    const PanelBox b = screen_panel(300.0f, 130.0f, "RATES");
    FCConfig cfg{};
    if (ctx.fc) cfg = *ctx.fc;
    push_text(b.x + 10.0f, b.row, "RATES UI A5-13", COL_TEXT);
    push_text(b.x + 10.0f, b.row + 10.0f,
              fmt_text("RATE %.0f %.0f %.0f", static_cast<double>(cfg.rates[0]),
                       static_cast<double>(cfg.rates[1]),
                       static_cast<double>(cfg.rates[2])), COL_TEXT_DIM);
    push_text(b.x + 10.0f, b.row + 20.0f,
              fmt_text("CURVE %.2f %.2f %.2f", static_cast<double>(cfg.rc_expo[0]),
                       static_cast<double>(cfg.rc_expo[1]),
                       static_cast<double>(cfg.rc_expo[2])), COL_TEXT_DIM);
    push_text(b.x + 10.0f, b.row + 30.0f,
              fmt_text("CENTER %.2f %.2f %.2f", static_cast<double>(cfg.rc_center[0]),
                       static_cast<double>(cfg.rc_center[1]),
                       static_cast<double>(cfg.rc_center[2])), COL_TEXT_DIM);
    screen_back_button(b, ui_id("RATES BACK"));
}

} // namespace

void ui_draw_screens(const UiContext& ctx) {
    switch (ui_top_screen()) {
    case UI_SCREEN_MAIN:  screen_main(); break;
    case UI_SCREEN_RADIO: screen_radio(ctx); break;
    case UI_SCREEN_PID:   screen_pid(ctx); break;
    case UI_SCREEN_RATES: screen_rates(ctx); break;
    default: break;
    }
}

} // namespace fs
