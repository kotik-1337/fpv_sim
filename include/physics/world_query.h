#pragma once
#include "core/types.h"

namespace fs {

struct Hit {
    bool hit;
    f32  t;
    Vec3 point;
    Vec3 normal;
    u32  user_id;
};

class IWorldQuery {
public:
    virtual ~IWorldQuery() = default;
    virtual bool sphere_sweep(Vec3 from, Vec3 to, f32 radius, Hit& out) const = 0;
    virtual bool closest_point(Vec3 p, Vec3& out, Vec3& normal, u32& id) const = 0;
};

} // namespace fs
