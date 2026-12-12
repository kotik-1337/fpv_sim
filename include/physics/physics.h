#pragma once
#include "core/types.h"
#include "fc/fc_api.h"

namespace fs {

class IWorldQuery;

struct MotorState {
    f32 omega;      // рад/с
    f32 cmd;        // 0..1
    f32 current;    // А (TASK-04)
    f32 rpm() const;
};

struct BodyState {
    Vec3 p;         // world, м
    Quat q;         // body -> world
    Vec3 v;         // world, м/с
    Vec3 w;         // body, рад/с
    MotorState motor[4];
    f32 soc, vbat, vpol;
    u64 tick;
};

void phys_init(const IWorldQuery* world);
void phys_reset(Vec3 spawn, Quat rot);
void phys_step(const FCOutput& fc, f32 dt);
const BodyState& phys_state();
void phys_apply_impulse(Vec3 p_world, Vec3 impulse);

} // namespace fs
