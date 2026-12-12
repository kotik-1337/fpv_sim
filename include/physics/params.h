#pragma once
#include "core/types.h"

namespace fs {

struct DroneProfile;

// Runtime-параметры физики, загружаемые из DroneProfile.
struct PhysicsParams {
    f32 mass, ix, iy, iz;
    f32 arm, prop_r, prop_blades;
    f32 kt, kq, motor_tau, omega_max;
    f32 drag_cda, ang_drag, yaw_gain;
    u32 cells;
    f32 cap_ah, r0, r1, c1;
    f32 idle_rpm;
};

void physics_params_set(const DroneProfile& p);
const PhysicsParams& physics_params();

} // namespace fs
