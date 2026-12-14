#include "world/world_gen.h"
#include "world/loc_dsl.h"
#include "world/terrain.h"   // A3-44: world_floor_at/world_ceiling_at (cross-zone)
#include "world/structures.h"
#include "world/texture_gen.h"
#include "world/world_bake.h"
#include "core/math.h"
#include "core/timer.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// Диагностика последнего world_generate (A3-19f). Не потокобезопасно:
// генерация выполняется один раз на старте из одного потока.
WorldGenStats g_stats;

// A3-52: контекст локации текущей генерации (см. world_location_current).
const LocationDesc* g_location = nullptr;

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

// ── A3-52: перенос параметров локации ─────────────────────────────────
// Сектор локации, покрывающий t ∈ [0,1] (последний включает правую границу).
i32 loc_sector_at(const LocationDesc& loc, f32 t) {
    for (u32 i = 0; i < loc.sector_count; ++i) {
        const bool last = i + 1 == loc.sector_count;
        if (t >= loc.sectors[i].from &&
            (t < loc.sectors[i].to || (last && t <= loc.sectors[i].to)))
            return static_cast<i32>(i);
    }
    return -1;
}

// Имя типа ворот из DSL → класс таксономии v2; -1 = не класс (пусто/auto).
i32 gate_class_from_name(const char* name) {
    if (!name || !name[0]) return -1;
    for (u32 c = GATE_CLASS_SQUARE; c < GATE_CLASS_COUNT; ++c) {
        const u16 type = gate_type_encode(0, static_cast<u16>(c), 0);
        if (std::strcmp(name, gate_class_name(type)) == 0) return static_cast<i32>(c);
    }
    return -1;
}

// Нормированная длина трассы для gate.at: явная из constraints, иначе
// фактическая длина сплайна [1].
f32 location_track_length(const LocationDesc& loc) {
    return loc.track_length > 1.0f ? loc.track_length : track_layout_length();
}

// Индекс ворот маршрута, ближайших к нормированной длине t.
bool nearest_route_gate(const Track& track, f32 t, u32& out_gate) {
    bool found = false;
    f32 best = 2.0f;
    for (u32 k = 0; k < track.route_count && k < ROUTE_MAX; ++k) {
        const u32 gi = track.route[k];
        if (gi >= track.gate_count) continue;
        const f32 gt = (static_cast<f32>(gi) + 0.5f) / static_cast<f32>(GATE_COUNT);
        const f32 d = std::fabs(gt - t);
        if (d < best) { best = d; out_gate = gi; found = true; }
    }
    return found;
}

// Переносит в готовый Track то, что DSL задаёт явно, а слои уже читают:
// палитру секторов и типы ворот маршрута. Позиции/высоты ворот остаются за
// слоем [1]: маршрут обязан быть достижимым (аудит track_route_audit).
void apply_location_to_track(const LocationDesc& loc, Track& track, WorldGenStats& st) {
    // 1) Явная палитра сектора локации → ближайший сектор Track (§6.7.2:
    // Sector.palette читают [3]/[4]/[5] через world_sector_palette).
    for (u32 i = 0; i < loc.sector_count; ++i) {
        const i32 pal = loc.sectors[i].palette;
        if (pal < 0) continue;
        const f32 mid = 0.5f * (loc.sectors[i].from + loc.sectors[i].to);
        u32 best = 0;
        f32 best_d = 2.0f;
        for (u32 s = 0; s < track.sector_count && s < SECTOR_COUNT; ++s) {
            const f32 c = (static_cast<f32>(s) + 0.5f) / static_cast<f32>(SECTOR_COUNT);
            const f32 d = std::fabs(c - mid);
            if (d < best_d) { best_d = d; best = s; }
        }
        track.sector[best].palette =
            static_cast<u8>(static_cast<u32>(pal) % SECTOR_THEME_COUNT);
        st.location_applied |= WORLD_LOC_APPLIED_PALETTE;
    }

    // 2) Стиль ворот сектора локации → класс ворот каждого активного ворот
    // маршрута в этом секторе (младшие биты архетипа сохраняются).
    for (u32 k = 0; k < track.route_count && k < ROUTE_MAX; ++k) {
        const u32 gi = track.route[k];
        if (gi >= track.gate_count) continue;
        const f32 t = (static_cast<f32>(gi) + 0.5f) / static_cast<f32>(GATE_COUNT);
        const i32 si = loc_sector_at(loc, t);
        if (si < 0) continue;
        const i32 cls = gate_class_from_name(loc.sectors[si].style);
        if (cls < 0) continue;
        track.gate[gi].type = gate_type_encode(
            gate_type_arch(track.gate[gi].type), static_cast<u16>(cls), 0);
        st.location_applied |= WORLD_LOC_APPLIED_GATE_STYLE;
    }

    // 3) Точечный gate <type> { at s }: класс ближайшего ворот маршрута.
    const f32 len = location_track_length(loc);
    if (len > 1.0f) {
        for (u32 i = 0; i < loc.gate_count; ++i) {
            const i32 cls = gate_class_from_name(loc.gates[i].type);
            if (cls < 0) continue;
            const f32 t = clampf(loc.gates[i].at / len, 0.0f, 1.0f);
            u32 gi = 0;
            if (!nearest_route_gate(track, t, gi)) continue;
            track.gate[gi].type = gate_type_encode(
                gate_type_arch(track.gate[gi].type), static_cast<u16>(cls), 0);
            st.location_applied |= WORLD_LOC_APPLIED_GATE_AT;
        }
    }
}

