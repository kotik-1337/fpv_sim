// [3] Структуры: ворота и препятствия по архетипам (A3-17 · ТЗ §6.7.4).
// [4] Декорации по секторам и палитре (ТЗ §6.7.5).
//
// Грамматика, а не случайные кубы: каждый архетип собирается параметрической
// функцией (базовая форма → детали → декор), материал берётся из реестра 3e
// (world/texture_gen.h), оттенки — из палитры сектора. Размещение
// детерминировано: jittered grid + Poisson rejection, посадка на террейн
// через world_height_at, коридор трассы и проёмы ворот гарантированно
// свободны.
//
// Детерминизм: единственный источник случайности при размещении — Rng32
// слоя (PCG32); визуальные детали каждого объекта используют локальный
// substream hash(seed, id), не зависящий от порядка отвергнутых попыток.
// Один seed → бит-в-бит одинаковые Track.obs и вершины (structures_hash_*).
#include "world/structures.h"

#include "world/gate_pass.h"   // A3-56: GATE_PASS_DRONE_MARGIN для раскладки ladder
#include "world/loc_dsl.h"     // A3-45: зоны/правила/кит текущей локации
#include "world/texture_gen.h"
#include "world/track.h"
#include "world/terrain.h"
#include "world/world_detmath.h"

#include "core/math.h"
#include "core/constants.h"

#include <cmath>
#include <cstring>

namespace fs {

namespace {

constexpr f32 STRUCT_PI     = 3.14159265358979f;
constexpr f32 STRUCT_TWO_PI = 6.28318530717959f;

// ── Векторные и цветовые помощники ─────────────────────────────────────
Vec3 add3(Vec3 a, Vec3 b, Vec3 c) { return v3_add(v3_add(a, b), c); }
Vec3 col_mul(Vec3 c, f32 k) { return {c.x * k, c.y * k, c.z * k}; }
Vec3 col_mix(Vec3 a, Vec3 b, f32 t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}

// ── Кватернион из ортонормированного базиса ────────────────────────────
// Колонки матрицы поворота x,y,z → кватернион (метод Шеппарда). Базис
// обязан быть правосторонним: x × y = z.
Quat quat_from_basis(Vec3 x, Vec3 y, Vec3 z) {
    const f32 m00 = x.x, m01 = y.x, m02 = z.x;
    const f32 m10 = x.y, m11 = y.y, m12 = z.y;
    const f32 m20 = x.z, m21 = y.z, m22 = z.z;
    const f32 tr = m00 + m11 + m22;
    Quat q = {1.0f, 0.0f, 0.0f, 0.0f};
    if (tr > 0.0f) {
        const f32 s = std::sqrt(tr + 1.0f) * 2.0f;
        q = {0.25f * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s};
    } else if (m00 > m11 && m00 > m22) {
        const f32 s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = {(m21 - m12) / s, 0.25f * s, (m01 + m10) / s, (m02 + m20) / s};
    } else if (m11 > m22) {
        const f32 s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m02 - m20) / s, (m01 + m10) / s, 0.25f * s, (m12 + m21) / s};
    } else {
        const f32 s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25f * s};
    }
    return q_norm(q);
}

// A3-21: только детерминированные sin/cos/atan (world_detmath.h), чтобы
// геометрия структур была бит-в-бит одинаковой на Win/Linux/WASM.
Quat yaw_quat(f32 yaw) { return det_yaw_quat(yaw); }

// ── Базовые эмиттеры ──────────────────────────────────────────────────
// Все грани обходятся CCW снаружи: builder считает нормаль из витка.
// Угол бокса: c + sx·ax + sy·ay + sz·az, где sx/sy/sz — полуоси.
Vec3 box_corner(Vec3 c, Vec3 sx, Vec3 sy, Vec3 sz, f32 ax, f32 ay, f32 az) {
    return add3(c, v3_scale(sx, ax), v3_add(v3_scale(sy, ay), v3_scale(sz, az)));
}

void emit_box(WorldBuilder& b, Vec3 c, Quat q, Vec3 h, MaterialId mat) {
    if (h.x <= 1e-4f || h.y <= 1e-4f || h.z <= 1e-4f) return;
    const Vec3 sx = q_rotate(q, Vec3{h.x, 0.0f, 0.0f});
    const Vec3 sy = q_rotate(q, Vec3{0.0f, h.y, 0.0f});
    const Vec3 sz = q_rotate(q, Vec3{0.0f, 0.0f, h.z});
    // +X
    b.push_quad(box_corner(c, sx, sy, sz,  1, -1, -1),
                box_corner(c, sx, sy, sz,  1,  1, -1),
                box_corner(c, sx, sy, sz,  1,  1,  1),
                box_corner(c, sx, sy, sz,  1, -1,  1), mat);
    // −X
    b.push_quad(box_corner(c, sx, sy, sz, -1, -1, -1),
                box_corner(c, sx, sy, sz, -1, -1,  1),
                box_corner(c, sx, sy, sz, -1,  1,  1),
                box_corner(c, sx, sy, sz, -1,  1, -1), mat);
    // +Y
    b.push_quad(box_corner(c, sx, sy, sz, -1,  1, -1),
                box_corner(c, sx, sy, sz, -1,  1,  1),
                box_corner(c, sx, sy, sz,  1,  1,  1),
                box_corner(c, sx, sy, sz,  1,  1, -1), mat);
    // −Y
    b.push_quad(box_corner(c, sx, sy, sz, -1, -1, -1),
                box_corner(c, sx, sy, sz,  1, -1, -1),
                box_corner(c, sx, sy, sz,  1, -1,  1),
                box_corner(c, sx, sy, sz, -1, -1,  1), mat);
    // +Z
    b.push_quad(box_corner(c, sx, sy, sz, -1, -1,  1),
                box_corner(c, sx, sy, sz,  1, -1,  1),
                box_corner(c, sx, sy, sz,  1,  1,  1),
                box_corner(c, sx, sy, sz, -1,  1,  1), mat);
    // −Z
    b.push_quad(box_corner(c, sx, sy, sz, -1, -1, -1),
                box_corner(c, sx, sy, sz, -1,  1, -1),
                box_corner(c, sx, sy, sz,  1,  1, -1),
                box_corner(c, sx, sy, sz,  1, -1, -1), mat);
}

// Балка между двумя точками: локальный X вдоль оси, Y/Z — толщина.
void emit_beam(WorldBuilder& b, Vec3 p0, Vec3 p1, f32 half_w, f32 half_d, MaterialId mat) {
    const Vec3 d = v3_sub(p1, p0);
    const f32 len = v3_len(d);
    if (len < 1e-4f) return;
    const Vec3 dir = v3_scale(d, 1.0f / len);
    const Vec3 ref = (std::fabs(dir.z) < 0.9f) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 side = v3_norm(v3_cross(dir, ref));
    const Vec3 up = v3_norm(v3_cross(side, dir));
    // X×Y = Z: dir × up = side.
    const Quat q = quat_from_basis(dir, up, side);
    emit_box(b, v3_scale(v3_add(p0, p1), 0.5f), q, Vec3{len * 0.5f, half_w, half_d}, mat);
}

// Призма/усечённый конус с эллиптическим сечением в локальных осях q.
// cap_top/cap_bottom добавляют веерные крышки.
void emit_prism(WorldBuilder& b, Vec3 base, Quat q, f32 rx0, f32 ry0, f32 rx1, f32 ry1,
                f32 h, u32 sides, MaterialId mat, bool cap_top, bool cap_bottom) {
    if (h <= 1e-4f || sides < 3) return;
    for (u32 k = 0; k < sides; ++k) {
        const f32 a0 = STRUCT_TWO_PI * static_cast<f32>(k) / static_cast<f32>(sides);
        const f32 a1 = STRUCT_TWO_PI * static_cast<f32>(k + 1) / static_cast<f32>(sides);
        f32 c0, s0, c1, s1;
        det_sincos(a0, s0, c0);
        det_sincos(a1, s1, c1);
        const Vec3 p00 = v3_add(base, q_rotate(q, Vec3{c0 * rx0, s0 * ry0, 0.0f}));
        const Vec3 p10 = v3_add(base, q_rotate(q, Vec3{c1 * rx0, s1 * ry0, 0.0f}));
        const Vec3 p01 = v3_add(base, q_rotate(q, Vec3{c0 * rx1, s0 * ry1, h}));
        const Vec3 p11 = v3_add(base, q_rotate(q, Vec3{c1 * rx1, s1 * ry1, h}));
        b.push_quad(p00, p10, p11, p01, mat);
        if (cap_top && rx1 > 1e-4f)
            b.push_tri(v3_add(base, q_rotate(q, Vec3{0.0f, 0.0f, h})), p01, p11, mat);
        if (cap_bottom && rx0 > 1e-4f)
            b.push_tri(base, p10, p00, mat);
    }
}

// ── Палитра сектора (3e) как набор оттенков для структур ─────────────
struct Palette {
    Vec3 tint;     // нейтральный множитель вершинного тинта
    Vec3 accent;   // акцент: ворота, маркеры, флаги
    Vec3 rock;     // камень
    Vec3 wood;     // дерево/мачты
    Vec3 foliage;  // листва
    Vec3 ground;   // грунт
};

Palette palette_at(u32 sector) {
    const SectorPalette& p = world_sector_palette(sector);
    Palette out;
    out.tint = world_sector_tint(sector);
    out.accent = p.accent;
    out.rock = p.rock;
    out.wood = p.wood;
    out.foliage = p.foliage;
    out.ground = p.ground;
    return out;
}

// A3-45: палитра гаража (`world_archetype_palette(WORLD_PAL_GARAGE, …)`, 3e).
// Тинт — нейтральный множитель ≈1; бетон берём из rock/ground, акцент
// (hazard/неон) — из accent/glow.
Palette garage_palette_at(u32 sector) {
    const SectorPalette& p = world_archetype_palette(WORLD_PAL_GARAGE, sector);
    Palette out;
    out.tint = p.tint;
    out.accent = p.accent;
    out.rock = p.rock;
    out.wood = p.wood;
    out.foliage = p.foliage;
    out.ground = p.ground;
    return out;
}

// ── Ворота ───────────────────────────────────────────────────────────
// Локальные оси Gate.q (3a): X = ширина, Y = нормаль плоскости (направление
// полёта), Z = вверх.
struct GateFrame {
    Vec3 p;
    Vec3 ex, ey, ez;
};

GateFrame gate_frame(const Gate& g) {
    GateFrame f;
    f.p = g.p;
    f.ex = q_rotate(g.q, Vec3{1.0f, 0.0f, 0.0f});
    f.ey = q_rotate(g.q, Vec3{0.0f, 1.0f, 0.0f});
    f.ez = q_rotate(g.q, Vec3{0.0f, 0.0f, 1.0f});
    return f;
}

Vec3 gate_pt(const GateFrame& f, f32 x, f32 y, f32 z) {
    return add3(f.p, v3_scale(f.ex, x), v3_add(v3_scale(f.ey, y), v3_scale(f.ez, z)));
}

// Квадратная рама: стойки от земли, перекладина, раскосы. Проём
// гарантированно шире 2·half_w по X и half_h по Z над линией.
void emit_gate_square(WorldBuilder& b, const Gate& g, const GateSpec& s, MaterialId mat,
                      const Palette& pal, bool finish) {
    const GateFrame f = gate_frame(g);
    const f32 half_w = s.half_w + s.thickness;
    const f32 top = g.p.z + s.half_h;
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = gate_pt(f, sgn * half_w, 0.0f, 0.0f);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 z0 = ground - 0.15f;
        const f32 hz = (top - z0) * 0.5f;
        b.set_color(pal.tint);
        emit_box(b, Vec3{base.x, base.y, z0 + hz}, g.q, Vec3{s.thickness, s.thickness, hz}, mat);
        b.set_color(col_mul(pal.tint, 0.8f));
        emit_box(b, Vec3{base.x, base.y, ground + 0.10f}, g.q,
                 Vec3{0.30f, 0.30f, 0.10f}, mat);
        b.set_color(pal.accent);
        emit_beam(b, Vec3{base.x, base.y, top - 1.4f},
                  gate_pt(f, sgn * 0.4f, 0.0f, top - s.thickness), 0.05f, 0.05f, mat);
    }
    const f32 beam_c = top - s.thickness;
    if (finish) {
        // Старт/финиш: шахматная перекладина.
        const u32 n = 8;
        for (u32 k = 0; k < n; ++k) {
            const f32 x = -half_w + (2.0f * half_w) *
                          (static_cast<f32>(k) + 0.5f) / static_cast<f32>(n);
            b.set_color((k & 1u) ? Vec3{0.06f, 0.06f, 0.07f} : Vec3{0.95f, 0.95f, 0.92f});
            emit_box(b, gate_pt(f, x, 0.0f, beam_c), g.q,
                     Vec3{half_w / static_cast<f32>(n), s.thickness, s.thickness}, mat);
        }
    } else {
        b.set_color(pal.tint);
        emit_box(b, gate_pt(f, 0.0f, 0.0f, beam_c), g.q,
                 Vec3{half_w, s.thickness, s.thickness}, mat);
        b.set_color(pal.accent);
        emit_box(b, gate_pt(f, 0.0f, 0.0f, top + 0.08f), g.q,
                 Vec3{half_w * 0.6f, s.thickness * 1.5f, 0.06f}, mat);
    }
}

// Кольцевые ворота (hex/ring): sides сегментов в плоскости XZ ворот.
void emit_gate_ring(WorldBuilder& b, const Gate& g, const GateSpec& s, MaterialId mat,
                    const Palette& pal, u32 sides) {
    const GateFrame f = gate_frame(g);
    const f32 r = s.half_w;
    for (u32 k = 0; k < sides; ++k) {
        const f32 a0 = STRUCT_TWO_PI * static_cast<f32>(k) / static_cast<f32>(sides);
        const f32 a1 = STRUCT_TWO_PI * static_cast<f32>(k + 1) / static_cast<f32>(sides);
        f32 s0, c0, s1, c1;
        det_sincos(a0, s0, c0);
        det_sincos(a1, s1, c1);
        const Vec3 p0 = gate_pt(f, c0 * r, 0.0f, s0 * r);
        const Vec3 p1 = gate_pt(f, c1 * r, 0.0f, s1 * r);
        const f32 am = (a0 + a1) * 0.5f;
        f32 sm, cm;
        det_sincos(am, sm, cm);
        const Vec3 radial = v3_norm(v3_add(v3_scale(f.ex, cm),
                                          v3_scale(f.ez, sm)));
        const Vec3 seg = v3_norm(v3_sub(p1, p0));
        // X = сегмент, Y = радиальная ось, Z = нормаль ворот; X×Y = Z.
        const Quat q = quat_from_basis(seg, radial, f.ey);
        const f32 seg_half = v3_len(v3_sub(p1, p0)) * 0.5f;
        b.set_color((k & 1u) ? pal.accent : pal.tint);
        emit_box(b, v3_scale(v3_add(p0, p1), 0.5f), q,
                 Vec3{seg_half, s.thickness, s.thickness}, mat);
    }
}

// Арка: стойки + полукруг над линией.
void emit_gate_arch(WorldBuilder& b, const Gate& g, const GateSpec& s, MaterialId mat,
                    const Palette& pal) {
    const GateFrame f = gate_frame(g);
    const f32 r = s.half_w;
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = gate_pt(f, sgn * r, 0.0f, 0.0f);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 z0 = ground - 0.15f;
        const f32 hz = (g.p.z - z0) * 0.5f;
        b.set_color(pal.tint);
        emit_box(b, Vec3{base.x, base.y, z0 + hz}, g.q, Vec3{s.thickness, s.thickness, hz}, mat);
        b.set_color(col_mul(pal.tint, 0.8f));
        emit_box(b, Vec3{base.x, base.y, ground + 0.10f}, g.q,
                 Vec3{0.30f, 0.30f, 0.10f}, mat);
    }
    const u32 n = 6;
    for (u32 k = 0; k < n; ++k) {
        const f32 a0 = STRUCT_PI * static_cast<f32>(k) / static_cast<f32>(n);
        const f32 a1 = STRUCT_PI * static_cast<f32>(k + 1) / static_cast<f32>(n);
        f32 s0, c0, s1, c1;
        det_sincos(a0, s0, c0);
        det_sincos(a1, s1, c1);
        const Vec3 p0 = gate_pt(f, c0 * r, 0.0f, s0 * r);
        const Vec3 p1 = gate_pt(f, c1 * r, 0.0f, s1 * r);
        const f32 am = (a0 + a1) * 0.5f;
        f32 sm, cm;
        det_sincos(am, sm, cm);
        const Vec3 radial = v3_norm(v3_add(v3_scale(f.ex, cm),
                                          v3_scale(f.ez, sm)));
        const Vec3 seg = v3_norm(v3_sub(p1, p0));
        const Quat q = quat_from_basis(seg, radial, f.ey);
        const f32 seg_half = v3_len(v3_sub(p1, p0)) * 0.5f;
        b.set_color((k & 1u) ? pal.tint : col_mul(pal.tint, 0.9f));
        emit_box(b, v3_scale(v3_add(p0, p1), 0.5f), q,
                 Vec3{seg_half, s.thickness, s.thickness}, mat);
    }
}

// Легаси-диспетчер (type без class-битов): 4 архетипа A3-17.
void emit_gate_legacy(WorldBuilder& b, const Gate& g, u32 arch, MaterialId mat,
                      const Palette& pal, bool finish) {
    const GateSpec spec = gate_archetype_spec(static_cast<u16>(arch));
    switch (arch) {
        case GATE_ARCH_SQUARE: emit_gate_square(b, g, spec, mat, pal, finish); break;
        case GATE_ARCH_HEX:    emit_gate_ring(b, g, spec, mat, pal, 6); break;
        case GATE_ARCH_RING:   emit_gate_ring(b, g, spec, mat, pal, 10); break;
        default:               emit_gate_arch(b, g, spec, mat, pal); break;
    }
}

// ── Таксономия v2 (A3-32): параметрические эмиттеры по классам ────────
// Все формы собираются из тех же базовых эмиттеров (box/beam/prism):
// грамматика класса, а не случайный куб. hw/hh берутся из GateClassSpec.

// Стойки от земли до top с пятой; общая часть прямоугольных рам.
void emit_gate_posts(WorldBuilder& b, const Gate& g, const GateFrame& f,
                     f32 half_w, f32 top, f32 thick, MaterialId mat,
                     const Palette& pal, bool braces) {
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = gate_pt(f, sgn * (half_w + thick), 0.0f, 0.0f);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 z0 = ground - 0.15f;
        if (top - z0 < 0.2f) continue;
        const f32 hz = (top - z0) * 0.5f;
        b.set_color(pal.tint);
        emit_box(b, Vec3{base.x, base.y, z0 + hz}, g.q, Vec3{thick, thick, hz}, mat);
        b.set_color(col_mul(pal.tint, 0.8f));
        emit_box(b, Vec3{base.x, base.y, ground + 0.10f}, g.q,
                 Vec3{0.30f, 0.30f, 0.10f}, mat);
        if (braces) {
            b.set_color(pal.accent);
            emit_beam(b, Vec3{base.x, base.y, top - 1.2f},
                      gate_pt(f, sgn * 0.4f, 0.0f, top - thick), 0.04f, 0.04f, mat);
        }
    }
}

// Прямоугольная рама: square/champ/micro/start и наклонные dive/launch.
void emit_gate_rect_v2(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                       MaterialId mat, const Palette& pal, bool checkered_top,
                       bool braces, u32 variant) {
    const GateFrame f = gate_frame(g);
    const f32 top = g.p.z + s.half_h;
    emit_gate_posts(b, g, f, s.half_w, top, s.thickness, mat, pal, braces);
    const f32 beam_c = top - s.thickness;
    if (checkered_top) {
        const u32 n = 8;
        for (u32 k = 0; k < n; ++k) {
            const f32 x = -s.half_w + (2.0f * s.half_w) *
                          (static_cast<f32>(k) + 0.5f) / static_cast<f32>(n);
            b.set_color((k & 1u) ? Vec3{0.06f, 0.06f, 0.07f} : Vec3{0.95f, 0.95f, 0.92f});
            emit_box(b, gate_pt(f, x, 0.0f, beam_c), g.q,
                     Vec3{s.half_w / static_cast<f32>(n), s.thickness, s.thickness}, mat);
        }
        // Тайминг-планка и стартовые огни.
        b.set_color(pal.accent);
        emit_box(b, gate_pt(f, 0.0f, 0.0f, top + 0.10f), g.q,
                 Vec3{s.half_w * 0.8f, s.thickness * 1.2f, 0.05f}, mat);
        for (u32 k = 0; k < 3; ++k) {
            b.set_color(k == 0 ? Vec3{0.90f, 0.15f, 0.10f}
                              : (k == 1 ? Vec3{0.95f, 0.75f, 0.10f}
                                        : Vec3{0.15f, 0.85f, 0.25f}));
            emit_box(b, gate_pt(f, (static_cast<f32>(k) - 1.0f) * 0.35f, 0.0f,
                                top + 0.28f), g.q, Vec3{0.10f, 0.06f, 0.10f}, mat);
        }
    } else {
        b.set_color(pal.tint);
        emit_box(b, gate_pt(f, 0.0f, 0.0f, beam_c), g.q,
                 Vec3{s.half_w, s.thickness, s.thickness}, mat);
        // Кант-акцент: у эмиссивных классов яркий, у остальных приглушённый.
        b.set_color(s.emissive ? pal.accent : col_mul(pal.tint, 0.9f));
        emit_box(b, gate_pt(f, 0.0f, 0.0f, top + 0.06f), g.q,
                 Vec3{s.half_w * 0.55f, s.thickness * 1.4f, 0.05f}, mat);
    }
    if (braces) {
        b.set_color(col_mul(pal.tint, 0.85f));
        emit_beam(b, gate_pt(f, -s.half_w, 0.0f, top - 0.3f),
                  gate_pt(f, s.half_w * 0.5f, 0.0f, g.p.z), 0.04f, 0.04f, mat);
        emit_beam(b, gate_pt(f, s.half_w, 0.0f, top - 0.3f),
                  gate_pt(f, -s.half_w * 0.5f, 0.0f, g.p.z), 0.04f, 0.04f, mat);
    }
    (void)variant;
}

// Кольцо/шестиугольник: эллипс rx×rz в плоскости ворот + две опоры до земли.
void emit_gate_ring_v2(WorldBuilder& b, const Gate& g, f32 rx, f32 rz, f32 thick,
                       u32 sides, MaterialId mat, const Palette& pal, u32 variant) {
    const GateFrame f = gate_frame(g);
    for (u32 k = 0; k < sides; ++k) {
        const f32 a0 = STRUCT_TWO_PI * static_cast<f32>(k) / static_cast<f32>(sides);
        const f32 a1 = STRUCT_TWO_PI * static_cast<f32>(k + 1) / static_cast<f32>(sides);
        f32 s0, c0, s1, c1;
        det_sincos(a0, s0, c0);
        det_sincos(a1, s1, c1);
        const Vec3 p0 = gate_pt(f, c0 * rx, 0.0f, s0 * rz);
        const Vec3 p1 = gate_pt(f, c1 * rx, 0.0f, s1 * rz);
        const f32 am = (a0 + a1) * 0.5f;
        f32 sm, cm;
        det_sincos(am, sm, cm);
        // Нормаль эллипса: градиент (x/rx², z/rz²) в локальных осях.
        const Vec3 radial = v3_norm(v3_add(v3_scale(f.ex, cm / (rx * rx)),
                                          v3_scale(f.ez, sm / (rz * rz))));
        const Vec3 seg = v3_norm(v3_sub(p1, p0));
        const Quat q = quat_from_basis(seg, radial, f.ey);
        const f32 seg_half = v3_len(v3_sub(p1, p0)) * 0.5f;
        b.set_color((k & 1u) ? pal.accent : pal.tint);
        emit_box(b, v3_scale(v3_add(p0, p1), 0.5f), q,
                 Vec3{seg_half, thick, thick}, mat);
    }
    // Опоры: кольцо не висит в воздухе (правило «всё стоит на поверхности»).
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const f32 ax = sgn * rx * 0.5f;
        const f32 az = -rz * 0.866f;
        const Vec3 base = gate_pt(f, ax, 0.0f, az);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 z0 = ground - 0.10f;
        const f32 hz = (base.z - z0) * 0.5f;
        if (hz <= 0.05f) continue;
        b.set_color(col_mul(pal.tint, 0.85f));
        emit_box(b, Vec3{base.x, base.y, z0 + hz}, g.q, Vec3{thick, thick, hz}, mat);
        emit_box(b, Vec3{base.x, base.y, ground + 0.08f}, g.q,
                 Vec3{0.24f, 0.24f, 0.08f}, mat);
    }
    (void)variant;
}

// Арка: стойки + полуэллипс над линией.
void emit_gate_arch_v2(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                       MaterialId mat, const Palette& pal) {
    const GateFrame f = gate_frame(g);
    const f32 rx = s.half_w, rz = s.half_h;
    emit_gate_posts(b, g, f, rx, g.p.z, s.thickness, mat, pal, false);
    const u32 n = 6;
    for (u32 k = 0; k < n; ++k) {
        const f32 a0 = STRUCT_PI * static_cast<f32>(k) / static_cast<f32>(n);
        const f32 a1 = STRUCT_PI * static_cast<f32>(k + 1) / static_cast<f32>(n);
        f32 s0, c0, s1, c1;
        det_sincos(a0, s0, c0);
        det_sincos(a1, s1, c1);
        const Vec3 p0 = gate_pt(f, c0 * rx, 0.0f, s0 * rz);
        const Vec3 p1 = gate_pt(f, c1 * rx, 0.0f, s1 * rz);
        const f32 am = (a0 + a1) * 0.5f;
        f32 sm, cm;
        det_sincos(am, sm, cm);
        const Vec3 radial = v3_norm(v3_add(v3_scale(f.ex, cm / (rx * rx)),
                                          v3_scale(f.ez, sm / (rz * rz))));
        const Vec3 seg = v3_norm(v3_sub(p1, p0));
        const Quat q = quat_from_basis(seg, radial, f.ey);
        const f32 seg_half = v3_len(v3_sub(p1, p0)) * 0.5f;
        b.set_color((k & 1u) ? pal.tint : col_mul(pal.tint, 0.9f));
        emit_box(b, v3_scale(v3_add(p0, p1), 0.5f), q,
                 Vec3{seg_half, s.thickness, s.thickness}, mat);
    }
    b.set_color(pal.accent);
    emit_box(b, gate_pt(f, 0.0f, 0.0f, rz), g.q, Vec3{rx * 0.35f, s.thickness, 0.04f}, mat);
}

