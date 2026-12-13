#include "world/world_gen.h"
#include "world/loc_dsl.h"
#include "core/math.h"
#include "core/timer.h"
#include <cmath>
#include <cstdio>

namespace fs {

namespace {

// Диагностика последнего world_generate (A3-19f). Не потокобезопасно:
// генерация выполняется один раз на старте из одного потока.
WorldGenStats g_stats;

Vec3 face_normal(Vec3 a, Vec3 b, Vec3 c) {
    return v3_norm(v3_cross(v3_sub(b, a), v3_sub(c, a)));
}

// Планарная проекция UV по доминирующей оси нормали; единица — метр мира.
// В координаты тайла атласа это переводит 3e (материал знает свой тайл).
void planar_uv(Vec3 p, Vec3 n, f32 scale, f32& u, f32& v) {
    const f32 ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
    if (az >= ax && az >= ay)      { u = p.x * scale; v = p.y * scale; }
    else if (ax >= ay)             { u = p.y * scale; v = p.z * scale; }
    else                          { u = p.x * scale; v = p.z * scale; }
}

WorldVertex make_vertex(Vec3 p, Vec3 n, f32 uv_scale, Vec3 color) {
    WorldVertex v;
    v.pos = p;
    v.normal = n;
    planar_uv(p, n, uv_scale, v.u, v.v);
    v.color = color;
    return v;
}

const char* layer_name(u32 id) {
    switch (id) {
        case WORLD_LAYER_LAYOUT:      return "[1] layout";
        case WORLD_LAYER_TERRAIN:     return "[2] terrain";
        case WORLD_LAYER_STRUCTURES:  return "[3] structures";
        case WORLD_LAYER_DECORATIONS: return "[4] decorations";
        case WORLD_LAYER_TEXTURES:    return "[5] textures";
        case WORLD_LAYER_BAKE:        return "[6] bake";
        default:                     return "[?]";
    }
}

void mark_layer(u32 id, u64 t0) {
    const u64 dt = timer_now_us() - t0;
    g_stats.layer_us[id] = dt;
    std::fprintf(stderr, "[world] %-16s %8.3f ms\n",
                 layer_name(id), static_cast<double>(dt) / 1000.0);
}

} // namespace

void world_builder_init(WorldBuilder& b, WorldVertex* buffer, u32 capacity) {
    b = WorldBuilder{};
    b.verts = buffer;
    b.capacity = capacity < MAX_VERTS ? capacity : MAX_VERTS;
    b.reset();
}

void WorldBuilder::reset() {
    count = 0;
    overflow = 0;
    tri_count = 0;
    quad_count = 0;
    layer = WORLD_LAYER_LAYOUT;
    material = 0;
    color = Vec3{1.0f, 1.0f, 1.0f};
    uv_scale = 1.0f;
    section_count = 0;
    section_overflow = 0;
}

void WorldBuilder::begin_layer(u32 layer_id) {
    layer = static_cast<u16>(layer_id);
}

void WorldBuilder::set_material(MaterialId material_id) {
    material = material_id;
}

void WorldBuilder::set_color(Vec3 tint) {
    color = tint;
}

// Секция = непрерывный диапазон вершин одного (слой, материал).
// Новая секция открывается при смене пары; при переполнении реестра
// вершина всё равно пишется, но в секцию не попадает (section_overflow).
bool WorldBuilder::push_vertex(const WorldVertex& v) {
    if (count >= capacity) { ++overflow; return false; }
    bool in_section = false;
    if (section_count > 0 &&
        sections[section_count - 1].layer == layer &&
        sections[section_count - 1].material == material) {
        ++sections[section_count - 1].count;
        in_section = true;
    } else if (section_count < WORLD_MAX_SECTIONS) {
        WorldSection& s = sections[section_count++];
        s.layer = layer;
        s.material = material;
        s.first = count;
        s.count = 1;
        in_section = true;
    }
    if (!in_section) ++section_overflow;
    verts[count++] = v;
    return true;
}

bool WorldBuilder::push_tri(Vec3 a, Vec3 b, Vec3 c, MaterialId material_id) {
    if (count + 3 > capacity) { overflow += 3; return false; }
    set_material(material_id);
    const Vec3 n = face_normal(a, b, c);
    push_vertex(make_vertex(a, n, uv_scale, color));
    push_vertex(make_vertex(b, n, uv_scale, color));
    push_vertex(make_vertex(c, n, uv_scale, color));
    ++tri_count;
    return true;
}

bool WorldBuilder::push_quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, MaterialId material_id) {
    if (count + 6 > capacity) { overflow += 6; return false; }
    set_material(material_id);
    // Одна нормаль на весь квад: грань не должна «ломаться» на диагонали.
    const Vec3 n = face_normal(a, b, c);
    push_vertex(make_vertex(a, n, uv_scale, color));
    push_vertex(make_vertex(b, n, uv_scale, color));
    push_vertex(make_vertex(c, n, uv_scale, color));
    push_vertex(make_vertex(a, n, uv_scale, color));
    push_vertex(make_vertex(c, n, uv_scale, color));
    push_vertex(make_vertex(d, n, uv_scale, color));
    ++quad_count;
    return true;
}

