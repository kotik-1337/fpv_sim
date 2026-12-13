#pragma once
#include "core/types.h"
#include "fc/fc_api.h"
#include "ui/calibration.h"   // A2-15: StickCalibration в профиле

namespace fs {

// Профиль дрона. PHASE 2: пока используется один профиль «5" race 4S»,
// но все параметры уже вынесены сюда — можно добавлять whoop/7"/15".
struct DroneProfile {
    char  name[32];
    f32   mass_kg;
    Vec3  inertia;
    f32   arm_length;
    f32   prop_diameter_m;
    u32   prop_blades;
    f32   kt;
    f32   kq_ratio;
    f32   motor_tau;
    f32   omega_max;
    f32   body_drag_cda;
    f32   ang_drag;
    f32   yaw_torque_gain;
    u32   cells;
    f32   batt_cap_ah;
    f32   batt_r0, batt_r1, batt_c1;
    f32   idle_rpm;
    FCConfig fc;
    // A2-15: калибровка пульта, переживает перезапуск (аддитивное расширение
    // замороженного интерфейса, согласовано с оркестратором).
    // radio_cal_valid = false: профиля калибровки нет, пульт не управляет.
    StickCalibration radio_cal;
    bool  radio_cal_valid;
};

DroneProfile drone_profile_default();
void       drone_profile_apply(const DroneProfile& p);
const DroneProfile& drone_profile_current();

} // namespace fs
