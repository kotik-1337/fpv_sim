#include "physics/physics.h"
#include "physics/world_query.h"
#include "physics/motor.h"
#include "physics/battery.h"
#include "physics/aero.h"
#include "physics/collision.h"
#include "physics/params.h"
#include "core/constants.h"
#include "core/math.h"

namespace fs {

namespace {
BodyState g_state;
BodyState g_last_good;   // BUG-03: карантин состояния при NaN/Inf
const IWorldQuery* g_world = nullptr;
const f32 A = physics_params().arm * 0.70710678f;
constexpr f32 GE_PROBE_R = 0.002f;   // A2-01: радиус луча «высота винта над землёй»

Vec3 arm_pos(u32 i) {
    switch (i) {
        case 0: return { A, -A, 0.0f};
        case 1: return {-A, -A, 0.0f};
        case 2: return {-A,  A, 0.0f};
        default: return { A,  A, 0.0f};
    }
}

Vec3 sphere_offset(u32 i) {
    if (i == 0) return {0.0f, 0.0f, 0.0f};
    if (i == 5) return {0.035f, 0.0f, 0.015f};   // камера
    return arm_pos(i - 1);
}

f32 sphere_radius(u32 i) {
    return (i == 0) ? DRONE_SPHERE_R : ((i == 5) ? 0.018f : ARM_SPHERE_R);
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
    g_last_good = g_state;
}

void phys_step(const FCOutput& fc, f32 dt) {
    // BUG-03/BUG-08: карантин входа и шага
    if (!std::isfinite(dt) || dt < 0.0f || dt > MAX_FRAME_DELTA_S) return;
    for (u32 i = 0; i < 4; ++i)
        if (!std::isfinite(fc.motor[i])) { g_state = g_last_good; return; }

    const PhysicsParams& P = physics_params();
    const Vec3 prev_p = g_state.p;
    const Quat prev_q = g_state.q;

    Vec3 thrust = {0.0f, 0.0f, 0.0f};
    Vec3 moment = {0.0f, 0.0f, 0.0f};
    const Vec3 body_up = {0.0f, 0.0f, 1.0f};
    const Vec3 up = q_rotate(g_state.q, body_up);

    BatteryState batt = {g_state.soc, g_state.vpol, g_state.vbat};
    const f32 v_nom = static_cast<f32>(P.cells) * 4.2f;
    const f32 v_scale = clampf(batt.vbat / v_nom, 0.0f, 1.2f);
    f32 current_total = 0.0f;
    Vec3 motor_pos[4];
    f32 vi[4], omega[4];

    // 1) Моторы, ток и индуцированная скорость (нужна для propwash).
    for (u32 i = 0; i < 4; ++i) {
        const f32 cmd = clampf(fc.motor[i], 0.0f, 1.0f);
        const f32 omega_cmd = cmd * P.omega_max * v_scale;
        motor_step(g_state.motor[i], cmd, omega_cmd, P.motor_tau, dt);
        omega[i] = g_state.motor[i].omega;
        vi[i] = aero_induced_velocity(P.kt * omega[i] * omega[i]);
        motor_pos[i] = v3_add(g_state.p, q_rotate(g_state.q, arm_pos(i)));

        const f32 electrical_w = motor_mech_power(g_state.motor[i]) / ESC_EFF;
        const f32 current = (batt.vbat > 1.0f) ? electrical_w / batt.vbat : 0.0f;
        g_state.motor[i].current = current;
        current_total += current;
    }

    // 2) Упрощённая BEMT: Ct(J) от обдува соседних винтов + VRS при снижении.
    const f32 v_desc = -v3_dot(g_state.v, up);
    f32 thrust_n[4] = {0,0,0,0};
    // A2-01: эффект земли — дальность вертикального луча: дальше 2R множитель уже 1.
    const f32 ge_reach = 2.0f * P.prop_r + GE_PROBE_R;
    for (u32 i = 0; i < 4; ++i) {
        const f32 wash = aero_wash_at(motor_pos[i], motor_pos, up, vi, i);
        f32 J = J_MIN;
        if (omega[i] > 1.0f) {
            const f32 axial = v3_dot(g_state.v, up) - wash;
            J = clampf(axial / (omega[i] * P.prop_r), J_MIN, J_MAX);
        }
        f32 T = P.kt * omega[i] * omega[i] * aero_ct(J);
        T *= aero_vrs_factor(v_desc, vi[i]);
        // A2-01: высота плоскости этого винта над поверхностью под ним.
        // Считаем только «пол» (нормаль вверх), чтобы стены сбоку не давали эффект.
        if (g_world) {
            Hit gh;
            const Vec3 from = motor_pos[i];
            const Vec3 to = v3_sub(from, Vec3{0.0f, 0.0f, ge_reach});
            if (g_world->sphere_sweep(from, to, GE_PROBE_R, gh) && gh.normal.z > 0.3f)
                T *= aero_ground_effect((from.z - gh.point.z) / P.prop_r);
        }

        thrust_n[i] = T;
        const Vec3 force = v3_scale(up, T);
        thrust = v3_add(thrust, force);
        const Vec3 r = q_rotate(g_state.q, arm_pos(i));
        moment = v3_add(moment, v3_cross(r, force));
    }

    // Реактивный момент винтов → рыскание (иначе ось yaw «не работает»).
    f32 yaw_torque = 0.0f;
    const f32 spin[4] = {1.0f, -1.0f, 1.0f, -1.0f};
    for (u32 i = 0; i < 4; ++i)
        yaw_torque += spin[i] * P.kq * P.prop_r * thrust_n[i];
    yaw_torque *= P.yaw_gain;
    moment = v3_add(moment, q_rotate(g_state.q, Vec3{0.0f, 0.0f, yaw_torque}));

    // 3) Downwash на панели корпуса + лобовое сопротивление.
    const Vec3 panel_pts[6] = {
        { ARM_LENGTH, 0, 0}, {-ARM_LENGTH, 0, 0},
        { 0, ARM_LENGTH, 0}, { 0,-ARM_LENGTH, 0},
        { 0, 0, 0.05f},      { 0, 0,-0.05f}
    };
    for (u32 i = 0; i < 6; ++i) {
        const Vec3 p = v3_add(g_state.p, q_rotate(g_state.q, panel_pts[i]));
        thrust = v3_add(thrust, aero_panel_force(p, motor_pos, up, vi));
    }
    thrust = v3_add(thrust, aero_body_drag(g_state.v));

    battery_step(batt, current_total, dt);
    g_state.soc = batt.soc;
    g_state.vpol = batt.vpol;
    g_state.vbat = batt.vbat;

    const Vec3 gravity = {0.0f, 0.0f, -P.mass * G};
    const Vec3 accel = v3_scale(v3_add(thrust, gravity), 1.0f / P.mass);

    // Эйлеровы уравнения в body frame: I·ω̇ = M - ω×(I·ω).
    // ВАЖНО: g_state.w уже в body frame — НЕ вращаем его повторно!
    const Quat qc = q_conj(g_state.q);
    const Vec3 w_body = g_state.w;
    const Vec3 Iw = {P.ix*w_body.x, P.iy*w_body.y, P.iz*w_body.z};
    const Vec3 gyro = v3_cross(w_body, Iw);
    Vec3 M_body = q_rotate(qc, moment);
    const f32 wmag = v3_len(w_body);
    M_body.x -= P.ang_drag * w_body.x * wmag;
    M_body.y -= P.ang_drag * w_body.y * wmag;
    M_body.z -= P.ang_drag * w_body.z * wmag;
    const Vec3 dw_body = {(M_body.x - gyro.x) / P.ix,
                          (M_body.y - gyro.y) / P.iy,
                          (M_body.z - gyro.z) / P.iz};
    // Semi-implicit (symplectic) Euler
    g_state.v = v3_add(g_state.v, v3_scale(accel, dt));
    g_state.w = v3_add(g_state.w, v3_scale(dw_body, dt));   //dw_body уже в body frame
    g_state.p = v3_add(g_state.p, v3_scale(g_state.v, dt));
    g_state.q = q_integrate(g_state.q, g_state.w, dt);

    // Коллизии: 6 сфер, swept-тест от предыдущего до текущего положения.
    if (g_world) {
        const Vec3 p_int = g_state.p;   // положение после интеграции, до коррекций
        for (u32 i = 0; i < SPHERE_COUNT; ++i) {
            // Коррекция предыдущих сфер сдвигает всё тело: сдвигаем и начало
            // свипа, иначе сфера «прочёсывает» поверхность фантомно.
            const Vec3 dp = v3_sub(g_state.p, p_int);
            const Vec3 from = v3_add(v3_add(prev_p, dp), q_rotate(prev_q, sphere_offset(i)));
            const Vec3 to = v3_add(g_state.p, q_rotate(g_state.q, sphere_offset(i)));
            Hit h;
            const f32 r = sphere_radius(i);
            if (g_world->sphere_sweep(from, to, r, h)) {
                CollisionWorld::resolve(g_state, v3_sub(to, g_state.p), r, h);
            }
        }
    }

    ++g_state.tick;

    // BUG-03: проверка состояния после интегрирования
    bool finite = std::isfinite(g_state.p.x) && std::isfinite(g_state.p.y) &&
                  std::isfinite(g_state.p.z) && std::isfinite(g_state.v.x) &&
                  std::isfinite(g_state.v.y) && std::isfinite(g_state.v.z) &&
                  std::isfinite(g_state.w.x) && std::isfinite(g_state.w.y) &&
                  std::isfinite(g_state.w.z) && std::isfinite(g_state.q.w) &&
                  std::isfinite(g_state.q.x) && std::isfinite(g_state.q.y) &&
                  std::isfinite(g_state.q.z) && std::isfinite(g_state.soc) &&
                  std::isfinite(g_state.vbat) && std::isfinite(g_state.vpol);
    if (!finite) {
        g_state = g_last_good;   // карантин: возврат к последнему валидному состоянию
        return;
    }
    g_last_good = g_state;
}

const BodyState& phys_state() { return g_state; }

void phys_apply_impulse(Vec3 p_world, Vec3 impulse) {
    const PhysicsParams& P = physics_params();
    g_state.v = v3_add(g_state.v, v3_scale(impulse, 1.0f / P.mass));
    // BUG-02: момент от точки приложения: L = r × J, r в body frame
    const Vec3 r_world = v3_sub(p_world, g_state.p);
    const Vec3 L_world = v3_cross(r_world, impulse);
    const Vec3 L_body = q_rotate(q_conj(g_state.q), L_world);
    g_state.w = v3_add(g_state.w, Vec3{L_body.x / P.ix,
                                       L_body.y / P.iy,
                                       L_body.z / P.iz});
}

} // namespace fs