// A3-44 (cross-zone, 3c): в гараже (terrain mode levels) слой [1] ставит
// ворота на «открытых» высотах. Подрезаем центр ворот в полосу зоны, чтобы
// рама не торчала из перекрытия/пола. Контракт Track не меняется (только
// p.z; q/тип/маршрут сохранены). Для прочих режимов не вызывается.
void clamp_level_gates(Track& track) {
    constexpr f32 MARGIN = 0.05f;
    // Слой [3] переопределяет класс ворот (и размер проёма) ПОСЛЕ этого
    // клампа, поэтому для зон с потолком берём консервативный вертикальный
    // полуразмер максимального стандартного класса (launch/start ≈1.2–1.5 м):
    // тогда финальная рама гарантированно не проткнёт плиту.
    constexpr f32 SAFE_HALF = 1.5f;
    for (u32 i = 0; i < track.gate_count && i < GATE_COUNT; ++i) {
        Gate& g = track.gate[i];
        const f32 floor = world_floor_at(g.p.x, g.p.y);
        if (!std::isfinite(floor)) continue;
        const f32 ceil = world_ceiling_at(g.p.x, g.p.y);
        if (!(ceil < LEVEL_INF_CEILING * 0.5f)) {
            // Открытая зона без потолка: только не проваливаем раму под пол.
            const GateSpec sp = gate_archetype_spec(g.type);
            if (g.p.z < floor + sp.half_h + MARGIN)
                g.p.z = floor + sp.half_h + MARGIN;
            continue;
        }
        const f32 lo = floor + SAFE_HALF + MARGIN;
        const f32 hi = ceil - SAFE_HALF - MARGIN;
        if (hi < lo) g.p.z = 0.5f * (floor + ceil);   // полоса уже 2·SAFE_HALF
        else if (g.p.z < lo) g.p.z = lo;
        else if (g.p.z > hi) g.p.z = hi;
    }
}

// Имена битов contract_errors для лога.
const char* contract_error_name(u32 bit) {
    switch (bit) {
        case WORLD_ERR_BUILDER:     return "builder";
        case WORLD_ERR_GATES:       return "gates";
        case WORLD_ERR_OBS:         return "obs";
        case WORLD_ERR_SECTORS:     return "sectors";
        case WORLD_ERR_ROUTE:       return "route";
        case WORLD_ERR_ROUTE_RANGE: return "route-range";
        case WORLD_ERR_BAKE:        return "bake";
        case WORLD_ERR_ATLAS:       return "atlas";
        default:                    return "?";
    }
}

} // namespace

const LocationDesc* world_location_current() { return g_location; }

u32 world_location_stream_salt(const LocationDesc& loc) {
    // Отличие от дефолтной open-локации с тем же seed: seed уже входит в
    // world_layer_seed, поэтому здесь он сокращается. Дефолт → 0.
    LocationDesc base;
    loc_defaults(base, LOC_ARCH_OPEN);
    base.seed = loc.seed;
    const u64 diff = loc_hash(loc) ^ loc_hash(base);
    return static_cast<u32>(diff) ^ static_cast<u32>(diff >> 32);
}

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

