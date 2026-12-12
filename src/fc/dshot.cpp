/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/dshot.h"
#include "core/math.h"

namespace fs {

f32 fc_dshot_clamp(f32 value) {
    if (value < 0.01f) return 0.0f;   // минимальный «мертвый» газ DShot
    return clampf(value, 0.0f, 1.0f);
}

} // namespace fs
