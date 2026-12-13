#include "physics/collision.h"
#include "core/math.h"
#include "physics/params.h"
#include <algorithm>

namespace fs {

namespace {

u32 hash_cell(i32 x, i32 y, i32 z) {
    const u32 h = static_cast<u32>(x * 73856093) ^
                  static_cast<u32>(y * 19349663) ^
                  static_cast<u32>(z * 83492791);
    return h & (HASH_BUCKETS - 1u);
}

void cell_range(Vec3 lo, Vec3 hi, i32 c[6]) {
    c[0] = static_cast<i32>(std::floor(lo.x / CELL_SIZE));
    c[1] = static_cast<i32>(std::floor(hi.x / CELL_SIZE));
    c[2] = static_cast<i32>(std::floor(lo.y / CELL_SIZE));
    c[3] = static_cast<i32>(std::floor(hi.y / CELL_SIZE));
    c[4] = static_cast<i32>(std::floor(lo.z / CELL_SIZE));
    c[5] = static_cast<i32>(std::floor(hi.z / CELL_SIZE));
}

f32 clamp01(f32 v) { return clampf(v, 0.0f, 1.0f); }

bool point_in_tri(Vec3 p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = v3_sub(b, a), ac = v3_sub(c, a), ap = v3_sub(p, a);
    const f32 d00 = v3_dot(ab, ab), d01 = v3_dot(ab, ac), d11 = v3_dot(ac, ac);
    const f32 d20 = v3_dot(ap, ab), d21 = v3_dot(ap, ac);
    const f32 den = d00 * d11 - d01 * d01;
    if (std::fabs(den) < 1e-12f) return false;
    const f32 v = (d11 * d20 - d01 * d21) / den;
    const f32 w = (d00 * d21 - d01 * d20) / den;
    return v >= 0.0f && w >= 0.0f && v + w <= 1.0f;
}

// Ближайшие точки между отрезками p1->q1 и p2->q2 (Ericson, Real-Time Collision Detection)
void closest_seg_seg(Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2, f32& s, f32& t) {
    const Vec3 d1 = v3_sub(q1, p1), d2 = v3_sub(q2, p2), r = v3_sub(p1, p2);
    const f32 a = v3_dot(d1, d1), e = v3_dot(d2, d2), f = v3_dot(d2, r);
    if (a < 1e-12f && e < 1e-12f) { s = t = 0.0f; return; }
    if (a < 1e-12f) { s = 0.0f; t = clamp01(f / e); return; }
    const f32 c = v3_dot(d1, r);
    if (e < 1e-12f) { t = 0.0f; s = clamp01(-c / a); return; }
    const f32 b = v3_dot(d1, d2);
    const f32 den = a * e - b * b;
    s = (den > 1e-12f) ? clamp01((b * f - c * e) / den) : 0.0f;
    t = (b * s + f) / e;
    if (t < 0.0f) { t = 0.0f; s = clamp01(-c / a); }
    else if (t > 1.0f) { t = 1.0f; s = clamp01((b - c) / a); }
}

Vec3 closest_on_triangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c, Vec3 n) {
    const f32 dist = v3_dot(v3_sub(p, a), n);
    const Vec3 proj = v3_sub(p, v3_scale(n, dist));
    if (point_in_tri(proj, a, b, c)) return proj;
    Vec3 best = a;
    f32 best_d = v3_len2(v3_sub(p, a));
    const Vec3 edges[3] = {b, c, a};
    const Vec3 starts[3] = {a, b, c};
    for (u32 i = 0; i < 3; ++i) {
        const Vec3 d = v3_sub(edges[i], starts[i]);
        const f32 l2 = v3_len2(d);
        const f32 u = (l2 > 1e-12f) ? clamp01(v3_dot(v3_sub(p, starts[i]), d) / l2) : 0.0f;
        const Vec3 q = v3_add(starts[i], v3_scale(d, u));
        const f32 dd = v3_len2(v3_sub(p, q));
        if (dd < best_d) { best_d = dd; best = q; }
    }
    return best;
}

} // namespace

CollisionWorld::CollisionWorld() { clear(); }

void CollisionWorld::clear() {
    count_ = 0;
    node_count_ = 0;
    for (u32 i = 0; i < HASH_BUCKETS; ++i) bucket_head_[i] = 0xFFFFFFFFu;
}

void CollisionWorld::add_triangle(Vec3 a, Vec3 b, Vec3 c, u32 user_id) {
    if (count_ >= MAX_TRIS) return;
    const Vec3 n = v3_norm(v3_cross(v3_sub(b, a), v3_sub(c, a)));
    tris_[count_] = Tri{a, b, c, n, user_id};
    ++count_;
}

