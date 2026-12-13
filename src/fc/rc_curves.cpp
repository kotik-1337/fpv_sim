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
    // BF 4.5.1 rc.c applyActualRates(): expof = |x| * (x^5 * expo + x * (1 - expo));
    // rate = x * center + max(0, max - center) * expof.
    const f32 x = clampf(raw, -1.0f, 1.0f);
    const f32 ax = std::fabs(x);
    const f32 e = clampf(expo, 0.0f, 1.0f);
    const f32 center = std::max(0.0f, center_dps);
    const f32 movement = std::max(0.0f, max_dps - center);
    const f32 x2 = x * x;
    const f32 x5 = x2 * x2 * x;  // power5(x) — нечётная, знак сохраняется
    const f32 expof = ax * (x5 * e + x * (1.0f - e));
    return x * center + movement * expof;
}

} // namespace fs