// Lite glowing: мини-рама 19″ с LED-углами (эмиссия = яркий vertex color).
void emit_gate_lite(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                    MaterialId mat, const Palette& pal) {
    const GateFrame f = gate_frame(g);
    const Vec3 glow = col_mul(pal.accent, 1.6f);
    const f32 hw = s.half_w, hh = s.half_h, th = s.thickness;
    b.set_color(glow);
    // Четыре стороны рамки.
    emit_box(b, gate_pt(f, 0.0f, 0.0f, hh), g.q, Vec3{hw, th, th}, mat);
    emit_box(b, gate_pt(f, 0.0f, 0.0f, -hh), g.q, Vec3{hw, th, th}, mat);
    emit_box(b, gate_pt(f, -hw, 0.0f, 0.0f), g.q, Vec3{th, th, hh}, mat);
    emit_box(b, gate_pt(f, hw, 0.0f, 0.0f), g.q, Vec3{th, th, hh}, mat);
    // Угловые LED-блоки.
    for (u32 k = 0; k < 4; ++k) {
        const f32 sx = (k & 1u) ? 1.0f : -1.0f;
        const f32 sz = (k & 2u) ? 1.0f : -1.0f;
        b.set_color(k & 1u ? glow : pal.tint);
        emit_box(b, gate_pt(f, sx * hw, 0.0f, sz * hh), g.q,
                 Vec3{th * 2.2f, th * 2.2f, th * 2.2f}, mat);
    }
    // Тонкие стойки до земли.
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = gate_pt(f, sgn * hw, 0.0f, -hh);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 z0 = ground - 0.10f;
        const f32 hz = (base.z - z0) * 0.5f;
        if (hz <= 0.05f) continue;
        b.set_color(col_mul(pal.tint, 0.8f));
        emit_box(b, Vec3{base.x, base.y, z0 + hz}, g.q, Vec3{th, th, hz}, mat);
    }
}

// Flags/slalom: две мачты с полотнищами, проём не ограничен (маска plane).
// Порядок эмиссии: сначала обе мачты (один материал), потом оба полотнища:
// секции builder'а не дробятся переключением материала.
void emit_gate_flags(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                     MaterialId mat, const Palette& pal, u32 variant) {
    const GateFrame f = gate_frame(g);
    const f32 top = g.p.z + s.half_h;
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 base = gate_pt(f, sgn * s.half_w, 0.0f, 0.0f);
        const f32 ground = world_height_at(base.x, base.y);
        const f32 hz = (top - ground) * 0.5f;
        if (hz <= 0.1f) continue;
        b.set_color(pal.wood);
        emit_box(b, Vec3{base.x, base.y, ground + hz}, g.q, Vec3{0.06f, 0.06f, hz}, mat);
    }
    const Vec3 ex = q_rotate(g.q, Vec3{1.0f, 0.0f, 0.0f});
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        const Vec3 top_p = gate_pt(f, sgn * s.half_w, 0.0f, s.half_h);
        const Vec3 p1 = v3_add(top_p, v3_scale(ex, -sgn * 0.7f));
        const Vec3 p2 = v3_add(p1, Vec3{0.0f, 0.0f, -0.45f});
        const Vec3 p3 = v3_add(top_p, Vec3{0.0f, 0.0f, -0.45f});
        b.set_color((side ^ (variant & 1u)) ? pal.accent : col_mul(pal.accent, 0.8f));
        b.push_quad(top_p, p1, p2, p3, WORLD_MAT_GATE_FLAG);
        b.push_quad(p3, p2, p1, top_p, WORLD_MAT_GATE_FLAG);
    }
}

// Ladder/tower/double: три проёма square в одной раме (маска multi-rect).
// A3-56: раскладка симметрична Gate.p (центры проёмов 0, ±pitch) и совпадает
// с хит-зоной MULTI_RECT: шаг и толщина перекладины берутся из общих формул
// structures.h, перекладина занимает ровно промежуток между хит-зонами
// соседних проёмов. Раньше проёмы стояли со сдвигом 0.125 м и были выше
// хит-зоны - реальный проём отвергался детекцией (A6-19-5).
void emit_gate_ladder(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                      MaterialId mat, const Palette& pal, u32 variant) {
    const GateFrame f = gate_frame(g);
    const f32 step = ladder_pitch(s.half_h);
    const f32 cross = ladder_crossbar_half(s.half_h, GATE_PASS_DRONE_MARGIN);
    const f32 top = g.p.z + 1.5f * step + cross;   // верх последней перекладины
    emit_gate_posts(b, g, f, s.half_w, top, s.thickness, mat, pal, false);
    for (u32 k = 0; k < 4; ++k) {
        const f32 z = g.p.z + (static_cast<f32>(k) - 1.5f) * step;
        b.set_color((k & 1u) ? pal.accent : pal.tint);
        emit_box(b, gate_pt(f, 0.0f, 0.0f, z), g.q,
                 Vec3{s.half_w, s.thickness, cross}, mat);
    }
    b.set_color(col_mul(pal.tint, 0.85f));
    emit_beam(b, gate_pt(f, -s.half_w, 0.0f, g.p.z - step),
              gate_pt(f, s.half_w, 0.0f, g.p.z + step), 0.03f, 0.03f, mat);
    (void)variant;
}

// A3-34: LED-полоса ворот. Эмиссия непрозрачная (без blend): эмиссивный
// тайл атласа (gate_state_material) + предкомпенсированный вершинный цвет
// состояния (gate_state_vertex_color), не зависящий от u_light и палитры.
// Вызывается отдельной фазой после всех рам: LED всех ворот идут подряд
// одним материалом = одна секция = один draw call.
constexpr u32 GATE_LED_BOXES = 3;                      // верх + две стойки
constexpr u32 GATE_LED_VERTS = GATE_LED_BOXES * 36u;   // box = 6 граней × 6 вершин

void emit_gate_led(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                   GateState state) {
    if (gate_type_class(g.type) == GATE_CLASS_CHECK) return;   // невидимый
    // Наклонные классы эмитятся с тем же наклоном, что и рама (см. emit_gate_v2).
    Gate gt = g;
    if (gate_type_class(g.type) == GATE_CLASS_DIVE)
        gt.q = q_mul(g.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, -0.52f));
    else if (gate_type_class(g.type) == GATE_CLASS_LAUNCH)
        gt.q = q_mul(g.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, 1.05f));

    const GateFrame f = gate_frame(gt);
    const MaterialId mat = gate_state_material(state);
    const f32 th = s.thickness;
    b.set_color(gate_state_vertex_color(state));
    // Верхняя LED-перекладина.
    emit_box(b, gate_pt(f, 0.0f, 0.0f, gt.p.z + s.half_h), gt.q,
             Vec3{s.half_w, th * 1.15f, th * 0.55f}, mat);
    // Вертикальные LED-полосы по стойкам (внутри проёма на 0.72 ширины).
    const f32 hz = s.half_h * 0.5f;
    for (u32 side = 0; side < 2; ++side) {
        const f32 sgn = side ? 1.0f : -1.0f;
        emit_box(b, gate_pt(f, sgn * s.half_w * 0.72f, 0.0f, gt.p.z + hz), gt.q,
                 Vec3{th * 0.55f, th * 0.9f, hz}, mat);
    }
}

// Диспетчер v2: класс из старших битов type.
void emit_gate_v2(WorldBuilder& b, const Gate& g, const GateClassSpec& s,
                  MaterialId mat, const Palette& pal, bool finish) {
    const u32 variant = gate_type_variant(g.type);
    switch (gate_type_class(g.type)) {
        case GATE_CLASS_HEX:
            emit_gate_ring_v2(b, g, s.half_w * 1.1547005f, s.half_h * 1.1547005f,
                              s.thickness, 6, mat, pal, variant);
            break;
        case GATE_CLASS_RING:
            emit_gate_ring_v2(b, g, s.half_w, s.half_h, s.thickness, 10, mat, pal, variant);
            break;
        case GATE_CLASS_ARCH:
            emit_gate_arch_v2(b, g, s, mat, pal);
            break;
        case GATE_CLASS_LITE:
            emit_gate_lite(b, g, s, mat, pal);
            break;
        case GATE_CLASS_FLAGS:
            emit_gate_flags(b, g, s, mat, pal, variant);
            break;
        case GATE_CLASS_LADDER:
            emit_gate_ladder(b, g, s, mat, pal, variant);
            break;
        case GATE_CLASS_CHECK:
            // Невидимый чекпоинт: только хит-зона, геометрии нет.
            break;
        case GATE_CLASS_DIVE: {
            Gate gt = g;
            gt.q = q_mul(g.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, -0.52f));  // −30°
            emit_gate_rect_v2(b, gt, s, mat, pal, false, false, variant);
        } break;
        case GATE_CLASS_LAUNCH: {
            Gate gt = g;
            gt.q = q_mul(g.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, 1.05f));   // +60°
            emit_gate_rect_v2(b, gt, s, mat, pal, false, false, variant);
        } break;
        case GATE_CLASS_START:
            emit_gate_rect_v2(b, g, s, mat, pal, true, true, variant);
            break;
        case GATE_CLASS_CHAMP:
            emit_gate_rect_v2(b, g, s, mat, pal, false, true, variant);
            break;
        case GATE_CLASS_MICRO:
            emit_gate_rect_v2(b, g, s, mat, pal, false, true, variant);
            break;
        default:
            emit_gate_rect_v2(b, g, s, mat, pal, finish, false, variant);
            break;
    }
}

// ── Препятствия ──────────────────────────────────────────────────────
// Коллизионный бокс Obstacle: p — центр, q — ориентация, half — полуразмеры.
// Для «портальных» архетипов (арка/рамка) коллизия описывает верхнюю балку,
// ноги остаются визуальными: сквозь проём можно пролететь.

constexpr f32 STRUCT_GRID_STEP = 4.0f;   // шаг jittered grid, м
constexpr f32 STRUCT_GRID_JITTER = 1.8f;
constexpr u32 STRUCT_TRACK_SAMPLES = 192;

struct PlaceCtx {
    Vec3 pts[STRUCT_TRACK_SAMPLES];
    u32 n;
};

f32 dist_to_track_xy(const PlaceCtx& c, f32 x, f32 y, Vec3* nearest) {
    f32 best = 1e30f;
    Vec3 best_p = {0.0f, 0.0f, 0.0f};
    for (u32 i = 0; i < c.n; ++i) {
        const Vec3& a = c.pts[i];
        const Vec3& bb = c.pts[(i + 1) % c.n];
        const f32 ex = bb.x - a.x, ey = bb.y - a.y;
        const f32 l2 = ex * ex + ey * ey;
        f32 t = 0.0f;
        if (l2 > 1e-9f) t = clampf(((x - a.x) * ex + (y - a.y) * ey) / l2, 0.0f, 1.0f);
        const f32 px = a.x + ex * t, py = a.y + ey * t;
        const f32 dx = x - px, dy = y - py;
        const f32 d2 = dx * dx + dy * dy;
        if (d2 < best) {
            best = d2;
            best_p = Vec3{px, py, a.z + (bb.z - a.z) * t};
        }
    }
    if (nearest) *nearest = best_p;
    return std::sqrt(best);
}

void track_points_init(PlaceCtx& c) {
    c.n = STRUCT_TRACK_SAMPLES;
    for (u32 i = 0; i < c.n; ++i) {
        Vec3 p, tan;
        const f32 u = static_cast<f32>(i) / static_cast<f32>(c.n);
        if (!track_layout_at(u, p, tan)) {
            // Слой [1] не отработал: запасное кольцо, чтобы мир не был пустым.
            const f32 a = STRUCT_TWO_PI * u;
            f32 sa, ca;
            det_sincos(a, sa, ca);
            p = Vec3{42.0f * ca, 42.0f * sa, 1.5f};
        }
        c.pts[i] = p;
    }
}

u32 sector_at(const Track& t, f32 x, f32 y) {
    u32 best = 0;
    f32 bd = 1e30f;
    for (u32 i = 0; i < t.sector_count && i < SECTOR_COUNT; ++i) {
        const f32 dx = x - t.sector[i].center.x;
        const f32 dy = y - t.sector[i].center.y;
        const f32 d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// Свободна ли зона проёма ворот: капсула радиуса R и глубины depth вдоль
// нормали ворот. Гарантирует, что препятствия не заходят в проём.
// r расширяет капсулу на габарит объекта (OBB-радиус в плане).
bool gate_clear_r(const Track& t, Vec3 p, f32 r) {
    for (u32 i = 0; i < t.gate_count && i < GATE_COUNT; ++i) {
        const Vec3 d = v3_sub(p, t.gate[i].p);
        const Vec3 n = q_rotate(t.gate[i].q, Vec3{0.0f, 1.0f, 0.0f});
        const f32 along = v3_dot(d, n);
        if (std::fabs(along) > STRUCT_GATE_CLEAR_DEPTH + r) continue;
        const Vec3 radial = v3_sub(d, v3_scale(n, along));
        const f32 rr = STRUCT_GATE_CLEAR_R + r;
        if (v3_len2(radial) < rr * rr) return false;
    }
    return true;
}

bool gate_clear(const Track& t, Vec3 p) { return gate_clear_r(t, p, 0.0f); }

f32 obs_radius(const Obstacle& o) {
    return std::sqrt(o.half.x * o.half.x + o.half.y * o.half.y);
}

// 2D-проекция OBB препятствия на плоскость XY (для точной проверки
// пересечения: полуразмеры вдоль горизонтальных осей).
struct Obb2 {
    f32 cx, cy;
    f32 ax0x, ax0y, ax1x, ax1y;   // единичные оси
    f32 h0, h1;                  // полуразмеры вдоль осей
};

Obb2 obb2_of(const Obstacle& o) {
    Obb2 r;
    r.cx = o.p.x;
    r.cy = o.p.y;
    const Vec3 x = q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 y = q_rotate(o.q, Vec3{0.0f, 1.0f, 0.0f});
    f32 lx = std::sqrt(x.x * x.x + x.y * x.y);
    f32 ly = std::sqrt(y.x * y.x + y.y * y.y);
    if (lx < 1e-6f) { lx = 1.0f; r.ax0x = 1.0f; r.ax0y = 0.0f; }
    else { r.ax0x = x.x / lx; r.ax0y = x.y / lx; }
    if (ly < 1e-6f) { ly = 1.0f; r.ax1x = 0.0f; r.ax1y = 1.0f; }
    else { r.ax1x = y.x / ly; r.ax1y = y.y / ly; }
    r.h0 = o.half.x * lx;
    r.h1 = o.half.y * ly;
    return r;
}

// Теорема о разделяющей оси для двух прямоугольников: пересечение есть,
// только если ни одна из четырёх осей не разделяет проекции.
bool obb2_overlap(const Obb2& a, const Obb2& b) {
    const f32 dx = b.cx - a.cx, dy = b.cy - a.cy;
    const f32 axes[4][2] = {{a.ax0x, a.ax0y}, {a.ax1x, a.ax1y},
                            {b.ax0x, b.ax0y}, {b.ax1x, b.ax1y}};
    for (u32 k = 0; k < 4; ++k) {
        const f32 lx = axes[k][0], ly = axes[k][1];
        const f32 dist = std::fabs(dx * lx + dy * ly);
        const f32 ra = std::fabs(a.ax0x * lx + a.ax0y * ly) * a.h0 +
                       std::fabs(a.ax1x * lx + a.ax1y * ly) * a.h1;
        const f32 rb = std::fabs(b.ax0x * lx + b.ax0y * ly) * b.h0 +
                       std::fabs(b.ax1x * lx + b.ax1y * ly) * b.h1;
        if (dist > ra + rb) return false;
    }
    return true;
}

// Poisson-подобное правило: не меньше OBSTACLE_MIN_DIST между центрами
// и никаких пересечений объёмов (точный SAT по 2D-проекции). clearance
// анкера может требовать большего зазора, чем базовый минимум.
bool poisson_ok(const Track& t, const Obstacle& o, f32 clearance) {
    const f32 min_d = clearance > STRUCT_OBSTACLE_MIN_DIST ? clearance
                                                          : STRUCT_OBSTACLE_MIN_DIST;
    const Obb2 b = obb2_of(o);
    const f32 b_circ = std::sqrt(b.h0 * b.h0 + b.h1 * b.h1);
    for (u32 i = 0; i < t.obs_count; ++i) {
        const f32 dx = o.p.x - t.obs[i].p.x;
        const f32 dy = o.p.y - t.obs[i].p.y;
        const f32 d2 = dx * dx + dy * dy;
        if (d2 < min_d * min_d) return false;
        const Obb2 a = obb2_of(t.obs[i]);
        const f32 a_circ = std::sqrt(a.h0 * a.h0 + a.h1 * a.h1);
        const f32 sep = a_circ + b_circ;
        if (d2 > sep * sep) continue;   // заведомо далеко
        if (obb2_overlap(a, b)) return false;
    }
    return true;
}

bool near_obstacle(const Track& t, Vec3 p, f32 margin) {
    for (u32 i = 0; i < t.obs_count; ++i) {
        const f32 dx = p.x - t.obs[i].p.x;
        const f32 dy = p.y - t.obs[i].p.y;
        const f32 need = margin + obs_radius(t.obs[i]);
        if (dx * dx + dy * dy < need * need) return true;
    }
    return false;
}

bool make_obstacle(u16 arch, Vec3 ground, Vec3 nearest, Rng32& rng, Obstacle& o,
                   f32 scale) {
    const f32 slope = world_slope_at(ground.x, ground.y);
    if (slope > 0.85f) return false;

    o.p = ground;
    o.q = yaw_quat(rng.range(0.0f, STRUCT_TWO_PI));
    o.half = Vec3{1.0f, 1.0f, 1.0f};
    o.type = arch;
    o.id = 0;

    const Vec3 to_track = v3_norm(Vec3{nearest.x - ground.x, nearest.y - ground.y, 0.0f});
    const f32 face_yaw = (v3_len2(to_track) > 1e-6f) ? det_atan2(to_track.y, to_track.x)
                                                     : 0.0f;

    switch (arch) {
        case OBS_ARCH_BLOCK: {
            const f32 sx = rng.range(0.8f, 1.8f), sy = rng.range(0.8f, 1.8f);
            const f32 sz = rng.range(0.6f, 1.5f);
            o.half = Vec3{sx, sy, sz};
            o.p = Vec3{ground.x, ground.y, ground.z + sz * 0.9f};
        } break;
        case OBS_ARCH_COLUMN: {
            if (slope > 0.5f) return false;
            const f32 r = rng.range(0.35f, 0.7f);
            const f32 h = rng.range(4.0f, 9.0f);
            o.half = Vec3{r, r, h * 0.5f};
            o.p = Vec3{ground.x, ground.y, ground.z + h * 0.5f};
        } break;
        case OBS_ARCH_ARCH: {
            if (slope > 0.55f) return false;
            const f32 span = rng.range(2.2f, 4.2f);
            const f32 depth = rng.range(0.35f, 0.6f);
            const f32 leg_h = rng.range(2.5f, 5.0f);
            const f32 beam = rng.range(0.35f, 0.6f);
            o.q = yaw_quat(face_yaw + STRUCT_PI * 0.5f);
            o.half = Vec3{span, depth, beam};
            o.p = Vec3{ground.x, ground.y, ground.z + leg_h + beam};
        } break;
        case OBS_ARCH_CONE: {
            const f32 r = rng.range(0.6f, 1.0f);
            const f32 h = rng.range(1.4f, 2.8f);
            o.half = Vec3{r, r, h * 0.5f};
            o.p = Vec3{ground.x, ground.y, ground.z + h * 0.5f};
        } break;
        case OBS_ARCH_FRAME: {
            if (slope > 0.55f) return false;
            const f32 span = rng.range(1.5f, 3.0f);
            const f32 leg_h = rng.range(2.5f, 4.5f);
            const f32 bar = rng.range(0.25f, 0.45f);
            o.q = yaw_quat(face_yaw + STRUCT_PI * 0.5f);
            o.half = Vec3{span, bar, bar};
            o.p = Vec3{ground.x, ground.y, ground.z + leg_h};
        } break;
        case OBS_ARCH_SLAB: {
            const f32 sx = rng.range(1.2f, 2.4f), sy = rng.range(0.15f, 0.3f);
            const f32 sz = rng.range(0.8f, 1.5f);
            // A3-21: порядок вызовов rng фиксирован отдельными операторами:
            // порядок вычисления аргументов функции в C++ не определён
            // (GCC и Clang дают разные миры при двух rng в одном выражении).
            const f32 yaw = rng.range(0.0f, STRUCT_TWO_PI);
            const f32 tilt = rng.range(0.35f, 0.6f);
            o.q = q_mul(yaw_quat(yaw), det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, tilt));
            o.half = Vec3{sx, sy, sz};
            o.p = Vec3{ground.x, ground.y, ground.z + sz * 1.1f};
        } break;
        case OBS_ARCH_TOWER: {
            if (slope > 0.55f) return false;
            const f32 r = rng.range(0.9f, 1.8f);
            const f32 h = rng.range(8.0f, 16.0f);
            o.half = Vec3{r, r, h * 0.5f};
            o.p = Vec3{ground.x, ground.y, ground.z + h * 0.5f};
        } break;
        default: {   // OBS_ARCH_BARRIER
            const f32 len = rng.range(2.0f, 4.0f);
            const f32 th = rng.range(0.25f, 0.45f);
            const f32 h = rng.range(1.0f, 2.2f);
            o.q = yaw_quat(face_yaw + STRUCT_PI * 0.5f);
            o.half = Vec3{len, th, h * 0.5f};
            o.p = Vec3{ground.x, ground.y, ground.z + h * 0.5f};
        } break;
    }
    // Иерархия 1-3-9: масштаб модуля задаёт уровень (hero крупнее filler).
    // Высота и полуразмеры масштабируются от земли, центр остаётся на грунте.
    o.half = v3_scale(o.half, scale);
    o.p.z = ground.z + (o.p.z - ground.z) * scale;
    return true;
}

// Точное (с запасом) число вершин меша архетипа: бюджет проверяется ДО
// размещения, чтобы builder не переполнился при эмиссии. Верхняя оценка по
// всем вариантам силуэта и уровню детализации (A3-39).
u32 obstacle_vert_cost(u16 arch, u8 tier) {
    (void)tier;   // верхняя оценка покрывает максимальную детализацию
    switch (arch) {
        case OBS_ARCH_BLOCK:   return 168;
        case OBS_ARCH_COLUMN:  return 312;
        case OBS_ARCH_ARCH:    return 360;
        case OBS_ARCH_CONE:    return 168;
        case OBS_ARCH_FRAME:   return 192;
        case OBS_ARCH_SLAB:    return 156;
        case OBS_ARCH_TOWER:   return 336;
        // A3-45: гаражный кит (фактическая эмиссия ниже оценки).
        case OBS_ARCH_CAR:      return 312;
        case OBS_ARCH_GCOLUMN:  return 240;
        case OBS_ARCH_GBARRIER: return 144;
        default:               return 228;
    }
}

// ── A3-39: параметрические варианты модулей ───────────────────────────
// Каждый архетип собирается из 3+ силуэтов (PROP_MAX_VARIANTS), а уровень
// иерархии задаёт детализацию: hero подробнее filler. Силуэт важнее
// мелочей: вариант должен читаться на фоне неба и отличаться от соседей.

// Число вариантов модуля: у части архетипов больше трёх (A3-41 расширит до 5).
u32 obstacle_variant_count(u16 arch) {
    switch (arch) {
        case OBS_ARCH_COLUMN: return 4;
        case OBS_ARCH_CONE:   return 4;
        default:              return 3;
    }
}

// Скальный ярусный силуэт: усечённые призмы с фазой поворота по слоям.
// Низ шире верха (taper), цвет светлеет к вершине. Стоит на base (z = 0).
void emit_rock_stack(WorldBuilder& b, Vec3 base, Quat q, f32 r, f32 h,
                     u32 sides, u32 layers, f32 taper, MaterialId mat,
                     Vec3 tint_lo, Vec3 tint_hi, f32 phase) {
    f32 z = 0.0f;
    const f32 lh = h / static_cast<f32>(layers);
    for (u32 k = 0; k < layers; ++k) {
        const f32 f0 = static_cast<f32>(k) / static_cast<f32>(layers);
        const f32 f1 = static_cast<f32>(k + 1) / static_cast<f32>(layers);
        const f32 ra = r * (1.0f - taper * f0);
        const f32 rb = r * (1.0f - taper * f1);
        const Quat qq = q_mul(q, det_yaw_quat(phase + static_cast<f32>(k) * 0.6f));
        b.set_color(col_mix(tint_lo, tint_hi, f1));
        emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, z}), qq, ra, ra * 0.9f, rb, rb * 0.9f,
                   lh, sides, mat, k + 1 == layers, false);
        z += lh;
    }
}

// Детализация по уровню: 0 filler, 1 supporting, 2 hero.
u32 tier_detail(u8 tier) {
    return tier == PROP_TIER_HERO ? 2u : (tier == PROP_TIER_SUPPORTING ? 1u : 0u);
}

void emit_block(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
                Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const Vec3 h = o.half;
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, h.z});
    const Vec3 tint = col_mul(col_mix(pal.tint, pal.rock, 0.45f),
                             1.0f + rng.range(-0.06f, 0.06f));
    switch (variant % 3u) {
        case 0:   // валун: ярусная скала
            emit_rock_stack(b, base, o.q, h.x, h.z * 2.0f, 6, 2 + detail, 0.32f, mat,
                            tint, col_mul(tint, 1.18f), rng.range(0.0f, 1.0f));
            break;
        case 1:   // расколотая плита: два наклонных блока
            b.set_color(col_mul(tint, 0.85f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, h.z * 0.55f}), o.q,
                     Vec3{h.x, h.y * 0.6f, h.z * 0.55f}, mat);
            b.set_color(tint);
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, h.z * 1.45f}),
                     q_mul(o.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, 0.35f)),
                     Vec3{h.x * 0.72f, h.y * 0.5f, h.z * 0.45f}, mat);
            if (detail > 0) {
                b.set_color(col_mul(tint, 0.7f));
                emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, 0.12f}),
                         yaw_quat(rng.range(0.0f, STRUCT_TWO_PI)),
                         Vec3{h.x * 0.8f, h.y * 0.5f, 0.12f}, mat);
            }
            break;
        default: { // каирн: пирамида камней
            f32 z = 0.0f;
            for (u32 k = 0; k < 3u + detail; ++k) {
                const f32 f = static_cast<f32>(k) / static_cast<f32>(3u + detail);
                const f32 r = h.x * (1.0f - 0.55f * f);
                const f32 lh = h.z * 2.0f / static_cast<f32>(3u + detail);
                b.set_color(col_mul(tint, 0.8f + 0.15f * f));
                emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, z}),
                           q_mul(o.q, det_yaw_quat(static_cast<f32>(k) * 0.9f)),
                           r, r * 0.9f, r * 0.8f, r * 0.7f, lh, 5, mat,
                           k + 1 == 3u + detail, false);
                z += lh;
            }
        } break;
    }
}