void CollisionWorld::build() {
    for (u32 i = 0; i < HASH_BUCKETS; ++i) bucket_head_[i] = 0xFFFFFFFFu;
    node_count_ = 0;
    for (u32 i = 0; i < count_; ++i) {
        const Tri& t = tris_[i];
        const Vec3 lo = {std::min(std::min(t.a.x,t.b.x),t.c.x),
                         std::min(std::min(t.a.y,t.b.y),t.c.y),
                         std::min(std::min(t.a.z,t.b.z),t.c.z)};
        const Vec3 hi = {std::max(std::max(t.a.x,t.b.x),t.c.x),
                         std::max(std::max(t.a.y,t.b.y),t.c.y),
                         std::max(std::max(t.a.z,t.b.z),t.c.z)};
        i32 c[6]; cell_range(lo, hi, c);
        for (i32 x = c[0]; x <= c[1]; ++x)
          for (i32 y = c[2]; y <= c[3]; ++y)
            for (i32 z = c[4]; z <= c[5]; ++z) {
                if (node_count_ >= MAX_ENTRIES) break;
                const u32 h = hash_cell(x,y,z);
                const u32 node = node_count_++;
                node_tri_[node] = i;
                node_next_[node] = bucket_head_[h];
                bucket_head_[h] = node;
            }
    }
}

bool CollisionWorld::sphere_sweep(Vec3 from, Vec3 to, f32 radius, Hit& out) const {
    constexpr f32 NO_HIT = 2.0f;   // вне валидного диапазона t ∈ [0,1]
    Hit best{};
    best.hit = false;
    best.t = NO_HIT;

    const Vec3 lo = {std::min(from.x,to.x)-radius, std::min(from.y,to.y)-radius,
                     std::min(from.z,to.z)-radius};
    const Vec3 hi = {std::max(from.x,to.x)+radius, std::max(from.y,to.y)+radius,
                     std::max(from.z,to.z)+radius};
    i32 c[6]; cell_range(lo, hi, c);

    const Vec3 d = v3_sub(to, from);
    for (i32 x = c[0]; x <= c[1]; ++x)
      for (i32 y = c[2]; y <= c[3]; ++y)
        for (i32 z = c[4]; z <= c[5]; ++z) {
            u32 node = bucket_head_[hash_cell(x,y,z)];
            while (node != 0xFFFFFFFFu) {
                const Tri& t = tris_[node_tri_[node]];
                f32 hit_t = NO_HIT;
                Vec3 hit_n = t.n;
                Vec3 hit_p = t.a;

                // 1) плоскость треугольника с учётом радиуса сферы (A2-11):
                //    контакт наступает, когда |знаковое расстояние центра| == radius,
                //    а не когда центр пересекает плоскость (иначе сфера успевала
                //    провалиться в текстуры на целый радиус до коррекции).
                const f32 d0 = v3_dot(t.n, v3_sub(from, t.a));
                const f32 d1 = v3_dot(t.n, v3_sub(to, t.a));
                if (std::fabs(d0) <= radius) {
                    // уже касаемся в начале шага (покой/повторный контакт)
                    const Vec3 proj = v3_sub(from, v3_scale(t.n, d0));
                    if (point_in_tri(proj, t.a, t.b, t.c)) { hit_t = 0.0f; hit_p = proj; }
                } else {
                    const f32 side = (d0 > 0.0f) ? 1.0f : -1.0f;
                    const f32 den = d0 - d1;
                    if (std::fabs(den) > 1e-12f) {
                        const f32 tt = (d0 - side * radius) / den;
                        if (tt >= 0.0f && tt <= 1.0f) {
                            const Vec3 ctr = v3_add(from, v3_scale(d, tt));
                            const Vec3 proj = v3_sub(ctr, v3_scale(t.n, side * radius));
                            if (point_in_tri(proj, t.a, t.b, t.c)) {
                                hit_t = tt;
                                hit_p = proj;
                            }
                        }
                    }
                }

                // 2) касание рёбер/вершин сферой радиуса radius
                const Vec3 vs[3] = {t.a, t.b, t.c};
                const Vec3 ve[3] = {t.b, t.c, t.a};
                for (u32 e = 0; e < 3; ++e) {
                    f32 s, u;
                    closest_seg_seg(from, to, vs[e], ve[e], s, u);
                    const Vec3 pa = v3_add(from, v3_scale(d, s));
                    const Vec3 pb = v3_add(vs[e], v3_scale(v3_sub(ve[e], vs[e]), u));
                    const Vec3 diff = v3_sub(pa, pb);
                    if (v3_len2(diff) <= radius * radius && s < hit_t) {
                        hit_t = s;
                        hit_p = pb;
                        // нормаль контакта — от ребра к центру сферы
                        const f32 dl = v3_len(diff);
                        hit_n = (dl > 1e-6f) ? v3_scale(diff, 1.0f / dl) : t.n;
                    }
                }

                if (hit_t < best.t) {
                    best.hit = true;
                    best.t = hit_t;
                    best.point = hit_p;
                    best.normal = hit_n;
                    best.user_id = t.id;
                }
                node = node_next_[node];
            }
        }
    out = best;
    return best.hit;
}

