#include "world/track.h"
#include "physics/collision.h"
#include "core/rng.h"
#include "core/math.h"
#include "core/constants.h"
#include "world/world_detmath.h"

namespace fs {

namespace {

void add_box(CollisionWorld& w, Vec3 p, Vec3 h, u32 id) {
    const Vec3 c[8] = {
        {p.x-h.x,p.y-h.y,p.z-h.z}, {p.x+h.x,p.y-h.y,p.z-h.z},
        {p.x+h.x,p.y+h.y,p.z-h.z}, {p.x-h.x,p.y+h.y,p.z-h.z},
        {p.x-h.x,p.y-h.y,p.z+h.z}, {p.x+h.x,p.y-h.y,p.z+h.z},
        {p.x+h.x,p.y+h.y,p.z+h.z}, {p.x-h.x,p.y+h.y,p.z+h.z}
    };
    static const u32 f[12][3] = {
        {0,2,1},{0,3,2}, {4,5,6},{4,6,7},
        {0,1,5},{0,5,4}, {3,7,6},{3,6,2},
        {0,4,7},{0,7,3}, {1,2,6},{1,6,5}
    };
    for (u32 i = 0; i < 12; ++i) w.add_triangle(c[f[i][0]], c[f[i][1]], c[f[i][2]], id);
}

bool too_close(Vec3 p, const Track& t, f32 min_gate, f32 min_obs) {
    for (u32 i = 0; i < t.gate_count; ++i)
        if (v3_len2(v3_sub(p, t.gate[i].p)) < min_gate * min_gate) return true;
    for (u32 i = 0; i < t.obs_count; ++i)
        if (v3_len2(v3_sub(p, t.obs[i].p)) < min_obs * min_obs) return true;
    return false;
}

} // namespace

bool track_generate(u32 seed, Track& out) {
    Rng32 rng(seed);
    out.seed = seed;
    out.arena_radius = 70.0f;

    const u32 n = GATE_COUNT;
    const f32 step = 2.0f * PI / static_cast<f32>(n);
    for (u32 i = 0; i < n; ++i) {
        const f32 a = i * step;
        const f32 radius = 42.0f + 9.0f * det_sin(3.0f * a + (seed & 0xFF) * 0.01f);
        const f32 height = 2.5f + 2.0f * det_sin(5.0f * a);
        f32 sa, ca;
        det_sincos(a, sa, ca);
        out.gate[i].p = {radius * ca, radius * sa, height};
        const f32 an = a + step;
        const f32 rn = 42.0f + 9.0f * det_sin(3.0f * an + (seed & 0xFF) * 0.01f);
        f32 san, can;
        det_sincos(an, san, can);
        const Vec3 next = {rn * can, rn * san, height};
        const Vec3 dir = v3_norm(v3_sub(next, out.gate[i].p));
        out.gate[i].q = det_yaw_quat(det_atan2(dir.y, dir.x));
        out.gate[i].type = static_cast<u16>(i % 4);
        out.gate[i].flags = 0;
    }
    out.gate_count = n;

    out.obs_count = 0;
    for (u32 tries = 0; tries < OBSTACLE_COUNT * 12 && out.obs_count < OBSTACLE_COUNT; ++tries) {
        const f32 a = rng.range(0.0f, 2.0f * PI);
        const f32 r = rng.range(8.0f, out.arena_radius);
        f32 sa, ca;
        det_sincos(a, sa, ca);
        const Vec3 p = {r * ca, r * sa, 0.0f};
        if (too_close(p, out, 3.0f, OBSTACLE_MIN_DIST)) continue;
        Obstacle& o = out.obs[out.obs_count++];
        o.p = {p.x, p.y, rng.range(0.8f, 2.5f)};
        o.q = det_yaw_quat(rng.range(0.0f, 2.0f * PI));
        o.half = {rng.range(0.4f, 1.8f), rng.range(0.4f, 1.8f), o.p.z};
        o.type = static_cast<u16>(rng.range_i(0, 3));
        o.id = out.obs_count;
    }
    return out.gate_count == GATE_COUNT;
}

void track_collision(const Track& t, CollisionWorld& w) {
    const f32 R = t.arena_radius + 5.0f;
    w.add_triangle({-R,-R,0},{ R,-R,0},{ R, R,0}, 0);
    w.add_triangle({-R,-R,0},{ R, R,0},{-R, R,0}, 0);
    for (u32 i = 0; i < t.obs_count; ++i)
        add_box(w, t.obs[i].p, t.obs[i].half, t.obs[i].id);
    w.build();
}

} // namespace fs
