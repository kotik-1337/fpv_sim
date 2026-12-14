// A3-52: интеграционный тест сборки мира по локациям.
//
// Для трёх поставляемых локаций (open_dune, parking, stadium) проверяется:
//  - world_generate(LocationDesc) успешен, контракт без ошибок, нет overflow;
//  - Track полон и конечен: ворота/препятствия/спавн/секторы;
//  - активный маршрут валиден, route_count/route_length в профиле слоя [1];
//  - коллизии [6] не пусты, bake ок, атлас [5] с полной цепочкой мипмапов;
//  - hash мира и bake стабильны на двух прогонах;
//  - параметры локации реально влияют: та же seed с другой палитрой даёт
//    другой мир (соль substream'ов), а дефолтная open-локация даёт соль 0
//    и бит-в-бит совпадает с world_generate(seed).
#include "world/world_gen.h"
#include "world/world_bake.h"
#include "world/loc_dsl.h"
#include "world/texture_gen.h"
#include "world/track.h"
#include "physics/collision.h"
#include "core/constants.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// FNV-1a по байтам Track: детерминизм двух прогонов без хрупкости к логике.
static u32 hash_track_bytes(const Track& t) {
    u32 h = 2166136261u;
    const u8* p = reinterpret_cast<const u8*>(&t);
    for (u32 i = 0; i < static_cast<u32>(sizeof(Track)); ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static bool finite3(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
static bool finiteq(Quat q) {
    return std::isfinite(q.w) && std::isfinite(q.x) &&
           std::isfinite(q.y) && std::isfinite(q.z);
}
static f32 quat_len(Quat q) {
    return std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

static bool find_example(const char* name, char* out, u32 cap) {
    const char* prefixes[3] = {"locations/", "../locations/", "../../locations/"};
    for (u32 k = 0; k < 3; ++k) {
        std::snprintf(out, cap, "%s%s", prefixes[k], name);
        std::FILE* f = std::fopen(out, "rb");
        if (f) { std::fclose(f); return true; }
    }
    out[0] = 0;
    return false;
}

// Полная проверка одного мира: контракт, Track, маршрут, bake, атлас.
static void check_world(const char* label, const LocationDesc& loc,
                        u32 expect_applied) {
    static Track t;
    CHECK(world_generate(loc, t));   // успех при контракте без ошибок
    const WorldGenStats st = world_gen_last_stats();
    const WorldBaked baked = world_bake_result();

    CHECK(st.ok);
    CHECK(st.contract_errors == WORLD_ERR_NONE);
    CHECK(st.overflow == 0);
    CHECK(st.section_overflow == 0);
    CHECK(st.location_hash == loc_hash(loc));
    CHECK(st.location_archetype == loc.archetype);
    CHECK((st.location_applied & expect_applied) == expect_applied);
    CHECK(world_location_current() == nullptr);   // контекст снят после [6]

    // Track полон и конечен.
    CHECK(t.gate_count == GATE_COUNT);
    CHECK(t.obs_count <= OBSTACLE_COUNT);
    CHECK(t.sector_count == SECTOR_COUNT);
    CHECK(t.seed == loc.seed);
    CHECK(t.arena_radius > 0.0f && std::isfinite(t.arena_radius));
    u32 bad = 0;
    for (u32 i = 0; i < t.gate_count && i < GATE_COUNT; ++i) {
        const Gate& g = t.gate[i];
        if (!finite3(g.p) || !finiteq(g.q) || std::fabs(quat_len(g.q) - 1.0f) > 1e-3f ||
            g.p.z < 0.0f) ++bad;
    }
    for (u32 i = 0; i < t.obs_count && i < OBSTACLE_COUNT; ++i) {
        const Obstacle& o = t.obs[i];
        if (!finite3(o.p) || !finiteq(o.q) || !finite3(o.half) ||
            o.half.x <= 0.0f || o.half.y <= 0.0f || o.half.z <= 0.0f ||
            o.id != static_cast<u16>(i)) ++bad;
    }
    if (!finite3(t.spawn) || !finiteq(t.spawn_q) ||
        std::fabs(quat_len(t.spawn_q) - 1.0f) > 1e-3f) ++bad;
    CHECK(bad == 0);

    // Активный маршрут: валиден и в профиле слоя [1] (Open Space-грамматика).
    CHECK(t.route_count >= ROUTE_COUNT_MIN);
    CHECK(t.route_count <= ROUTE_COUNT_MAX);
    CHECK(t.route_length >= ROUTE_LENGTH_MIN);
    CHECK(t.route_length <= ROUTE_LENGTH_MAX);
    RouteAudit au;
    CHECK(track_route_audit(t, au));
    CHECK(au.valid);
    CHECK(au.gates == t.route_count);
    CHECK(au.hash == t.route_hash);

    // Bake [6] и атлас [5].
    CHECK(baked.ok);
    CHECK(baked.vert_count > 0);
    CHECK(baked.collision_tris > 0);
    CHECK(world_bake_collision().triangle_count() > 0);
    CHECK(world_atlas_rgba() != nullptr);
    CHECK(world_atlas_mip(TEX_MIP_LEVELS - 1) != nullptr);
    CHECK(world_atlas_mip_size(TEX_MIP_LEVELS - 1) == 1u);

    // Детерминизм: второй прогон даёт тот же мир и тот же bake.
    const u32 track_hash = hash_track_bytes(t);
    const u64 bake_hash = baked.hash;
    const u32 coll_hash = baked.collision_hash;
    static Track t2;
    CHECK(world_generate(loc, t2));
    CHECK(hash_track_bytes(t2) == track_hash);
    CHECK(world_bake_result().hash == bake_hash);
    CHECK(world_bake_result().collision_hash == coll_hash);

    std::printf("  %-18s verts=%6u route=%2u len=%6.1f m gates=%3u obs=%3u "
                "salt=0x%08X applied=0x%02X track=0x%08X bake=0x%016llX\n",
                label, st.verts, t.route_count, static_cast<double>(t.route_length),
                t.gate_count, t.obs_count, st.location_salt, st.location_applied,
                track_hash, static_cast<unsigned long long>(bake_hash));
}

int main() {
    // ── Дефолтная open-локация: соль 0 и бит-в-бит прежний путь по seed ──
    {
        LocationDesc def;
        loc_defaults(def, LOC_ARCH_OPEN);
        def.seed = DEFAULT_SEED;
        CHECK(world_location_stream_salt(def) == 0u);

        static Track by_seed, by_loc;
        CHECK(world_generate(DEFAULT_SEED, by_seed));
        CHECK(world_generate(def, by_loc));
        CHECK(hash_track_bytes(by_seed) == hash_track_bytes(by_loc));

        // Дефолт тоже проходит полный контракт.
        const WorldGenStats st = world_gen_last_stats();
        CHECK(st.ok);
        CHECK(st.contract_errors == WORLD_ERR_NONE);
        CHECK(st.location_salt == 0u);
        CHECK(st.location_applied == 0u);
        CHECK(st.route_fits_profile == 1u);   // open-профиль активного маршрута
    }

    // ── Три поставляемые локации ─────────────────────────────────────────
    struct Case { const char* file; u32 applied; };
    static const Case CASES[3] = {
        {"open_dune.loc", WORLD_LOC_APPLIED_GATE_STYLE | WORLD_LOC_APPLIED_GATE_AT},
        {"parking.loc",   WORLD_LOC_APPLIED_GATE_STYLE | WORLD_LOC_APPLIED_GATE_AT},
        {"stadium.loc",   WORLD_LOC_APPLIED_GATE_STYLE | WORLD_LOC_APPLIED_GATE_AT},
    };
    for (u32 i = 0; i < 3; ++i) {
        char path[LOC_PATH_MAX];
        if (!find_example(CASES[i].file, path, sizeof path)) { CHECK(false); continue; }
        static LocationDesc loc;
        LocError e;
        if (!loc_parse_file(path, loc, e)) { CHECK(false); continue; }
        const u32 salt = world_location_stream_salt(loc);
        CHECK(salt != 0u);   // не дефолт
        // Соль входит в substream каждого слоя [1]..[6]: потоки отличаются
        // от несолёных, но остаются своими у каждого слоя.
        u32 distinct = 0;
        u32 seen[WORLD_LAYER_COUNT] = {};
        for (u32 layer = 1; layer <= WORLD_LAYER_COUNT; ++layer) {
            Rng32 salted = world_location_layer_rng(loc.seed, layer, salt);
            Rng32 plain = world_layer_rng(loc.seed, layer);
            CHECK(salted.next_u32() != plain.next_u32());
            seen[layer - 1] = world_layer_seed(loc.seed, layer) ^ salt;
        }
        for (u32 a = 0; a < WORLD_LAYER_COUNT; ++a)
            for (u32 b = a + 1; b < WORLD_LAYER_COUNT; ++b)
                if (seen[a] != seen[b]) ++distinct;
        CHECK(distinct == WORLD_LAYER_COUNT * (WORLD_LAYER_COUNT - 1) / 2);
        check_world(CASES[i].file, loc, CASES[i].applied);
    }

    // ── Параметры локации влияют на мир при той же seed ─────────────────
    {
        char path[LOC_PATH_MAX];
        CHECK(find_example("open_dune.loc", path, sizeof path));
        static LocationDesc a, b;
        LocError e;
        if (loc_parse_file(path, a, e)) {
            b = a;
            b.pal_ground = Vec3{0.1f, 0.2f, 0.3f};   // другая палитра, seed тот же
            CHECK(world_location_stream_salt(a) != world_location_stream_salt(b));
            static Track ta, tb;
            CHECK(world_generate(a, ta));
            CHECK(world_generate(b, tb));
            CHECK(hash_track_bytes(ta) != hash_track_bytes(tb));
        } else {
            CHECK(false);
        }
    }

    if (failures) {
        std::printf("test_location_assembly: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_location_assembly: PASS\n");
    return 0;
}
