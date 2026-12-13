#pragma once
#include "core/types.h"

namespace fs {

// A3-03 (§6.10): динамическое разрешение сцены.
//
// Масштаб рендера сцены 0.70…1.0 меняется по времени кадра:
//  - frame_ms заметно выше периода 60 Гц → scale -= RENDER_SCALE_STEP (min 0.70);
//  - frame_ms ниже периода на 2 мс непрерывно 2 с → scale += STEP (max 1.0);
//  - между порогами (±2 мс, мёртвая зона) масштаб не меняется.
// EMA времени кадра сглаживает шум, пауза после изменения и мёртвая зона дают
// гистерезис: у порога масштаб не дребезжит.
//
// Порог взят как период 60 Гц (16.7 мс), а не TARGET_FRAME_MS=14 из
// constants.h: 14 мс - бюджет рендера, при vsync 60 Гц время кадра всегда
// ~16.7 мс и сравнение с 14 мс навсегда опустило бы масштаб в минимум.
//
// Подъём при жёстком vsync не виден по времени кадра (оно всегда ~период),
// поэтому в мёртвой зоне раз в DYN_PROBE_WAIT_S делается проба: масштаб
// поднимается на шаг, и если за DYN_PROBE_GUARD_S кадр не ухудшился, шаг
// остаётся. Неудачная проба откатывается, а пауза до следующей удваивается
// (до DYN_PROBE_WAIT_MAX_S) → качество восстанавливается без дребезга.
constexpr f32 DYN_TARGET_MS      = 1000.0f / 60.0f;
constexpr f32 DYN_MARGIN_DOWN_MS = 1.0f;   // гистерезис на спуск (vsync-джиттер)
constexpr f32 DYN_MARGIN_MS      = 2.0f;   // §6.10: подъём после < TARGET-2
constexpr f32 DYN_EMA_TAU_S      = 0.35f;  // сглаживание времени кадра
constexpr f32 DYN_UP_DWELL_S     = 2.0f;   // §6.10: 2 с подряд ниже порога
constexpr f32 DYN_COOLDOWN_S     = 0.4f;   // пауза между изменениями
constexpr f32 DYN_WARMUP_S       = 0.5f;   // первые кадры (компиляция шейдеров)
constexpr f32 DYN_PROBE_WAIT_S   = 30.0f;  // выдержка до пробы подъёма
constexpr f32 DYN_PROBE_WAIT_MAX_S = 300.0f;
constexpr f32 DYN_PROBE_GUARD_S  = 2.0f;   // сколько ждать после пробы
constexpr u32 DYN_LEVELS         = 7;      // 0.70, 0.75 … 1.00

struct DynResState {
    f32 scale;       // текущий масштаб (кратен RENDER_SCALE_STEP)
    f32 ema_ms;      // сглаженное время кадра, мс
    f32 low_s;       // сколько подряд кадры быстрее порога, с
    f32 cooldown_s;  // пауза после последнего изменения, с
    f32 warmup_s;    // прогрев после старта, с
    f32 calm_s;      // время в мёртвой зоне с масштабом < 1, с
    f32 probe_wait_s;  // требуемая выдержка до следующей пробы, с
    f32 probe_guard_s; // > 0: проба идёт, ждём оценки, с
    f32 probe_from;    // масштаб до пробы (для отката)
    u32 changes;     // число изменений (для логов/тестов)
};

void dynres_init(DynResState& s);
// frame_ms - время кадра, dt_s - его длительность. Возвращает новый масштаб.
f32 dynres_update(DynResState& s, f32 frame_ms, f32 dt_s);

// Уровень FBO по масштабу: 0 = 0.70 … DYN_LEVELS-1 = 1.00.
u32 dynres_level(f32 scale);
f32 dynres_level_scale(u32 level);

// Фактически применённый рендером масштаб (для HUD и логов).
void dynres_set_applied(f32 scale);
f32 dynres_applied();

} // namespace fs
