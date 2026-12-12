#include "physics/physics.h"
#include "physics/world_query.h"
#include "physics/motor.h"
#include "physics/battery.h"
#include "core/constants.h"
#include "core/math.h"

namespace fs {

namespace {
BodyState g_state;
const IWorldQuery* g_world = nullptr;
const f32 A = ARM_LENGTH * 0.70710678f;

Vec3 arm_pos(u32 i) {
    switch (i) {
        case 0: return { A, -A, 0.0f};
        case 1: return {-A, -A, 0.0f};
        case 2: return {-A,  A, 0.0f};
        default: return { A,  A, 0.0f};
    }
}
}

f32 MotorState::rpm() const {
    return omega * 60.0f / (2.0f * PI);
}

void phys_init(const IWorldQuery* world) {
    g_world = world;
    phys_reset(Vec3{0,0,0}, Quat{1,0,0,0});
}

void phys_reset(Vec3 spawn, Quat rot) {
    g_state.p = spawn;
    g_state.q = q_norm(rot);
    g_state.v = {0.0f,0.0f,0.0f};
    g_state.w = {0.0f,0.0f,0.0f};
    for (u32 i = 0; i < 4; ++i) {
        g_state.motor[i].omega = 0.0f;
        g_state.motor[i].cmd = 0.0f;
        g_state.motor[i].current = 0.0f;
    }
    BatteryState batt;
    battery_init(batt);
    g_state.soc = batt.soc;
    g_state.vbat = batt.vbat;
    g_state.vpol = batt.vpol;
    g_state.tick = 0;
}

void phys_step(const FCOutput& fc, f32 dt) {
    Vec3 thrust = {0.0f, 0.0f, 0.0f};
    Vec3 moment = {0.0f, 0.0f, 0.0f};
    const Vec3 body_up = {0.0f, 0.0f, 1.0f};
    const Vec3 up = q_rotate(g_state.q, body_up);

    BatteryState batt = {g_state.soc, g_state.vpol, g_state.vbat};
    const f32 v_nom = static_cast<f32>(BATT_CELLS) * 4.2f;
    const f32 v_scale = clampf(batt.vbat / v_nom, 0.0f, 1.2f);
    f32 current_total = 0.0f;

    for (u32 i = 0; i < 4; ++i) {
        const f32 cmd = clampf(fc.motor[i], 0.0f, 1.0f);
        // Просадка АКБ снижает доступные обороты: ω_max ∝ V_bat.
        const f32 omega_cmd = cmd * OMEGA_MAX * v_scale;
        motor_step(g_state.motor[i], cmd, omega_cmd, MOTOR_TAU, dt);

        const f32 T = KT * g_state.motor[i].omega * g_state.motor[i].omega;
        const f32 electrical_w = motor_mech_power(g_state.motor[i]) / ESC_EFF;
        const f32 current = (batt.vbat > 1.0f) ? electrical_w / batt.vbat : 0.0f;
        g_state.motor[i].current = current;
        current_total += current;

        const Vec3 force = v3_scale(up, T);
        thrust = v3_add(thrust, force);
        const Vec3 r = q_rotate(g_state.q, arm_pos(i));
        moment = v3_add(moment, v3_cross(r, force));
    }

    battery_step(batt, current_total, dt);
    g_state.soc = batt.soc;
    g_state.vpol = batt.vpol;
    g_state.vbat = batt.vbat;

    const Vec3 gravity = {0.0f, 0.0f, -MASS_KG * G};
    const Vec3 accel = v3_scale(v3_add(thrust, gravity), 1.0f / MASS_KG);

    // Эйлеровы уравнения в body frame: I·ω̇ = M - ω×(I·ω)
    const Quat qc = q_conj(g_state.q);
    const Vec3 w_body = q_rotate(qc, g_state.w);
    const Vec3 Iw = {INERTIA.x*w_body.x, INERTIA.y*w_body.y, INERTIA.z*w_body.z};
    const Vec3 gyro = v3_cross(w_body, Iw);
    const Vec3 M_body = q_rotate(qc, moment);
    const Vec3 dw_body = {(M_body.x - gyro.x) / INERTIA.x,
                          (M_body.y - gyro.y) / INERTIA.y,
                          (M_body.z - gyro.z) / INERTIA.z};
    const Vec3 dw_world = q_rotate(g_state.q, dw_body);

    // Semi-implicit (symplectic) Euler
    g_state.v = v3_add(g_state.v, v3_scale(accel, dt));
    g_state.w = v3_add(g_state.w, v3_scale(dw_world, dt));
    g_state.p = v3_add(g_state.p, v3_scale(g_state.v, dt));
    g_state.q = q_integrate(g_state.q, g_state.w, dt);
    ++g_state.tick;
}

const BodyState& phys_state() { return g_state; }

void phys_apply_impulse(Vec3 p_world, Vec3 impulse) {
    (void)p_world;   // TASK-06 добавит момент от точки контакта
    g_state.v = v3_add(g_state.v, v3_scale(impulse, 1.0f / MASS_KG));
}

} // namespace fs
