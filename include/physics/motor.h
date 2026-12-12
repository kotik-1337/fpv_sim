#pragma once
#include "physics/physics.h"

namespace fs {

// Апериодическое звено 1-го порядка: ω̇ = (ω_cmd - ω)/τ.
void motor_step(MotorState& m, f32 cmd, f32 omega_cmd, f32 tau, f32 dt);

// Механическая мощность Q·ω, Вт. Q = KQ_RATIO · T · PROP_R.
f32 motor_mech_power(const MotorState& m);

} // namespace fs