void emit_column(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
                 Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const Vec3 h = o.half;
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, h.z});
    const f32 hgt = h.z * 2.0f;
    const Vec3 tint = col_mul(col_mix(pal.tint, pal.rock, 0.40f),
                             1.0f + rng.range(-0.06f, 0.06f));
    const f32 phase = rng.range(0.0f, 1.0f);
    switch (variant % 4u) {
        case 0:   // восьмигранная колонна с базой и капителью
            b.set_color(col_mul(tint, 0.8f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, 0.12f}), o.q,
                     Vec3{h.x * 1.35f, h.y * 1.35f, 0.12f}, mat);
            b.set_color(tint);
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, 0.24f}), o.q, h.x, h.y,
                       h.x * 0.8f, h.y * 0.8f, hgt - 0.48f, 8, mat, false, false);
            b.set_color(col_mul(tint, 1.2f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, hgt - 0.12f}), o.q,
                     Vec3{h.x * 1.1f, h.y * 1.1f, 0.12f}, mat);
            break;
        case 1:   // скала-палец: ярусная башня с нависающей шляпой
            emit_rock_stack(b, base, o.q, h.x * 1.15f, hgt * 0.82f, 7, 3 + detail,
                            0.30f, mat, tint, col_mul(tint, 1.15f), phase);
            b.set_color(col_mul(tint, 0.9f));
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, hgt * 0.82f}), o.q,
                       h.x * 1.05f, h.y * 1.05f, h.x * 0.75f, h.y * 0.75f,
                       hgt * 0.18f, 7, mat, true, false);
            break;
        case 2:   // худу: наклонённые блоки с тонкой «шеей»
            b.set_color(col_mul(tint, 0.8f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, hgt * 0.2f}), o.q,
                     Vec3{h.x * 1.2f, h.y * 1.2f, hgt * 0.2f}, mat);
            b.set_color(tint);
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, hgt * 0.6f}),
                     q_mul(o.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, 0.12f)),
                     Vec3{h.x * 0.75f, h.y * 0.75f, hgt * 0.22f}, mat);
            b.set_color(col_mul(tint, 1.1f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, hgt * 0.92f}),
                     q_mul(o.q, det_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, -0.18f)),
                     Vec3{h.x * 1.1f, h.y * 1.1f, hgt * 0.12f}, mat);
            break;
        default: { // дерево-гигант: ствол + ярусы кроны (A3-41)
            b.set_color(col_mul(pal.wood, 0.9f));
            emit_prism(b, base, o.q, h.x * 0.45f, h.y * 0.45f, h.x * 0.28f,
                       h.y * 0.28f, hgt * 0.7f, 6, WORLD_MAT_WOOD, false, false);
            b.set_color(col_mul(pal.foliage, 1.0f + rng.range(-0.08f, 0.08f)));
            for (u32 k = 0; k < 2u + detail; ++k) {
                const f32 f = static_cast<f32>(k) / static_cast<f32>(2u + detail);
                const f32 r = h.x * (2.0f - 0.7f * f);
                emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, hgt * (0.55f + 0.2f * f)}),
                           q_mul(o.q, det_yaw_quat(phase + static_cast<f32>(k) * 0.8f)),
                           r, r * 0.9f, r * 0.55f, r * 0.5f, hgt * 0.18f, 7,
                           WORLD_MAT_FOLIAGE, true, false);
            }
        } break;
    }
}

void emit_arch(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
               Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const f32 ground = world_height_at(o.p.x, o.p.y);
    const Vec3 ex = q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 ez = q_rotate(o.q, Vec3{0.0f, 0.0f, 1.0f});
    const f32 span = o.half.x;
    const f32 leg_h = o.p.z - ground - o.half.z;
    const Vec3 tint = col_mul(col_mix(pal.tint, pal.rock, 0.40f),
                             1.0f + rng.range(-0.05f, 0.05f));
    const f32 phase = rng.range(0.0f, 1.0f);
    switch (variant % 3u) {
        case 0: { // портал: ноги + балка + акцент
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                const Vec3 c = v3_add(o.p, v3_scale(ex, sgn * span * 0.9f));
                b.set_color(col_mul(tint, 0.85f));
                emit_box(b, Vec3{c.x, c.y, ground + leg_h * 0.5f}, o.q,
                         Vec3{0.18f, o.half.y, leg_h * 0.5f}, mat);
            }
            b.set_color(tint);
            emit_box(b, o.p, o.q, o.half, mat);
            b.set_color(pal.accent);
            emit_box(b, v3_add(o.p, v3_scale(ez, o.half.z * 0.9f)), o.q,
                     Vec3{span * 0.22f, o.half.y * 1.1f, o.half.z * 0.5f}, mat);
        } break;
        case 1: { // каменная арка: ярусные ноги + свод из сегментов
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                const Vec3 c = v3_add(Vec3{o.p.x, o.p.y, ground},
                                     v3_scale(ex, sgn * span * 0.85f));
                emit_rock_stack(b, c, o.q, o.half.y * 1.4f, leg_h, 5, 2 + detail,
                                0.25f, mat, col_mul(tint, 0.85f), tint, phase + sgn);
            }
            const u32 seg = 3 + detail;
            for (u32 k = 0; k < seg; ++k) {
                const f32 a0 = STRUCT_PI * static_cast<f32>(k) / static_cast<f32>(seg);
                const f32 a1 = STRUCT_PI * static_cast<f32>(k + 1) / static_cast<f32>(seg);
                f32 s0, c0, s1, c1;
                det_sincos(a0, s0, c0);
                det_sincos(a1, s1, c1);
                const Vec3 p0 = v3_add(Vec3{o.p.x, o.p.y, ground + leg_h},
                                      v3_scale(ex, c0 * span * 0.85f));
                const Vec3 p1 = v3_add(Vec3{o.p.x, o.p.y, ground + leg_h},
                                      v3_scale(ex, c1 * span * 0.85f));
                const Vec3 q0 = v3_add(p0, Vec3{0.0f, 0.0f, s0 * o.half.z * 2.2f});
                const Vec3 q1 = v3_add(p1, Vec3{0.0f, 0.0f, s1 * o.half.z * 2.2f});
                b.set_color(col_mul(tint, 0.9f + 0.1f * static_cast<f32>(k & 1u)));
                emit_beam(b, q0, q1, o.half.z * 1.2f, o.half.y * 0.9f, mat);
            }
        } break;
        default: { // двойная перекладина с раскосами
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                const Vec3 c = v3_add(o.p, v3_scale(ex, sgn * span * 0.9f));
                b.set_color(col_mul(tint, 0.85f));
                emit_box(b, Vec3{c.x, c.y, ground + leg_h * 0.5f}, o.q,
                         Vec3{0.16f, o.half.y, leg_h * 0.5f}, mat);
            }
            b.set_color(tint);
            emit_box(b, o.p, o.q, o.half, mat);
            b.set_color(col_mul(tint, 0.9f));
            emit_box(b, v3_add(o.p, Vec3{0.0f, 0.0f, -o.half.z * 2.2f}), o.q,
                     Vec3{span * 0.8f, o.half.y * 0.7f, o.half.z * 0.35f}, mat);
        } break;
    }
}

void emit_cone(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
               Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const f32 r = o.half.x;
    const f32 h = o.half.z * 2.0f;
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, o.half.z});
    const Vec3 tint = col_mix(pal.tint, pal.accent, 0.35f);
    switch (variant % 4u) {
        case 0:   // конус-маркер с юбкой
            b.set_color(col_mul(tint, 0.7f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, 0.10f}), o.q,
                     Vec3{r * 1.05f, r * 1.05f, 0.10f}, mat);
            b.set_color(tint);
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, 0.20f}), o.q, r, r,
                       r * 0.28f, r * 0.28f, h * 0.62f, 8, mat, false, false);
            b.set_color(col_mul(pal.accent, 1.0f + rng.range(-0.05f, 0.05f)));
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, 0.20f + h * 0.62f}), o.q,
                       r * 0.28f, r * 0.28f, r * 0.06f, r * 0.06f, h * 0.20f, 8,
                       mat, false, false);
            break;
        case 1:   // каирн-пирамида
            emit_rock_stack(b, base, o.q, r, h * 0.95f, 5, 3 + detail, 0.5f, mat,
                            col_mul(tint, 0.8f), tint, rng.range(0.0f, 1.0f));
            break;
        case 2:   // термитник: сужающийся шип
            emit_rock_stack(b, base, o.q, r * 0.85f, h, 6, 2 + detail, 0.55f, mat,
                            tint, col_mul(tint, 1.15f), rng.range(0.0f, 1.0f));
            break;
        default:  // груда камней с плоским верхом
            b.set_color(col_mul(tint, 0.85f));
            emit_prism(b, base, o.q, r * 1.1f, r, r * 0.75f, r * 0.7f, h * 0.55f, 6,
                       mat, true, false);
            b.set_color(tint);
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, h * 0.55f}), o.q,
                       r * 0.55f, r * 0.5f, r * 0.2f, r * 0.2f, h * 0.4f, 5,
                       mat, true, false);
            break;
    }
}

void emit_frame(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
                Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_WOOD;
    const f32 ground = world_height_at(o.p.x, o.p.y);
    const Vec3 ex = q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f});
    const f32 span = o.half.x;
    const f32 leg_h = o.p.z - ground;
    const Vec3 tint = col_mul(col_mix(pal.tint, pal.wood, 0.45f),
                             1.0f + rng.range(-0.05f, 0.05f));
    switch (variant % 3u) {
        case 0:   // рамка-билборд
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                b.set_color(col_mul(tint, 0.85f));
                emit_box(b, Vec3{o.p.x + ex.x * sgn * span * 0.9f,
                                 o.p.y + ex.y * sgn * span * 0.9f,
                                 ground + leg_h * 0.5f},
                         o.q, Vec3{0.12f, o.half.y, leg_h * 0.5f}, mat);
            }
            b.set_color(tint);
            emit_box(b, o.p, o.q, o.half, mat);
            b.set_color(col_mul(tint, 0.8f));
            emit_box(b, Vec3{o.p.x, o.p.y, ground + 0.35f}, o.q,
                     Vec3{span, o.half.y * 0.8f, 0.08f}, mat);
            break;
        case 1:   // сухое дерево: ствол + ветви
            b.set_color(col_mul(tint, 0.9f));
            emit_prism(b, Vec3{o.p.x, o.p.y, ground}, o.q, o.half.y * 0.8f,
                       o.half.y * 0.8f, o.half.y * 0.4f, o.half.y * 0.4f,
                       leg_h * 0.7f, 6, mat, false, false);
            for (u32 k = 0; k < 2u + detail; ++k) {
                const f32 f = (static_cast<f32>(k) + 0.6f) / static_cast<f32>(2u + detail);
                const Vec3 a = Vec3{o.p.x, o.p.y, ground + leg_h * 0.7f * f};
                const f32 ang = rng.range(0.0f, STRUCT_TWO_PI);
                f32 sa, ca;
                det_sincos(ang, sa, ca);
                const Vec3 tip = v3_add(a, Vec3{ca * span * 0.6f, sa * span * 0.6f,
                                               span * (0.35f + 0.2f * f)});
                b.set_color(col_mul(tint, 0.75f + 0.1f * f));
                emit_beam(b, a, tip, 0.06f, 0.06f, mat);
            }
            break;
        default:  // тотем: столб с перекладинами
            b.set_color(col_mul(tint, 0.9f));
            emit_box(b, Vec3{o.p.x, o.p.y, ground + leg_h * 0.5f}, o.q,
                     Vec3{o.half.y, o.half.y, leg_h * 0.5f}, mat);
            for (u32 k = 0; k <= detail; ++k) {
                b.set_color((k & 1u) ? pal.accent : col_mul(tint, 0.8f));
                emit_box(b, Vec3{o.p.x, o.p.y, ground + leg_h * (0.55f + 0.3f * k)},
                         q_mul(o.q, yaw_quat(static_cast<f32>(k) * 0.5f)),
                         Vec3{span * 0.7f, o.half.y * 0.6f, 0.10f}, mat);
            }
            break;
    }
}

void emit_slab(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
               Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const Vec3 tint = col_mix(pal.tint, pal.rock, 0.45f);
    const f32 ground = world_height_at(o.p.x, o.p.y);
    switch (variant % 3u) {
        case 0:   // наклонная плита
            b.set_color(tint);
            emit_box(b, o.p, o.q, o.half, mat);
            b.set_color(col_mul(tint, 0.7f));
            emit_box(b, Vec3{o.p.x, o.p.y, ground + 0.10f},
                     yaw_quat(rng.range(0.0f, STRUCT_TWO_PI)),
                     Vec3{o.half.x * 0.6f, o.half.y * 2.0f, 0.10f}, mat);
            break;
        case 1:   // нависающий козырёк: два блока
            b.set_color(col_mul(tint, 0.85f));
            emit_box(b, v3_add(o.p, Vec3{0.0f, 0.0f, -o.half.z * 0.4f}),
                     q_mul(o.q, det_axis_angle(Vec3{1.0f, 0.0f, 0.0f}, 0.25f)),
                     Vec3{o.half.x, o.half.y * 1.6f, o.half.z * 0.5f}, mat);
            b.set_color(tint);
            emit_box(b, v3_add(o.p, Vec3{0.0f, 0.0f, o.half.z * 0.5f}), o.q,
                     Vec3{o.half.x * 0.8f, o.half.y * 1.2f, o.half.z * 0.4f}, mat);
            break;
        default:  // полка-ярус: тонкие плиты
            for (u32 k = 0; k < 2u + detail; ++k) {
                b.set_color(col_mul(tint, 0.8f + 0.1f * static_cast<f32>(k)));
                emit_box(b, v3_add(o.p, Vec3{0.0f, 0.0f,
                                             -o.half.z + o.half.z * static_cast<f32>(k)}),
                         q_mul(o.q, yaw_quat(static_cast<f32>(k) * 0.4f)),
                         Vec3{o.half.x * (1.0f - 0.18f * static_cast<f32>(k)),
                              o.half.y * 1.4f, o.half.z * 0.22f}, mat);
            }
            break;
    }
}

void emit_tower(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
                Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_ROCK;
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, o.half.z});
    const f32 h = o.half.z * 2.0f;
    const Vec3 tint = col_mul(col_mix(pal.tint, pal.rock, 0.35f),
                             1.0f + rng.range(-0.05f, 0.05f));
    switch (variant % 3u) {
        case 0: { // ярусная башня-страты
            for (u32 k = 0; k < 4; ++k) {
                const f32 z0 = h * static_cast<f32>(k) * 0.25f;
                const f32 w = o.half.x * (1.0f - 0.16f * static_cast<f32>(k));
                b.set_color((k & 1u) ? col_mul(tint, 0.85f) : tint);
                emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, z0 + h * 0.125f}), o.q,
                         Vec3{w, w, h * 0.115f}, mat);
            }
            b.set_color(pal.accent);
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, h}), o.q, 0.08f, 0.08f,
                       0.0f, 0.0f, 1.4f, 4, mat, false, false);
        } break;
        case 1:   // меса: плато на ярусах обрыва
            emit_rock_stack(b, base, o.q, o.half.x, h * 0.9f, 9, 3 + detail, 0.42f,
                            mat, col_mul(tint, 0.85f), tint, rng.range(0.0f, 1.0f));
            b.set_color(col_mul(tint, 1.1f));
            emit_prism(b, v3_add(base, Vec3{0.0f, 0.0f, h * 0.9f}), o.q,
                       o.half.x * 0.6f, o.half.y * 0.6f, o.half.x * 0.5f,
                       o.half.y * 0.5f, h * 0.1f, 9, mat, true, false);
            break;
        default: { // куст шипов: три башни разной высоты
            for (u32 k = 0; k < 3; ++k) {
                f32 sa, ca;
                det_sincos(static_cast<f32>(k) * 2.1f + rng.range(0.0f, 0.5f), sa, ca);
                const f32 off = o.half.x * 0.45f;
                const f32 hh = h * (0.55f + 0.2f * static_cast<f32>(k & 1u));
                emit_rock_stack(b, v3_add(base, Vec3{ca * off, sa * off, 0.0f}), o.q,
                                o.half.x * 0.45f, hh, 5, 2 + (detail > 0 ? 1u : 0u),
                                0.35f, mat, col_mul(tint, 0.85f),
                                col_mul(tint, 1.1f), static_cast<f32>(k));
            }
        } break;
    }
}

void emit_barrier(WorldBuilder& b, const Obstacle& o, u32 variant, u32 detail,
                  Rng32& rng, const Palette& pal) {
    const MaterialId mat = WORLD_MAT_WOOD;
    const Vec3 ex = q_rotate(o.q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 tint = col_mul(pal.tint, 1.0f + rng.range(-0.05f, 0.05f));
    switch (variant % 3u) {
        case 0: { // сегментный барьер
            const f32 seg_half = o.half.x / 3.0f;
            for (u32 k = 0; k < 3; ++k) {
                const f32 off = (static_cast<f32>(k) - 1.0f) * 2.0f * seg_half;
                b.set_color((k & 1u) ? col_mul(pal.accent, 0.9f) : col_mul(tint, 0.95f));
                emit_box(b, v3_add(o.p, v3_scale(ex, off)), o.q,
                         Vec3{seg_half, o.half.y,
                              o.half.z * (0.72f + 0.08f * static_cast<f32>(k & 1u))}, mat);
            }
            b.set_color(col_mul(tint, 0.6f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, v3_add(o.p, v3_scale(ex, sgn * o.half.x)), o.q,
                         Vec3{0.12f, o.half.y * 1.3f, o.half.z * 1.2f}, mat);
            }
        } break;
        case 1: { // бревенчатый барьер
            const f32 ground = world_height_at(o.p.x, o.p.y);
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                b.set_color(col_mul(tint, 0.7f));
                emit_box(b, Vec3{o.p.x + ex.x * sgn * o.half.x,
                                 o.p.y + ex.y * sgn * o.half.x,
                                 ground + o.half.z * 0.5f}, o.q,
                         Vec3{0.10f, 0.10f, o.half.z * 0.5f}, mat);
            }
            for (u32 k = 0; k < 2; ++k) {
                b.set_color(col_mul(tint, 0.85f + 0.1f * static_cast<f32>(k)));
                emit_prism(b, Vec3{o.p.x, o.p.y, ground + 0.35f + static_cast<f32>(k) * 0.45f},
                           q_mul(o.q, yaw_quat(STRUCT_PI * 0.5f)), o.half.x,
                           o.half.y * 0.8f, o.half.x, o.half.y * 0.8f, 0.35f, 6,
                           mat, false, false);
            }
        } break;
        default: { // каменная гряда
            const u32 n = 3u + detail;
            for (u32 k = 0; k < n; ++k) {
                const f32 f = (static_cast<f32>(k) + 0.5f) / static_cast<f32>(n) * 2.0f - 1.0f;
                const f32 hh = o.half.z * (0.7f + 0.3f * static_cast<f32>((k * 7u) & 3u) / 3.0f);
                b.set_color(col_mul(tint, 0.8f + 0.1f * static_cast<f32>(k & 1u)));
                emit_prism(b, v3_add(Vec3{o.p.x, o.p.y, o.p.z - o.half.z},
                                     v3_scale(ex, f * o.half.x * 0.8f)), o.q,
                           o.half.y * 0.8f, o.half.y * 0.8f, o.half.y * 0.4f,
                           o.half.y * 0.4f, hh * 2.0f, 5, mat, true, false);
            }
        } break;
    }
}

// ── A3-45: эмиттеры кита garage_concrete_v1 ──────────────────────────
// Бетонные колонны с hazard-полосой снизу (square/round), машины одного
// масштаба (sedan/hatch/suv + hero-фургон), барьеры и колёсные упоры.
// Коллизия у всех трёх — OBB из Track.obs; визуал не выходит за OBB.
// Проходы эмиссии по материалу: объект гаража может состоять из бетона и
// hazard-полосы, поэтому геометрия каждого материала выпускается своим
// пассом по всем объектам — секции builder'а не дробятся (draw calls ≤ 40).
constexpr u32 GARAGE_PASS_ALL      = 0xFFu;
constexpr u32 GARAGE_PASS_CONCRETE = 0u;
constexpr u32 GARAGE_PASS_METAL    = 1u;
constexpr u32 GARAGE_PASS_HAZARD   = 2u;

void emit_garage_column(WorldBuilder& b, const Obstacle& o, u32 variant,
                        u32 pass, Rng32& rng, const Palette& pal) {
    (void)rng;
    (void)pal;
    const Palette gpal = garage_palette_at(0);
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, o.half.z});
    const f32 h = o.half.z * 2.0f;
    const f32 side = o.half.x;
    const Vec3 concrete = col_mix(gpal.rock, gpal.ground, 0.35f);
    const f32 band = GARAGE_HAZARD_H < h ? GARAGE_HAZARD_H : h * 0.5f;
    const bool sq = (variant & 1u) == 0;
    if (pass == GARAGE_PASS_ALL || pass == GARAGE_PASS_CONCRETE) {
        if (sq) {
            b.set_color(col_mul(concrete, 0.92f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, h * 0.5f}), o.q,
                     Vec3{side, side, h * 0.5f}, WORLD_MAT_CONCRETE);
            b.set_color(col_mul(concrete, 1.08f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, h - 0.06f}), o.q,
                     Vec3{side * 1.10f, side * 1.10f, 0.06f}, WORLD_MAT_CONCRETE);
        } else {
            b.set_color(col_mul(concrete, 0.92f));
            emit_prism(b, base, o.q, side, side, side * 0.96f, side * 0.96f, h,
                       10, WORLD_MAT_CONCRETE, true, false);
        }
    }
    if (pass == GARAGE_PASS_ALL || pass == GARAGE_PASS_HAZARD) {
        b.set_color(gpal.accent);
        if (sq) {
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, band * 0.5f}), o.q,
                     Vec3{side * 1.06f, side * 1.06f, band * 0.5f}, WORLD_MAT_HAZARD);
        } else {
            emit_prism(b, base, o.q, side * 1.05f, side * 1.05f, side * 1.05f,
                       side * 1.05f, band, 10, WORLD_MAT_HAZARD, false, false);
        }
    }
}

void emit_garage_car(WorldBuilder& b, const Obstacle& o, u32 variant,
                     u32 pass, Rng32& rng, const Palette& pal) {
    if (pass != GARAGE_PASS_ALL && pass != GARAGE_PASS_METAL) return;
    (void)rng;
    (void)pal;
    const Palette gpal = garage_palette_at(0);
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, o.half.z});
    const f32 hl = o.half.x;        // полудлина (локальный X)
    const f32 hw = o.half.y;        // полуширина (локальный Y)
    const f32 H = o.half.z * 2.0f;  // высота кузова
    const u32 v = variant % GARAGE_CAR_VARIANTS;
    Vec3 body;
    switch (v) {
        case 0:  body = col_mix(gpal.tint, gpal.accent, 0.18f); break;          // sedan
        case 1:  body = col_mix(gpal.tint, Vec3{0.55f, 0.60f, 0.66f}, 0.55f); break;  // hatch
        case 2:  body = col_mix(gpal.tint, Vec3{0.30f, 0.34f, 0.30f}, 0.55f); break;  // suv
        default: body = col_mix(gpal.tint, Vec3{0.78f, 0.78f, 0.74f}, 0.55f); break;  // van
    }
    const Vec3 glass = col_mul(gpal.tint, 0.35f);
    const Vec3 dark = col_mul(gpal.ground, 0.30f);
    b.set_color(body);
    emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, H * 0.38f}), o.q,
             Vec3{hl, hw, H * 0.30f}, WORLD_MAT_METAL);
    if (v == 3) {
        // фургон: высокая надстройка на всю длину
        b.set_color(body);
        emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, H * 0.72f}), o.q,
                 Vec3{hl * 0.92f, hw * 0.96f, H * 0.28f}, WORLD_MAT_METAL);
    } else {
        b.set_color(body);
        emit_box(b, v3_add(base, Vec3{-hl * 0.10f, 0.0f, H * 0.70f}), o.q,
                 Vec3{hl * 0.52f, hw * 0.90f, H * 0.20f}, WORLD_MAT_METAL);
        b.set_color(glass);
        emit_box(b, v3_add(base, Vec3{-hl * 0.10f, 0.0f, H * 0.74f}), o.q,
                 Vec3{hl * 0.40f, hw * 0.86f, H * 0.10f}, WORLD_MAT_METAL);
    }
    // колёса: короткие блоки у углов, внутри OBB (коллизия — корпус)
    b.set_color(dark);
    const f32 wr = H * 0.16f;
    for (u32 s = 0; s < 2; ++s) {
        const f32 sx = s ? 1.0f : -1.0f;
        for (u32 t = 0; t < 2; ++t) {
            const f32 sy = t ? 1.0f : -1.0f;
            emit_box(b, v3_add(base, Vec3{sx * hl * 0.62f, sy * hw * 0.98f, wr}),
                     o.q, Vec3{hl * 0.16f, 0.06f, wr}, WORLD_MAT_METAL);
        }
    }
}

void emit_garage_barrier(WorldBuilder& b, const Obstacle& o, u32 variant,
                         u32 pass, Rng32& rng, const Palette& pal) {
    (void)rng;
    (void)pal;
    const Palette gpal = garage_palette_at(0);
    const Vec3 base = v3_sub(o.p, Vec3{0.0f, 0.0f, o.half.z});
    if ((variant & 1u) == 0) {
        // колёсный упор: hazard-брусок с тёмной вставкой
        if (pass != GARAGE_PASS_ALL && pass != GARAGE_PASS_HAZARD) return;
        b.set_color(gpal.accent);
        emit_box(b, o.p, o.q, o.half, WORLD_MAT_HAZARD);
        b.set_color(col_mul(gpal.tint, 0.5f));
        emit_box(b, v3_add(o.p, Vec3{0.0f, 0.0f, o.half.z * 0.2f}), o.q,
                 Vec3{o.half.x * 0.18f, o.half.y * 1.02f, o.half.z * 0.9f},
                 WORLD_MAT_HAZARD);
    } else {
        // бетонный барьер с hazard-гребнем
        if (pass == GARAGE_PASS_ALL || pass == GARAGE_PASS_CONCRETE) {
            b.set_color(col_mix(gpal.rock, gpal.ground, 0.3f));
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, o.half.z * 0.72f}), o.q,
                     Vec3{o.half.x, o.half.y, o.half.z * 0.72f}, WORLD_MAT_CONCRETE);
        }
        if (pass == GARAGE_PASS_ALL || pass == GARAGE_PASS_HAZARD) {
            b.set_color(gpal.accent);
            emit_box(b, v3_add(base, Vec3{0.0f, 0.0f, o.half.z * 1.62f}), o.q,
                     Vec3{o.half.x * 1.04f, o.half.y * 1.02f, o.half.z * 0.30f},
                     WORLD_MAT_HAZARD);
        }
    }
}

