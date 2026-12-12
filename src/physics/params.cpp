#include "physics/params.h"
#include "config/drone_profile.h"
#include "core/constants.h"

namespace fs {

namespace {
PhysicsParams g_params = {
    MASS_KG, INERTIA.x, INERTIA.y, INERTIA.z,
    ARM_LENGTH, PROP_R, static_cast<f32>(PROP_BLADES),
    KT, KQ_RATIO, MOTOR_TAU, OMEGA_MAX,
    BODY_DRAG_CDA, ANG_DRAG, YAW_TORQUE_GAIN,
    BATT_CELLS, BATT_CAP_AH, BATT_R0, BATT_R1, BATT_C1, IDLE_TARGET_RPM
};
}

void physics_params_set(const DroneProfile& p) {
    g_params.mass = p.mass_kg;
    g_params.ix = p.inertia.x;
    g_params.iy = p.inertia.y;
    g_params.iz = p.inertia.z;
    g_params.arm = p.arm_length;
    g_params.prop_r = p.prop_diameter_m * 0.5f;
    g_params.prop_blades = static_cast<f32>(p.prop_blades);
    g_params.kt = p.kt;
    g_params.kq = p.kq_ratio;
    g_params.motor_tau = p.motor_tau;
    g_params.omega_max = p.omega_max;
    g_params.drag_cda = p.body_drag_cda;
    g_params.ang_drag = p.ang_drag;
    g_params.yaw_gain = p.yaw_torque_gain;
    g_params.cells = p.cells;
    g_params.cap_ah = p.batt_cap_ah;
    g_params.r0 = p.batt_r0;
    g_params.r1 = p.batt_r1;
    g_params.c1 = p.batt_c1;
    g_params.idle_rpm = p.idle_rpm;
}

const PhysicsParams& physics_params() { return g_params; }

} // namespace fs
