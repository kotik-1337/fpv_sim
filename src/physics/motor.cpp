#include "physics/motor.h"
#include "core/constants.h"
#include "physics/params.h"

namespace fs {

void motor_step(MotorState& m, f32 cmd, f32 omega_cmd, f32 tau, f32 dt) {
    m.cmd = cmd;
    if (tau <= 0.0f) {
        m.omega = omega_cmd;
        return;
    }
    const f32 a = dt / tau;
    m.omega += (omega_cmd - m.omega) * (a > 1.0f ? 1.0f : a);
    if (m.omega < 0.0f) m.omega = 0.0f;
}

f32 motor_mech_power(const MotorState& m) {
    const PhysicsParams& P = physics_params();
    const f32 torque = P.kq * P.kt * m.omega * m.omega * P.prop_r;
    return torque * m.omega;
}

} // namespace fs