void emit_obstacle(WorldBuilder& b, const Obstacle& o, u32 variant, u8 tier,
                   Rng32& rng, const Palette& pal) {
    const u32 detail = tier_detail(tier);
    switch (o.type) {
        case OBS_ARCH_BLOCK:   emit_block(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_COLUMN:  emit_column(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_ARCH:    emit_arch(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_CONE:    emit_cone(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_FRAME:   emit_frame(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_SLAB:    emit_slab(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_TOWER:   emit_tower(b, o, variant, detail, rng, pal); break;
        case OBS_ARCH_CAR:      emit_garage_car(b, o, variant, GARAGE_PASS_ALL, rng, pal); break;
        case OBS_ARCH_GCOLUMN:  emit_garage_column(b, o, variant, GARAGE_PASS_ALL, rng, pal); break;
        case OBS_ARCH_GBARRIER: emit_garage_barrier(b, o, variant, GARAGE_PASS_ALL, rng, pal); break;
        default:               emit_barrier(b, o, variant, detail, rng, pal); break;
    }
}

// Локальный substream объекта: не зависит от порядка отвергнутых попыток.
Rng32 local_rng(u32 seed, u32 id) {
    return Rng32(world_mix_u32(seed ^ (id * 0x9E3779B9u + 0x85EBCA6Bu)));
}

// Точная стоимость меша варианта: эмиссия во временный builder и подсчёт
// вершин. Верхние оценки по архетипу слишком грубые для 400 объектов:
// сумма оценок съедала бюджет раньше реальной геометрии.
u32 measure_obstacle_verts(u32 seed, const Obstacle& o, u32 variant, u8 tier,
                           const Palette& pal) {
    static WorldVertex scratch[512];
    WorldBuilder tb;
    world_builder_init(tb, scratch, 512);
    tb.begin_layer(WORLD_LAYER_STRUCTURES);
    Rng32 visual = local_rng(seed, o.id);
    emit_obstacle(tb, o, variant, tier, visual, pal);
    return tb.count;
}

// ── A3-33: движок правил размещения ───────────────────────────────────
// Каждый объект появляется из правила с якорем и маской:
//   якорь (zone/grid/bay/ridge/cluster) → уровень иерархии (hero/
//   supporting/filler) → маска (коридор, проём ворот, стартовая зона,
//   склон, Poisson/OBB). rng выбирает только вариант внутри правила;
//   слоты обходятся в фиксированном порядке, локальный rng слота не
//   зависит от отвергнутых кандидатов → один seed = один мир.
// Журнал размещения: правило/якорь/уровень на каждый Obstacle.id
// (публичный PropPlacement из structures.h).
static PropPlacement g_place_log[OBSTACLE_COUNT];
static PlacementStats g_pstats;
// A3-45: диагностика кита garage_concrete_v1 за последнюю генерацию.
static GarageKitStats g_garage_stats;
// A3-39: верхняя оценка вершин уже размещённых объектов. Эмиссия
// отложена до конца размещения (группировка по материалам), поэтому
// бюджет проверяется по сумме оценок, а не по b.count.
static u32 g_planned_verts = 0;

struct AnchorSlot {
    Vec3 p;
    Vec3 tangent;   // направление «вдоль» поверхности (обычно тангент трассы)
    f32 radius;     // радиус пятна, где ищется точка
    u8 kind;        // PropAnchor
    u8 tier;        // PropTier
    u8 sector;
    u8 alt_count;   // A3-39: запасные анкеры, если основной не проходит маску
    u8 alt[2];
    Vec3 fallback_p[2];   // A3-39: гарантированные точки у трассы (обе стороны)
    u8 kit;         // A3-41: OpenKitModule + 1 (0 = обычный архетип)
};

constexpr u32 PLACE_COMPOSITIONS_PER_SECTOR =
    STRUCT_COMP_QUOTA[PROP_TIER_HERO] + STRUCT_COMP_QUOTA[PROP_TIER_SUPPORTING] +
    STRUCT_COMP_QUOTA[PROP_TIER_FILLER];                     // A3-39: 13
constexpr u32 PLACE_COMPOSITIONS = SECTOR_COUNT * PLACE_COMPOSITIONS_PER_SECTOR;  // 52
constexpr u32 PLACE_ANCHOR_MAX = PLACE_COMPOSITIONS + 16;
constexpr u32 PLACE_CANDIDATES = 6;             // кандидатов на слот
constexpr f32 PLACE_HERO_R = 9.0f;
constexpr f32 PLACE_SUPPORT_R = 6.5f;
constexpr f32 PLACE_FILLER_R = 4.0f;

// Метрики модульных сеток (совпадают с гайдом .loc: паркинг 8 м,
// парковочное место 5×5.5 м, ярус трибуны 4 м).
constexpr f32 PLACE_GRID_STEP = 8.0f;
constexpr f32 PLACE_BAY_W = 5.0f;
constexpr f32 PLACE_BAY_D = 5.5f;
constexpr f32 PLACE_STAND_TIER_W = 4.0f;
constexpr u32 PLACE_DARTS = 8192;               // добор случайными точками

// Первичный/вторичный анкер сектора: поверхность и вариация.
u8 anchor_primary_for_sector(u32 sec) {
    switch (sec % SECTOR_COUNT) {
        case 0: return PROP_ANCHOR_FLOOR;
        case 1: return PROP_ANCHOR_GRID;
        case 2: return PROP_ANCHOR_BAY;
        default: return PROP_ANCHOR_RIDGE;
    }
}
u8 anchor_secondary_for_sector(u32 sec) {
    switch (sec % SECTOR_COUNT) {
        case 0: return PROP_ANCHOR_PLATFORM;
        case 1: return PROP_ANCHOR_TRACK;
        case 2: return PROP_ANCHOR_FLOOR;
        default: return PROP_ANCHOR_CORNER;
    }
}

// Правило уровня → семейство архетипов (грамматика сектора, не голый rng).
u16 rule_archetype(Rng32& local, u8 tier, u8 anchor, u32 sector) {
    const u32 base = (sector * 2u + anchor) % OBSTACLE_ARCHETYPES;
    // Подвесные анкоры (потолок) не должны давать башни/колонны в пол.
    if (anchor == PROP_ANCHOR_CEILING) {
        static const u16 hang[4] = {OBS_ARCH_FRAME, OBS_ARCH_CONE,
                                    OBS_ARCH_BLOCK, OBS_ARCH_SLAB};
        return hang[(base + local.range_i(0, 3)) % 4];
    }
    switch (tier) {
        case PROP_TIER_HERO: {
            static const u16 hero[3] = {OBS_ARCH_TOWER, OBS_ARCH_ARCH, OBS_ARCH_COLUMN};
            return hero[(base + local.range_i(0, 2)) % 3];
        }
        case PROP_TIER_SUPPORTING: {
            static const u16 sup[4] = {OBS_ARCH_FRAME, OBS_ARCH_ARCH,
                                       OBS_ARCH_COLUMN, OBS_ARCH_BARRIER};
            return sup[(base + local.range_i(0, 3)) % 4];
        }
        default: {
            static const u16 fill[4] = {OBS_ARCH_BLOCK, OBS_ARCH_CONE,
                                        OBS_ARCH_SLAB, OBS_ARCH_BARRIER};
            return fill[(base + local.range_i(0, 3)) % 4];
        }
    }
}

// Масштаб модуля по уровню иерархии (1-3-9): hero читается издалека.
f32 tier_scale(u8 tier) {
    switch (tier) {
        case PROP_TIER_HERO:       return 1.7f;
        case PROP_TIER_SUPPORTING: return 1.2f;
        default:                   return 0.85f;
    }
}

// ── A3-39: плотность по маске ─────────────────────────────────────────
// Плотность размещения растёт от коридора трассы к кромке арены (ресерч
// §4.2: «плотность нарастает к краям арены и падает у трассы»). Внутри
// коридора 0, на STRUCT_DENSITY_FULL_M и дальше 1; множитель плотности
// сектора (Sector.density 0..255) сжимает кривую на «бедных» секторах.
f32 density_at(f32 dist, u32 sector_density) {
    const f32 t = clampf((dist - STRUCT_TRACK_CLEAR) /
                             (STRUCT_DENSITY_FULL_M - STRUCT_TRACK_CLEAR),
                         0.0f, 1.0f);
    const f32 base = 0.12f + 0.88f * t * t;
    const f32 sd = 0.55f + 0.45f * (static_cast<f32>(sector_density) / 255.0f);
    return clampf(base * sd, 0.0f, 1.0f);
}

// t-выборки трассы, сгруппированные по секторам: распределяют квоты 1-3-9
// вдоль дуги каждого сектора (в порядке обхода трассы, с учётом замыкания).
struct SectorSpan {
    f32 t[96];
    u32 n;
};

void sector_spans_build(const Track& track, SectorSpan* spans) {
    for (u32 s = 0; s < SECTOR_COUNT; ++s) spans[s].n = 0;
    for (u32 i = 0; i < 256; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / 256.0f;
        Vec3 p, tan;
        if (!track_layout_at(t, p, tan)) continue;
        SectorSpan& sp = spans[sector_at(track, p.x, p.y) % SECTOR_COUNT];
        if (sp.n < 96) sp.t[sp.n++] = t;
    }
}

// A3-41: hero-композиция сектора задаёт его лендмарк из кита open_rocks_v1
// (док: 1 hero на сектор: скала-палец, меса, каменная арка, дерево-гигант).
u8 hero_kit_for_sector(u32 sec) {
    switch (sec % 4u) {
        case 0:  return static_cast<u8>(KIT_ROCK_FINGER + 1);
        case 1:  return static_cast<u8>(KIT_ROCK_MESA + 1);
        case 2:  return static_cast<u8>(KIT_ROCK_ARCH + 1);
        default: return static_cast<u8>(KIT_TREE_GIANT + 1);
    }
}

// Модуль кита → архетип препятствия и вариант силуэта (эмиттеры A3-39).
u16 kit_archetype(u8 kit) {
    switch (kit - 1u) {
        case KIT_ROCK_FINGER:  return OBS_ARCH_COLUMN;
        case KIT_ROCK_MESA:    return OBS_ARCH_TOWER;
        case KIT_ROCK_ARCH:    return OBS_ARCH_ARCH;
        case KIT_TREE_GIANT:   return OBS_ARCH_COLUMN;
        default:               return OBS_ARCH_BLOCK;
    }
}
u32 kit_variant(u8 kit) {
    switch (kit - 1u) {
        case KIT_ROCK_FINGER:  return 1;
        case KIT_ROCK_MESA:    return 1;
        case KIT_ROCK_ARCH:    return 1;
        case KIT_TREE_GIANT:   return 3;
        default:               return 0;
    }
}

// Якорные слоты композиций: ровно 13 на сектор (1 hero + 3 supporting +
// 9 filler). Анкер выбирается грамматикой уровня, сторона/вынос/вариант —
// hash(seed, сектор, уровень, индекс), без общего rng: добавление слота не
// сдвигает соседние.
u32 build_anchor_slots(const Track& track, const SpaceBounds& space, AnchorSlot* slots) {
    u32 n = 0;
    SectorSpan spans[SECTOR_COUNT];
    sector_spans_build(track, spans);
    AnchorFrame af;
    for (u32 sec = 0; sec < SECTOR_COUNT; ++sec) {
        const SectorSpan& sp = spans[sec];
        const u8 primary = anchor_primary_for_sector(sec);
        const u8 secondary = anchor_secondary_for_sector(sec);
        u32 comp_idx = 0;   // 0..12: все композиции сектора равномерно по дуге
        for (u32 tier = 0; tier < PROP_TIER_COUNT; ++tier) {
            const u32 quota = STRUCT_COMP_QUOTA[tier];
            for (u32 k = 0; k < quota; ++k, ++comp_idx) {
                // Позиция вдоль сектора: равномерно по его дуге.
                f32 t = (static_cast<f32>(sec) + 0.5f) / static_cast<f32>(SECTOR_COUNT);
                if (sp.n > 0) t = sp.t[(comp_idx * sp.n) / PLACE_COMPOSITIONS_PER_SECTOR];
                Vec3 pos, tan;
                if (!track_layout_at(t, pos, tan)) continue;
                Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
                right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
                const u32 h = world_mix_u32(track.seed ^
                    (sec * 0x9E3779B9u + tier * 0x517CC1B7u + k * 0x85EBCA6Bu));
                const f32 side = (h & 1u) ? 1.0f : -1.0f;
                const f32 off = 8.0f + static_cast<f32>((h >> 8) & 0xFFu) *
                                          (4.0f / 255.0f) + static_cast<f32>(tier) * 1.0f;
                Vec3 center = v3_add(pos, v3_scale(right, side * off));
                // Композиция не выходит за кромку арены: на маленькой арене
                // сплайн вплотную подходит к стене, и якорь вне её невалиден.
                const f32 cr = std::sqrt(center.x * center.x + center.y * center.y);
                const f32 max_r = space.wall_radius * 0.88f;
                if (cr > max_r && cr > 1e-5f) center = v3_scale(center, max_r / cr);

                u8 kind = primary;
                u8 alt_count = 0;
                u8 alt[2] = {0, 0};
                f32 radius = PLACE_FILLER_R;
                if (tier == PROP_TIER_HERO) {
                    kind = PROP_ANCHOR_CLUSTER;
                    radius = PLACE_HERO_R;
                } else if (tier == PROP_TIER_SUPPORTING) {
                    kind = (k == 0) ? primary : ((k == 1) ? secondary
                                        : static_cast<u8>((sec & 1u) ? PROP_ANCHOR_WALL
                                                                    : PROP_ANCHOR_CORNER));
                    radius = PLACE_SUPPORT_R;
                    // Стена/угол у кромки арены могут пересечь коридор трассы
                    // или крутой склон: запасные анкеры внутри композиции.
                    if (k == 2) {
                        alt_count = 2;
                        alt[0] = PROP_ANCHOR_PLATFORM;
                        alt[1] = PROP_ANCHOR_FLOOR;
                    } else if (kind == PROP_ANCHOR_RIDGE || kind == PROP_ANCHOR_TRACK) {
                        alt_count = 1;
                        alt[0] = PROP_ANCHOR_FLOOR;
                    }
                } else {
                    kind = (k & 1u) ? static_cast<u8>(PROP_ANCHOR_GRID) : primary;
                    if (k == 8u) kind = PROP_ANCHOR_PLATFORM;
                    if (kind == PROP_ANCHOR_RIDGE) {
                        alt_count = 1; alt[0] = PROP_ANCHOR_PLATFORM;
                    } else if (kind == PROP_ANCHOR_PLATFORM) {
                        alt_count = 1; alt[0] = PROP_ANCHOR_FLOOR;
                    }
                }
                if (n + 1u > PLACE_ANCHOR_MAX) break;
                if (!anchor_frame(kind, space, center, tan, af)) continue;
                AnchorSlot& sl = slots[n++];
                sl.p = af.p;
                sl.tangent = tan;
                sl.radius = radius;
                sl.kind = kind;
                sl.tier = static_cast<u8>(tier);
                sl.sector = static_cast<u8>(sec);
                sl.alt_count = alt_count;
                sl.alt[0] = alt[0];
                sl.alt[1] = alt[1];
                sl.kit = (tier == PROP_TIER_HERO) ? hero_kit_for_sector(sec) : 0u;
                // Резервные точки у трассы: обе стороны на 13 м, в пределах
                // арены. Нужны, чтобы 1-3-9 на сектор разместились, даже если
                // предпочтительный анкер упирается в стену/склон/коридор.
                for (u32 s = 0; s < 2; ++s) {
                    const f32 sgn = s ? 1.0f : -1.0f;
                    Vec3 fb = v3_add(pos, v3_scale(right, sgn * 13.0f));
                    const f32 fr = std::sqrt(fb.x * fb.x + fb.y * fb.y);
                    if (fr > max_r && fr > 1e-5f) fb = v3_scale(fb, max_r / fr);
                    sl.fallback_p[s] = fb;
                }
            }
        }
    }
    return n;
}

// Посадка объекта по поверхности анкера: потолок (свисает), стена
// (прижимается изнутри, нормаль внутрь), ярус трибуны. Пол/площадка уже
// посажены make_obstacle на world_height_at.
void seat_on_anchor(u8 anchor, const AnchorFrame& af, const SpaceBounds& sp,
                    Obstacle& o) {
    switch (anchor_spec(anchor).surface) {
        case ANCHOR_SURFACE_CEILING:
            o.p.z = sp.ceiling_z - o.half.z;
            break;
        case ANCHOR_SURFACE_WALL: {
            const f32 r = std::sqrt(o.p.x * o.p.x + o.p.y * o.p.y);
            if (r > 1e-5f) {
                const f32 ground_old = world_height_at(o.p.x, o.p.y);
                const f32 ca = o.p.x / r, sa = o.p.y / r;
                const f32 inside = sp.wall_radius - o.half.y;
                o.p.x = ca * inside;
                o.p.y = sa * inside;
                o.q = yaw_quat(det_atan2(sa, ca) + STRUCT_PI * 0.5f);
                // Объект остаётся посаженным на рельеф после сдвига к стене.
                o.p.z += world_height_at(o.p.x, o.p.y) - ground_old;
            }
        } break;
        case ANCHOR_SURFACE_FLOOR:
        default:
            if (anchor == PROP_ANCHOR_STAND) o.p.z = af.p.z + o.half.z;
            break;
    }
    if (o.p.z - o.half.z < sp.floor_z) o.p.z = sp.floor_z + o.half.z;
    if (o.p.z + o.half.z > sp.ceiling_z) o.p.z = sp.ceiling_z - o.half.z;
}

// Round-robin вариантов модуля: счётчики g_pstats.variants копятся по миру,
// поэтому каждый вариант архетипа встречается до повтора (A3-39: ≥ 3 варианта).
u32 pick_variant(u16 arch) {
    const u32 a = arch % OBSTACLE_ARCHETYPES;
    u32 used = 0;
    for (u32 v = 0; v < PROP_MAX_VARIANTS; ++v) used += g_pstats.variants[a][v];
    return used % obstacle_variant_count(arch);
}

// Один слот: до PLACE_CANDIDATES позиций внутри радиуса якоря; первая,
// прошедшая реестр анкеров и все маски, становится объектом. density_gate
// включает маску плотности A3-39 (только для доборного прохода filler).
bool try_place_slot(WorldBuilder& b, Track& track, const PlaceCtx& pc,
                    const SpaceBounds& space, const AnchorSlot& slot, u32 slot_id,
                    bool density_gate) {
    if (track.obs_count >= OBSTACLE_COUNT) return false;
    const f32 arena = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;
    const f32 lim = arena + 6.0f;
    Rng32 local(world_mix_u32(track.seed ^ (slot_id * 0x9E3779B9u + 0x85EBCA6Bu)));

    // Hero-слоты пробуют больше кандидатов: композиция без hero читается хуже.
    // Квотные слоты (A3-39) тоже настойчивее добора: 1-3-9 обязаны разместиться.
    const u32 attempts = density_gate
                             ? PLACE_CANDIDATES
                             : PLACE_CANDIDATES * 4u;
    for (u32 attempt = 0; attempt < attempts; ++attempt) {
        // A3-39: анкеры композиции чередуются; если основной не проходит
        // маску мира (стена в коридоре, хребет в низине), пробуем запасной.
        const u32 alt_n = 1u + slot.alt_count;
        const u8 anchor_kind = (attempt % alt_n == 0)
                                   ? slot.kind : slot.alt[(attempt % alt_n) - 1u];
        const AnchorSpec& as = anchor_spec(anchor_kind);
        const f32 ang = local.range(0.0f, STRUCT_TWO_PI);
        const f32 r = std::sqrt(local.next_f32()) * slot.radius;
        f32 sa, ca;
        det_sincos(ang, sa, ca);
        const Vec3 seed = {slot.p.x + ca * r, slot.p.y + sa * r, slot.p.z};

        // Реестр анкеров: геометрия поверхности и маска допустимой области.
        AnchorFrame af;
        if (!anchor_frame(anchor_kind, space, seed, slot.tangent, af) ||
            !anchor_allowed(anchor_kind, space, af.p)) {
            ++g_pstats.rejected_mask;
            continue;
        }
        const f32 x = af.p.x, y = af.p.y;

        // Маска арены и запретная зона стартовой площадки.
        if (x * x + y * y > lim * lim) { ++g_pstats.rejected_arena; continue; }
        const f32 dsx = x - track.spawn.x, dsy = y - track.spawn.y;
        if (dsx * dsx + dsy * dsy < STRUCT_START_CLEAR_R * STRUCT_START_CLEAR_R) {
            ++g_pstats.rejected_arena;
            continue;
        }

        // Маска коридора трассы; якорь track живёт в полосе у трассы.
        Vec3 nearest;
        f32 d_track = dist_to_track_xy(pc, x, y, &nearest);
        if (anchor_kind == PROP_ANCHOR_TRACK) {
            if (d_track < STRUCT_TRACK_CLEAR ||
                d_track > STRUCT_TRACK_CLEAR + as.radius + 6.0f) {
                ++g_pstats.rejected_corridor;
                continue;
            }
        } else if (d_track < STRUCT_TRACK_CLEAR) {
            ++g_pstats.rejected_corridor;
            continue;
        }

        // Маска плотности A3-39: вероятность размещения падает к трассе и
        // растёт к кромке арены. Розыгрыш идёт только в доборном проходе,
        // поэтому квоты 1-3-9 от него не зависят.
        if (density_gate) {
            const u32 sd = (slot.sector < track.sector_count)
                               ? track.sector[slot.sector].density : 128u;
            if (local.next_f32() > density_at(d_track, sd)) {
                ++g_pstats.rejected_density;
                continue;
            }
        }

        // Маска проёма/подхода ворот.
        const f32 ground = world_height_at(x, y);
        if (!gate_clear(track, Vec3{x, y, ground})) {
            ++g_pstats.rejected_gate;
            continue;
        }

        // Платформа требует ровной площадки; хребет — не низины.
        const f32 slope = world_slope_at(x, y);
        if (anchor_kind == PROP_ANCHOR_PLATFORM && slope > 0.35f) {
            ++g_pstats.rejected_slope;
            continue;
        }
        if (anchor_kind == PROP_ANCHOR_RIDGE && ground < space.floor_z + 1.0f) {
            ++g_pstats.rejected_mask;
            continue;
        }

        // Правило уровня → архетип; посадка на террейн и склон внутри.
        // Kit-слот A3-41 задаёт архетип и вариант явно (лендмарк сектора).
        const u16 arch = slot.kit ? kit_archetype(slot.kit)
                                  : rule_archetype(local, slot.tier, anchor_kind,
                                                   slot.sector);
        Obstacle o;
        if (!make_obstacle(arch, Vec3{x, y, ground}, nearest, local, o,
                           tier_scale(slot.tier))) {
            ++g_pstats.rejected_slope;
            continue;
        }
        // Посадка по поверхности анкера (потолок/стена/ярус).
        seat_on_anchor(anchor_kind, af, space, o);
        if (o.p.z - o.half.z < space.floor_z - 0.05f ||
            o.p.z + o.half.z > space.ceiling_z + 0.05f) {
            ++g_pstats.rejected_mask;
            continue;
        }

        // Уточнённый коридор: габарит объекта тоже не заходит в коридор.
        d_track = dist_to_track_xy(pc, o.p.x, o.p.y, nullptr);
        if (d_track - obs_radius(o) < STRUCT_TRACK_CLEAR) {
            ++g_pstats.rejected_corridor;
            continue;
        }
        // Уточнённый проём ворот: капсула расширена габаритом объекта.
        if (!gate_clear_r(track, o.p, obs_radius(o))) {
            ++g_pstats.rejected_gate;
            continue;
        }
        // Poisson внутри маски: clearance анкера + SAT OBB.
        if (!poisson_ok(track, o, as.clearance)) {
            ++g_pstats.rejected_poisson;
            continue;
        }
        // Вариант силуэта: у kit-модуля фиксирован, иначе round-robin по
        // архетипу (все варианты модуля встречаются в мире).
        const u32 variant = slot.kit ? kit_variant(slot.kit) : pick_variant(arch);
        o.id = static_cast<u16>(track.obs_count);
        const Palette pal = palette_at(slot.sector);
        const u32 need = measure_obstacle_verts(track.seed, o, variant, slot.tier, pal);
        if (g_planned_verts + need > b.capacity - b.count) {
            ++g_pstats.rejected_budget;
            continue;
        }
        g_planned_verts += need;

        track.obs[track.obs_count++] = o;
        g_place_log[o.id] = PropPlacement{static_cast<u8>(slot.tier + 1u), anchor_kind,
                                         slot.tier, static_cast<u8>(variant),
                                         slot.sector};
        ++g_pstats.placed_tier[slot.tier];
        ++g_pstats.placed_anchor[anchor_kind];
        ++g_pstats.placed_sector[slot.sector % SECTOR_COUNT];
        ++g_pstats.variants[o.type % OBSTACLE_ARCHETYPES][variant];
        if (slot.kit) ++g_pstats.kit_modules[slot.kit - 1u];
        if (!density_gate)
            ++g_pstats.comp_placed[slot.sector % SECTOR_COUNT][slot.tier];
        g_pstats.hash = world_mix_u32(g_pstats.hash ^
            (static_cast<u32>(o.type) + 0x100u * (anchor_kind + 16u * slot.tier) +
             0x1000u * variant));
        return true;
    }
    return false;
}

// A3-39: групповая эмиссия по материалам. Секция builder'а = непрерывный
// диапазон одного (слой, материал), поэтому объекты эмитятся пассами по
// материалу, а не в порядке размещения: иначе 400 объектов с чередованием
// материалов переполняют реестр секций (WORLD_MAX_SECTIONS).
MaterialId obstacle_primary_material(u16 arch, u32 variant) {
    switch (arch) {
        case OBS_ARCH_FRAME:
        case OBS_ARCH_BARRIER: return WORLD_MAT_WOOD;
        case OBS_ARCH_COLUMN:  return (variant % 4u == 3u) ? WORLD_MAT_FOLIAGE
                                                           : WORLD_MAT_ROCK;
        // A3-45: гаражный кит.
        case OBS_ARCH_CAR:      return WORLD_MAT_METAL;
        case OBS_ARCH_GCOLUMN:  return WORLD_MAT_CONCRETE;
        case OBS_ARCH_GBARRIER: return WORLD_MAT_HAZARD;
        default:              return WORLD_MAT_ROCK;
    }
}

void emit_obstacles(WorldBuilder& b, const Track& track) {
    static const MaterialId order[] = {WORLD_MAT_ROCK, WORLD_MAT_WOOD,
                                       WORLD_MAT_FOLIAGE, WORLD_MAT_METAL,
                                       WORLD_MAT_HAZARD, WORLD_MAT_CONCRETE};
    for (u32 m = 0; m < sizeof(order) / sizeof(order[0]); ++m) {
        for (u32 id = 0; id < track.obs_count; ++id) {
            const Obstacle& o = track.obs[id];
            const PropPlacement& pl = g_place_log[id];
            if (obstacle_primary_material(o.type, pl.variant) != order[m]) continue;
            if (b.capacity - b.count < obstacle_vert_cost(o.type, pl.tier)) continue;
            Rng32 visual = local_rng(track.seed, id);
            emit_obstacle(b, o, pl.variant, pl.tier, visual, palette_at(pl.sector));
        }
    }
}

// A3-39: негативное пространство. Доля площади арены, не занятой
// препятствиями (круг пятна в плане), и доля 20-м полосы вдоль трассы без
// объектов: вторая прямо показывает, что плотность падает к трассе.
void measure_negative_space(const PlaceCtx& pc, const Track& track) {
    const f32 arena = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;
    const f32 step = 2.0f;
    const i32 n = static_cast<i32>(arena / step);
    u32 total = 0, occupied = 0;
    u32 band_total = 0, band_occupied = 0;
    for (i32 gy = -n; gy <= n; ++gy) {
        for (i32 gx = -n; gx <= n; ++gx) {
            const f32 x = static_cast<f32>(gx) * step;
            const f32 y = static_cast<f32>(gy) * step;
            if (x * x + y * y > arena * arena) continue;
            bool hit = false;
            for (u32 i = 0; i < track.obs_count && !hit; ++i) {
                const f32 dx = x - track.obs[i].p.x;
                const f32 dy = y - track.obs[i].p.y;
                const f32 r = obs_radius(track.obs[i]);
                hit = dx * dx + dy * dy <= r * r;
            }
            ++total;
            if (hit) ++occupied;
            const f32 d = dist_to_track_xy(pc, x, y, nullptr);
            if (d >= STRUCT_TRACK_CLEAR && d <= 20.0f) {
                ++band_total;
                if (hit) ++band_occupied;
            }
        }
    }
    g_pstats.negative_space = total ? 1.0f - static_cast<f32>(occupied) /
                                              static_cast<f32>(total) : 0.0f;
    g_pstats.quiet_near_track = band_total ? 1.0f - static_cast<f32>(band_occupied) /
                                                 static_cast<f32>(band_total) : 0.0f;
}

// Размещение препятствий: квоты композиций 1-3-9 по секторам (A3-39), затем
// плотностный добор сеткой и «дротиками» (та же маска, низший приоритет),
// чтобы бюджет Track был заполнен полностью.
// ── A3-45: размещение кита garage_concrete_v1 ─────────────────────────
// Эмиссия гаража пассами по материалу (CONCRETE → METAL → HAZARD): секций
// ровно по числу использованных материалов, а не по числу объектов.
void emit_garage_obstacles(WorldBuilder& b, const Track& track) {
    static const u32 passes[3] = {GARAGE_PASS_CONCRETE, GARAGE_PASS_METAL,
                                  GARAGE_PASS_HAZARD};
    for (u32 pi = 0; pi < 3; ++pi) {
        const u32 pass = passes[pi];
        for (u32 id = 0; id < track.obs_count; ++id) {
            const Obstacle& o = track.obs[id];
            const PropPlacement& pl = g_place_log[id];
            if (o.type != OBS_ARCH_CAR && o.type != OBS_ARCH_GCOLUMN &&
                o.type != OBS_ARCH_GBARRIER) continue;
            if (b.capacity - b.count < obstacle_vert_cost(o.type, pl.tier)) continue;
            Rng32 visual = local_rng(track.seed, id);
            const Palette pal = palette_at(pl.sector);
            switch (o.type) {
                case OBS_ARCH_CAR:
                    emit_garage_car(b, o, pl.variant, pass, visual, pal);
                    break;
                case OBS_ARCH_GCOLUMN:
                    emit_garage_column(b, o, pl.variant, pass, visual, pal);
                    break;
                default:
                    emit_garage_barrier(b, o, pl.variant, pass, visual, pal);
                    break;
            }
        }
    }
}

// Зоны и правила локации: hall (сетка колонн, лампы/короба), bay (машины и
// упоры). Высоты берутся у уровней A3-44 (world_floor_at / world_ceiling_at):
// колонны и машины стоят на полу этажа, лампы/короба — у потолка.
const LocZone* loc_find_zone_name(const LocationDesc& loc, const char* name) {
    for (u32 i = 0; i < loc.zone_count && i < LOC_MAX_ZONES; ++i)
        if (std::strcmp(loc.zones[i].name, name) == 0) return &loc.zones[i];
    return nullptr;
}

const LocZone* loc_find_zone_tag(const LocationDesc& loc, const char* tag) {
    for (u32 i = 0; i < loc.zone_count && i < LOC_MAX_ZONES; ++i)
        if (std::strcmp(loc.zones[i].tag, tag) == 0) return &loc.zones[i];
    return nullptr;
}

// Потолок/пол этажа в точке: уровни A3-44, иначе — поля зоны.
f32 garage_floor_at(const LocZone* z, f32 x, f32 y) {
    const f32 wf = world_floor_at(x, y);
    if (std::isfinite(wf)) return wf;
    return z ? z->floor : 0.0f;
}
f32 garage_ceiling_at(const LocZone* z, f32 x, f32 y) {
    const f32 wc = world_ceiling_at(x, y);
    if (std::isfinite(wc) && wc < LEVEL_INF_CEILING * 0.5f) return wc;
    return z ? z->ceiling : GARAGE_COLUMN_H;
}

// Кандидат парковочного места: позиция, сторона упора и удалённость от
// трассы (для устойчивого выбора hero-слота вне коридора).
struct GarageBaySlot {
    f32 x, y;
    u8 row;
    f32 clearance;   // расстояние до трассы минус габарит
};

void place_garage_kit(WorldBuilder& b, Track& track, const LocationDesc& loc) {
    PlaceCtx pc;
    track_points_init(pc);
    const f32 corridor = loc.corridor_clear > 0.0f ? loc.corridor_clear : 1.5f;

    const LocZone* hall = loc_find_zone_name(loc, "hall");
    if (!hall) hall = loc_find_zone_tag(loc, "concrete");
    if (!hall && loc.zone_count > 0) hall = &loc.zones[0];
    const LocZone* bay = loc_find_zone_name(loc, "bay_a");
    if (!bay) bay = loc_find_zone_tag(loc, "parking");

    g_garage_stats.floor_ref = hall ? garage_floor_at(hall, 0.0f, 0.0f) : 0.0f;
    g_garage_stats.ceiling_ref = hall ? garage_ceiling_at(hall, 0.0f, 0.0f) : 0.0f;

    // ── Колонны: строго по сетке GARAGE_GRID_STEP (8×8 м), от начала
    // координат; высота — до потолка этажа (не выше 3.2 м).
    if (hall) {
        const f32 hx0 = std::fmin(hall->p[0], hall->p[2]);
        const f32 hx1 = std::fmax(hall->p[0], hall->p[2]);
        const f32 hy0 = std::fmin(hall->p[1], hall->p[3]);
        const f32 hy1 = std::fmax(hall->p[1], hall->p[3]);
        const i32 ix0 = static_cast<i32>(std::ceil(hx0 / GARAGE_GRID_STEP - 1e-4f));
        const i32 ix1 = static_cast<i32>(std::floor(hx1 / GARAGE_GRID_STEP + 1e-4f));
        const i32 iy0 = static_cast<i32>(std::ceil(hy0 / GARAGE_GRID_STEP - 1e-4f));
        const i32 iy1 = static_cast<i32>(std::floor(hy1 / GARAGE_GRID_STEP + 1e-4f));
        for (i32 gy = iy0; gy <= iy1 && track.obs_count < OBSTACLE_COUNT; ++gy) {
            for (i32 gx = ix0; gx <= ix1 && track.obs_count < OBSTACLE_COUNT; ++gx) {
                const f32 x = static_cast<f32>(gx) * GARAGE_GRID_STEP;
                const f32 y = static_cast<f32>(gy) * GARAGE_GRID_STEP;
                const f32 fl = garage_floor_at(hall, x, y);
                const f32 ce = garage_ceiling_at(hall, x, y);
                f32 h = GARAGE_COLUMN_H;
                if (ce - fl < 1.0f) continue;
                if (ce - fl < h) h = ce - fl;
                Obstacle o;
                o.p = Vec3{x, y, fl + h * 0.5f};
                o.q = yaw_quat(0.0f);
                o.half = Vec3{GARAGE_COLUMN_HALF, GARAGE_COLUMN_HALF, h * 0.5f};
                o.type = OBS_ARCH_GCOLUMN;
                o.id = 0;
                const f32 rad = std::sqrt(o.half.x * o.half.x + o.half.y * o.half.y);
                if (dist_to_track_xy(pc, x, y, nullptr) - rad < corridor + 0.25f) {
                    ++g_pstats.rejected_corridor;
                    continue;
                }
                if (!gate_clear_r(track, o.p, rad)) {
                    ++g_pstats.rejected_gate;
                    continue;
                }
                const f32 dsx = x - track.spawn.x, dsy = y - track.spawn.y;
                if (dsx * dsx + dsy * dsy < 36.0f) {   // стартовая площадка 6 м
                    ++g_pstats.rejected_arena;
                    continue;
                }
                if (!poisson_ok(track, o, 0.5f)) {
                    ++g_pstats.rejected_poisson;
                    continue;
                }
                const u32 variant = world_mix_u32(
                    track.seed ^ (static_cast<u32>(gx) * 0x9E3779B9u +
                                  static_cast<u32>(gy) * 0x85EBCA6Bu)) & 1u;
                o.id = static_cast<u16>(track.obs_count);
                const Palette gpal = garage_palette_at(0);
                const u32 need = measure_obstacle_verts(track.seed, o, variant,
                                                        PROP_TIER_SUPPORTING, gpal);
                if (g_planned_verts + need > b.capacity - b.count) {
                    ++g_pstats.rejected_budget;
                    continue;
                }
                g_planned_verts += need;
                track.obs[track.obs_count++] = o;
                g_place_log[o.id] = PropPlacement{2, PROP_ANCHOR_GRID,
                                                  PROP_TIER_SUPPORTING,
                                                  static_cast<u8>(variant), 0};
                ++g_pstats.placed_anchor[PROP_ANCHOR_GRID];
                ++g_pstats.placed_tier[PROP_TIER_SUPPORTING];
                ++g_garage_stats.columns;
                if (variant) {
                    ++g_garage_stats.columns_round;
                    ++g_garage_stats.modules[GARAGE_COLUMN_ROUND];
                } else {
                    ++g_garage_stats.columns_square;
                    ++g_garage_stats.modules[GARAGE_COLUMN_SQUARE];
                }
            }
        }
    }

    // ── Машины: bay-паттерн (ряды в боксе), на полу, длинной осью в бокс
    // (поперёк проезда не стоят). Сначала приоритет у зоны bay_a; если
    // трасса/ворота полностью её накрывают, свободные места ищутся в hall.
    // Кандидаты сортируются по зазору — hero-фургон занимает лучший слот.
    if (hall) {
        const f32 hx0 = std::fmin(hall->p[0], hall->p[2]);
        const f32 hx1 = std::fmax(hall->p[0], hall->p[2]);
        const f32 hy0 = std::fmin(hall->p[1], hall->p[3]);
        const f32 hy1 = std::fmax(hall->p[1], hall->p[3]);
        const f32 bx0 = bay ? std::fmin(bay->p[0], bay->p[2]) : hx0;
        const f32 bx1 = bay ? std::fmax(bay->p[0], bay->p[2]) : hx0;
        const f32 by0 = bay ? std::fmin(bay->p[1], bay->p[3]) : hy0;
        const f32 by1 = bay ? std::fmax(bay->p[1], bay->p[3]) : hy0;
        GarageBaySlot slots[160];
        u32 slot_n = 0;
        const f32 car_rad = std::sqrt(GARAGE_CAR_HALF_L * GARAGE_CAR_HALF_L +
                                      GARAGE_CAR_HALF_W * GARAGE_CAR_HALF_W);
        const f32 row_mid = 0.5f * (hy0 + hy1);
        // Ряды с шагом 2.6 м по Y; внутри ряда — шаг 1.3 м по X. Оставляем
        // только слоты, где кузов (габарит фургона) целиком в hall, вне
        // коридора трассы и вне капсулы ворот.
        for (f32 y = hy0 + 2.6f; y <= hy1 - 2.6f + 1e-4f; y += 2.6f) {
            for (f32 x = hx0 + 1.2f; x <= hx1 - 1.2f + 1e-4f; x += 1.3f) {
                if (x - GARAGE_VAN_HALF_W < hx0 - 1e-4f ||
                    x + GARAGE_VAN_HALF_W > hx1 + 1e-4f) continue;
                if (y - GARAGE_VAN_HALF_L < hy0 - 1e-4f ||
                    y + GARAGE_VAN_HALF_L > hy1 + 1e-4f) continue;
                const f32 dsx = x - track.spawn.x, dsy = y - track.spawn.y;
                if (dsx * dsx + dsy * dsy < 64.0f) continue;   // стартовая площадка 8 м
                const f32 fl = garage_floor_at(hall, x, y);
                const f32 clr = dist_to_track_xy(pc, x, y, nullptr) - car_rad;
                if (clr < corridor + 0.25f) { ++g_pstats.rejected_corridor; continue; }
                // 6 м от центра ворот без расширения на кузов: рама ~2 м,
                // такой зазор гарантирует, что машина не стоит в проёме.
                if (!gate_clear_r(track, Vec3{x, y, fl}, 0.0f)) {
                    ++g_pstats.rejected_gate;
                    continue;
                }
                const bool in_bay = bay && x >= bx0 && x <= bx1 &&
                                    y >= by0 && y <= by1;
                if (slot_n < 160) {
                    const u8 row = (y < row_mid) ? 0u : 1u;
                    slots[slot_n++] = GarageBaySlot{x, y, row,
                                                    clr + (in_bay ? 100.0f : 0.0f)};
                }
            }
        }
        // Сортировка по приоритету (bay) и зазору убыванию.
        for (u32 i = 1; i < slot_n; ++i) {
            GarageBaySlot cur = slots[i];
            u32 j = i;
            while (j > 0 && slots[j - 1].clearance < cur.clearance) {
                slots[j] = slots[j - 1];
                --j;
            }
            slots[j] = cur;
        }
        u32 placed_cars = 0;
        const u32 car_target = slot_n < 10u ? slot_n : 10u;
        for (u32 si = 0; si < slot_n && placed_cars < car_target; ++si) {
            const GarageBaySlot& s = slots[si];
            const bool hero = (placed_cars == 0) || (placed_cars == 5);
            const u32 variant = hero ? 3u
                : (world_mix_u32(track.seed ^ (si * 0x9E3779B9u + 0x51ED270Bu)) % 3u);
            const f32 hw = hero ? GARAGE_VAN_HALF_W : GARAGE_CAR_HALF_W;
            const f32 hl = hero ? GARAGE_VAN_HALF_L : GARAGE_CAR_HALF_L;
            const f32 hh = hero ? GARAGE_VAN_HALF_H : GARAGE_CAR_HALF_H;
            const f32 fl = garage_floor_at(hall, s.x, s.y);
            Obstacle o;
            o.p = Vec3{s.x, s.y, fl + hh};
            o.q = yaw_quat(STRUCT_PI * 0.5f);   // длинная ось вдоль Y (в бокс)
            o.half = Vec3{hl, hw, hh};
            o.type = OBS_ARCH_CAR;
            o.id = 0;
            if (!poisson_ok(track, o, 0.0f)) {
                ++g_pstats.rejected_poisson;
                continue;
            }
            o.id = static_cast<u16>(track.obs_count);
            const Palette gpal = garage_palette_at(0);
            const u32 need = measure_obstacle_verts(track.seed, o, variant,
                                                    PROP_TIER_SUPPORTING, gpal);
            if (g_planned_verts + need > b.capacity - b.count) {
                ++g_pstats.rejected_budget;
                continue;
            }
            g_planned_verts += need;
            track.obs[track.obs_count++] = o;
            g_place_log[o.id] = PropPlacement{2, PROP_ANCHOR_BAY,
                                              PROP_TIER_SUPPORTING,
                                              static_cast<u8>(variant), 0};
            ++g_pstats.placed_anchor[PROP_ANCHOR_BAY];
            ++g_pstats.placed_tier[PROP_TIER_SUPPORTING];
            ++g_garage_stats.cars;
            ++placed_cars;
            if (hero) {
                ++g_garage_stats.hero_vans;
                ++g_garage_stats.modules[GARAGE_CAR_VAN];
            } else {
                const u16 car_mod = variant == 0 ? GARAGE_CAR_SEDAN
                                  : (variant == 1 ? GARAGE_CAR_HATCH : GARAGE_CAR_SUV);
                ++g_garage_stats.modules[car_mod];
            }

            // Колёсный упор у носа машины (сторона от проезда).
            const f32 sign = (s.row == 0) ? -1.0f : 1.0f;
            Obstacle stop;
            stop.p = Vec3{s.x, s.y + sign * 2.6f, fl + 0.08f};
            stop.q = yaw_quat(0.0f);
            stop.half = Vec3{0.90f, 0.12f, 0.08f};
            stop.type = OBS_ARCH_GBARRIER;
            stop.id = 0;
            if (poisson_ok(track, stop, 0.0f)) {
                stop.id = static_cast<u16>(track.obs_count);
                const u32 need2 = measure_obstacle_verts(track.seed, stop, 0u,
                                                         PROP_TIER_FILLER, gpal);
                if (g_planned_verts + need2 <= b.capacity - b.count) {
                    g_planned_verts += need2;
                    track.obs[track.obs_count++] = stop;
                    g_place_log[stop.id] = PropPlacement{1, PROP_ANCHOR_BAY,
                                                         PROP_TIER_FILLER, 0, 0};
                    ++g_pstats.placed_anchor[PROP_ANCHOR_BAY];
                    ++g_pstats.placed_tier[PROP_TIER_FILLER];
                    ++g_garage_stats.wheel_stops;
                    ++g_garage_stats.modules[GARAGE_WHEEL_STOP];
                }
            }
        }
    }

    // ── Барьеры вдоль дальней стены hall (с зазором от коридора).
    if (hall) {
        const f32 hx1 = std::fmax(hall->p[0], hall->p[2]);
        const f32 hy0 = std::fmin(hall->p[1], hall->p[3]);
        const f32 hy1 = std::fmax(hall->p[1], hall->p[3]);
        const f32 bx = hx1 - 1.0f;
        const f32 brad = std::sqrt(0.15f * 0.15f + 1.2f * 1.2f);
        for (f32 y = hy0 + 4.0f; y <= hy1 - 4.0f; y += 8.0f) {
            if (track.obs_count >= OBSTACLE_COUNT) break;
            const f32 fl = garage_floor_at(hall, bx, y);
            Obstacle o;
            o.p = Vec3{bx, y, fl + 0.55f};
            o.q = yaw_quat(0.0f);
            o.half = Vec3{0.15f, 1.20f, 0.55f};
            o.type = OBS_ARCH_GBARRIER;
            o.id = 0;
            if (dist_to_track_xy(pc, bx, y, nullptr) - brad < corridor + 0.25f) {
                ++g_pstats.rejected_corridor;
                continue;
            }
            if (!gate_clear_r(track, o.p, brad)) { ++g_pstats.rejected_gate; continue; }
            if (!poisson_ok(track, o, 0.0f)) {
                ++g_pstats.rejected_poisson;
                continue;
            }
            o.id = static_cast<u16>(track.obs_count);
            const Palette gpal = garage_palette_at(0);
            const u32 need = measure_obstacle_verts(track.seed, o, 1u,
                                                    PROP_TIER_SUPPORTING, gpal);
            if (g_planned_verts + need > b.capacity - b.count) {
                ++g_pstats.rejected_budget;
                continue;
            }
            g_planned_verts += need;
            track.obs[track.obs_count++] = o;
            g_place_log[o.id] = PropPlacement{2, PROP_ANCHOR_WALL,
                                              PROP_TIER_SUPPORTING, 1, 0};
            ++g_pstats.placed_anchor[PROP_ANCHOR_WALL];
            ++g_pstats.placed_tier[PROP_TIER_SUPPORTING];
            ++g_garage_stats.barriers;
            ++g_garage_stats.modules[GARAGE_BARRIER];
        }
    }

    g_garage_stats.collisions = track.obs_count;
    g_pstats.hash = world_mix_u32(g_pstats.hash ^ track.obs_count);
    g_garage_stats.hash = g_pstats.hash;

    // Эмиссия после размещения: группы по материалам (секции builder'а).
    emit_garage_obstacles(b, track);
}

void place_obstacles(WorldBuilder& b, Rng32& rng, Track& track) {
    g_pstats = PlacementStats{};
    g_pstats.hash = 2166136261u;
    g_garage_stats = GarageKitStats{};
    g_planned_verts = 0;
    for (u32 i = 0; i < OBSTACLE_COUNT; ++i) g_place_log[i] = PropPlacement{0, 0, 0, 0, 0};

    // A3-45: гараж (parking.loc) использует кит garage_concrete_v1 вместо
    // открытого 1-3-9-скаттера. Открытый мир ниже не меняется.
    const LocationDesc* loc = world_location_current();
    if (loc && loc->archetype == LOC_ARCH_GARAGE) {
        place_garage_kit(b, track, *loc);
        return;
    }

    PlaceCtx pc;
    track_points_init(pc);

    const SpaceBounds space = space_bounds_from_track(track);
    static AnchorSlot slots[PLACE_ANCHOR_MAX];
    const u32 n = build_anchor_slots(track, space, slots);
    g_pstats.anchors = n;
    g_pstats.clusters = PLACE_COMPOSITIONS;

    // Квоты: hero → supporting → filler. Плотностная маска здесь выключена:
    // 1-3-9 на сектор размещаются всегда. Если предпочтительный анкер упирается
    // в маску мира (стена в коридоре, хребет в низине), композиция садится на
    // гарантированную резервную точку у трассы (та же маска коридора/ворот).
    for (u32 tier = 0; tier < PROP_TIER_COUNT && track.obs_count < OBSTACLE_COUNT; ++tier) {
        for (u32 i = 0; i < n && track.obs_count < OBSTACLE_COUNT; ++i) {
            if (slots[i].tier != tier) continue;
            if (try_place_slot(b, track, pc, space, slots[i], i, false)) continue;
            for (u32 s = 0; s < 2 && track.obs_count < OBSTACLE_COUNT; ++s) {
                AnchorSlot fb = slots[i];
                fb.p = slots[i].fallback_p[s];
                fb.radius = 2.0f;
                fb.kind = PROP_ANCHOR_FLOOR;
                fb.alt_count = 0;
                if (try_place_slot(b, track, pc, space, fb, i, false)) break;
            }
        }
    }

    // Гарантия квот A3-39: если композиция не села из-за масок мира, добираем
    // её анкером zone (всегда доступен внутри арены) в кольце сектора.
    const f32 arena = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;
    const f32 lim = arena + 6.0f;
    u32 extra_id = PLACE_ANCHOR_MAX + 64u;
    for (u32 tier = 0; tier < PROP_TIER_COUNT; ++tier) {
        for (u32 sec = 0; sec < SECTOR_COUNT; ++sec) {
            for (u32 guard = 0; guard < 8 &&
                 g_pstats.comp_placed[sec][tier] < STRUCT_COMP_QUOTA[tier]; ++guard) {
                const u32 hh = world_mix_u32(track.seed ^
                    (tier * 0x9E3779B9u + sec * 0x85EBCA6Bu + guard * 0xC2B2AE35u +
                     0x27D4EB2Fu));
                const f32 ang = static_cast<f32>(hh & 0xFFFFu) *
                                (STRUCT_TWO_PI / 65536.0f);
                const f32 rr = std::sqrt(static_cast<f32>((hh >> 16) & 0xFFFFu) /
                                        65536.0f) * track.sector[sec].radius;
                f32 sa, ca;
                det_sincos(ang, sa, ca);
                Vec3 cp = {track.sector[sec].center.x + ca * rr,
                           track.sector[sec].center.y + sa * rr, 0.0f};
                const f32 cr = std::sqrt(cp.x * cp.x + cp.y * cp.y);
                if (cr > lim * 0.9f && cr > 1e-5f) cp = v3_scale(cp, lim * 0.9f / cr);
                AnchorSlot s = {cp, Vec3{1.0f, 0.0f, 0.0f}, 2.0f, PROP_ANCHOR_ZONE,
                                static_cast<u8>(tier), static_cast<u8>(sec), 0, {0, 0},
                                {Vec3{0, 0, 0}, Vec3{0, 0, 0}}, 0};
                try_place_slot(b, track, pc, space, s, extra_id++, false);
            }
        }
    }

    // Добор: jittered grid по арене, всё ещё правило filler + якорь floor,
    // но с маской плотности (у трассы почти не размещаем).
    const u32 cells = static_cast<u32>((2.0f * lim) / STRUCT_GRID_STEP) + 1;
    u32 slot_id = PLACE_ANCHOR_MAX;
    for (u32 gj = 0; gj < cells && track.obs_count < OBSTACLE_COUNT; ++gj) {
        for (u32 gi = 0; gi < cells && track.obs_count < OBSTACLE_COUNT; ++gi) {
            const f32 x = -lim + (static_cast<f32>(gi) + 0.5f) * STRUCT_GRID_STEP +
                          rng.range(-STRUCT_GRID_JITTER, STRUCT_GRID_JITTER);
            const f32 y = -lim + (static_cast<f32>(gj) + 0.5f) * STRUCT_GRID_STEP +
                          rng.range(-STRUCT_GRID_JITTER, STRUCT_GRID_JITTER);
            const u32 sec = sector_at(track, x, y);
            AnchorSlot s = {Vec3{x, y, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, 0.0f,
                            PROP_ANCHOR_FLOOR, PROP_TIER_FILLER, static_cast<u8>(sec),
                            0, {0, 0}, {Vec3{0, 0, 0}, Vec3{0, 0, 0}}, 0};
            try_place_slot(b, track, pc, space, s, slot_id++, true);
        }
    }

    // Последний добор: детерминированные «дротики» по арене (тот же анкер
    // floor и правило filler). Нужен, чтобы дискретная сетка не оставляла
    // бюджет Track недозаполненным в узких местах между масками.
    for (u32 attempt = 0; attempt < PLACE_DARTS && track.obs_count < OBSTACLE_COUNT;
         ++attempt) {
        const f32 a = rng.range(0.0f, STRUCT_TWO_PI);
        const f32 rr = std::sqrt(rng.next_f32()) * lim;
        f32 sa, ca;
        det_sincos(a, sa, ca);
        const u32 sec = sector_at(track, ca * rr, sa * rr);
        AnchorSlot s = {Vec3{ca * rr, sa * rr, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, 0.0f,
                        PROP_ANCHOR_ZONE, PROP_TIER_FILLER, static_cast<u8>(sec),
                        0, {0, 0}, {Vec3{0, 0, 0}, Vec3{0, 0, 0}}, 0};
        try_place_slot(b, track, pc, space, s, slot_id++, true);
    }

    measure_negative_space(pc, track);

    // Эмиссия после размещения: группы по материалам не дробят секции.
    emit_obstacles(b, track);
}

// ── Декорации [4] ────────────────────────────────────────────────────
// Неколлизирующие объекты: собираются в список, эмитятся группами по
// материалу. Лимит на сектор и на весь слой; в Track.obs не попадают.
enum DecorShape : u16 {
    DECOR_SHAPE_PYLON = 0,
    DECOR_SHAPE_FLAG,
    DECOR_SHAPE_CHEVRON,
    DECOR_SHAPE_START,
    DECOR_SHAPE_BUSH,
    DECOR_SHAPE_POST,
    DECOR_SHAPE_STRIPE,
    // A3-41: модули кита open_rocks_v1 (силуэты open-space).
    DECOR_SHAPE_KIT_ROCK,       // валун/гряда/нависание у хребта
    DECOR_SHAPE_KIT_MESA,       // меза на горизонте
    DECOR_SHAPE_KIT_TREE,       // дерево-гигант / сухостой
    DECOR_SHAPE_KIT_FLAG,       // флагшток на старте
    DECOR_SHAPE_KIT_WINDSOCK,   // ветроуказатель
    DECOR_SHAPE_KIT_START_ARCH, // стартовая арка
    DECOR_SHAPE_KIT_DIVE_DECK,  // площадка для dive с обрыва
    // A3-45: неколлизирующее наполнение гаража (потолок/стены).
    DECOR_SHAPE_GAR_LAMP,       // люминесцентная лампа/неоновая трубка
    DECOR_SHAPE_GAR_VENT_DUCT,  // короб вентиляции под потолком
    DECOR_SHAPE_GAR_VENT_GRILLE,// решётка
    DECOR_SHAPE_GAR_VENT_PIPE,  // труба
    DECOR_SHAPE_GAR_SIGN,       // знак hazard/exit/номер зоны
    DECOR_SHAPE_GAR_EXTINGUISHER, // огнетушитель на стене
    DECOR_SHAPE_COUNT
};

struct DecorItem {
    Vec3 p;
    Quat q;
    u16 kind;      // 0..3 → world_decor_material(kind)
    u16 shape;     // DecorShape
    u16 palette;   // сектор
    u16 aux;       // сторона/вариант
    u8 rule;       // DecorRule: какое правило породило объект
    u8 anchor;     // PropAnchor якоря
    f32 a, b;      // параметры формы
};

// Правила слоя [4]: каждый объект появляется из правила с якорем, а не из
// равномерного шума (§6.7.5, «без случайного скаттера»).
enum DecorRule : u8 {
    DECOR_RULE_TRACK_MARKER = 0,   // столбики вдоль трассы
    DECOR_RULE_GATE_FLAG,         // флаг на стойке ворот
    DECOR_RULE_CORNER_CHEVRON,     // шеврон на внешней стороне поворота
    DECOR_RULE_START_FARM,         // стартовая ферма с огнями
    DECOR_RULE_START_STRIPE,       // шахматная линия старта
    DECOR_RULE_BUSH_CLUSTER,       // кусты у трассы
    DECOR_RULE_WOOD_POST,         // деревянные стойки
    // A3-41: правила кита open_rocks_v1.
    DECOR_RULE_KIT_RIDGE_ROCK,     // скалы/нависания на хребте
    DECOR_RULE_KIT_HORIZON_MESA,   // мезы у кромки арены
    DECOR_RULE_KIT_GROVE,          // деревья-гиганты на площадках
    DECOR_RULE_KIT_START_FLAGS,    // флаги на старте
    DECOR_RULE_KIT_WINDSOCK,       // ветроуказатель
    DECOR_RULE_KIT_START_ARCH,     // стартовая арка
    DECOR_RULE_KIT_DIVE_DECK,      // площадка для dive с обрыва
    // A3-45: правила наполнения гаража (лимит decor_rule[16]).
    DECOR_RULE_GAR_CEILING = 14,   // лампы, короба, решётки, трубы (ceiling)
    DECOR_RULE_GAR_WALL,           // знаки и огнетушители (wall)
    DECOR_RULE_COUNT
};

u32 decor_vert_cost(u16 shape) {
    switch (shape) {
        case DECOR_SHAPE_PYLON:   return 72;
        case DECOR_SHAPE_FLAG:    return 48;
        case DECOR_SHAPE_CHEVRON: return 108;
        case DECOR_SHAPE_START:   return 216;
        case DECOR_SHAPE_BUSH:    return 140;
        case DECOR_SHAPE_POST:    return 108;
        // A3-41: kit-модули с запасом (эмиттер ≤ значения).
        case DECOR_SHAPE_KIT_ROCK:       return 180;
        case DECOR_SHAPE_KIT_MESA:       return 300;
        case DECOR_SHAPE_KIT_TREE:       return 260;
        case DECOR_SHAPE_KIT_FLAG:       return 96;
        case DECOR_SHAPE_KIT_WINDSOCK:   return 160;
        case DECOR_SHAPE_KIT_START_ARCH: return 420;
        case DECOR_SHAPE_KIT_DIVE_DECK:  return 360;
        // A3-45: наполнение гаража.
        case DECOR_SHAPE_GAR_LAMP:        return 168;
        case DECOR_SHAPE_GAR_VENT_DUCT:   return 120;
        case DECOR_SHAPE_GAR_VENT_GRILLE: return 156;
        case DECOR_SHAPE_GAR_VENT_PIPE:   return 120;
        case DECOR_SHAPE_GAR_SIGN:        return 96;
        case DECOR_SHAPE_GAR_EXTINGUISHER: return 156;
        default:                  return 96;   // STRIPE: 2×8 квадов
    }
}

bool decor_push(DecorItem* items, u32& n, u32* per_sector, u32 sec, const DecorItem& it) {
    if (n >= DECOR_MAX_ITEMS) return false;
    const u32 s = (sec < SECTOR_COUNT) ? sec : 0u;
    if (per_sector[s] >= DECOR_PER_SECTOR_MAX) return false;
    ++per_sector[s];
    items[n++] = it;
    return true;
}

// A3-41: материал модуля декорации. Один материал на объект: эмиссия [4]
// идёт пассами по материалу, секции builder'а не дробятся.
MaterialId decor_material(u16 shape) {
    switch (shape) {
        case DECOR_SHAPE_BUSH:
        case DECOR_SHAPE_KIT_TREE:       return WORLD_MAT_FOLIAGE;
        case DECOR_SHAPE_FLAG:
        case DECOR_SHAPE_POST:
        case DECOR_SHAPE_KIT_FLAG:
        case DECOR_SHAPE_KIT_DIVE_DECK:  return WORLD_MAT_WOOD;
        case DECOR_SHAPE_KIT_ROCK:
        case DECOR_SHAPE_KIT_MESA:       return WORLD_MAT_ROCK;
        case DECOR_SHAPE_KIT_WINDSOCK:   return WORLD_MAT_METAL;
        case DECOR_SHAPE_KIT_START_ARCH: return WORLD_MAT_GATE;
        case DECOR_SHAPE_GAR_LAMP:
        case DECOR_SHAPE_GAR_SIGN:        return WORLD_MAT_MARKER;
        case DECOR_SHAPE_GAR_VENT_DUCT:
        case DECOR_SHAPE_GAR_VENT_GRILLE:
        case DECOR_SHAPE_GAR_VENT_PIPE:
        case DECOR_SHAPE_GAR_EXTINGUISHER: return WORLD_MAT_METAL;
        default:                        return WORLD_MAT_MARKER;
    }
}

// Poisson-подобный зазор между декорациями: объекты не пересекаются и не
// слипаются в кашу (rng выбирает вариант, а не место «где попало»).
bool decor_spacing_ok(const DecorItem* items, u32 n, Vec3 p, f32 min_d) {
    for (u32 i = 0; i < n; ++i) {
        const f32 dx = p.x - items[i].p.x;
        const f32 dy = p.y - items[i].p.y;
        if (dx * dx + dy * dy < min_d * min_d) return false;
    }
    return true;
}

// A3-45: наполнение гаража слоем [4] (без коллизий). Каждый элемент — из
// правила с якорем: ceiling (лампы, короба, решётки, трубы), wall (знаки,
// огнетушители). Всё привязано к потолку/стене этажа A3-44, висящих в
// воздухе пропсов нет; колонны/машины/упоры — слой [3] (Track.obs).
void collect_garage_decorations(DecorItem* items, u32& n, u32* per_sector,
                                const Track& track, const LocationDesc& loc) {
    const LocZone* hall = loc_find_zone_name(loc, "hall");
    if (!hall) hall = loc_find_zone_tag(loc, "concrete");
    if (!hall && loc.zone_count > 0) hall = &loc.zones[0];
    if (!hall) return;
    const f32 x0 = std::fmin(hall->p[0], hall->p[2]);
    const f32 x1 = std::fmax(hall->p[0], hall->p[2]);
    const f32 y0 = std::fmin(hall->p[1], hall->p[3]);
    const f32 y1 = std::fmax(hall->p[1], hall->p[3]);
    const f32 floor_ref = garage_floor_at(hall, 0.0f, 0.0f);
    (void)floor_ref;

    u32 lamp_n = 0, duct_n = 0, grille_n = 0, pipe_n = 0, sign_n = 0, ext_n = 0;
    f32 lamp_min = 1e30f, lamp_max = -1e30f;
    f32 vent_min = 1e30f, vent_max = -1e30f;

    // 1. Люминесцентные лампы/неоновые трубки на потолке: сетка 16×12 м
    //    со сдвигом 4 м от осей колонн (лампы висят между колоннами).
    for (f32 y = y0 + 4.0f; y <= y1 - 4.0f; y += 12.0f) {
        for (f32 x = x0 + 4.0f; x <= x1 - 4.0f; x += 16.0f) {
            const f32 ce = garage_ceiling_at(hall, x, y);
            const f32 fl = garage_floor_at(hall, x, y);
            if (ce - fl < 2.6f) continue;
            const u32 sec = sector_at(track, x, y);
            DecorItem it;
            it.p = Vec3{x, y, ce - GARAGE_LAMP_DROP};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_LAMP;
            it.rule = DECOR_RULE_GAR_CEILING;
            it.anchor = PROP_ANCHOR_CEILING;
            it.palette = static_cast<u16>(sec);
            it.aux = static_cast<u16>(world_mix_u32(track.seed ^
                          (lamp_n * 0x9E3779B9u)) & 3u);
            it.a = 1.8f;   // полудлина трубки
            it.b = ce;
            if (decor_push(items, n, per_sector, sec, it)) {
                ++lamp_n;
                if (it.p.z < lamp_min) lamp_min = it.p.z;
                if (it.p.z > lamp_max) lamp_max = it.p.z;
            }
        }
    }

    // 2. Вентиляция под потолком: короба вдоль стен, решётки, труба.
    for (u32 row = 0; row < 2; ++row) {
        const f32 y = (row == 0) ? y0 + 1.5f : y1 - 1.5f;
        for (f32 x = x0 + 4.0f; x <= x1 - 4.0f; x += 12.0f) {
            const f32 ce = garage_ceiling_at(hall, x, y);
            const f32 fl = garage_floor_at(hall, x, y);
            if (ce - fl < 2.6f) continue;
            const u32 sec = sector_at(track, x, y);
            DecorItem it;
            it.p = Vec3{x, y, ce - 0.35f};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_VENT_DUCT;
            it.rule = DECOR_RULE_GAR_CEILING;
            it.anchor = PROP_ANCHOR_CEILING;
            it.palette = static_cast<u16>(sec);
            it.aux = 0;
            it.a = 1.6f;   // полудлина короба
            it.b = ce;
            if (decor_push(items, n, per_sector, sec, it)) {
                ++duct_n;
                const f32 z = it.p.z;
                if (z < vent_min) vent_min = z;
                if (z > vent_max) vent_max = z;
            }
        }
    }
    // Решётки в торцах коробов.
    for (u32 row = 0; row < 2; ++row) {
        const f32 y = (row == 0) ? y0 + 1.5f : y1 - 1.5f;
        for (f32 x = x0 + 10.0f; x <= x1 - 4.0f; x += 24.0f) {
            const f32 ce = garage_ceiling_at(hall, x, y);
            if (ce < 0.5f) continue;
            const u32 sec = sector_at(track, x, y);
            DecorItem it;
            it.p = Vec3{x, y, ce - 0.12f};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_VENT_GRILLE;
            it.rule = DECOR_RULE_GAR_CEILING;
            it.anchor = PROP_ANCHOR_CEILING;
            it.palette = static_cast<u16>(sec);
            it.aux = 0;
            it.a = 0.5f;
            it.b = ce;
            if (decor_push(items, n, per_sector, sec, it)) {
                ++grille_n;
                if (it.p.z < vent_min) vent_min = it.p.z;
                if (it.p.z > vent_max) vent_max = it.p.z;
            }
        }
    }
    // Труба вдоль потолка (один ряд).
    {
        const f32 y = y0 + 2.7f;
        for (f32 x = x0 + 4.0f; x <= x1 - 4.0f; x += 12.0f) {
            const f32 ce = garage_ceiling_at(hall, x, y);
            const f32 fl = garage_floor_at(hall, x, y);
            if (ce - fl < 2.6f) continue;
            const u32 sec = sector_at(track, x, y);
            DecorItem it;
            it.p = Vec3{x, y, ce - 0.22f};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_VENT_PIPE;
            it.rule = DECOR_RULE_GAR_CEILING;
            it.anchor = PROP_ANCHOR_CEILING;
            it.palette = static_cast<u16>(sec);
            it.aux = 0;
            it.a = 1.6f;
            it.b = ce;
            if (decor_push(items, n, per_sector, sec, it)) {
                ++pipe_n;
                if (it.p.z < vent_min) vent_min = it.p.z;
                if (it.p.z > vent_max) vent_max = it.p.z;
            }
        }
    }

    // 3. Знаки hazard/exit/номер зоны — на дальней стене этажа.
    {
        const f32 wx = x1 - 0.15f;
        const f32 ys[3] = {y0 + 6.0f, 0.5f * (y0 + y1), y1 - 6.0f};
        for (u32 k = 0; k < 3; ++k) {
            const f32 ce = garage_ceiling_at(hall, wx, ys[k]);
            const f32 fl = garage_floor_at(hall, wx, ys[k]);
            if (ce - fl < 2.6f) continue;
            const u32 sec = sector_at(track, wx, ys[k]);
            DecorItem it;
            it.p = Vec3{wx, ys[k], fl + 2.2f};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_SIGN;
            it.rule = DECOR_RULE_GAR_WALL;
            it.anchor = PROP_ANCHOR_WALL;
            it.palette = static_cast<u16>(sec);
            it.aux = static_cast<u16>(k);   // 0 hazard, 1 exit, 2 зона
            it.a = 0.0f;
            it.b = 0.0f;
            if (decor_push(items, n, per_sector, sec, it)) ++sign_n;
        }
    }

    // 4. Огнетушители на стене у пола.
    {
        const f32 wx = x1 - 0.25f;
        const f32 ys[2] = {y0 + 10.0f, y1 - 9.0f};
        for (u32 k = 0; k < 2; ++k) {
            const f32 fl = garage_floor_at(hall, wx, ys[k]);
            const u32 sec = sector_at(track, wx, ys[k]);
            DecorItem it;
            it.p = Vec3{wx, ys[k], fl + 0.55f};
            it.q = yaw_quat(0.0f);
            it.kind = 2;
            it.shape = DECOR_SHAPE_GAR_EXTINGUISHER;
            it.rule = DECOR_RULE_GAR_WALL;
            it.anchor = PROP_ANCHOR_WALL;
            it.palette = static_cast<u16>(sec);
            it.aux = 0;
            it.a = 0.0f;
            it.b = 0.0f;
            if (decor_push(items, n, per_sector, sec, it)) ++ext_n;
        }
    }

    g_garage_stats.lamps = lamp_n;
    g_garage_stats.vent_ducts = duct_n;
    g_garage_stats.vent_grilles = grille_n;
    g_garage_stats.vent_pipes = pipe_n;
    g_garage_stats.signs = sign_n;
    g_garage_stats.extinguishers = ext_n;
    g_garage_stats.lamp_z_min = lamp_n ? lamp_min : g_garage_stats.ceiling_ref;
    g_garage_stats.lamp_z_max = lamp_n ? lamp_max : g_garage_stats.ceiling_ref;
    g_garage_stats.vent_z_min = (duct_n + grille_n + pipe_n) ? vent_min
                                                             : g_garage_stats.ceiling_ref;
    g_garage_stats.vent_z_max = (duct_n + grille_n + pipe_n) ? vent_max
                                                             : g_garage_stats.ceiling_ref;
    g_garage_stats.modules[GARAGE_LAMP] = lamp_n;
    g_garage_stats.modules[GARAGE_VENT_DUCT] = duct_n;
    g_garage_stats.modules[GARAGE_VENT_GRILLE] = grille_n;
    g_garage_stats.modules[GARAGE_VENT_PIPE] = pipe_n;
    g_garage_stats.modules[GARAGE_SIGN_HAZARD] = sign_n;
    g_garage_stats.modules[GARAGE_EXTINGUISHER] = ext_n;
}

void collect_decorations(DecorItem* items, u32& n, u32* per_sector, Rng32& rng,
                         const Track& track) {
    // A3-45: гараж наполняется китом garage_concrete_v1 вместо открытых
    // декораций (столбики/кусты/флаги).
    const LocationDesc* loc = world_location_current();
    if (loc && loc->archetype == LOC_ARCH_GARAGE) {
        collect_garage_decorations(items, n, per_sector, track, *loc);
        return;
    }
    PlaceCtx pc;
    track_points_init(pc);
    // 1. Столбики-маркеры вдоль трассы, попеременно по сторонам.
    for (u32 i = 0; i < 48; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / 48.0f;
        Vec3 pos, tan;
        if (!track_layout_at(t, pos, tan)) break;
        Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 side = (i & 1u) ? 1.0f : -1.0f;
        const f32 off = 6.5f + rng.range(0.0f, 2.0f);
        const Vec3 p = v3_add(pos, v3_scale(right, side * off));
        if (!gate_clear(track, Vec3{p.x, p.y, world_height_at(p.x, p.y)})) continue;
        if (near_obstacle(track, p, 0.8f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, world_height_at(p.x, p.y)};
        it.q = yaw_quat(det_atan2(tan.y, tan.x));
        it.kind = 2; it.shape = DECOR_SHAPE_PYLON; it.rule = DECOR_RULE_TRACK_MARKER; it.anchor = PROP_ANCHOR_GRID; it.palette = static_cast<u16>(sec);
        it.aux = 0; it.a = rng.range(0.0f, 1.0f); it.b = 0.0f;
        decor_push(items, n, per_sector, sec, it);
    }

    // 2. Флаги у каждого 5-го ворот (на стойке, вне проёма).
    for (u32 i = 2; i < track.gate_count; i += 5) {
        const Gate& g = track.gate[i];
        const Vec3 ex = q_rotate(g.q, Vec3{1.0f, 0.0f, 0.0f});
        const f32 sgn = (i & 2u) ? 1.0f : -1.0f;
        const Vec3 base = v3_add(g.p, v3_scale(ex, sgn * 3.15f));
        const f32 ground = world_height_at(base.x, base.y);
        const f32 top = g.p.z + 2.8f;
        if (top - ground < 1.0f) continue;
        const u32 sec = sector_at(track, base.x, base.y);
        DecorItem it;
        it.p = Vec3{base.x, base.y, ground};
        it.q = g.q;
        it.kind = 2; it.shape = DECOR_SHAPE_FLAG; it.rule = DECOR_RULE_GATE_FLAG; it.anchor = PROP_ANCHOR_CLUSTER; it.palette = static_cast<u16>(sec);
        it.aux = 0; it.a = top - ground; it.b = 0.0f;
        decor_push(items, n, per_sector, sec, it);
    }

    // 3. Шевроны на внешней стороне крутых поворотов.
    f32 last_t = -1.0f;
    u32 chevrons = 0;
    for (u32 i = 0; i < 64 && chevrons < 8; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / 64.0f;
        Vec3 p0, t0, p1, t1;
        if (!track_layout_at(t, p0, t0)) continue;
        if (!track_layout_at(t + 1.0f / 64.0f, p1, t1)) continue;
        // Поворот > 0.30 рад: cos монотонно убывает, порог сравниваем по dot
        // (без acos): dot < cos(0.30) ⇔ угол > 0.30.
        const f32 dot = clampf(v3_dot(t0, t1), -1.0f, 1.0f);
        if (dot > 0.95533645f) continue;   // cos(0.30) = 0.9553365
        if (last_t >= 0.0f && t - last_t < 0.10f) continue;
        last_t = t;
        Vec3 right = v3_cross(t0, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 turn = v3_cross(t0, t1).z;
        const f32 side = (turn >= 0.0f) ? 1.0f : -1.0f;
        const Vec3 p = v3_add(p0, v3_scale(right, side * 7.0f));
        if (near_obstacle(track, p, 0.8f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, world_height_at(p.x, p.y)};
        it.q = yaw_quat(det_atan2(-t0.y, -t0.x));   // лицом к налетающему
        it.kind = 2; it.shape = DECOR_SHAPE_CHEVRON; it.rule = DECOR_RULE_CORNER_CHEVRON; it.anchor = PROP_ANCHOR_ZONE; it.palette = static_cast<u16>(sec);
        it.aux = 0; it.a = side; it.b = 0.0f;
        if (decor_push(items, n, per_sector, sec, it)) ++chevrons;
    }

    // 4. Стартовая ферма с огнями и шахматная линия.
    {
        Vec3 sp, stan;
        if (track_layout_at(0.01f, sp, stan)) {
            const u32 sec = sector_at(track, sp.x, sp.y);
            DecorItem it;
            it.p = Vec3{sp.x, sp.y, world_height_at(sp.x, sp.y)};
            it.q = yaw_quat(det_atan2(stan.y, stan.x));
            it.kind = 2; it.shape = DECOR_SHAPE_START; it.rule = DECOR_RULE_START_FARM; it.anchor = PROP_ANCHOR_CLUSTER; it.palette = static_cast<u16>(sec);
            it.aux = 0; it.a = 0.0f; it.b = 0.0f;
            decor_push(items, n, per_sector, sec, it);
        }
        Vec3 lp, ltan;
        if (track_layout_at(0.0f, lp, ltan)) {
            const u32 sec = sector_at(track, lp.x, lp.y);
            DecorItem it;
            it.p = Vec3{lp.x, lp.y, world_height_at(lp.x, lp.y)};
            it.q = yaw_quat(det_atan2(ltan.y, ltan.x));
            it.kind = 2; it.shape = DECOR_SHAPE_STRIPE; it.rule = DECOR_RULE_START_STRIPE; it.anchor = PROP_ANCHOR_ZONE; it.palette = static_cast<u16>(sec);
            it.aux = 0; it.a = 0.0f; it.b = 0.0f;
            decor_push(items, n, per_sector, sec, it);
        }
    }

    // 5. Кусты у трассы (foliage) и деревянные стойки (wood).
    for (u32 i = 0; i < 32; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.25f) / 32.0f;
        Vec3 pos, tan;
        if (!track_layout_at(t, pos, tan)) break;
        Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 side = (i & 1u) ? 1.0f : -1.0f;
        const Vec3 p = v3_add(pos, v3_scale(right, side * (9.0f + rng.range(0.0f, 5.0f))));
        if (near_obstacle(track, p, 0.2f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, world_height_at(p.x, p.y)};
        it.q = yaw_quat(rng.range(0.0f, STRUCT_TWO_PI));
        it.kind = 0; it.shape = DECOR_SHAPE_BUSH; it.rule = DECOR_RULE_BUSH_CLUSTER; it.anchor = PROP_ANCHOR_RIDGE; it.palette = static_cast<u16>(sec);
        it.aux = static_cast<u16>(rng.range_i(0, 4)); it.a = rng.range(0.7f, 1.3f); it.b = rng.range(-0.1f, 0.1f);
        decor_push(items, n, per_sector, sec, it);
    }
    for (u32 i = 0; i < 8; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / 8.0f;
        Vec3 pos, tan;
        if (!track_layout_at(t, pos, tan)) break;
        Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 side = (i & 1u) ? 1.0f : -1.0f;
        const Vec3 p = v3_add(pos, v3_scale(right, side * 7.5f));
        if (!gate_clear(track, Vec3{p.x, p.y, world_height_at(p.x, p.y)})) continue;
        if (near_obstacle(track, p, 0.6f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, world_height_at(p.x, p.y)};
        it.q = yaw_quat(det_atan2(tan.y, tan.x));
        it.kind = 1; it.shape = DECOR_SHAPE_POST; it.rule = DECOR_RULE_WOOD_POST; it.anchor = PROP_ANCHOR_BAY; it.palette = static_cast<u16>(sec);
        it.aux = 0; it.a = rng.range(1.0f, 1.6f); it.b = 0.0f;
        decor_push(items, n, per_sector, sec, it);
    }

    // ── A3-41: кит open_rocks_v1 ─────────────────────────────────────
    // Каждый модуль появляется из правила с якорем и маской: хребет/обрыв
    // (rock, mesa), площадка (tree), старт (flags, windsock, arch), обрыв у
    // dive-ворот (deck). Вариант выбирает rng, место задаёт маска. Всё
    // посажено на world_height_at: висящих камней нет по построению.

    // 6a. Скалы и нависания вдоль хребтов: маска требует крутой склон или
    // высокий рельеф вдали от трассы; у плоского коридора не размещается.
    for (u32 i = 0; i < 14; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.35f) / 14.0f;
        Vec3 pos, tan;
        if (!track_layout_at(t, pos, tan)) break;
        Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 side = (i & 1u) ? 1.0f : -1.0f;
        const Vec3 p = v3_add(pos, v3_scale(right, side * (12.0f + rng.range(0.0f, 8.0f))));
        const f32 ground = world_height_at(p.x, p.y);
        if (!gate_clear(track, Vec3{p.x, p.y, ground})) continue;
        if (near_obstacle(track, p, 0.8f)) continue;
        if (!decor_spacing_ok(items, n, p, STRUCT_OBSTACLE_MIN_DIST)) continue;
        const f32 slope = world_slope_at(p.x, p.y);
        if (slope < 0.18f && ground < 2.5f) continue;   // не хребет и не обрыв
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, ground};
        it.q = yaw_quat(det_atan2(tan.y, tan.x) + rng.range(-0.6f, 0.6f));
        it.shape = DECOR_SHAPE_KIT_ROCK;
        it.rule = DECOR_RULE_KIT_RIDGE_ROCK;
        it.anchor = PROP_ANCHOR_RIDGE;
        it.palette = static_cast<u16>(sec);
        it.aux = static_cast<u16>(rng.range_i(0, 2));
        it.a = rng.range(0.8f, 1.6f) * (1.0f + slope);
        it.b = rng.range(0.0f, 1.0f);
        decor_push(items, n, per_sector, sec, it);
    }

    // 6b. Мезы на горизонте: фоновый слой за кромкой арены (декорации не
    // коллизируют) — силуэт на горизонте, а не объект внутри поля.
    for (u32 i = 0; i < 8; ++i) {
        const f32 a = STRUCT_TWO_PI * (static_cast<f32>(i) + 0.5f) / 8.0f;
        f32 sa, ca;
        det_sincos(a, sa, ca);
        const f32 rr = track.arena_radius + 14.0f + rng.range(0.0f, 14.0f);
        const Vec3 p = {ca * rr, sa * rr, 0.0f};
        if (dist_to_track_xy(pc, p.x, p.y, nullptr) < 12.0f) continue;   // маска
        const f32 ground = world_height_at(p.x, p.y);
        if (!decor_spacing_ok(items, n, p, 6.0f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, ground};
        it.q = yaw_quat(det_atan2(-sa, -ca));
        it.shape = DECOR_SHAPE_KIT_MESA;
        it.rule = DECOR_RULE_KIT_HORIZON_MESA;
        it.anchor = PROP_ANCHOR_WALL;
        it.palette = static_cast<u16>(sec);
        it.aux = static_cast<u16>(rng.range_i(0, 2));
        it.a = rng.range(6.0f, 10.0f);
        it.b = rng.range(0.0f, 1.0f);
        decor_push(items, n, per_sector, sec, it);
    }

    // 6c. Деревья-гиганты: только на ровных площадках вдали от трассы.
    for (u32 i = 0; i < 8; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / 8.0f;
        Vec3 pos, tan;
        if (!track_layout_at(t, pos, tan)) break;
        Vec3 right = v3_cross(tan, Vec3{0.0f, 0.0f, 1.0f});
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        const f32 side = (i & 1u) ? 1.0f : -1.0f;
        const Vec3 p = v3_add(pos, v3_scale(right, side * (14.0f + rng.range(0.0f, 6.0f))));
        const f32 ground = world_height_at(p.x, p.y);
        if (world_slope_at(p.x, p.y) > 0.50f) continue;                  // маска площадки
        if (dist_to_track_xy(pc, p.x, p.y, nullptr) < 12.0f) continue;   // вне коридора
        if (near_obstacle(track, p, 0.2f)) continue;
        if (!decor_spacing_ok(items, n, p, 3.0f)) continue;
        const u32 sec = sector_at(track, p.x, p.y);
        DecorItem it;
        it.p = Vec3{p.x, p.y, ground};
        it.q = yaw_quat(rng.range(0.0f, STRUCT_TWO_PI));
        it.shape = DECOR_SHAPE_KIT_TREE;
        it.rule = DECOR_RULE_KIT_GROVE;
        it.anchor = PROP_ANCHOR_PLATFORM;
        it.palette = static_cast<u16>(sec);
        it.aux = static_cast<u16>(rng.range_i(0, 2));
        it.a = rng.range(1.0f, 1.5f);
        it.b = rng.range(0.0f, 1.0f);
        decor_push(items, n, per_sector, sec, it);
    }

    // 6d. Старт: арка над линией, флаги по сторонам, ветроуказатель.
    {
        Vec3 sp, stan;
        if (track_layout_at(0.0f, sp, stan)) {
            const u32 sec = sector_at(track, sp.x, sp.y);
            Vec3 right = v3_cross(stan, Vec3{0.0f, 0.0f, 1.0f});
            right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
            const Vec3 ground = {sp.x, sp.y, world_height_at(sp.x, sp.y)};
            const Quat q = yaw_quat(det_atan2(stan.y, stan.x));

            DecorItem arch;
            arch.p = ground;
            arch.q = q;
            arch.shape = DECOR_SHAPE_KIT_START_ARCH;
            arch.rule = DECOR_RULE_KIT_START_ARCH;
            arch.anchor = PROP_ANCHOR_CLUSTER;
            arch.palette = static_cast<u16>(sec);
            arch.aux = 0; arch.a = 4.6f; arch.b = 0.0f;
            decor_push(items, n, per_sector, sec, arch);

            for (u32 k = 0; k < 2; ++k) {
                const f32 sgn = k ? -1.0f : 1.0f;
                const Vec3 fp = v3_add(ground, v3_scale(right, sgn * 5.5f));
                DecorItem f;
                f.p = Vec3{fp.x, fp.y, world_height_at(fp.x, fp.y)};
                f.q = q;
                f.shape = DECOR_SHAPE_KIT_FLAG;
                f.rule = DECOR_RULE_KIT_START_FLAGS;
                f.anchor = PROP_ANCHOR_ZONE;
                f.palette = static_cast<u16>(sec);
                f.aux = static_cast<u16>(k); f.a = rng.range(3.5f, 4.5f); f.b = 0.0f;
                decor_push(items, n, per_sector, sec, f);
            }

            const Vec3 wp = v3_add(ground, v3_scale(right, 8.0f));
            DecorItem w;
            w.p = Vec3{wp.x, wp.y, world_height_at(wp.x, wp.y)};
            w.q = q;
            w.shape = DECOR_SHAPE_KIT_WINDSOCK;
            w.rule = DECOR_RULE_KIT_WINDSOCK;
            w.anchor = PROP_ANCHOR_ZONE;
            w.palette = static_cast<u16>(sec);
            w.aux = 0; w.a = 4.0f; w.b = rng.range(0.0f, 1.0f);
            decor_push(items, n, per_sector, sec, w);
        }
    }

    // 6e. Площадка для dive с обрыва: у dive-ворот на высоком берегу, иначе
    // на самой высокой точке кольца трассы. Ноги площадки идут до земли.
    {
        Vec3 dp = {0.0f, 0.0f, 0.0f};
        Quat dq = yaw_quat(0.0f);
        f32 deck_h = 1.2f;
        bool ok = false;
        u32 dive = GATE_COUNT;
        for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
            if (gate_type_class(track.gate[i].type) == GATE_CLASS_DIVE) {
                dive = i;
                break;
            }
        }
        if (dive < track.gate_count) {
            const Gate& g = track.gate[dive];
            const Vec3 nrm = q_rotate(g.q, Vec3{0.0f, 1.0f, 0.0f});
            const Vec3 c = v3_sub(g.p, v3_scale(nrm, 7.0f));
            dp = Vec3{c.x, c.y, world_height_at(c.x, c.y)};
            dq = yaw_quat(det_atan2(nrm.y, nrm.x));
            deck_h = clampf(g.p.z - dp.z - 1.5f, 1.2f, 5.0f);
            ok = true;
        } else {
            f32 best = -1e30f;
            for (u32 i = 0; i < 32; ++i) {
                Vec3 p, tan;
                if (!track_layout_at(static_cast<f32>(i) / 32.0f, p, tan)) continue;
                const f32 gz = world_height_at(p.x, p.y);
                if (gz > best) {
                    best = gz;
                    dp = Vec3{p.x, p.y, gz};
                    dq = yaw_quat(det_atan2(tan.y, tan.x));
                }
            }
            ok = best > 2.0f;
        }
        if (ok && !near_obstacle(track, dp, 0.8f) &&
            decor_spacing_ok(items, n, dp, 2.5f)) {
            const u32 sec = sector_at(track, dp.x, dp.y);
            DecorItem it;
            it.p = dp;
            it.q = dq;
            it.shape = DECOR_SHAPE_KIT_DIVE_DECK;
            it.rule = DECOR_RULE_KIT_DIVE_DECK;
            it.anchor = PROP_ANCHOR_RIDGE;
            it.palette = static_cast<u16>(sec);
            it.aux = 0; it.a = deck_h; it.b = rng.range(0.0f, 1.0f);
            decor_push(items, n, per_sector, sec, it);
        }
    }
}

void emit_decor(WorldBuilder& b, const DecorItem& it, MaterialId mat) {
    const Palette pal = palette_at(it.palette);
    switch (it.shape) {
        case DECOR_SHAPE_PYLON: {
            b.set_color(pal.tint);
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 0.55f}), it.q,
                     Vec3{0.10f, 0.10f, 0.55f}, mat);
            b.set_color(pal.accent);
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 1.20f}), it.q,
                     Vec3{0.20f, 0.20f, 0.14f}, mat);
        } break;
        case DECOR_SHAPE_FLAG: {
            const f32 h = it.a;
            b.set_color(col_mul(pal.wood, 0.9f));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, h * 0.5f}), it.q,
                     Vec3{0.05f, 0.05f, h * 0.5f}, mat);
            const Vec3 ex = q_rotate(it.q, Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 top = v3_add(it.p, Vec3{0.0f, 0.0f, h});
            const Vec3 p1 = v3_add(top, v3_scale(ex, 0.9f));
            const Vec3 p2 = v3_add(p1, Vec3{0.0f, 0.0f, -0.55f});
            const Vec3 p3 = v3_add(top, Vec3{0.0f, 0.0f, -0.55f});
            b.set_color(pal.accent);
            b.push_quad(top, p1, p2, p3, mat);
            b.push_quad(p3, p2, p1, top, mat);   // двусторонний
        } break;
        case DECOR_SHAPE_CHEVRON: {
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            b.set_color(col_mul(pal.wood, 0.8f));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 1.0f}), it.q,
                     Vec3{0.06f, 0.06f, 1.0f}, mat);
            b.set_color(pal.accent);
            const Vec3 tip = v3_add(it.p, Vec3{0.0f, 0.0f, 1.9f});
            const Vec3 wing = v3_add(v3_add(it.p, v3_scale(ey, it.a * 0.6f)),
                                    Vec3{0.0f, 0.0f, 2.4f});
            const Vec3 wing2 = v3_add(v3_add(it.p, v3_scale(ey, it.a * 0.6f)),
                                     Vec3{0.0f, 0.0f, 1.4f});
            emit_beam(b, wing, tip, 0.06f, 0.06f, mat);
            emit_beam(b, wing2, tip, 0.06f, 0.06f, mat);
        } break;
        case DECOR_SHAPE_START: {
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            const f32 ground = it.p.z;
            b.set_color(col_mul(pal.tint, 0.85f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, Vec3{it.p.x + ey.x * sgn * 3.4f,
                                 it.p.y + ey.y * sgn * 3.4f,
                                 ground + 2.2f},
                         it.q, Vec3{0.10f, 0.10f, 2.2f}, mat);
            }
            emit_box(b, Vec3{it.p.x, it.p.y, ground + 4.4f}, it.q,
                     Vec3{0.12f, 3.5f, 0.12f}, mat);
            const Vec3 lights[3] = {{0.90f, 0.15f, 0.10f},
                                    {0.95f, 0.75f, 0.10f},
                                    {0.15f, 0.85f, 0.25f}};
            for (u32 k = 0; k < 3; ++k) {
                b.set_color(lights[k]);
                emit_box(b, Vec3{it.p.x + ey.x * (static_cast<f32>(k) - 1.0f) * 0.8f,
                                 it.p.y + ey.y * (static_cast<f32>(k) - 1.0f) * 0.8f,
                                 ground + 4.15f},
                         it.q, Vec3{0.22f, 0.22f, 0.28f}, mat);
            }
        } break;
        case DECOR_SHAPE_BUSH: {
            // A3-41: 5 вариантов куста (док: кусты 3–5 вариантов).
            const f32 r = it.a;
            const Vec3 tint = col_mul(pal.foliage, 1.0f + it.b);
            switch (it.aux % 5u) {
                case 0:
                    b.set_color(tint);
                    emit_prism(b, it.p, it.q, r, r * 0.85f, r * 0.45f, r * 0.4f,
                               r * 1.8f, 6, mat, true, false);
                    break;
                case 1:   // кластер из трёх кустов
                    for (u32 k = 0; k < 3; ++k) {
                        f32 sa, ca;
                        det_sincos(static_cast<f32>(k) * 2.1f, sa, ca);
                        b.set_color(col_mul(tint, 0.9f + 0.1f * static_cast<f32>(k)));
                        emit_prism(b, v3_add(it.p, Vec3{ca * r * 0.7f, sa * r * 0.7f, 0.0f}),
                                   it.q, r * 0.6f, r * 0.55f, r * 0.3f, r * 0.28f,
                                   r * 1.2f, 5, mat, true, false);
                    }
                    break;
                case 2:   // высокий куст
                    b.set_color(tint);
                    emit_prism(b, it.p, it.q, r * 0.8f, r * 0.7f, r * 0.35f, r * 0.3f,
                               r * 2.6f, 7, mat, true, false);
                    break;
                case 3:   // широкий низкий
                    b.set_color(col_mul(tint, 1.05f));
                    emit_prism(b, it.p, it.q, r * 1.3f, r * 1.1f, r * 0.6f, r * 0.5f,
                               r * 0.9f, 8, mat, true, false);
                    break;
                default:  // двухъярусный
                    b.set_color(col_mul(tint, 0.9f));
                    emit_prism(b, it.p, it.q, r, r * 0.9f, r * 0.7f, r * 0.6f,
                               r * 1.1f, 6, mat, false, false);
                    b.set_color(tint);
                    emit_prism(b, v3_add(it.p, Vec3{0.0f, 0.0f, r * 1.1f}), it.q,
                               r * 0.7f, r * 0.6f, r * 0.3f, r * 0.28f, r * 0.9f, 6,
                               mat, true, false);
                    break;
            }
        } break;
        case DECOR_SHAPE_POST: {
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            b.set_color(pal.wood);
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, Vec3{it.p.x + ey.x * sgn * 0.9f,
                                 it.p.y + ey.y * sgn * 0.9f,
                                 it.p.z + 0.8f},
                         it.q, Vec3{0.09f, 0.09f, 0.8f}, mat);
            }
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 1.25f}), it.q,
                     Vec3{0.07f, 1.6f, 0.07f}, mat);
        } break;
        case DECOR_SHAPE_KIT_ROCK: {
            const Vec3 tint = col_mul(col_mix(pal.tint, pal.rock, 0.5f), 0.9f + 0.2f * it.b);
            switch (it.aux % 3u) {
                case 0:   // гряда валунов
                    emit_rock_stack(b, it.p, it.q, it.a * 1.2f, it.a * 2.2f, 6, 2,
                                    0.35f, mat, tint, col_mul(tint, 1.15f), it.b);
                    break;
                case 1:   // скала-палец
                    emit_rock_stack(b, it.p, it.q, it.a * 0.8f, it.a * 4.0f, 7, 3,
                                    0.45f, mat, tint, col_mul(tint, 1.2f), it.b);
                    break;
                default:  // нависание: опора + плита
                    b.set_color(col_mul(tint, 0.8f));
                    emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, it.a}), it.q,
                             Vec3{it.a * 0.5f, it.a * 0.5f, it.a}, mat);
                    b.set_color(tint);
                    emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, it.a * 2.1f}), it.q,
                             Vec3{it.a * 1.6f, it.a * 1.1f, it.a * 0.3f}, mat);
                    break;
            }
        } break;
        case DECOR_SHAPE_KIT_MESA: {
            const Vec3 tint = col_mix(pal.tint, pal.rock, 0.55f);
            const f32 h = it.a;
            const u32 layers = 3u + (it.aux % 2u);
            f32 z = 0.0f;
            for (u32 k = 0; k < layers; ++k) {
                const f32 f = static_cast<f32>(k) / static_cast<f32>(layers);
                const f32 r = h * (0.45f - 0.22f * f) + 1.5f;
                const f32 lh = h / static_cast<f32>(layers);
                b.set_color(col_mul(tint, 0.75f + 0.12f * f));
                emit_prism(b, v3_add(it.p, Vec3{0.0f, 0.0f, z}),
                           q_mul(it.q, det_yaw_quat(it.b + static_cast<f32>(k) * 0.4f)),
                           r, r * 0.9f, r * 0.92f, r * 0.82f, lh, 9, mat,
                           k + 1u == layers, false);
                z += lh;
            }
        } break;
        case DECOR_SHAPE_KIT_TREE: {
            const f32 h = 5.0f * it.a;
            switch (it.aux % 3u) {
                case 0:   // дерево-гигант: ствол + ярусы кроны
                    b.set_color(col_mul(pal.wood, 0.85f));
                    emit_prism(b, it.p, it.q, h * 0.06f, h * 0.06f, h * 0.035f,
                               h * 0.035f, h * 0.7f, 6, mat, false, false);
                    b.set_color(col_mul(pal.foliage, 0.95f + 0.15f * it.b));
                    for (u32 k = 0; k < 3; ++k) {
                        const f32 f = static_cast<f32>(k) / 3.0f;
                        const f32 r = h * (0.22f - 0.05f * f);
                        emit_prism(b, v3_add(it.p, Vec3{0.0f, 0.0f, h * (0.5f + 0.17f * f)}),
                                   q_mul(it.q, det_yaw_quat(it.b + static_cast<f32>(k))),
                                   r, r * 0.9f, r * 0.5f, r * 0.45f, h * 0.2f, 7,
                                   mat, true, false);
                    }
                    break;
                case 1:   // сухостой: голый ствол с ветвями
                    b.set_color(col_mul(pal.wood, 0.8f));
                    emit_prism(b, it.p, it.q, h * 0.05f, h * 0.05f, h * 0.02f,
                               h * 0.02f, h * 0.8f, 5, mat, false, false);
                    for (u32 k = 0; k < 3; ++k) {
                        const Vec3 a = v3_add(it.p, Vec3{0.0f, 0.0f,
                            h * (0.3f + 0.2f * static_cast<f32>(k))});
                        f32 sa, ca;
                        det_sincos(it.b * 6.0f + static_cast<f32>(k) * 2.0f, sa, ca);
                        emit_beam(b, a, v3_add(a, Vec3{ca * h * 0.2f, sa * h * 0.2f,
                                                      h * 0.15f}), 0.05f, 0.05f, mat);
                    }
                    break;
                default:  // двойной ствол
                    for (u32 t = 0; t < 2; ++t) {
                        const f32 sgn = t ? 1.0f : -1.0f;
                        b.set_color(col_mul(pal.wood, t ? 0.8f : 0.9f));
                        emit_prism(b, it.p,
                                   q_mul(it.q, det_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, sgn * 0.25f)),
                                   h * 0.05f, h * 0.05f, h * 0.02f, h * 0.02f, h * 0.75f,
                                   5, mat, false, false);
                    }
                    b.set_color(col_mul(pal.foliage, 1.0f + 0.1f * it.b));
                    emit_prism(b, v3_add(it.p, Vec3{0.0f, 0.0f, h * 0.7f}), it.q,
                               h * 0.2f, h * 0.18f, h * 0.1f, h * 0.1f, h * 0.25f, 7,
                               mat, true, false);
                    break;
            }
        } break;
        case DECOR_SHAPE_KIT_FLAG: {
            const f32 h = it.a;
            b.set_color(col_mul(pal.wood, 0.9f));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, h * 0.5f}), it.q,
                     Vec3{0.05f, 0.05f, h * 0.5f}, mat);
            const Vec3 ex = q_rotate(it.q, Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 top = v3_add(it.p, Vec3{0.0f, 0.0f, h});
            const Vec3 p1 = v3_add(top, v3_scale(ex, 1.1f));
            const Vec3 p2 = v3_add(p1, Vec3{0.0f, 0.0f, -0.6f});
            const Vec3 p3 = v3_add(top, Vec3{0.0f, 0.0f, -0.6f});
            b.set_color(it.aux ? pal.accent : col_mul(pal.accent, 0.8f));
            b.push_quad(top, p1, p2, p3, mat);
            b.push_quad(p3, p2, p1, top, mat);   // двусторонний
        } break;
        case DECOR_SHAPE_KIT_WINDSOCK: {
            const f32 h = it.a;
            b.set_color(col_mul(pal.tint, 0.9f));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, h * 0.5f}), it.q,
                     Vec3{0.06f, 0.06f, h * 0.5f}, mat);
            const Vec3 ex = q_rotate(it.q, Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 top = v3_add(it.p, Vec3{0.0f, 0.0f, h});
            for (u32 k = 0; k < 3; ++k) {
                const f32 r0 = 0.32f - 0.07f * static_cast<f32>(k);
                const Vec3 c0 = v3_add(top, v3_scale(ex, 0.35f + 0.5f * static_cast<f32>(k)));
                const Vec3 c1 = v3_add(top, v3_scale(ex, 0.35f + 0.5f * static_cast<f32>(k + 1)));
                b.set_color((k & 1u) ? pal.accent : col_mul(pal.accent, 0.75f));
                emit_beam(b, c0, c1, r0, r0, mat);
            }
        } break;
        case DECOR_SHAPE_KIT_START_ARCH: {
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            const f32 hw = it.a;
            const f32 h = 4.2f;
            b.set_color(col_mul(pal.tint, 0.9f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                const Vec3 c = v3_add(it.p, v3_scale(ey, sgn * hw));
                emit_box(b, Vec3{c.x, c.y, it.p.z + h * 0.5f}, it.q,
                         Vec3{0.16f, 0.16f, h * 0.5f}, mat);
                emit_box(b, Vec3{c.x, c.y, it.p.z + 0.15f}, it.q,
                         Vec3{0.35f, 0.35f, 0.15f}, mat);
            }
            const u32 seg = 6;
            for (u32 k = 0; k < seg; ++k) {
                const f32 a0 = STRUCT_PI * static_cast<f32>(k) / static_cast<f32>(seg);
                const f32 a1 = STRUCT_PI * static_cast<f32>(k + 1) / static_cast<f32>(seg);
                f32 s0, c0, s1, c1;
                det_sincos(a0, s0, c0);
                det_sincos(a1, s1, c1);
                const Vec3 p0 = v3_add(it.p, Vec3{ey.x * c0 * hw, ey.y * c0 * hw,
                                                 h + s0 * 1.2f});
                const Vec3 p1 = v3_add(it.p, Vec3{ey.x * c1 * hw, ey.y * c1 * hw,
                                                 h + s1 * 1.2f});
                b.set_color((k & 1u) ? pal.accent : pal.tint);
                emit_beam(b, p0, p1, 0.10f, 0.10f, mat);
            }
        } break;
        case DECOR_SHAPE_KIT_DIVE_DECK: {
            const f32 dh = it.a;
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            b.set_color(col_mul(pal.wood, 0.75f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                for (u32 k = 0; k < 2; ++k) {
                    const f32 ks = k ? 1.0f : -1.0f;
                    const Vec3 c = v3_add(it.p, Vec3{ey.x * sgn * 1.6f + ey.y * ks * 1.6f,
                                                    ey.y * sgn * 1.6f - ey.x * ks * 1.6f,
                                                    dh * 0.5f});
                    emit_box(b, c, it.q, Vec3{0.09f, 0.09f, dh * 0.5f}, mat);
                }
            }
            b.set_color(pal.wood);
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, dh + 0.08f}), it.q,
                     Vec3{2.0f, 2.0f, 0.08f}, mat);
            b.set_color(col_mul(pal.wood, 0.9f));
            for (u32 s = 0; s < 3; ++s) {
                const f32 sgn = (s == 0) ? -1.0f : 1.0f;
                const f32 lat = (s == 2) ? 0.0f : sgn;
                const Vec3 c = v3_add(it.p, Vec3{ey.x * lat * 2.0f, ey.y * lat * 2.0f,
                                                dh + 0.55f});
                emit_box(b, c, it.q, Vec3{lat != 0.0f ? 0.07f : 2.0f,
                                         lat != 0.0f ? 0.07f : 0.07f, 0.5f}, mat);
            }
            // Трап вниз со стороны, обратной трассе.
            b.set_color(col_mul(pal.wood, 0.8f));
            emit_beam(b, v3_add(it.p, Vec3{-2.0f, 0.0f, dh}),
                      v3_add(it.p, Vec3{-3.0f, 0.0f, 0.1f}), 0.10f, 0.5f, mat);
        } break;
        case DECOR_SHAPE_GAR_LAMP: {
            const Palette gpal = garage_palette_at(it.palette);
            const SectorPalette& sp = world_archetype_palette(WORLD_PAL_GARAGE,
                                                              it.palette);
            const f32 hl = it.a;
            b.set_color(col_mul(gpal.rock, 0.70f));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 0.06f}), it.q,
                     Vec3{hl, 0.13f, 0.05f}, mat);
            b.set_color(emissive_vertex_color(sp.glow));
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, -0.04f}), it.q,
                     Vec3{hl * 0.94f, 0.05f, 0.05f}, mat);
            b.set_color(col_mul(gpal.rock, 0.50f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, v3_add(it.p, Vec3{sgn * hl * 0.80f, 0.0f, 0.14f}),
                         it.q, Vec3{0.04f, 0.04f, 0.10f}, mat);
            }
        } break;
        case DECOR_SHAPE_GAR_VENT_DUCT: {
            const Palette gpal = garage_palette_at(it.palette);
            const f32 hl = it.a;
            b.set_color(col_mul(gpal.rock, 0.85f));
            emit_box(b, it.p, it.q, Vec3{hl, 0.22f, 0.14f}, mat);
            b.set_color(col_mul(gpal.rock, 0.65f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, v3_add(it.p, Vec3{sgn * hl * 0.60f, 0.0f, 0.0f}),
                         it.q, Vec3{0.06f, 0.25f, 0.18f}, mat);
            }
        } break;
        case DECOR_SHAPE_GAR_VENT_GRILLE: {
            const Palette gpal = garage_palette_at(it.palette);
            const f32 hl = it.a;
            b.set_color(col_mul(gpal.rock, 0.80f));
            emit_box(b, it.p, it.q, Vec3{hl, 0.42f, 0.05f}, mat);
            b.set_color(col_mul(gpal.rock, 0.45f));
            for (u32 k = 0; k < 3; ++k) {
                emit_box(b, v3_add(it.p, Vec3{0.0f, -0.22f + 0.22f *
                                              static_cast<f32>(k), 0.06f}),
                         it.q, Vec3{hl * 0.90f, 0.05f, 0.03f}, mat);
            }
        } break;
        case DECOR_SHAPE_GAR_VENT_PIPE: {
            const Palette gpal = garage_palette_at(it.palette);
            const f32 hl = it.a;
            b.set_color(col_mul(gpal.rock, 0.70f));
            emit_box(b, it.p, it.q, Vec3{hl, 0.07f, 0.07f}, mat);
            b.set_color(col_mul(gpal.rock, 0.50f));
            for (u32 s = 0; s < 2; ++s) {
                const f32 sgn = s ? 1.0f : -1.0f;
                emit_box(b, v3_add(it.p, Vec3{sgn * hl * 0.70f, 0.0f, 0.12f}),
                         it.q, Vec3{0.05f, 0.05f, 0.12f}, mat);
            }
        } break;
        case DECOR_SHAPE_GAR_SIGN: {
            const Palette gpal = garage_palette_at(it.palette);
            Vec3 face = gpal.accent;
            if (it.aux == 1) face = Vec3{0.15f, 0.80f, 0.25f};       // exit
            else if (it.aux == 2) face = Vec3{0.20f, 0.55f, 0.90f};  // номер зоны
            b.set_color(col_mul(gpal.rock, 0.35f));
            emit_box(b, it.p, it.q, Vec3{0.05f, 0.45f, 0.30f}, mat);
            b.set_color(face);
            emit_box(b, v3_add(it.p, Vec3{-0.06f, 0.0f, 0.0f}), it.q,
                     Vec3{0.02f, 0.30f, 0.18f}, mat);
        } break;
        case DECOR_SHAPE_GAR_EXTINGUISHER: {
            const Palette gpal = garage_palette_at(it.palette);
            (void)gpal;
            b.set_color(Vec3{0.75f, 0.12f, 0.10f});
            emit_prism(b, v3_sub(it.p, Vec3{0.0f, 0.0f, 0.30f}), it.q,
                       0.11f, 0.11f, 0.09f, 0.09f, 0.50f, 8, mat, true, false);
            b.set_color(Vec3{0.30f, 0.30f, 0.32f});
            emit_box(b, v3_add(it.p, Vec3{0.0f, 0.0f, 0.28f}), it.q,
                     Vec3{0.06f, 0.06f, 0.06f}, mat);
        } break;
        default: {   // DECOR_SHAPE_STRIPE: шахматная разметка старта
            const Vec3 ex = q_rotate(it.q, Vec3{1.0f, 0.0f, 0.0f});
            const Vec3 ey = q_rotate(it.q, Vec3{0.0f, 1.0f, 0.0f});
            const f32 sq = 0.45f;
            const f32 hs = sq * 0.5f;
            for (u32 row = 0; row < 2; ++row) {
                for (u32 col = 0; col < 8; ++col) {
                    const Vec3 c = v3_add(
                        it.p,
                        v3_add(v3_scale(ex, (static_cast<f32>(row) - 0.5f) * sq),
                               v3_scale(ey, (static_cast<f32>(col) - 3.5f) * sq)));
                    const f32 z = world_height_at(c.x, c.y) + 0.05f;
                    const Vec3 a = {c.x - ex.x * hs - ey.x * hs,
                                    c.y - ex.y * hs - ey.y * hs, z};
                    const Vec3 p1 = {c.x + ex.x * hs - ey.x * hs,
                                     c.y + ex.y * hs - ey.y * hs, z};
                    const Vec3 p2 = {c.x + ex.x * hs + ey.x * hs,
                                     c.y + ex.y * hs + ey.y * hs, z};
                    const Vec3 p3 = {c.x - ex.x * hs + ey.x * hs,
                                     c.y - ex.y * hs + ey.y * hs, z};
                    b.set_color(((row + col) & 1u) ? Vec3{0.08f, 0.08f, 0.09f}
                                                   : Vec3{0.95f, 0.95f, 0.90f});
                    b.push_quad(a, p1, p2, p3, mat);
                }
            }
        } break;
    }
}

