#include "render/dynres.h"
#include "core/constants.h"
#include "core/math.h"

namespace fs {

namespace {
f32 g_applied = 1.0f;
}

void dynres_init(DynResState& s) {
    s.scale = 1.0f;
    s.ema_ms = DYN_TARGET_MS;
    s.low_s = 0.0f;
    s.cooldown_s = 0.0f;
    s.warmup_s = 0.0f;
    s.calm_s = 0.0f;
    s.probe_wait_s = DYN_PROBE_WAIT_S;
    s.probe_guard_s = 0.0f;
    s.probe_from = 1.0f;
    s.changes = 0;
}

f32 dynres_update(DynResState& s, f32 frame_ms, f32 dt_s) {
    if (!(frame_ms > 0.0f) || frame_ms != frame_ms) return s.scale;
    if (!(dt_s > 0.0f) || dt_s != dt_s) dt_s = 0.0f;
    if (dt_s > 0.25f) dt_s = 0.25f;

    // Первые кадры (компиляция шейдеров, загрузка текстур) не должны
    // навсегда опускать масштаб.
    if (s.warmup_s < DYN_WARMUP_S) {
        s.warmup_s += dt_s;
        return s.scale;
    }

    const f32 a = clampf(dt_s / (DYN_EMA_TAU_S + dt_s), 0.0f, 1.0f);
    s.ema_ms += (frame_ms - s.ema_ms) * a;
    s.cooldown_s = (s.cooldown_s > dt_s) ? s.cooldown_s - dt_s : 0.0f;

    // Идёт проба подъёма: обычные правила не трогают масштаб, пока не оценим.
    if (s.probe_guard_s > 0.0f) {
        s.low_s = 0.0f;
        s.probe_guard_s -= dt_s;
        if (s.probe_guard_s > 0.0f) return s.scale;
        if (s.ema_ms > DYN_TARGET_MS + DYN_MARGIN_DOWN_MS) {
            s.scale = s.probe_from;                 // проба не удалась: откат
            s.probe_wait_s = s.probe_wait_s * 2.0f < DYN_PROBE_WAIT_MAX_S
                ? s.probe_wait_s * 2.0f : DYN_PROBE_WAIT_MAX_S;
            s.cooldown_s = DYN_COOLDOWN_S;
            ++s.changes;
        } else {
            s.probe_wait_s = DYN_PROBE_WAIT_S;       // удалась: обычная выдержка
        }
        return s.scale;
    }

    if (s.ema_ms > DYN_TARGET_MS + DYN_MARGIN_DOWN_MS) {
        // Перегрузка: опускаем масштаб, но не ниже минимума.
        s.low_s = 0.0f;
        s.calm_s = 0.0f;
        if (s.cooldown_s <= 0.0f && s.scale > RENDER_SCALE_MIN) {
            s.scale = clampf(s.scale - RENDER_SCALE_STEP, RENDER_SCALE_MIN, 1.0f);
            s.cooldown_s = DYN_COOLDOWN_S;
            ++s.changes;
        }
    } else if (s.ema_ms < DYN_TARGET_MS - DYN_MARGIN_MS) {
        // Есть запас: поднимаем только после 2 с подряд (§6.10).
        s.calm_s = 0.0f;
        s.low_s += dt_s;
        if (s.low_s >= DYN_UP_DWELL_S && s.cooldown_s <= 0.0f && s.scale < 1.0f) {
            s.scale = clampf(s.scale + RENDER_SCALE_STEP, RENDER_SCALE_MIN, 1.0f);
            s.low_s = 0.0f;
            s.cooldown_s = DYN_COOLDOWN_S;
            ++s.changes;
        }
    } else {
        // Мёртвая зона: масштаб держится (гистерезис), но раз в probe_wait_s
        // пробуем поднять его на шаг (см. комментарий в dynres.h).
        s.low_s = 0.0f;
        if (s.scale < 1.0f && s.cooldown_s <= 0.0f && s.ema_ms < DYN_TARGET_MS + 0.5f) {
            // Проба только при явном запасе: у верхней границы мёртвой зоны
            // (загрузка чуть ниже порога) подъём качества только добавил бы
            // колебаний.
            s.calm_s += dt_s;
            if (s.calm_s >= s.probe_wait_s) {
                s.calm_s = 0.0f;
                s.probe_from = s.scale;
                s.scale = clampf(s.scale + RENDER_SCALE_STEP, RENDER_SCALE_MIN, 1.0f);
                s.probe_guard_s = DYN_PROBE_GUARD_S;
                ++s.changes;
            }
        }
    }
    return s.scale;
}

u32 dynres_level(f32 scale) {
    if (!(scale >= RENDER_SCALE_MIN)) scale = RENDER_SCALE_MIN;   // NaN → минимум
    if (scale > 1.0f) scale = 1.0f;
    u32 l = static_cast<u32>((scale - RENDER_SCALE_MIN) / RENDER_SCALE_STEP + 0.5f);
    if (l >= DYN_LEVELS) l = DYN_LEVELS - 1;
    return l;
}

f32 dynres_level_scale(u32 level) {
    if (level >= DYN_LEVELS) level = DYN_LEVELS - 1;
    return RENDER_SCALE_MIN + static_cast<f32>(level) * RENDER_SCALE_STEP;
}

void dynres_set_applied(f32 scale) {
    g_applied = (!(scale >= RENDER_SCALE_MIN)) ? RENDER_SCALE_MIN
                                              : clampf(scale, RENDER_SCALE_MIN, 1.0f);
}
f32 dynres_applied() { return g_applied; }

} // namespace fs