// Внутренний проход пайплайна: одинаков для seed- и LocationDesc-форм.
static bool world_generate_impl(u32 seed, Track& out, WorldBuilder& builder) {
    if (!builder.verts || builder.capacity == 0) return false;

    out = Track{};
    out.seed = seed;
    builder.reset();
    g_stats = WorldGenStats{};
    const u64 t_start = timer_now_us();

    // Порядок слоёв фиксирован (§6.7.1): каждый получает свой substream,
    // поэтому результаты предыдущих слоёв не зависят от следующих.
    {
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_LAYOUT);
        builder.begin_layer(WORLD_LAYER_LAYOUT);
        const u64 t0 = timer_now_us();
        world_gen_layout(builder, rng, out);
        mark_layer(WORLD_LAYER_LAYOUT, t0);
    }
    {
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_TERRAIN);
        builder.begin_layer(WORLD_LAYER_TERRAIN);
        const u64 t0 = timer_now_us();
        world_gen_terrain(builder, rng, out);
        mark_layer(WORLD_LAYER_TERRAIN, t0);
    }
    {
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_STRUCTURES);
        builder.begin_layer(WORLD_LAYER_STRUCTURES);
        const u64 t0 = timer_now_us();
        world_gen_structures(builder, rng, out);
        mark_layer(WORLD_LAYER_STRUCTURES, t0);
    }
    {
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_DECORATIONS);
        builder.begin_layer(WORLD_LAYER_DECORATIONS);
        const u64 t0 = timer_now_us();
        world_gen_decorations(builder, rng, out);
        mark_layer(WORLD_LAYER_DECORATIONS, t0);
    }
    {
        Rng32 rng = world_layer_rng(seed, WORLD_LAYER_TEXTURES);
        const u64 t0 = timer_now_us();
        world_gen_textures(rng);
        mark_layer(WORLD_LAYER_TEXTURES, t0);
    }
    {
        builder.begin_layer(WORLD_LAYER_BAKE);
        const u64 t0 = timer_now_us();
        world_gen_bake(builder, out);
        mark_layer(WORLD_LAYER_BAKE, t0);
    }

    g_stats.layer_us[0] = timer_now_us() - t_start;
    g_stats.verts = builder.count;
    g_stats.tris = builder.tri_count;
    g_stats.quads = builder.quad_count;
    g_stats.sections = builder.section_count;
    g_stats.overflow = builder.overflow;
    g_stats.section_overflow = builder.section_overflow;
    // Контракт: геометрия не потерялась по лимитам, слой [1] дал полный Track.
    g_stats.ok = builder.healthy() && out.gate_count == GATE_COUNT;

    std::fprintf(stderr,
        "[world] total %.3f ms | verts %u tris %u quads %u sections %u "
        "overflow %u/%u | %s\n",
        static_cast<double>(g_stats.layer_us[0]) / 1000.0,
        builder.count, builder.tri_count, builder.quad_count,
        builder.section_count, builder.overflow, builder.section_overflow,
        g_stats.ok ? "OK" : "CONTRACT ERROR");
    return g_stats.ok;
}

// §5.9-совместимая форма. Временный двойник буфера (8.8 МБ BSS) исчезнет,
// когда статический меш переедет из scene.cpp на этот builder.
bool world_generate(u32 seed, Track& out) {
    LocationDesc loc;
    loc_defaults(loc, LOC_ARCH_OPEN);
    loc.seed = seed;
    return world_generate(loc, out);
}

bool world_generate(const LocationDesc& loc, Track& out) {
    static WorldVertex verts[MAX_VERTS];
    static WorldBuilder builder;
    if (!builder.verts)
        world_builder_init(builder, verts, MAX_VERTS);
    return world_generate(loc, out, builder);
}

bool world_generate(u32 seed, Track& out, WorldBuilder& builder) {
    // Обратная совместимость: seed-форма = дефолтная open-локация.
    LocationDesc loc;
    loc_defaults(loc, LOC_ARCH_OPEN);
    loc.seed = seed;
    return world_generate(loc, out, builder);
}

bool world_generate(const LocationDesc& loc, Track& out, WorldBuilder& builder) {
    if (!builder.verts || builder.capacity == 0) return false;
    LocError err;
    if (!loc_validate(loc, err)) {
        char text[LOC_PATH_MAX + LOC_MSG_MAX];
        loc_error_string(err, text, sizeof(text));
        std::fprintf(stderr, "[world] location invalid: %s\n", text);
        return false;
    }
    const bool ok = world_generate_impl(loc.seed, out, builder);
    g_stats.location_hash = loc_hash(loc);
    g_stats.location_archetype = loc.archetype;
    std::fprintf(stderr,
                 "[world] location=%s seed=0x%08X schema=%u hash=0x%016llX\n",
                 loc.name, static_cast<unsigned>(loc.seed),
                 static_cast<unsigned>(loc.schema),
                 static_cast<unsigned long long>(g_stats.location_hash));
    return ok;
}

const WorldGenStats& world_gen_last_stats() {
    return g_stats;
}

} // namespace fs