// ── Хэширование (FNV-1a по битам полей) ───────────────────────────────
u32 hash_u32(u32 h, u32 v) { return (h ^ v) * 16777619u; }
u32 hash_f32(u32 h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return hash_u32(h, bits);
}
u32 hash_quat(u32 h, Quat q) {
    h = hash_f32(h, q.w); h = hash_f32(h, q.x);
    h = hash_f32(h, q.y); return hash_f32(h, q.z);
}
u32 hash_vec3(u32 h, Vec3 p) {
    h = hash_f32(h, p.x); h = hash_f32(h, p.y); return hash_f32(h, p.z);
}

} // namespace

// ── Публичный контракт ───────────────────────────────────────────────
// ── A3-32: кодирование таксономии v2 в Gate.type ──────────────────────
u16 gate_type_encode(u16 arch, u16 gate_class, u16 variant) {
    return static_cast<u16>((arch & GATE_TYPE_ARCH_MASK) |
                           ((gate_class << GATE_TYPE_CLASS_SHIFT) & GATE_TYPE_CLASS_MASK) |
                           ((variant << GATE_TYPE_VARIANT_SHIFT) & GATE_TYPE_VARIANT_MASK));
}
u16 gate_type_arch(u16 type) { return type & GATE_TYPE_ARCH_MASK; }
u16 gate_type_class(u16 type) {
    return static_cast<u16>((type & GATE_TYPE_CLASS_MASK) >> GATE_TYPE_CLASS_SHIFT);
}
u16 gate_type_variant(u16 type) {
    return static_cast<u16>((type & GATE_TYPE_VARIANT_MASK) >> GATE_TYPE_VARIANT_SHIFT);
}

