#include "ui/theme.h"
#include <cmath>
#include <cstring>

namespace fs {

namespace {

// Палитра в стиле HUD (значения согласованы с render/hud.cpp и ui.cpp).
const UiPalette g_palette = {
    {10, 18, 28, 205},    // panel_bg
    {22, 42, 58, 230},    // panel_head
    {70, 150, 190, 255},  // border
    {50, 90, 115, 255},   // border_dim
    {215, 240, 255, 255}, // text
    {120, 200, 230, 255}, // text_dim
    {90, 110, 125, 255},  // text_disabled
    {170, 235, 255, 255}, // title
    {30, 55, 75, 230},    // button
    {45, 85, 115, 240},   // button_hover
    {70, 130, 170, 255},  // button_active
    {35, 42, 48, 200},    // button_disabled
    {20, 35, 48, 255},    // track
    {60, 160, 210, 255},  // fill
    {255, 210, 60, 255},  // knob
    {80, 200, 120, 255},  // toggle_on
    {55, 65, 75, 255},    // toggle_off
    {80, 200, 120, 255},  // success
    {255, 210, 60, 255},  // warn
    {230, 80, 80, 255},   // danger
    {255, 210, 60, 255},  // focus
    {0, 0, 0, 140}        // overlay
};

// Базовые метрики в единицах canvas 512×256 (s = 1).
const UiMetrics g_metrics = {
    3.0f,   // pad
    3.0f,   // gap
    12.0f,  // row_h
    11.0f,  // header_h
    13.0f,  // button_h
    18.0f,  // slider_h
    6.0f,   // slider_track_h
    9.0f,   // toggle_box
    200.0f, // panel_w
    3.0f,   // knob_w
    1.0f,   // border
    0.0f    // radius (HUD-стиль — прямые углы)
};

// Зазор не бывает отрицательным: отрицательный ломает раскладку.
f32 gap_or_zero(f32 gap) { return gap > 0.0f ? gap : 0.0f; }

// Общая ячейка для строки/колонки: размер count ячеек с зазорами gap.
f32 cell_size(f32 total, i32 count, f32 gap) {
    const f32 s = (total - gap * static_cast<f32>(count - 1)) / static_cast<f32>(count);
    return s > 0.0f ? s : 0.0f;
}

} // namespace

const UiPalette& ui_palette() { return g_palette; }

f32 ui_scale_for(f32 w, f32 h) {
    if (!(w > 0.0f) || !(h > 0.0f)) return 1.0f; // NaN/0/отрицательное — базовый масштаб
    f32 s = w / UI_CANVAS_W;
    const f32 sy = h / UI_CANVAS_H;
    if (sy < s) s = sy; // равномерно по меньшей оси
    if (s < UI_SCALE_MIN) s = UI_SCALE_MIN;
    else if (s > UI_SCALE_MAX) s = UI_SCALE_MAX;
    return s;
}

const UiMetrics& ui_metrics() { return g_metrics; }

UiMetrics ui_metrics_scaled(f32 s) {
    UiMetrics m = g_metrics;
    m.pad *= s;
    m.gap *= s;
    m.row_h *= s;
    m.header_h *= s;
    m.button_h *= s;
    m.slider_h *= s;
    m.slider_track_h *= s;
    m.toggle_box *= s;
    m.panel_w *= s;
    m.knob_w *= s;
    m.border *= s;
    m.radius *= s;
    return m;
}

UiMetrics ui_metrics_for(f32 w, f32 h) {
    return ui_metrics_scaled(ui_scale_for(w, h));
}

i32 ui_text_width(const char* s) {
    return s ? static_cast<i32>(std::strlen(s)) * UI_FONT_STEP : 0;
}

f32 ui_align_x(f32 x, f32 w, i32 text_w, UiAlign align) {
    const f32 tw = static_cast<f32>(text_w);
    switch (align) {
        case UI_ALIGN_CENTER: return x + (w - tw) * 0.5f;
        case UI_ALIGN_RIGHT:  return x + w - tw;
        case UI_ALIGN_LEFT:
        default:             return x;
    }
}

i32 ui_text_fit(const char* s, i32 max_w) {
    if (!s || max_w <= 0) return 0;
    const i32 n = static_cast<i32>(std::strlen(s));
    const i32 fits = max_w / UI_FONT_STEP;
    return n < fits ? n : fits;
}

i32 ui_text_ellipsis(char* out, i32 cap, const char* s, i32 max_w) {
    if (!out || cap <= 0) return 0;
    out[0] = '\0';
    if (!s) return 0;

    const i32 len = static_cast<i32>(std::strlen(s));
    const i32 fit = ui_text_fit(s, max_w);
    const bool truncated = fit < len;
    i32 n = truncated ? (fit >= 3 ? fit - 3 : 0) : len; // 3 символа под "..."
    if (n > cap - 1) n = cap - 1; // буфер теснее ширины

    std::memcpy(out, s, static_cast<size_t>(n));
    if (truncated && fit >= 3 && n + 3 <= cap - 1) {
        out[n++] = '.';
        out[n++] = '.';
        out[n++] = '.';
    }
    out[n] = '\0';
    return n;
}

UiRect ui_rect_inset(UiRect r, f32 pad) {
    UiRect o;
    o.x = r.x + pad;
    o.y = r.y + pad;
    o.w = r.w - pad * 2.0f;
    o.h = r.h - pad * 2.0f;
    if (o.w < 0.0f) o.w = 0.0f;
    if (o.h < 0.0f) o.h = 0.0f;
    return o;
}

bool ui_rect_contains(UiRect r, f32 px, f32 py) {
    return px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h;
}

UiRect ui_row_cell(UiRect area, i32 index, i32 count, f32 gap) {
    if (count <= 0 || index < 0 || index >= count)
        return UiRect{area.x, area.y, 0.0f, 0.0f};
    gap = gap_or_zero(gap);
    const f32 w = cell_size(area.w, count, gap);
    return UiRect{area.x + static_cast<f32>(index) * (w + gap), area.y, w, area.h};
}

UiRect ui_col_cell(UiRect area, i32 index, i32 count, f32 gap) {
    if (count <= 0 || index < 0 || index >= count)
        return UiRect{area.x, area.y, 0.0f, 0.0f};
    gap = gap_or_zero(gap);
    const f32 h = cell_size(area.h, count, gap);
    return UiRect{area.x, area.y + static_cast<f32>(index) * (h + gap), area.w, h};
}

UiRect ui_grid_cell(UiRect area, i32 index, i32 cols, i32 rows, f32 gap_x, f32 gap_y) {
    if (cols <= 0 || rows <= 0 || index < 0 || index >= cols * rows)
        return UiRect{area.x, area.y, 0.0f, 0.0f};
    gap_x = gap_or_zero(gap_x);
    gap_y = gap_or_zero(gap_y);
    const f32 w = cell_size(area.w, cols, gap_x);
    const f32 h = cell_size(area.h, rows, gap_y);
    const i32 col = index % cols;
    const i32 row = index / cols;
    return UiRect{area.x + static_cast<f32>(col) * (w + gap_x),
                  area.y + static_cast<f32>(row) * (h + gap_y), w, h};
}

f32 ui_list_content_h(i32 count, f32 row_h, f32 gap) {
    if (count <= 0 || row_h <= 0.0f) return 0.0f;
    gap = gap_or_zero(gap);
    return static_cast<f32>(count) * row_h + static_cast<f32>(count - 1) * gap;
}

f32 ui_scroll_max(f32 content_h, f32 view_h) {
    const f32 m = content_h - view_h;
    return m > 0.0f ? m : 0.0f;
}

f32 ui_scroll_clamp(f32 offset, f32 content_h, f32 view_h) {
    if (!(offset > 0.0f)) return 0.0f; // NaN и отрицательное → 0
    const f32 m = ui_scroll_max(content_h, view_h);
    return offset > m ? m : offset;
}

f32 ui_scroll_wheel(f32 offset, f32 wheel, f32 content_h, f32 view_h, f32 step) {
    if (step < 0.0f) step = 0.0f;
    // Колесо «от себя» (положительное) листает вверх — offset уменьшается.
    return ui_scroll_clamp(offset - wheel * step, content_h, view_h);
}

f32 ui_scroll_ensure(f32 offset, i32 index, f32 row_h, f32 gap,
                     f32 view_h, f32 content_h) {
    if (index < 0 || row_h <= 0.0f) return ui_scroll_clamp(offset, content_h, view_h);
    gap = gap_or_zero(gap);
    const f32 stride = row_h + gap;
    const f32 top = static_cast<f32>(index) * stride;
    const f32 bottom = top + row_h;
    if (top < offset) offset = top;                      // строка выше окна
    else if (bottom > offset + view_h) offset = bottom - view_h; // ниже окна
    return ui_scroll_clamp(offset, content_h, view_h);
}

i32 ui_list_first(f32 offset, f32 row_h, f32 gap) {
    if (row_h <= 0.0f || !(offset > 0.0f)) return 0;
    gap = gap_or_zero(gap);
    return static_cast<i32>(offset / (row_h + gap));
}

i32 ui_list_visible(f32 view_h, f32 offset, f32 row_h, f32 gap) {
    if (view_h <= 0.0f || row_h <= 0.0f) return 0;
    if (!(offset > 0.0f)) offset = 0.0f;
    gap = gap_or_zero(gap);
    const f32 stride = row_h + gap;
    const i32 first = ui_list_first(offset, row_h, gap);
    // Первая невидимая строка: ceil((offset + view_h) / stride).
    const i32 end = static_cast<i32>(std::ceil((offset + view_h) / stride));
    const i32 n = end - first;
    return n > 0 ? n : 0;
}

UiRect ui_list_item(UiRect view, f32 offset, f32 row_h, f32 gap, i32 index,
                    bool* visible) {
    if (visible) *visible = false;
    if (index < 0 || row_h <= 0.0f) return UiRect{view.x, view.y, 0.0f, 0.0f};

    gap = gap_or_zero(gap);
    const f32 stride = row_h + gap;
    const f32 top = view.y + static_cast<f32>(index) * stride - offset;
    const f32 bottom = top + row_h;
    const f32 vy0 = view.y;
    const f32 vy1 = view.y + view.h;

    if (view.h <= 0.0f || bottom <= vy0 || top >= vy1)
        return UiRect{view.x, top, 0.0f, 0.0f};

    if (visible) *visible = true;
    const f32 y0 = top < vy0 ? vy0 : top;
    const f32 y1 = bottom > vy1 ? vy1 : bottom;
    return UiRect{view.x, y0, view.w, y1 - y0};
}

i32 ui_list_hit(UiRect view, f32 offset, f32 row_h, f32 gap, f32 py, i32 count) {
    if (row_h <= 0.0f || count <= 0 || py < view.y || py >= view.y + view.h) return -1;
    gap = gap_or_zero(gap);
    const f32 stride = row_h + gap;
    const f32 local = py - view.y + (offset > 0.0f ? offset : 0.0f);
    const i32 index = static_cast<i32>(local / stride);
    if (index < 0 || index >= count) return -1;
    if (local - static_cast<f32>(index) * stride > row_h) return -1; // попали в зазор
    return index;
}

} // namespace fs
