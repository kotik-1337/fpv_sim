#pragma once
#include "core/types.h"
#include "core/math.h"

namespace fs {

// ── Детерминированная математика мира (A3-21) ──────────────────────────
//
// §6.7.8 требует бит-в-бит одинаковый мир на Win/Linux/WASM. libm-функции
// (sinf/cosf/atan2f, std::sin/...) реализованы в MSVC/MinGW/glibc/musl
// по-разному и расходятся в младших битах, а в слоях [1]..[4] от них
// зависят позиции ворот, секторов и структур. Поэтому здесь только:
//   + − × ÷, sqrt/floor/fabs (IEEE-754 корректно округлённые операции)
//   и целочисленная арифметика.
//
// Точность: sin/cos ~1e-7, atan ~1e-5 рад (~0.0006°). Для геометрии,
// ориентаций и порогов этого достаточно; главное — одинаковые биты
// на всех платформах при одном и том же входе.
//
// Контракт сборки: -ffp-contract=off (без FMA-слияния), без fast-math.

constexpr f32 DET_PI = 3.14159265359f;
constexpr f32 DET_HALF_PI = DET_PI * 0.5f;
// 2/π: приведение аргумента к квадранту.
constexpr f32 DET_TWO_OVER_PI = 2.0f / DET_PI;

// sin и cos одновременно: k = round(x/(π/2)), r = x − k·π/2 ∈ [−π/4, π/4],
// затем полиномы Cephes (минимакс на квадранте) и перестановка квадранта.
inline void det_sincos(f32 x, f32& s, f32& c) {
    const f32 kf = std::floor(x * DET_TWO_OVER_PI + 0.5f);
    const i32 k = static_cast<i32>(kf);
    const f32 r = x - kf * DET_HALF_PI;
    const f32 z = r * r;
    const f32 sr = r + r * z * (-1.6666654611e-1f +
                    z * (8.3321608736e-3f + z * (-1.9515295891e-4f)));
    const f32 cr = 1.0f - 0.5f * z +
                   z * z * (4.166664568298827e-2f +
                            z * (-1.388731625493765e-3f +
                                 z * 2.443315711809948e-5f));
    switch (k & 3) {
        case 0:  s =  sr; c =  cr; break;
        case 1:  s =  cr; c = -sr; break;
        case 2:  s = -sr; c = -cr; break;
        default: s = -cr; c =  sr; break;
    }
}

inline f32 det_sin(f32 x) { f32 s, c; det_sincos(x, s, c); return s; }
inline f32 det_cos(f32 x) { f32 s, c; det_sincos(x, s, c); return c; }

// atan на [0,1]: полином A&S 4.4.49 (нечётный, z = t²), ошибка < 1.5e-4 рад.
inline f32 det_atan_poly(f32 t) {
    const f32 z = t * t;
    return t * (0.9998660f + z * (-0.3302995f +
           z * (0.1801410f + z * (-0.0851330f + z * 0.0208351f))));
}

// atan(x) для любого x: |x|>1 через atan(x) = sign(x)·π/2 − atan(1/|x|).
inline f32 det_atan(f32 x) {
    const f32 ax = std::fabs(x);
    f32 r = (ax <= 1.0f) ? det_atan_poly(ax)
                        : DET_HALF_PI - det_atan_poly(1.0f / ax);
    return (x < 0.0f) ? -r : r;
}

// atan2(y, x) в (−π, π]; квадранты через |x|/|y| и знаки.
inline f32 det_atan2(f32 y, f32 x) {
    if (y == 0.0f) return (x < 0.0f) ? DET_PI : 0.0f;
    if (x == 0.0f) return (y > 0.0f) ? DET_HALF_PI : -DET_HALF_PI;
    const f32 ax = std::fabs(x), ay = std::fabs(y);
    f32 a = (ax >= ay) ? det_atan(ay / ax) : (DET_HALF_PI - det_atan(ax / ay));
    if (x < 0.0f) a = DET_PI - a;
    if (y < 0.0f) a = -a;
    return a;
}

// Поворот вокруг Z на yaw: кватернион из половинного угла.
inline Quat det_yaw_quat(f32 yaw) {
    f32 s, c;
    det_sincos(yaw * 0.5f, s, c);
    return Quat{c, 0.0f, 0.0f, s};
}

// Поворот вокруг произвольной оси (ось нормируется через sqrt).
inline Quat det_axis_angle(Vec3 axis, f32 rad) {
    const Vec3 n = v3_norm(axis);
    if (v3_len2(n) < 1e-12f) return Quat{1.0f, 0.0f, 0.0f, 0.0f};
    f32 s, c;
    det_sincos(rad * 0.5f, s, c);
    return Quat{c, n.x * s, n.y * s, n.z * s};
}

} // namespace fs
