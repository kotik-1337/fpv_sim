// A3-30/A3-31: тесты DSL локаций `.loc` — парсер, валидатор, хэш, file IO.
#include "world/loc_dsl.h"
#include "world/world_gen.h"
#include "core/constants.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool parse_text(const char* text, LocationDesc& d, LocError& e) {
    return loc_parse(text, static_cast<u32>(std::strlen(text)), d, e);
}

static bool parse_ok(const char* text, LocationDesc& d) {
    LocError e;
    if (parse_text(text, d, e)) return true;
    char buf[LOC_PATH_MAX + LOC_MSG_MAX];
    std::printf("  parse error: %s\n", loc_error_string(e, buf, sizeof buf));
    return false;
}

static bool parse_fails(const char* text, LocErrorCode code, u32 line) {
    LocationDesc d;
    LocError e;
    if (parse_text(text, d, e)) {
        std::printf("  ожидалась ошибка %s, разбор прошёл\n", loc_error_code_name(code));
        return false;
    }
    if (e.code != code) {
        char buf[LOC_PATH_MAX + LOC_MSG_MAX];
        std::printf("  ожидался код %s, получено %s\n", loc_error_code_name(code),
                    loc_error_string(e, buf, sizeof buf));
        return false;
    }
    if (line != 0 && e.line != line) {
        std::printf("  ожидалась строка %u, получено %u\n", line, e.line);
        return false;
    }
    return true;
}

// Полный пример Open Space (тот же, что locations/open_dune.loc).
static const char* OPEN_LOC = R"loc(
# Open Space «Dune Basin»
location "Dune Basin" {
  schema 1
  seed 0xC0FFEE
  archetype open

  terrain  { mode heightfield cell 2.0 height_max 25 base -1.0 corridor_flat_in 10 corridor_flat_out 20 }
  palette  { ground #8a7a52 rock #6b5f4c track #a08a5e accent #e8b23a glow #ffd25a sky #7fa7c9 fog 0.25 }
  lighting { mode outdoor_day key_dir 0.4 0.3 -0.85 key 1.0 ambient 0.45 }

  kit "open_rocks_v1"

  zone basin { circle 0 0 70 floor 0 ceiling 30 theme desert }
  zone start { circle 0 0 10 floor 0 ceiling 30 tag spawn overlap 1 }

  rule rocks   { kit rock_cluster count 40 place ridge zone basin clearance 4.0 }
  rule shrubs  { kit desert_shrub count 30 place floor zone basin cluster 6.0 }
  rule markers { kit track_post   count 24 place track zone basin }

  anchor mesa_a { pos 52 12 6 normal -0.6 0.8 0 up 1 }

  route {
    start (0, 0, 0.5) heading 0
    sector "start" { from 0.00 to 0.20 style square }
    sector "flow"  { from 0.20 to 0.55 style hex }
    sector "tech"  { from 0.55 to 0.80 style lite }
    sector "final" { from 0.80 to 1.00 style dive }
    gate square { at 12  height 1.6 size 2.4 2.2 }
    gate hex    { at 40  height 3.2 size 2.6 2.6 }
    gate lite   { at 90  height 1.2 size 1.2 1.2 }
    gate dive   { at 140 height 5.0 size 2.4 2.2 angle 30 anchor mesa_a }
  }

  constraints { corridor_clear 2.0 gate_clear 4.0 max_verts 180000 max_gates 36 track_length 420 }
}
)loc";