const char* gate_class_name(u16 type) {
    switch (gate_type_class(type)) {
        case GATE_CLASS_AUTO:   return "auto";
        case GATE_CLASS_SQUARE: return "square";
        case GATE_CLASS_CHAMP:  return "champ";
        case GATE_CLASS_HEX:    return "hex";
        case GATE_CLASS_RING:   return "ring";
        case GATE_CLASS_ARCH:   return "arch";
        case GATE_CLASS_LITE:   return "lite";
        case GATE_CLASS_MICRO:  return "micro";
        case GATE_CLASS_DIVE:   return "dive";
        case GATE_CLASS_LAUNCH: return "launch";
        case GATE_CLASS_FLAGS:  return "flags";
        case GATE_CLASS_START:  return "start";
        case GATE_CLASS_LADDER: return "ladder";
        case GATE_CLASS_CHECK:  return "check";
        default:                return "?";
    }
}

// Размеры классов: ресерч A7-11 §7.1 (MultiGP 5×5 ft, champ 7×6 ft,
// whoop 19×19 in, micro 40×48 in, ring 2.0–2.5 м, start 3.0×2.4 м).
GateClassSpec gate_class_spec(u16 type) {
    switch (gate_type_class(type)) {
        case GATE_CLASS_SQUARE:
            return GateClassSpec{0.76f, 0.76f, 0.055f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_CHAMP:
            return GateClassSpec{1.065f, 0.915f, 0.070f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_HEX:
            return GateClassSpec{2.0f, 2.0f, 0.070f, GATE_MASK_HEX,
                                 GATE_ARCH_HEX, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_RING:
            return GateClassSpec{1.125f, 1.125f, 0.070f, GATE_MASK_ELLIPSE,
                                 GATE_ARCH_RING, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_ARCH:
            return GateClassSpec{0.535f, 0.30f, 0.045f, GATE_MASK_RECT,
                                 GATE_ARCH_ARCH, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_LITE:
            return GateClassSpec{0.24f, 0.24f, 0.030f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_MARKER, 1, 1};
        case GATE_CLASS_MICRO:
            return GateClassSpec{0.51f, 0.61f, 0.045f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_DIVE:
            return GateClassSpec{0.76f, 0.76f, 0.055f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_GATE, 0, 1};
        case GATE_CLASS_LAUNCH:
            return GateClassSpec{0.76f, 0.76f, 0.060f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_METAL, 1, 1};
        case GATE_CLASS_FLAGS:
            return GateClassSpec{1.20f, 1.00f, 0.035f, GATE_MASK_PLANE,
                                 GATE_ARCH_ARCH, WORLD_MAT_WOOD, 0, 0};
        case GATE_CLASS_START:
            return GateClassSpec{1.50f, 1.20f, 0.090f, GATE_MASK_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_GATE, 1, 1};
        case GATE_CLASS_LADDER:
            return GateClassSpec{0.76f, 0.76f, 0.055f, GATE_MASK_MULTI_RECT,
                                 GATE_ARCH_SQUARE, WORLD_MAT_METAL, 0, 1};
        case GATE_CLASS_CHECK:
            return GateClassSpec{0.76f, 0.76f, 0.020f, GATE_MASK_PLANE,
                                 GATE_ARCH_SQUARE, WORLD_MAT_MARKER, 0, 0};
        default: {
            // AUTO: легаси-архетипы 0..3 (§2.6) без изменений.
            const u16 arch = gate_type_arch(type);
            switch (arch) {
                case GATE_ARCH_SQUARE:
                    return GateClassSpec{2.6f, 2.2f, 0.10f, GATE_MASK_RECT,
                                         GATE_ARCH_SQUARE, WORLD_MAT_GATE, 0, 1};
                case GATE_ARCH_HEX:
                    return GateClassSpec{3.0f, 3.0f, 0.11f, GATE_MASK_HEX,
                                         GATE_ARCH_HEX, WORLD_MAT_METAL, 0, 1};
                case GATE_ARCH_RING:
                    return GateClassSpec{3.0f, 3.0f, 0.11f, GATE_MASK_ELLIPSE,
                                         GATE_ARCH_RING, WORLD_MAT_TUNNEL, 0, 1};
                default:
                    return GateClassSpec{2.8f, 2.8f, 0.13f, GATE_MASK_RECT,
                                         GATE_ARCH_ARCH, WORLD_MAT_GATE_FLAG, 0, 1};
            }
        }
    }
}

GateSpec gate_archetype_spec(u16 type) {
    const GateClassSpec s = gate_class_spec(type);
    return GateSpec{s.half_w, s.half_h, s.thickness};
}

const char* prop_anchor_name(u8 anchor) {
    switch (anchor) {
        case PROP_ANCHOR_ZONE:     return "zone";
        case PROP_ANCHOR_GRID:     return "grid";
        case PROP_ANCHOR_BAY:      return "bay";
        case PROP_ANCHOR_RIDGE:    return "ridge";
        case PROP_ANCHOR_CLUSTER:  return "cluster";
        case PROP_ANCHOR_FLOOR:    return "floor";
        case PROP_ANCHOR_CEILING:  return "ceiling";
        case PROP_ANCHOR_WALL:     return "wall";
        case PROP_ANCHOR_CORNER:   return "corner";
        case PROP_ANCHOR_STAND:    return "stand";
        case PROP_ANCHOR_TRACK:    return "track";
        case PROP_ANCHOR_PLATFORM: return "platform";
        default:                  return "?";
    }
}

// Реестр анкеров (A3-38): имя, поверхность, clearance, радиус пятна.
const AnchorSpec& anchor_spec(u8 anchor) {
    static const AnchorSpec kSpecs[PROP_ANCHOR_COUNT] = {
        {"zone",     ANCHOR_SURFACE_FLOOR,   2.5f, 8.0f},
        {"grid",     ANCHOR_SURFACE_FLOOR,   1.2f, 8.0f},
        {"bay",      ANCHOR_SURFACE_FLOOR,   1.0f, 5.5f},
        {"ridge",    ANCHOR_SURFACE_FLOOR,   3.0f, 7.0f},
        {"cluster",  ANCHOR_SURFACE_FLOOR,   3.0f, 9.0f},
        {"floor",    ANCHOR_SURFACE_FLOOR,   2.5f, 6.0f},
        {"ceiling",  ANCHOR_SURFACE_CEILING, 1.0f, 4.0f},
        {"wall",     ANCHOR_SURFACE_WALL,    1.5f, 5.0f},
        {"corner",   ANCHOR_SURFACE_FLOOR,   3.0f, 6.0f},
        {"stand",    ANCHOR_SURFACE_FLOOR,   1.5f, 4.0f},
        {"track",    ANCHOR_SURFACE_FLOOR,   2.0f, 3.0f},
        {"platform", ANCHOR_SURFACE_FLOOR,   2.5f, 6.0f},
    };
    return kSpecs[anchor < PROP_ANCHOR_COUNT ? anchor : 0];
}

// Границы открытого мира: пол = рельеф, стена = кромка арены. Потолок и
// трибуны появятся с архетипами garage/stadium (A3-44/A3-48).
SpaceBounds space_bounds_from_track(const Track& track) {
    SpaceBounds sp;
    sp.floor_z = 0.0f;
    sp.ceiling_z = 30.0f;   // open-дефолт схемы локаций
    sp.wall_radius = (track.arena_radius > 1.0f) ? track.arena_radius : 70.0f;
    sp.stand_r0 = sp.wall_radius * 0.75f;
    sp.stand_r1 = sp.wall_radius;
    sp.stand_h = 6.0f;
    sp.flags = SPACE_HAS_WALLS;
    return sp;
}

// Геометрия анкера: точка + нормаль поверхности + касательная. seed задаёт
// желаемое место, функция детерминированно «привязывает» его к поверхности.
bool anchor_frame(u8 anchor, const SpaceBounds& space, Vec3 seed, Vec3 track_t,
                  AnchorFrame& out) {
    if (space.ceiling_z <= space.floor_z) return false;
    Vec3 t = {track_t.x, track_t.y, 0.0f};
    if (v3_len2(t) < 1e-8f) t = Vec3{1.0f, 0.0f, 0.0f};
    out.p = seed;
    out.normal = Vec3{0.0f, 0.0f, 1.0f};
    out.tangent = v3_norm(t);
    out.surface = ANCHOR_SURFACE_FLOOR;

    switch (anchor) {
        case PROP_ANCHOR_FLOOR:
        case PROP_ANCHOR_PLATFORM:
        case PROP_ANCHOR_ZONE:
        case PROP_ANCHOR_CLUSTER:
        case PROP_ANCHOR_RIDGE:
        case PROP_ANCHOR_TRACK:
            out.p.z = space.floor_z;
            break;
        case PROP_ANCHOR_CEILING:
            if (!(space.flags & SPACE_HAS_CEILING)) return false;
            out.p.z = space.ceiling_z;
            out.normal = Vec3{0.0f, 0.0f, -1.0f};
            out.surface = ANCHOR_SURFACE_CEILING;
            break;
        case PROP_ANCHOR_WALL: {
            if (!(space.flags & SPACE_HAS_WALLS) || space.wall_radius <= 0.0f) return false;
            const f32 a = det_atan2(seed.y, seed.x);
            f32 sa, ca;
            det_sincos(a, sa, ca);
            out.p = Vec3{space.wall_radius * ca, space.wall_radius * sa,
                         clampf(seed.z, space.floor_z + 0.5f, space.ceiling_z - 0.5f)};
            out.normal = Vec3{-ca, -sa, 0.0f};
            out.surface = ANCHOR_SURFACE_WALL;
        } break;
        case PROP_ANCHOR_GRID:
            out.p = Vec3{std::floor(seed.x / PLACE_GRID_STEP + 0.5f) * PLACE_GRID_STEP,
                         std::floor(seed.y / PLACE_GRID_STEP + 0.5f) * PLACE_GRID_STEP,
                         space.floor_z};
            break;
        case PROP_ANCHOR_BAY:
            out.p = Vec3{std::floor(seed.x / PLACE_BAY_W + 0.5f) * PLACE_BAY_W,
                         std::floor(seed.y / PLACE_BAY_D + 0.5f) * PLACE_BAY_D,
                         space.floor_z};
            break;
        case PROP_ANCHOR_CORNER: {
            if (!(space.flags & SPACE_HAS_WALLS) || space.wall_radius <= 0.0f) return false;
            const f32 a = det_atan2(seed.y, seed.x);
            const f32 quarter = STRUCT_PI * 0.5f;
            const f32 snapped = std::floor(a / quarter + 0.5f) * quarter;
            f32 sa, ca;
            det_sincos(snapped, sa, ca);
            const f32 r = space.wall_radius * 0.7f;
            out.p = Vec3{r * ca, r * sa, space.floor_z};
            out.normal = v3_norm(Vec3{-ca, -sa, 0.6f});
        } break;
        case PROP_ANCHOR_STAND: {
            if (!(space.flags & SPACE_HAS_STANDS) || space.stand_r1 <= space.stand_r0)
                return false;
            const f32 a = det_atan2(seed.y, seed.x);
            f32 sa, ca;
            det_sincos(a, sa, ca);
            const f32 r0 = std::sqrt(seed.x * seed.x + seed.y * seed.y);
            const f32 r = clampf(r0, space.stand_r0, space.stand_r1);
            const f32 tier = std::floor((r - space.stand_r0) / PLACE_STAND_TIER_W);
            out.p = Vec3{r * ca, r * sa, space.floor_z + (tier + 1.0f) * space.stand_h};
            out.normal = v3_norm(Vec3{-ca, -sa, 0.5f});
        } break;
        default:
            return false;
    }
    return true;
}

// Маска допустимой области анкера (точка принадлежит поверхности/пятну).
bool anchor_allowed(u8 anchor, const SpaceBounds& space, Vec3 p) {
    if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))) return false;
    if (anchor >= PROP_ANCHOR_COUNT) return false;
    if (p.z < space.floor_z - 0.5f || p.z > space.ceiling_z + 0.5f) return false;
    const f32 r = std::sqrt(p.x * p.x + p.y * p.y);
    const bool walls = (space.flags & SPACE_HAS_WALLS) && space.wall_radius > 0.0f;
    if (walls && anchor != PROP_ANCHOR_WALL && r > space.wall_radius + 0.5f) return false;

    switch (anchor) {
        case PROP_ANCHOR_FLOOR:
        case PROP_ANCHOR_ZONE:
        case PROP_ANCHOR_CLUSTER:
        case PROP_ANCHOR_RIDGE:
        case PROP_ANCHOR_TRACK:
        case PROP_ANCHOR_PLATFORM:
            return true;
        case PROP_ANCHOR_CEILING:
            return (space.flags & SPACE_HAS_CEILING) &&
                   std::fabs(p.z - space.ceiling_z) <= 0.75f;
        case PROP_ANCHOR_WALL:
            return walls && r <= space.wall_radius + 0.5f &&
                   r >= space.wall_radius * 0.5f;
        case PROP_ANCHOR_CORNER: {
            if (!walls) return false;
            const f32 a = det_atan2(p.y, p.x);
            const f32 quarter = STRUCT_PI * 0.5f;
            const f32 rel = a - std::floor(a / quarter + 0.5f) * quarter;
            return std::fabs(rel) <= 0.30f && r >= space.wall_radius * 0.4f &&
                   r <= space.wall_radius;
        }
        case PROP_ANCHOR_STAND:
            return (space.flags & SPACE_HAS_STANDS) &&
                   r >= space.stand_r0 - 0.5f && r <= space.stand_r1 + 0.5f &&
                   p.z >= space.floor_z;
        case PROP_ANCHOR_GRID: {
            const f32 g = PLACE_GRID_STEP;
            const f32 dx = p.x - std::floor(p.x / g + 0.5f) * g;
            const f32 dy = p.y - std::floor(p.y / g + 0.5f) * g;
            return std::fabs(dx) <= 1.0f && std::fabs(dy) <= 1.0f;
        }
        case PROP_ANCHOR_BAY: {
            const f32 dx = p.x - std::floor(p.x / PLACE_BAY_W + 0.5f) * PLACE_BAY_W;
            const f32 dy = p.y - std::floor(p.y / PLACE_BAY_D + 0.5f) * PLACE_BAY_D;
            return std::fabs(dx) <= 0.75f && std::fabs(dy) <= 0.75f;
        }
        default:
            return false;
    }
}

const char* open_kit_module_name(u16 module) {
    switch (module) {
        case KIT_ROCK_FINGER:   return "rock_finger";
        case KIT_ROCK_MESA:     return "rock_mesa";
        case KIT_ROCK_ARCH:     return "rock_arch";
        case KIT_TREE_GIANT:    return "tree_giant";
        case KIT_ROCK_CLUSTER:  return "rock_cluster";
        case KIT_BUSH:         return "bush";
        case KIT_FLAG:         return "flag";
        case KIT_WINDSOCK:     return "windsock";
        case KIT_START_ARCH:   return "start_arch";
        case KIT_DIVE_PLATFORM: return "dive_platform";
        default:               return "?";
    }
}

const char* garage_kit_module_name(u16 module) {
    switch (module) {
        case GARAGE_COLUMN_SQUARE:  return "column_square";
        case GARAGE_COLUMN_ROUND:   return "column_round";
        case GARAGE_CAR_SEDAN:      return "car_sedan";
        case GARAGE_CAR_HATCH:      return "car_hatch";
        case GARAGE_CAR_SUV:        return "car_suv";
        case GARAGE_CAR_VAN:        return "car_van";
        case GARAGE_BARRIER:        return "barrier";
        case GARAGE_WHEEL_STOP:     return "wheel_stop";
        case GARAGE_LAMP:           return "neon_lamp";
        case GARAGE_VENT_DUCT:      return "vent_duct";
        case GARAGE_VENT_GRILLE:    return "vent_grille";
        case GARAGE_VENT_PIPE:      return "vent_pipe";
        case GARAGE_SIGN_HAZARD:    return "sign_hazard";
        case GARAGE_SIGN_EXIT:      return "sign_exit";
        case GARAGE_SIGN_ZONE:      return "sign_zone";
        case GARAGE_EXTINGUISHER:   return "extinguisher";
        default:                    return "?";
    }
}

const char* prop_tier_name(u8 tier) {    switch (tier) {
        case PROP_TIER_HERO:       return "hero";
        case PROP_TIER_SUPPORTING: return "supporting";
        case PROP_TIER_FILLER:     return "filler";
        default:                  return "?";
    }
}

u32 structures_composition_quota(u8 tier) {
    return tier < PROP_TIER_COUNT ? STRUCT_COMP_QUOTA[tier] : 0u;
}

f32 structures_density_at(f32 dist_to_track, u32 sector_density) {
    return density_at(dist_to_track, sector_density);
}

const PlacementStats& structures_placement_stats() { return g_pstats; }

const GarageKitStats& garage_kit_stats() { return g_garage_stats; }

const PropPlacement* structures_placement_log(u32& count) {
    count = g_pstats.placed_tier[PROP_TIER_HERO] +
            g_pstats.placed_tier[PROP_TIER_SUPPORTING] +
            g_pstats.placed_tier[PROP_TIER_FILLER];
    return g_place_log;
}


u32 structures_hash_obs(const Track& track) {
    u32 h = 2166136261u;
    h = hash_u32(h, track.obs_count);
    const u32 n = track.obs_count < OBSTACLE_COUNT ? track.obs_count : OBSTACLE_COUNT;
    for (u32 i = 0; i < n; ++i) {
        const Obstacle& o = track.obs[i];
        h = hash_vec3(h, o.p);
        h = hash_quat(h, o.q);
        h = hash_vec3(h, o.half);
        h = hash_u32(h, o.type);
        h = hash_u32(h, o.id);
    }
    return h;
}

u32 structures_hash_verts(const WorldBuilder& builder) {
    u32 h = 2166136261u;
    h = hash_u32(h, builder.count);
    for (u32 i = 0; i < builder.count; ++i) {
        const WorldVertex& v = builder.verts[i];
        h = hash_vec3(h, v.pos);
        h = hash_vec3(h, v.normal);
        h = hash_f32(h, v.u);
        h = hash_f32(h, v.v);
        h = hash_vec3(h, v.color);
    }
    return h;
}

// ── Слой [3]: ворота + препятствия ────────────────────────────────────
void world_gen_structures(WorldBuilder& b, Rng32& rng, Track& track) {
    track.obs_count = 0;
    const u32 verts0 = b.count;

    // [3a] Таксономия v2 (A3-32): класс и вариант кодируются в старшие
    // биты Gate.type, младшие (arch) сохраняются для scene/lap/world_bake.
    // Семейство класса задаёт сектор, вариант внутри семейства — hash.
    for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
        Gate& g = track.gate[i];
        const u16 arch = gate_type_arch(g.type);
        const u32 sec = sector_at(track, g.p.x, g.p.y);
        const u32 h = world_mix_u32(track.seed ^ (i * 0x9E3779B9u + 0x632BE59Bu));
        u16 cls = GATE_CLASS_SQUARE;
        switch (sec % SECTOR_COUNT) {
            case 0: {
                static const u16 fam[4] = {GATE_CLASS_SQUARE, GATE_CLASS_CHAMP,
                                           GATE_CLASS_MICRO, GATE_CLASS_SQUARE};
                cls = fam[(i + h) & 3u];
            } break;
            case 1: {
                static const u16 fam[4] = {GATE_CLASS_HEX, GATE_CLASS_RING,
                                           GATE_CLASS_SQUARE, GATE_CLASS_DIVE};
                cls = fam[(i + h) & 3u];
            } break;
            case 2: {
                static const u16 fam[4] = {GATE_CLASS_LITE, GATE_CLASS_MICRO,
                                           GATE_CLASS_ARCH, GATE_CLASS_SQUARE};
                cls = fam[(i + h) & 3u];
            } break;
            default: {
                static const u16 fam[4] = {GATE_CLASS_DIVE, GATE_CLASS_LAUNCH,
                                           GATE_CLASS_ARCH, GATE_CLASS_RING};
                cls = fam[(i + h) & 3u];
            } break;
        }
        // Редкие слоты каталога: старт, флаги, составные ворота, чекпоинт.
        if (i == 0) cls = GATE_CLASS_START;
        else if (i % 37u == 12u) cls = GATE_CLASS_LADDER;
        else if (i % 53u == 20u) cls = GATE_CLASS_CHECK;
        else if (i % 19u == 7u) cls = GATE_CLASS_FLAGS;
        g.type = gate_type_encode(arch, cls, static_cast<u16>(h & 0xFFu));
        g.flags = 0;
        if (i == 0) g.flags |= GATE_FLAG_START_FINISH;
        if (gate_class_spec(g.type).emissive) g.flags |= GATE_FLAG_EMISSIVE;
    }

    // [3b] Эмиссия ворот: внешний цикл по классам группирует материалы в
    // секции (draw calls), внутри порядок ворот сохранён.
    for (u32 cls = 1; cls < GATE_CLASS_COUNT; ++cls) {
        for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
            const Gate& g = track.gate[i];
            if (gate_type_class(g.type) != cls) continue;
            if (b.capacity - b.count < 900u) continue;   // худший класс + запас
            const GateClassSpec spec = gate_class_spec(g.type);
            const u32 sec = sector_at(track, g.p.x, g.p.y);
            const Palette pal = palette_at(sec);
            emit_gate_v2(b, g, spec, static_cast<MaterialId>(spec.material), pal, i == 0);
        }
    }
    // Легаси-совместимость: type без class-битов (внешние Track).
    for (u32 arch = 0; arch < GATE_ARCHETYPES; ++arch) {
        for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
            const Gate& g = track.gate[i];
            if (gate_type_class(g.type) != GATE_CLASS_AUTO) continue;
            if (gate_type_arch(g.type) != arch) continue;
            if (b.capacity - b.count < 512u) continue;
            const Palette pal = palette_at(arch);
            emit_gate_legacy(b, g, arch, world_gate_material(arch), pal, i == 0);
        }
    }

    // [3b-LED] A3-34: LED-полосы всех ворот одной фазой после рам: единый
    // эмиссивный материал → одна секция (draw call), порядок = индексы
    // Track.gate. Базовое состояние LOCKED; FSM A3-37 (Agent 3) переключает
    // цвета по таблице gate_state_color().
    for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
        const Gate& g = track.gate[i];
        if (b.capacity - b.count < GATE_LED_VERTS + 16u) continue;
        emit_gate_led(b, g, gate_class_spec(g.type), GATE_STATE_LOCKED);
    }

    // [3c] Препятствия вокруг коридора: движок правил заполняет Track.obs.
    place_obstacles(b, rng, track);
    g_pstats.structure_verts = b.count - verts0;

    // Диагностика таксономии для отчёта/тестов (A3-32).
    for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
        const u16 cls = gate_type_class(track.gate[i].type);
        if (cls < GATE_CLASS_COUNT) ++g_pstats.gate_classes[cls];
    }
}