bool CollisionWorld::closest_point(Vec3 p, Vec3& out, Vec3& normal, u32& id) const {
    const i32 cx = static_cast<i32>(std::floor(p.x / CELL_SIZE));
    const i32 cy = static_cast<i32>(std::floor(p.y / CELL_SIZE));
    const i32 cz = static_cast<i32>(std::floor(p.z / CELL_SIZE));
    f32 best_d = 1e30f;
    bool found = false;
    for (i32 dx = -1; dx <= 1; ++dx)
      for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dz = -1; dz <= 1; ++dz) {
            u32 node = bucket_head_[hash_cell(cx+dx,cy+dy,cz+dz)];
            while (node != 0xFFFFFFFFu) {
                const Tri& t = tris_[node_tri_[node]];
                const Vec3 q = closest_on_triangle(p, t.a, t.b, t.c, t.n);
                const f32 dist = v3_len2(v3_sub(p, q));
                if (dist < best_d) {
                    best_d = dist; out = q; normal = t.n; id = t.id; found = true;
                }
                node = node_next_[node];
            }
        }
    return found;
}

void CollisionWorld::resolve(BodyState& s, Vec3 offset, f32 radius, const Hit& hit) {
    const Vec3 c = v3_add(s.p, offset);              // центр сферы в world
    const Vec3 n = hit.normal;
    // A2-11: знаковое расстояние от центра сферы до поверхности вдоль нормали.
    const f32 dist = v3_dot(v3_sub(c, hit.point), n);

    // Импульс: нормаль ориентируем против относительной скорости точки контакта.
    const Vec3 w_world = q_rotate(s.q, s.w);
    const Vec3 rel = v3_add(s.v, v3_cross(w_world, offset));
    Vec3 ni = n;
    if (v3_dot(ni, rel) > 0.0f) ni = v3_neg(ni);
    const f32 vn = v3_dot(rel, ni);

    if (vn < 0.0f) {
        // BUG-01: используем runtime-параметры профиля, а не константы PHASE 0
        const PhysicsParams& P = physics_params();
        const f32 r2 = v3_len2(offset);
        const f32 i_min = std::min(P.ix, std::min(P.iy, P.iz));
        const f32 denom = 1.0f / P.mass + r2 / i_min;
        const f32 j = -(1.0f + RESTITUTION) * vn / denom;

        s.v = v3_add(s.v, v3_scale(ni, j / P.mass));

        const Vec3 ang_world = v3_cross(offset, v3_scale(ni, j));
        const Quat qc = q_conj(s.q);
        const Vec3 ang_body = q_rotate(qc, ang_world);
        s.w = v3_add(s.w, Vec3{ang_body.x / P.ix,
                               ang_body.y / P.iy,
                               ang_body.z / P.iz});

        // Трение по касательной
        const Vec3 vt = v3_sub(rel, v3_scale(ni, vn));
        const f32 vt_len = v3_len(vt);
        if (vt_len > 1e-5f) {
            const Vec3 tangent = v3_scale(vt, -1.0f / vt_len);
            const f32 jt = std::min(FRICTION_MU * j, vt_len * P.mass / denom);
            s.v = v3_add(s.v, v3_scale(tangent, jt / P.mass));
        }
    }

    // BUG-14/A2-11: выталкивание на реальную глубину проникновения этой сферы.
    // Делаем всегда, даже при vn >= 0: иначе покоящийся дрон не выталкивается
    // и медленно тонет в геометрии, а затем «выстреливает» вверх.
    const f32 depth = radius - std::fabs(dist);
    if (depth > 0.0f) {
        const Vec3 push = (dist >= 0.0f) ? n : v3_neg(n);
        s.p = v3_add(s.p, v3_scale(push, depth + 1e-4f));
    }
}

u32 CollisionWorld::triangle_count() const { return count_; }

} // namespace fs
