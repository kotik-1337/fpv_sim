#pragma once
#include "physics/world_query.h"
#include "physics/physics.h"
#include "core/constants.h"

namespace fs {

constexpr u32 MAX_TRIS = 40000;
// A3-21: узел на (треугольник × ячейку хеша). Террейн теперь полный 2-м
// (32768 тр.): его треугольник занимает ≤ 2×2×4 ячейки, препятствие-бокс
// (худшее — башня 16 м) ≤ 81. Фактических узлов ~110k из 640k, поэтому
// коэффициент 16 (было 64) экономит ~15 МБ статических массивов.
constexpr u32 MAX_ENTRIES = MAX_TRIS * 16;

// Статический мир: triangle soup + равномерная пространственная хеш-сетка.
// Выделения только на этапе build(), в кадре — ноль malloc.
class CollisionWorld : public IWorldQuery {
public:
    CollisionWorld();
    void clear();
    void add_triangle(Vec3 a, Vec3 b, Vec3 c, u32 user_id);
    void build();

    bool sphere_sweep(Vec3 from, Vec3 to, f32 radius, Hit& out) const override;
    bool closest_point(Vec3 p, Vec3& out, Vec3& normal, u32& id) const override;

    // Импульсный отклик для центра масс дрона (вызывается из phys_step).
    // radius — радиус сферы контакта: A2-11 считает глубину проникновения
    // для конкретной сферы, а не для центральной.
    static void resolve(BodyState& s, Vec3 contact_offset, f32 radius, const Hit& hit);

    u32 triangle_count() const;
private:
    struct Tri { Vec3 a, b, c, n; u32 id; };
    Tri tris_[MAX_TRIS];
    u32 node_tri_[MAX_ENTRIES];   // треугольник → узел
    u32 node_next_[MAX_ENTRIES];
    u32 bucket_head_[HASH_BUCKETS];
    u32 node_count_;
    u32 count_;
};

} // namespace fs
