#pragma once
#include "physics/physics.h"

namespace fs {

// Нормированный коэффициент тяги по advance ratio J ∈ [0, 0.8].
// Ct(0) = 1.0, Ct(0.8) = 0.35, между узлами — линейная интерполяция (32 узла).
f32 aero_ct(f32 J);

// Индуцированная скорость идеального винта: v_i = sqrt(T / (2 ρ A)).
f32 aero_induced_velocity(f32 thrust);

// Суммарный downwash от остальных винтов в мировой точке p.
// up — ось винта в world, vi[4] — индуцированные скорости каждого винта.
// skip — индекс собственного винта; 0xFFFFFFFF = не исключать никого (BUG-07)
f32 aero_wash_at(Vec3 p, const Vec3 motor_pos[4], const Vec3 up, const f32 vi[4],
                 u32 skip = 0xFFFFFFFFu);

// Vortex ring state: множитель тяги 1…(1-VRS_K). Ниже порога — 1.
f32 aero_vrs_factor(f32 v_desc, f32 vi);

// A2-01: эффект земли. Множитель тяги винта по высоте плоскости винта над
// поверхностью в долях радиуса h/R: моментная теория T/T∞ = 1/(1 − (R/4h)²),
// clamp, плавное затухание к 1 на h/R >= 2. При h/R >= 2 ровно 1.
f32 aero_ground_effect(f32 h_over_r);

// Downwash-нагрузка на панель корпуса (направлена вдоль -up).
Vec3 aero_panel_force(Vec3 p, const Vec3 motor_pos[4], const Vec3 up, const f32 vi[4]);

// Лобовое сопротивление корпуса: -½ ρ CdA |v| v.
Vec3 aero_body_drag(Vec3 v_world);

} // namespace fs
