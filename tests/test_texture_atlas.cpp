// A3-53: приёмочный тест атласа материалов (A9-09, слой [5]).
//
// Проверяет финализацию атласа: валидатор texture_validate() без ошибок
// (POT/padding/рамка/мипмапы/альфа/роли/эмиттеры/палитры/время), валидность
// материалов всех секций merged VBO реального мира, материал каждого класса
// ворот, 3×4 палитры архетипов и детерминизм атласа по seed.
#include "world/texture_gen.h"
#include "world/world_gen.h"
#include "world/world_bake.h"
#include "world/structures.h"
#include "core/constants.h"
#include "core/rng.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// Суммарный размер цепочки мипмапов, байт.
static u32 atlas_total_bytes() {
    u32 total = 0;
    for (u32 level = 0; level < TEX_MIP_LEVELS; ++level) {
        const u32 dim = world_atlas_mip_size(level);
        total += dim * dim * 4u;
    }
    return total;
}

int main() {
    // ── Мир: слои [1]..[4] эмитят материалы, [5] строит атлас ─────────
    static Track track;
    CHECK(world_generate(DEFAULT_SEED, track));

    // ── Валидатор: 0 ошибок ──────────────────────────────────────────
    const TextureValidation v = texture_validate();
    if (v.errors) std::printf("  texture_validate: errors=0x%X\n", v.errors);
    CHECK(v.errors == 0);
    CHECK(v.tiles_checked == WORLD_MAT_TILE_COUNT);
    CHECK(v.border_texels > 0 && v.border_failures == 0);
    CHECK(v.mip_texels > 0 && v.mip_failures == 0);
    CHECK(v.alpha_failures == 0);
    CHECK(v.empty_tiles == 0);
    CHECK(v.role_failures == 0);
    CHECK(v.emitter_failures == 0);
    CHECK(v.palette_failures == 0);
    // A3-53: генерация атласа < 100 мс (§6.7.6).
    CHECK(v.gen_us < TEX_GEN_BUDGET_US);

    // ── Цепочка мипмапов: 1024 → 512 → … → 1, POT, полный размер ──────
    CHECK(world_atlas_size() == TEX_ATLAS_SIZE);
    u32 prev = TEX_ATLAS_SIZE + 1u;
    u32 levels_ok = 0;
    for (u32 level = 0; level < TEX_MIP_LEVELS; ++level) {
        const u32 dim = world_atlas_mip_size(level);
        if (world_atlas_mip(level) && dim == (TEX_ATLAS_SIZE >> level) &&
            (dim & (dim - 1u)) == 0u && dim < prev) ++levels_ok;
        prev = dim;
    }
    CHECK(levels_ok == TEX_MIP_LEVELS);
    CHECK(prev == 1u);
    CHECK(world_atlas_mip(TEX_MIP_LEVELS) == nullptr);
    CHECK(world_atlas_mip_size(TEX_MIP_LEVELS) == 0);
    // Память: уровень 0 + полная цепочка = 4/3 от 4 MiB, запас < 6 MiB.
    CHECK(atlas_total_bytes() <= 6u * 1024u * 1024u);

    // ── Материалы реального мира: каждая секция несёт валидный тайл ──
    const WorldBaked& baked = world_bake_result();
    CHECK(baked.ok);
    u32 used_mask = 0;
    u32 bad_sections = 0;
    for (u32 s = 0; s < baked.section_count; ++s) {
        const u32 m = baked.sections[s].material;
        if (m >= WORLD_MAT_TILE_COUNT) ++bad_sections;
        else used_mask |= 1u << m;
    }
    CHECK(baked.section_count > 0);
    CHECK(bad_sections == 0);
    CHECK(used_mask != 0);
    // Каждый встреченный материал имеет имя и роль (нет ID без тайла).
    u32 used_count = 0;
    for (u32 t = 0; t < WORLD_MAT_TILE_COUNT; ++t) {
        if (!(used_mask & (1u << t))) continue;
        ++used_count;
        CHECK(world_material_name(t) != nullptr);
        CHECK(world_material_role(t) < WORLD_ROLE_COUNT);
    }
    CHECK(used_count >= 8);   // в реальном мире участвует большинство семейств
    std::printf("  materials in world:");
    for (u32 t = 0; t < WORLD_MAT_TILE_COUNT; ++t)
        if (used_mask & (1u << t)) std::printf(" %s", world_material_name(t));
    std::printf("\n");

    // ── Классы ворот: материал каждого класса валиден ─────────────────
    u32 gate_classes_ok = 0;
    for (u32 cls = 0; cls < GATE_CLASS_COUNT; ++cls) {
        const u16 type = gate_type_encode(0, static_cast<u16>(cls), 0);
        const GateClassSpec spec = gate_class_spec(type);
        if (spec.material < WORLD_MAT_TILE_COUNT &&
            world_material_name(spec.material) != nullptr) ++gate_classes_ok;
    }
    CHECK(gate_classes_ok == GATE_CLASS_COUNT);
    // Легаси-архетипы (class AUTO): материал тоже из реестра.
    for (u32 arch = 0; arch < 4; ++arch) {
        const u16 type = gate_type_encode(static_cast<u16>(arch), GATE_CLASS_AUTO, 0);
        const GateClassSpec spec = gate_class_spec(type);
        CHECK(spec.material < WORLD_MAT_TILE_COUNT);
    }

    // ── Палитры 3 архетипов × 4 сектора ─────────────────────────────
    u32 palettes_ok = 0;
    for (u32 a = 0; a < WORLD_PAL_COUNT; ++a) {
        for (u32 s = 0; s < SECTOR_THEME_COUNT; ++s) {
            if (world_archetype_palette_contrast_ok(a, s) &&
                world_archetype_palette_name(a, s) != nullptr) ++palettes_ok;
        }
    }
    CHECK(palettes_ok == WORLD_PAL_COUNT * SECTOR_THEME_COUNT);
    // Совместимость: world_sector_palette = open-палитра архетипа.
    for (u32 s = 0; s < SECTOR_THEME_COUNT; ++s)
        CHECK(&world_sector_palette(s) == &world_archetype_palette(WORLD_PAL_OPEN, s));
    CHECK(&world_archetype_palette(WORLD_PAL_COUNT, 0) ==
          &world_archetype_palette(WORLD_PAL_OPEN, 0));   // невалидный → open

    // ── Детерминизм: тот же seed → тот же атлас, другой → другой ─────
    Rng32 rng_a = world_layer_rng(DEFAULT_SEED, WORLD_LAYER_TEXTURES);
    world_gen_textures(rng_a);
    const TextureValidation v_a = texture_validate();
    CHECK(v_a.errors == 0);
    CHECK(v_a.atlas_hash == v.atlas_hash);   // совпадает с атласом мира
    Rng32 rng_a2 = world_layer_rng(DEFAULT_SEED, WORLD_LAYER_TEXTURES);
    world_gen_textures(rng_a2);
    CHECK(texture_validate().atlas_hash == v.atlas_hash);
    Rng32 rng_b = world_layer_rng(DEFAULT_SEED + 1u, WORLD_LAYER_TEXTURES);
    world_gen_textures(rng_b);
    const TextureValidation v_b = texture_validate();
    CHECK(v_b.errors == 0);                  // валидатор не зависит от seed
    CHECK(v_b.atlas_hash != v.atlas_hash);

    std::printf("  texture: gen=%llu us | hash=0x%08X | border=%u mip=%u "
                "texels | sections=%u materials=%u | palettes=%u\n",
                static_cast<unsigned long long>(v.gen_us), v.atlas_hash,
                v.border_texels, v.mip_texels, baked.section_count,
                used_count, palettes_ok);

    if (failures) {
        std::printf("test_texture_atlas: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_texture_atlas: PASS\n");
    return 0;
}