// Внутренний проход пайплайна: порядок [1]..[6], substream на слой.
static bool world_generate_impl(const LocationDesc& loc, Track& out,
                                WorldBuilder& builder) {
    if (!builder.verts || builder.capacity == 0) return false;

    const u32 seed = loc.seed;
    const u32 salt = world_location_stream_salt(loc);
    g_location = &loc;

    out = Track{};
    out.seed = seed;
    builder.reset();
    g_stats = WorldGenStats{};
    g_stats.location_salt = salt;
    const u64 t_start = timer_now_us();

    // Порядок слоёв фиксирован (§6.7.1): каждый получает свой substream,
    // поэтому результаты предыдущих слоёв не зависят от следующих.
    {
        Rng32 rng = world_location_layer_rng(seed, WORLD_LAYER_LAYOUT, salt);
        builder.begin_layer(WORLD_LAYER_LAYOUT);
        const u64 t0 = timer_now_us();
        world_gen_layout(builder, rng, out);
        mark_layer(WORLD_LAYER_LAYOUT, t0);
    }
    // A3-52: параметры локации (палитра, стили ворот) переносятся в Track
    // до слоёв [2]..[5], которые читают его поля.
    apply_location_to_track(loc, out, g_stats);
    {
        Rng32 rng = world_location_layer_rng(seed, WORLD_LAYER_TERRAIN, salt);
        builder.begin_layer(WORLD_LAYER_TERRAIN);
        const u64 t0 = timer_now_us();
        world_gen_terrain(builder, rng, out);
        mark_layer(WORLD_LAYER_TERRAIN, t0);
    }
    // A3-44 (cross-zone): ворота гаража — внутрь полосы уровня, иначе рама
    // торчит из перекрытия (2–3 уровня). Запросы [2] уже доступны.
    if (loc.terrain_mode == LOC_TERRAIN_LEVELS) clamp_level_gates(out);
    {
        Rng32 rng = world_location_layer_rng(seed, WORLD_LAYER_STRUCTURES, salt);
        builder.begin_layer(WORLD_LAYER_STRUCTURES);
        const u64 t0 = timer_now_us();
        world_gen_structures(builder, rng, out);
        mark_layer(WORLD_LAYER_STRUCTURES, t0);
    }
    {
        Rng32 rng = world_location_layer_rng(seed, WORLD_LAYER_DECORATIONS, salt);
        builder.begin_layer(WORLD_LAYER_DECORATIONS);
        const u64 t0 = timer_now_us();
        world_gen_decorations(builder, rng, out);
        mark_layer(WORLD_LAYER_DECORATIONS, t0);
    }
    {
        Rng32 rng = world_location_layer_rng(seed, WORLD_LAYER_TEXTURES, salt);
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

    // Контракт сборки: ничего не потерялось по лимитам, Track полон,
    // активный маршрут валиден и укладывается в профиль слоя [1],
    // [6] и [5] отработали.
    RouteAudit audit;
    const bool route_ok = track_route_audit(out, audit);
    RouteProfile prof;
    route_profile(loc.archetype, prof);
    const bool atlas_ok = world_atlas_rgba() != nullptr &&
                          world_atlas_mip(TEX_MIP_LEVELS - 1) != nullptr &&
                          world_atlas_mip_size(TEX_MIP_LEVELS - 1) == 1u;

    u32 err = WORLD_ERR_NONE;
    if (!builder.healthy()) err |= WORLD_ERR_BUILDER;
    if (out.gate_count != GATE_COUNT) err |= WORLD_ERR_GATES;
    if (out.obs_count > OBSTACLE_COUNT) err |= WORLD_ERR_OBS;
    if (out.sector_count != SECTOR_COUNT) err |= WORLD_ERR_SECTORS;
    if (!route_ok || !audit.valid) err |= WORLD_ERR_ROUTE;
    if (out.route_count < ROUTE_COUNT_MIN || out.route_count > ROUTE_COUNT_MAX ||
        out.route_length < ROUTE_LENGTH_MIN || out.route_length > ROUTE_LENGTH_MAX)
        err |= WORLD_ERR_ROUTE_RANGE;
    if (!world_bake_result().ok) err |= WORLD_ERR_BAKE;
    if (!atlas_ok) err |= WORLD_ERR_ATLAS;

    g_stats.contract_errors = err;
    g_stats.ok = err == WORLD_ERR_NONE;
    g_stats.route_fits_profile =
        (route_ok && out.route_count >= prof.gate_min && out.route_count <= prof.gate_max &&
         out.route_length >= prof.length_min && out.route_length <= prof.length_max)
            ? 1u : 0u;
    g_stats.gates_over_budget = out.route_count > loc.max_gates ? 1u : 0u;
    g_stats.verts_over_budget = builder.count > loc.max_verts ? 1u : 0u;

    std::fprintf(stderr,
        "[world] total %.3f ms | verts %u tris %u quads %u sections %u "
        "overflow %u/%u | loc applied 0x%02X salt 0x%08X | "
        "gates %u route %u/%.1f m profile %s | budgets %s%s | %s",
        static_cast<double>(g_stats.layer_us[0]) / 1000.0,
        builder.count, builder.tri_count, builder.quad_count,
        builder.section_count, builder.overflow, builder.section_overflow,
        g_stats.location_applied, salt, out.gate_count, out.route_count,
        static_cast<double>(out.route_length),
        g_stats.route_fits_profile ? "in" : "OUT",
        g_stats.gates_over_budget ? "gates " : "",
        g_stats.verts_over_budget ? "verts" : "",
        g_stats.ok ? "OK" : "CONTRACT ERROR");
    if (err != WORLD_ERR_NONE) {
        std::fprintf(stderr, " (0x%02X:", err);
        for (u32 bit = 0; bit < 8; ++bit)
            if (err & (1u << bit)) std::fprintf(stderr, " %s", contract_error_name(1u << bit));
        std::fprintf(stderr, ")");
    }
    std::fprintf(stderr, "\n");

    g_location = nullptr;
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
    const bool ok = world_generate_impl(loc, out, builder);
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
