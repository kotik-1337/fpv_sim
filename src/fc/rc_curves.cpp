/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/rc_curves.h"
#include "core/math.h"
#include <algorithm>

namespace fs {

f32 fc_rc_command(f32 raw, f32 expo, f32 center, f32 rate) {
    const f32 x = clampf(raw, -1.0f, 1.0f);
    const f32 sign = (x < 0.0f) ? -1.0f : 1.0f;
    f32 a = std::fabs(x);
    if (center > 0.0f && center < 1.0f)
        a = clampf((a - center) / (1.0f - center), 0.0f, 1.0f);
    const f32 e = clampf(expo, 0.0f, 1.0f);
    const f32 shaped = a * (1.0f - e) + a*a*a * e;
    return sign * shaped * rate;
}

f32 fc_actual_rate_dps(f32 raw, f32 center_dps, f32 max_dps, f32 expo) {
    const f32 x = clampf(raw, -1.0f, 1.0f);
    const f32 ax = std::fabs(x);
    const f32 e = clampf(expo, 0.0f, 1.0f);
    const f32 shaped = ax * (1.0f - e) + ax*ax*ax * e;
    const f32 center = std::max(0.0f, center_dps);
    const f32 extra = std::max(0.0f, max_dps - center);
    return (x >= 0.0f ? 1.0f : -1.0f) * (center * ax + extra * shaped);
}

} // namespace fs