// ── Слой [4]: декорации ──────────────────────────────────────────────
void world_gen_decorations(WorldBuilder& b, Rng32& rng, const Track& track) {
    const u32 verts0 = b.count;
    static DecorItem items[DECOR_MAX_ITEMS];
    u32 n = 0;
    u32 per_sector[SECTOR_COUNT] = {0, 0, 0, 0};
    collect_decorations(items, n, per_sector, rng, track);

    // Эмиссия группами по материалу: секции builder'а не дробятся.
    static const MaterialId order[] = {
        WORLD_MAT_FOLIAGE, WORLD_MAT_WOOD, WORLD_MAT_ROCK, WORLD_MAT_MARKER,
        WORLD_MAT_METAL, WORLD_MAT_GATE, WORLD_MAT_GATE_FLAG, WORLD_MAT_GROUND};
    for (u32 m = 0; m < sizeof(order) / sizeof(order[0]); ++m) {
        for (u32 i = 0; i < n; ++i) {
            if (decor_material(items[i].shape) != order[m]) continue;
            if (b.capacity - b.count < decor_vert_cost(items[i].shape) + 16u) continue;
            emit_decor(b, items[i], order[m]);
        }
    }

    // A3-41: покрытие кита open_rocks_v1 для отчёта.
    static_assert(DECOR_RULE_COUNT <= 16, "decor_rule[] в PlacementStats мал");
    for (u32 i = 0; i < n; ++i) {
        ++g_pstats.decor_rule[items[i].rule < DECOR_RULE_COUNT ? items[i].rule : 0u];
        switch (items[i].shape) {
            case DECOR_SHAPE_KIT_ROCK:       ++g_pstats.kit_modules[KIT_ROCK_CLUSTER]; break;
            case DECOR_SHAPE_KIT_MESA:       ++g_pstats.kit_modules[KIT_ROCK_MESA]; break;
            case DECOR_SHAPE_KIT_TREE:       ++g_pstats.kit_modules[KIT_TREE_GIANT]; break;
            case DECOR_SHAPE_BUSH:           ++g_pstats.kit_modules[KIT_BUSH]; break;
            case DECOR_SHAPE_KIT_FLAG:       ++g_pstats.kit_modules[KIT_FLAG]; break;
            case DECOR_SHAPE_KIT_WINDSOCK:   ++g_pstats.kit_modules[KIT_WINDSOCK]; break;
            case DECOR_SHAPE_KIT_START_ARCH: ++g_pstats.kit_modules[KIT_START_ARCH]; break;
            case DECOR_SHAPE_KIT_DIVE_DECK:  ++g_pstats.kit_modules[KIT_DIVE_PLATFORM]; break;
            default: break;
        }
    }

    // A3-39: диагностика слоя [4] для отчёта по секторам.
    g_pstats.decor_items = n;
    for (u32 s = 0; s < SECTOR_COUNT; ++s)
        g_pstats.decor_sector[s] = per_sector[s];
    g_pstats.decor_verts = b.count - verts0;
}

} // namespace fs
