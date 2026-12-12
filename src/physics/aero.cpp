#include "physics/aero.h"
#include "core/constants.h"
#include "core/math.h"

namespace fs {

namespace {
const f32 PROP_AREA = PI * PROP_R * PROP_R;
const f32 PANEL_CDA = 0.005f;   // {ADDENDUM} эффективная площадь 6 панелей корпуса
}

f32 aero_ct(f32 J) {
    const f32 j = clampf(J, J_MIN, J_MAX);
    const f32 t = j / J_MAX;
    return lerp(CT_AT_J0, CT_AT_J08, t);
}

f32 aero_induced_velocity(f32 thrust) {
    if (thrust <= 0.0f) return 0.0f;
    return sqrtf(thrust / (2.0f * AIR_RHO * PROP_AREA));
}

f32 aero_wash_at(Vec3 p, const Vec3 motor_pos[4], const Vec3 up, const f32 vi[4], u32 skip) {
    f32 sum = 0.0f;
    for (u32 i = 0; i < 4; ++i) {
        if (i == skip || vi[i] <= 0.0f) continue;
        const Vec3 d = v3_sub(p, motor_pos[i]);
        const f32 dist = v3_len(d);
        const f32 axial = v3_dot(d, up);
        const Vec3 lateral = v3_sub(d, v3_scale(up, axial));
        const f32 r = v3_len(lateral);
        const f32 along = 1.0f / powf(1.0f + (dist / PROP_R) * (dist / PROP_R),
                                      PROPWAKE_DECAY);
        const f32 radial = expf(-powf(r / (PROPWAKE_RADIAL * PROP_R), 2.0f));
        sum += vi[i] * along * radial;
    }
    return sum;
}

f32 aero_vrs_factor(f32 v_desc, f32 vi) {
    // Порог 0.4·v_i исключает влияние VRS на обычный ховер (иначе тяга падала бы на 13%).
    if (vi <= 0.0f || v_desc <= 0.4f * vi) return 1.0f;
    const f32 ratio = v_desc / vi;
    const f32 d = ratio - 1.0f;
    return 1.0f - VRS_K * expf(-d * d);
}

Vec3 aero_panel_force(Vec3 p, const Vec3 motor_pos[4], const Vec3 up, const f32 vi[4]) {
    const f32 wash = aero_wash_at(p, motor_pos, up, vi);
    if (wash <= 0.0f) return Vec3{0.0f, 0.0f, 0.0f};
    return v3_scale(up, -0.5f * AIR_RHO * PANEL_CDA * wash * wash);
}

Vec3 aero_body_drag(Vec3 v_world) {
    const f32 speed = v3_len(v_world);
    if (speed < 1e-5f) return Vec3{0.0f, 0.0f, 0.0f};
    return v3_scale(v_world, -0.5f * AIR_RHO * BODY_DRAG_CDA * speed);
}

} // namespace fs
