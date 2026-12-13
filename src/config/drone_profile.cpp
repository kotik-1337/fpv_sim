#include "config/drone_profile.h"
#include "physics/params.h"
#include "fc/fc_api.h"
#include "fc/fc_config.h"
#include "core/constants.h"
#include <cstring>

namespace fs {

namespace {
DroneProfile g_current = drone_profile_default();
}

DroneProfile drone_profile_default() {
    DroneProfile p{};
    std::strncpy(p.name, "5in-race-4S", sizeof(p.name) - 1);
    p.mass_kg = MASS_KG;
    p.inertia = INERTIA;
    p.arm_length = ARM_LENGTH;
    p.prop_diameter_m = 2.0f * PROP_R;
    p.prop_blades = PROP_BLADES;
    p.kt = KT;
    p.kq_ratio = KQ_RATIO;
    p.motor_tau = MOTOR_TAU;
    p.omega_max = OMEGA_MAX;
    p.body_drag_cda = BODY_DRAG_CDA;
    p.ang_drag = ANG_DRAG;
    p.yaw_torque_gain = YAW_TORQUE_GAIN;
    p.cells = BATT_CELLS;
    p.batt_cap_ah = BATT_CAP_AH;
    p.batt_r0 = BATT_R0;
    p.batt_r1 = BATT_R1;
    p.batt_c1 = BATT_C1;
    p.idle_rpm = IDLE_TARGET_RPM;
    p.fc = fc_config_default();
    // A2-15: по умолчанию пульт не откалиброван (файла калибровки нет).
    p.radio_cal = cal_default();
    p.radio_cal_valid = false;
    return p;
}

void drone_profile_apply(const DroneProfile& p) {
    g_current = p;
    // A2-15: невалидная калибровка не должна включать управление пультом.
    if (g_current.radio_cal_valid && !cal_validate(g_current.radio_cal)) {
        g_current.radio_cal = cal_default();
        g_current.radio_cal_valid = false;
    }
    physics_params_set(g_current);
    fc_set_pid(&g_current.fc);
}

const DroneProfile& drone_profile_current() { return g_current; }

} // namespace fs
