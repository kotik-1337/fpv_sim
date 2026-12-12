#pragma once
#include "types.h"
#include <cmath>

namespace fs {

inline Vec3 v3_add(Vec3 a, Vec3 b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
inline Vec3 v3_sub(Vec3 a, Vec3 b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
inline Vec3 v3_scale(Vec3 a, f32 s) { return {a.x*s, a.y*s, a.z*s}; }
inline Vec3 v3_neg(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 v3_mul_add(Vec3 a, Vec3 b, f32 s) { return {a.x+b.x*s, a.y+b.y*s, a.z+b.z*s}; }
inline f32  v3_dot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }

inline Vec3 v3_cross(Vec3 a, Vec3 b) {
    return {a.y*b.z - a.z*b.y,
            a.z*b.x - a.x*b.z,
            a.x*b.y - a.y*b.x};
}

inline f32 v3_len2(Vec3 a) { return v3_dot(a, a); }
inline f32 v3_len(Vec3 a) { return sqrtf(v3_len2(a)); }

inline Vec3 v3_norm(Vec3 a) {
    const f32 l2 = v3_len2(a);
    if (l2 < 1e-12f) return {0.0f, 0.0f, 0.0f};
    return v3_scale(a, 1.0f / sqrtf(l2));
}

inline Quat q_mul(Quat a, Quat b) {
    return {a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z,
            a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
            a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
            a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w};
}

inline Quat q_conj(Quat q) { return {q.w, -q.x, -q.y, -q.z}; }
inline Quat q_norm(Quat q);   // forward declaration для q_integrate

// q_next = normalize(q + 0.5 * (q ⊗ (0,w)) * dt)
inline Quat q_integrate(Quat q, Vec3 w, f32 dt) {
    const Quat d = q_mul(q, Quat{0.0f, w.x, w.y, w.z});
    return q_norm(Quat{q.w + 0.5f*d.w*dt,
                       q.x + 0.5f*d.x*dt,
                       q.y + 0.5f*d.y*dt,
                       q.z + 0.5f*d.z*dt});
}

inline Quat q_norm(Quat q) {
    const f32 l2 = q.w*q.w + q.x*q.x + q.y*q.y + q.z*q.z;
    if (l2 < 1e-12f) return {1.0f, 0.0f, 0.0f, 0.0f};
    const f32 inv = 1.0f / sqrtf(l2);
    return {q.w*inv, q.x*inv, q.y*inv, q.z*inv};
}

inline Quat q_axis_angle(Vec3 axis, f32 rad) {
    const Vec3 n = v3_norm(axis);
    if (v3_len2(n) < 1e-12f) return {1.0f, 0.0f, 0.0f, 0.0f};
    const f32 h = 0.5f * rad, s = sinf(h);
    return {cosf(h), n.x*s, n.y*s, n.z*s};
}

inline Vec3 q_rotate(Quat q, Vec3 v) {
    const Vec3 qv = {q.x, q.y, q.z};
    const Vec3 t = v3_scale(v3_cross(qv, v), 2.0f);
    return v3_add(v, v3_add(v3_scale(t, q.w), v3_cross(qv, t)));
}

inline Mat3 q_to_mat3(Quat q) {
    const f32 w=q.w, x=q.x, y=q.y, z=q.z;
    const f32 x2=x+x, y2=y+y, z2=z+z;
    const f32 xx=x*x2, xy=x*y2, xz=x*z2;
    const f32 yy=y*y2, yz=y*z2, zz=z*z2;
    const f32 wx=w*x2, wy=w*y2, wz=w*z2;
    Mat3 r;
    r.m[0]=1.0f-(yy+zz); r.m[1]=xy-wz;       r.m[2]=xz+wy;
    r.m[3]=xy+wz;        r.m[4]=1.0f-(xx+zz); r.m[5]=yz-wx;
    r.m[6]=xz-wy;        r.m[7]=yz+wx;        r.m[8]=1.0f-(xx+yy);
    return r;
}

inline Mat4 q_to_mat4(Quat q, Vec3 t, f32 scale) {
    const Mat3 r = q_to_mat3(q);
    Mat4 m;
    for (u32 c=0; c<3; ++c)
        for (u32 row=0; row<3; ++row)
            m.m[c*4+row] = r.m[row*3+c] * scale;
    m.m[3] = 0.0f; m.m[7] = 0.0f; m.m[11] = 0.0f;
    m.m[12] = t.x; m.m[13] = t.y; m.m[14] = t.z; m.m[15] = 1.0f;
    return m;
}

inline f32 clampf(f32 v, f32 lo, f32 hi);   // forward declaration

// Углы Крылова в градусах: x=roll (вокруг X), y=pitch (вокруг Y), z=yaw (вокруг Z).
inline Vec3 q_to_euler_deg(Quat q) {
    const f32 w=q.w, x=q.x, y=q.y, z=q.z;
    const f32 roll  = atan2f(2.0f*(w*x + y*z), 1.0f-2.0f*(x*x+y*y)) * RAD2DEG;
    const f32 pitch = asinf(clampf(2.0f*(w*y - z*x), -1.0f, 1.0f)) * RAD2DEG;
    const f32 yaw   = atan2f(2.0f*(w*z + x*y), 1.0f-2.0f*(y*y+z*z)) * RAD2DEG;
    return {roll, pitch, yaw};
}

inline Mat4 mat4_identity() {
    Mat4 m;
    for (u32 i = 0; i < 16; ++i) m.m[i] = 0.0f;
    m.m[0] = m.m[5] = m.m[10] = m.m[15] = 1.0f;
    return m;
}

inline Mat4 mat4_mul(Mat4 a, Mat4 b) {   // column-major: a * b
    Mat4 r;
    for (u32 c = 0; c < 4; ++c)
        for (u32 row = 0; row < 4; ++row) {
            f32 s = 0.0f;
            for (u32 k = 0; k < 4; ++k) s += a.m[k*4+row] * b.m[c*4+k];
            r.m[c*4+row] = s;
        }
    return r;
}

inline Mat4 mat4_perspective(f32 fovy, f32 aspect, f32 near_z, f32 far_z) {
    Mat4 m = mat4_identity();
    const f32 f = 1.0f / tanf(fovy * 0.5f);
    const f32 nf = 1.0f / (near_z - far_z);
    m.m[0] = f / aspect;
    m.m[5] = f;
    m.m[10] = (far_z + near_z) * nf;
    m.m[11] = -1.0f;
    m.m[14] = 2.0f * far_z * near_z * nf;
    m.m[15] = 0.0f;
    return m;
}

inline Mat4 mat4_ortho(f32 l, f32 r, f32 b, f32 t, f32 n, f32 f) {
    Mat4 m = mat4_identity();
    m.m[0] = 2.0f / (r - l);
    m.m[5] = 2.0f / (t - b);
    m.m[10] = -2.0f / (f - n);
    m.m[12] = -(r + l) / (r - l);
    m.m[13] = -(t + b) / (t - b);
    m.m[14] = -(f + n) / (f - n);
    return m;
}

inline Mat4 mat4_look_at(Vec3 eye, Vec3 target, Vec3 up) {
    const Vec3 f = v3_norm(v3_sub(target, eye));
    const Vec3 s = v3_norm(v3_cross(f, up));
    const Vec3 u = v3_cross(s, f);
    Mat4 m = mat4_identity();
    m.m[0]=s.x; m.m[1]=u.x; m.m[2]=-f.x;  m.m[3]=0.0f;
    m.m[4]=s.y; m.m[5]=u.y; m.m[6]=-f.y;  m.m[7]=0.0f;
    m.m[8]=s.z; m.m[9]=u.z; m.m[10]=-f.z; m.m[11]=0.0f;
    m.m[12]=-v3_dot(s,eye); m.m[13]=-v3_dot(u,eye);
    m.m[14]=v3_dot(f,eye);  m.m[15]=1.0f;
    return m;
}

inline f32 lerp(f32 a, f32 b, f32 t) { return a + (b-a)*t; }
inline f32 clampf(f32 v, f32 lo, f32 hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace fs