int main() {
    // ── 1. Минимальный файл и дефолты архетипов ──────────────────────
    {
        LocationDesc d;
        CHECK(parse_ok("location \"Min\" {\n  schema 1\n}\n", d));
        CHECK(std::strcmp(d.name, "Min") == 0);
        CHECK(d.schema == LOC_SCHEMA_VERSION);
        CHECK(d.archetype == LOC_ARCH_OPEN);
        CHECK(d.terrain_mode == LOC_TERRAIN_HEIGHTFIELD);
        CHECK(d.zone_count == 0 && d.gate_count == 0 && d.sector_count == 0);

        LocationDesc g;
        loc_defaults(g, LOC_ARCH_GARAGE);
        CHECK(g.archetype == LOC_ARCH_GARAGE);
        CHECK(g.terrain_mode == LOC_TERRAIN_LEVELS);
        CHECK(g.ceiling_z > g.floor_z);
        CHECK(std::strcmp(g.kit, "garage_concrete_v1") == 0);

        // archetype применяет дефолты даже если объявлен после секций.
        LocationDesc late;
        CHECK(parse_ok(
            "location \"Late\" {\n  schema 1\n  seed 1\n  archetype garage\n}\n", late));
        CHECK(late.archetype == LOC_ARCH_GARAGE);
        CHECK(late.terrain_mode == LOC_TERRAIN_LEVELS);
    }

    // ── 2. Полный пример: поля ───────────────────────────────────────
    static LocationDesc full;
    CHECK(parse_ok(OPEN_LOC, full));
    CHECK(std::strcmp(full.name, "Dune Basin") == 0);
    CHECK(full.seed == 0xC0FFEEu);
    CHECK(full.archetype == LOC_ARCH_OPEN);
    CHECK(full.zone_count == 2);
    CHECK(full.rule_count == 3);
    CHECK(full.anchor_count == 1);
    CHECK(full.sector_count == 4);
    CHECK(full.gate_count == 4);
    CHECK(full.route_has_start == 1);
    CHECK(full.max_gates == 36);
    CHECK(full.max_verts == 180000);
    CHECK(full.track_length == 420.0f);
    CHECK(std::fabs(full.pal_fog - 0.25f) < 1e-6f);
    CHECK(std::strcmp(full.zones[0].name, "basin") == 0);
    CHECK(full.zones[0].shape == LOC_ZONE_CIRCLE);
    CHECK(full.zones[0].p[2] == 70.0f);
    CHECK(std::strcmp(full.rules[0].kit, "rock_cluster") == 0);
    CHECK(full.rules[0].place == LOC_PLACE_RIDGE);
    CHECK(std::strcmp(full.gates[3].type, "dive") == 0);
    CHECK(std::strcmp(full.gates[3].anchor, "mesa_a") == 0);
    CHECK(full.gates[3].angle == 30.0f);

    // ── 3. Хэш: стабилен, семантичен, чувствителен к полям ───────────
    {
        static LocationDesc hb;
        CHECK(parse_ok(OPEN_LOC, hb));
        CHECK(loc_hash(full) == loc_hash(hb));
        CHECK(loc_hash(full) != 0);
        CHECK(loc_hash(full) == loc_hash(full));

        static LocationDesc h1, h2, h3;
        CHECK(parse_ok("location \"H\" { schema 1 seed 1 }", h1));
        CHECK(parse_ok("# комментарий\nlocation \"H\" { schema 1 seed 1 }", h2));
        CHECK(parse_ok("location \"H\" { schema 1 seed 2 }", h3));
        CHECK(loc_hash(h1) == loc_hash(h2));   // комментарии не влияют
        CHECK(loc_hash(h1) != loc_hash(h3));   // seed влияет
    }

    // ── 4. Ошибки: код + строка ──────────────────────────────────────
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  terrain { bogus 1 }\n}\n",
                      LOC_ERR_UNKNOWN_KEY, 3));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  schema 1\n}\n",
                      LOC_ERR_DUPLICATE, 3));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  palette { fog 1.5 }\n}\n",
                      LOC_ERR_RANGE, 3));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  terrain { mode swamp }\n}\n",
                      LOC_ERR_ENUM, 3));
    CHECK(parse_fails("location \"Bad\" {\n  schema 2\n}\n",
                      LOC_ERR_SCHEMA, 2));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n", LOC_ERR_TRUNCATED, 0));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  rule r { kit k zone nope }\n}\n",
                      LOC_ERR_SEMANTIC, 3));
    CHECK(parse_fails(
        "location \"Bad\" {\n"
        "  schema 1\n"
        "  route {\n"
        "    sector \"a\" { from 0.0 to 0.5 style square }\n"
        "    sector \"b\" { from 0.6 to 1.0 style square }\n"
        "  }\n"
        "}\n", LOC_ERR_SEMANTIC, 5));
    CHECK(parse_fails(
        "location \"Bad\" {\n"
        "  schema 1\n"
        "  route {\n"
        "    start (0, 0, 0) heading 0\n"
        "    gate square { at 10 }\n"
        "    gate hex { at 5 }\n"
        "  }\n"
        "}\n", LOC_ERR_SEMANTIC, 6));
    CHECK(parse_fails("location \"Bad\" {\n  schema 1\n  route { gate square { at 1 } }\n}\n",
                      LOC_ERR_SEMANTIC, 0));   // ворота без start

    // ── 5. Мусор/обрезки не падают ───────────────────────────────────
    {
        static LocationDesc d;
        LocError e;
        CHECK(!parse_text("", d, e));
        CHECK(e.code == LOC_ERR_TRUNCATED);
        CHECK(!parse_text("@@@", d, e));
        CHECK(e.code == LOC_ERR_SYNTAX);
        CHECK(!parse_text("location \"X { schema 1 }", d, e));
        CHECK(e.code == LOC_ERR_SYNTAX);
        CHECK(!parse_text("location \"X\" { schema 1 palette { ground #12345 } }", d, e));
        CHECK(e.code != LOC_ERR_NONE);

        char big[2048];
        std::memset(big, 'a', sizeof big - 1);
        big[sizeof big - 1] = 0;
        CHECK(!parse_text(big, d, e));
        CHECK(e.code != LOC_ERR_NONE);
    }

    // ── 6. Переполнение статического лимита ──────────────────────────
    {
        char text[4096];
        int n = std::snprintf(text, sizeof text, "location \"Big\" {\n  schema 1\n");
        for (int i = 0; i < 17; ++i)
            n += std::snprintf(text + n, sizeof text - static_cast<u32>(n),
                               "  zone z%d { circle 0 0 5 }\n", i);
        std::snprintf(text + n, sizeof text - static_cast<u32>(n), "}\n");
        CHECK(parse_fails(text, LOC_ERR_CAPACITY, 0));
    }

    // ── 7. Файловый ввод/вывод и формат ошибки файл:строка ───────────
    {
        const char* path = "loc_dsl_tmp.loc";
        std::FILE* f = std::fopen(path, "wb");
        CHECK(f != nullptr);
        if (f) {
            const char* text = "location \"File\" {\n  schema 1\n}\n";
            CHECK(std::fwrite(text, 1, std::strlen(text), f) == std::strlen(text));
            std::fclose(f);

            static LocationDesc fd;
            LocError e;
            CHECK(loc_parse_file(path, fd, e));
            CHECK(std::strcmp(fd.name, "File") == 0);

            f = std::fopen(path, "wb");
            CHECK(f != nullptr);
            if (f) {
                const char* bad = "location \"File\" {\n  bogus 1\n}\n";
                CHECK(std::fwrite(bad, 1, std::strlen(bad), f) == std::strlen(bad));
                std::fclose(f);

                CHECK(!loc_parse_file(path, fd, e));
                CHECK(e.code == LOC_ERR_UNKNOWN_KEY);
                CHECK(e.line == 2);
                CHECK(std::strcmp(e.file, path) == 0);
                char buf[LOC_PATH_MAX + LOC_MSG_MAX];
                loc_error_string(e, buf, sizeof buf);
                CHECK(std::strstr(buf, "loc_dsl_tmp.loc:2:") != nullptr);
            }
            std::remove(path);
        }
    }

    // ── 8. Поставляемые примеры (locations/) парсятся ───────────────
    {
        const char* names[4] = {"open_dune.loc", "parking.loc", "stadium.loc", "minimal.loc"};
        const char* prefixes[3] = {"locations/", "../locations/", "../../locations/"};
        u32 checked = 0;
        for (u32 i = 0; i < 4; ++i) {
            char path[LOC_PATH_MAX];
            bool found = false;
            for (u32 k = 0; k < 3 && !found; ++k) {
                std::snprintf(path, sizeof path, "%s%s", prefixes[k], names[i]);
                std::FILE* f = std::fopen(path, "rb");
                if (f) {
                    std::fclose(f);
                    found = true;
                }
            }
            if (!found) continue;
            static LocationDesc d;
            LocError e;
            const bool ok = loc_parse_file(path, d, e);
            if (!ok) {
                char buf[LOC_PATH_MAX + LOC_MSG_MAX];
                std::printf("  %s: %s\n", path, loc_error_string(e, buf, sizeof buf));
            }
            CHECK(ok);
            ++checked;
        }
        std::printf("  примеров из locations/ разобрано: %u/4\n", checked);
    }

    // ── 9. Lint не падает и не блокирует ─────────────────────────────
    {
        LocLint l;
        loc_lint(full, l);
        CHECK(l.overflow == 0);
        CHECK(l.count <= LOC_MAX_LINT);
        for (u32 i = 0; i < l.count; ++i) CHECK(l.items[i].message[0] != 0);

        static LocationDesc m;
        CHECK(parse_ok("location \"Min\" {\n  schema 1\n}\n", m));
        loc_lint(m, l);
        CHECK(l.count >= 1);   // нет ворот/route
    }

    // ── 10. Интеграция с world_generate ──────────────────────────────
    {
        static Track track;
        static WorldVertex verts[MAX_VERTS];
        static WorldBuilder b;
        world_builder_init(b, verts, MAX_VERTS);
        CHECK(world_generate(full, track, b));
        const WorldGenStats& st = world_gen_last_stats();
        CHECK(st.ok);
        CHECK(st.location_hash == loc_hash(full));
        CHECK(st.location_archetype == full.archetype);
        CHECK(track.seed == full.seed);

        // Обратная совместимость: seed-форма = дефолтная open-локация.
        static Track t2;
        LocationDesc def;
        loc_defaults(def, LOC_ARCH_OPEN);
        def.seed = DEFAULT_SEED;
        CHECK(world_generate(DEFAULT_SEED, t2));
        CHECK(world_gen_last_stats().location_hash == loc_hash(def));
        CHECK(t2.seed == DEFAULT_SEED);
    }

    // ── 11. A3-31b: hardening по итогам гайда A8-16 ─────────────────
    {
        static LocationDesc d;
        static LocationDesc h1, h2;

        // (1) дубль имени сектора.
        CHECK(parse_fails(
            "location \"H\" {\n"
            "  schema 1\n"
            "  route {\n"
            "    sector \"a\" { from 0 to 0.5 style square }\n"
            "    sector \"a\" { from 0.5 to 1 style square }\n"
            "  }\n"
            "}\n", LOC_ERR_DUPLICATE, 5));

        // (2) heading, gate.at vs track_length, gate.height vs потолок.
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n  route { start (0,0,0) heading 1000 }\n}\n",
            LOC_ERR_RANGE, 3));
        CHECK(parse_fails(
            "location \"H\" {\n"
            "  schema 1\n"
            "  constraints { track_length 100 }\n"
            "  route {\n"
            "    start (0,0,0) heading 0\n"
            "    gate square { at 150 }\n"
            "  }\n"
            "}\n", LOC_ERR_RANGE, 6));
        CHECK(parse_fails(
            "location \"H\" {\n"
            "  schema 1\n"
            "  archetype garage\n"
            "  route {\n"
            "    start (0,0,0) heading 0\n"
            "    gate square { at 10 height 3.0 size 2 2 }\n"
            "  }\n"
            "}\n", LOC_ERR_SEMANTIC, 6));

        // (3) пересечения зон и выход за ceiling_z; overlap 1 разрешает.
        CHECK(parse_fails(
            "location \"H\" {\n"
            "  schema 1\n"
            "  zone a { circle 0 0 10 floor 0 ceiling 5 }\n"
            "  zone b { circle 5 0 10 floor 0 ceiling 5 }\n"
            "}\n", LOC_ERR_SEMANTIC, 4));
        CHECK(parse_ok(
            "location \"H\" {\n"
            "  schema 1\n"
            "  zone a { circle 0 0 10 floor 0 ceiling 5 }\n"
            "  zone b { circle 5 0 10 floor 0 ceiling 5 overlap 1 }\n"
            "}\n", d));
        CHECK(parse_fails(
            "location \"H\" {\n"
            "  schema 1\n"
            "  zone a { circle 0 0 10 floor 0 ceiling 40 }\n"
            "}\n", LOC_ERR_SEMANTIC, 3));

        // (4) ссылки зон/якорей разрешаются на валидации (независимо от порядка).
        CHECK(parse_ok(
            "location \"H\" {\n"
            "  schema 1\n"
            "  rule r { kit k zone z }\n"
            "  zone z { circle 0 0 5 }\n"
            "  route {\n"
            "    start (0,0,0) heading 0\n"
            "    gate square { at 5 anchor a }\n"
            "  }\n"
            "  anchor a { pos 0 0 1 }\n"
            "}\n", d));

        // (5) реестры: kit/style/material проверяются, kit правила и theme/tag — свободны.
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n  kit \"unknown_kit\"\n}\n",
            LOC_ERR_ENUM, 3));
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n"
            "  route { sector \"s\" { from 0 to 1 style nope } }\n}\n",
            LOC_ERR_ENUM, 3));
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n  rule r { kit k material nope }\n}\n",
            LOC_ERR_ENUM, 3));
        CHECK(parse_ok(
            "location \"H\" {\n"
            "  schema 1\n"
            "  rule r { kit any_custom_kit material hazard }\n"
            "  zone z { circle 0 0 5 theme my_theme tag my_tag }\n"
            "}\n", d));

        // (6) хэш: zone/anchor/pin каноничны по имени, rule/gate/sector — по порядку.
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n"
            "  zone a { circle 0 0 5 }\n  zone b { circle 20 0 5 }\n}\n", h1));
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n"
            "  zone b { circle 20 0 5 }\n  zone a { circle 0 0 5 }\n}\n", h2));
        CHECK(loc_hash(h1) == loc_hash(h2));
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n  rule a { kit k }\n  rule b { kit k }\n}\n", h1));
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n  rule b { kit k }\n  rule a { kit k }\n}\n", h2));
        CHECK(loc_hash(h1) != loc_hash(h2));   // порядок применения правил значим

        // (7) точность и диапазон чисел: без молчаливой потери.
        CHECK(parse_ok("location \"H\" { schema 1 seed 16777217 }", d));
        CHECK(d.seed == 16777217u);   // 2^24+1 — f32 бы округлил
        CHECK(parse_ok("location \"H\" { schema 1 seed 4294967295 }", d));
        CHECK(d.seed == 4294967295u);
        CHECK(parse_fails("location \"H\" { schema 1 seed 4294967296 }",
                          LOC_ERR_RANGE, 1));
        CHECK(parse_fails("location \"H\" { schema 1 seed 0x1FFFFFFFF }",
                          LOC_ERR_RANGE, 1));

        // (8) palette -1 («наследовать») можно написать явно.
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n"
            "  route { sector \"a\" { from 0 to 1 palette -1 } }\n}\n", d));
        CHECK(d.sectors[0].palette == -1);
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n"
            "  route { sector \"a\" { from 0 to 1 palette 4 } }\n}\n",
            LOC_ERR_RANGE, 3));

        // (9) лимит ворот парсера = 100 (как Track).
        {
            static char text[16384];
            int n = std::snprintf(
                text, sizeof text,
                "location \"G\" {\n  schema 1\n  constraints { max_gates 100 }\n"
                "  route {\n    start (0,0,0) heading 0\n");
            for (int i = 0; i < 100; ++i)
                n += std::snprintf(text + n, sizeof text - static_cast<u32>(n),
                                   "    gate square { at %d }\n", i * 10);
            std::snprintf(text + n, sizeof text - static_cast<u32>(n), "  }\n}\n");
            CHECK(parse_ok(text, d));
            CHECK(d.gate_count == 100);

            n = std::snprintf(
                text, sizeof text,
                "location \"G\" {\n  schema 1\n  constraints { max_gates 100 }\n"
                "  route {\n    start (0,0,0) heading 0\n");
            for (int i = 0; i < 101; ++i)
                n += std::snprintf(text + n, sizeof text - static_cast<u32>(n),
                                   "    gate square { at %d }\n", i * 10);
            std::snprintf(text + n, sizeof text - static_cast<u32>(n), "  }\n}\n");
            CHECK(parse_fails(text, LOC_ERR_CAPACITY, 0));
        }

        // (10) angle привязан к dive; pin зарезервирован, но входит в хэш.
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n  route {\n    start (0,0,0) heading 0\n"
            "    gate dive { at 10 angle 10 }\n  }\n}\n", LOC_ERR_SEMANTIC, 5));
        CHECK(parse_fails(
            "location \"H\" {\n  schema 1\n  route {\n    start (0,0,0) heading 0\n"
            "    gate square { at 10 angle 30 }\n  }\n}\n", LOC_ERR_SEMANTIC, 5));
        CHECK(parse_ok(
            "location \"H\" {\n  schema 1\n  route {\n    start (0,0,0) heading 0\n"
            "    gate dive { at 10 angle 30 }\n  }\n}\n", d));
        CHECK(parse_ok("location \"H\" { schema 1 pin a (1, 2, 3) }", h1));
        CHECK(parse_ok("location \"H\" { schema 1 pin a (1, 2, 4) }", h2));
        CHECK(loc_hash(h1) != loc_hash(h2));
    }

    if (failures) {
        std::printf("test_loc_dsl: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_loc_dsl: PASS\n");
    return 0;
}
