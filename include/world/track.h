#pragma once
#include "core/types.h"

namespace fs {

class CollisionWorld;

struct Gate {
    Vec3 p;
    Quat q;
    u16 type;
    u16 flags;
};

struct Obstacle {
    Vec3 p;
    Quat q;
    Vec3 half;
    u16 type;
    u16 id;
};

struct Track {
    Gate gate[100];
    u32 gate_count;
    Obstacle obs[400];
    u32 obs_count;
    f32 arena_radius;
    u32 seed;
};

bool track_generate(u32 seed, Track& out);

// Земля (z=0) + препятствия → triangle soup для коллизий.
void track_collision(const Track& track, CollisionWorld& world);

} // namespace fs
