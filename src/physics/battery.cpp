#include "physics/battery.h"
#include "core/constants.h"
#include "core/math.h"
#include "physics/params.h"

namespace fs {

f32 battery_ocv(f32 soc) {
    const f32 s = clampf(soc, 0.0f, 1.0f);
    // Таблица BATT_OCV идёт от SOC=1.0 (4.20 В) к SOC=0.0 (3.30 В).
    const f32 idx = (1.0f - s) * static_cast<f32>(9);
    const u32 i = static_cast<u32>(idx);
    if (i >= 9) return BATT_OCV[9];
    return lerp(BATT_OCV[i], BATT_OCV[i+1], idx - static_cast<f32>(i));
}

void battery_init(BatteryState& b) {
    const PhysicsParams& P = physics_params();
    b.soc = 1.0f;
    b.vpol = 0.0f;
    b.vbat = static_cast<f32>(P.cells) * battery_ocv(b.soc);
}

f32 battery_step(BatteryState& b, f32 current, f32 dt) {
    const PhysicsParams& P = physics_params();
    // Кулонометрия: запас в кулонах = CAP_AH * 3600
    const f32 dq = current * dt / (P.cap_ah * 3600.0f);
    b.soc = clampf(b.soc - dq, 0.0f, 1.0f);

    // Поляризационное звено: τ = R1*C1
    b.vpol += ((current * P.r1) - b.vpol) / (P.r1 * P.c1) * dt;

    const f32 ocv_pack = static_cast<f32>(P.cells) * battery_ocv(b.soc);
    b.vbat = ocv_pack - current * P.r0 - b.vpol;
    if (b.vbat < 0.0f) b.vbat = 0.0f;
    return b.vbat;
}

} // namespace fs
