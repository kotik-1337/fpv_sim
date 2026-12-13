// A4-13: CLI превью локаций `.loc` — чистый разбор аргументов и
// headless-режимы (сводка, проверка каталога, нормализованный экспорт).
#include "sim/loc_cli.h"
#include "world/loc_dsl.h"

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <dirent.h>

namespace fs {

namespace {

constexpr u32 CHECK_MAX_FILES = 64;

bool set_err(char* err, u32 cap, const char* msg) {
    if (err && cap) std::snprintf(err, cap, "%s", msg);
    return false;
}

bool is_loc_name(const char* name) {
    const size_t n = std::strlen(name);
    return n > 4 && std::strcmp(name + n - 4, ".loc") == 0;
}

// Цвет 0..1 → #RRGGBB (обратная операция к разбору палитры).
void color_hex(Vec3 c, char* out, u32 cap) {
    u32 rgb[3];
    const f32 v[3] = {c.x, c.y, c.z};
    for (u32 i = 0; i < 3; ++i) {
        f32 f = v[i] * 255.0f + 0.5f;
        if (f < 0.0f) f = 0.0f;
        if (f > 255.0f) f = 255.0f;
        rgb[i] = static_cast<u32>(f);
    }
    std::snprintf(out, cap, "#%02x%02x%02x", static_cast<unsigned>(rgb[0]),
                  static_cast<unsigned>(rgb[1]), static_cast<unsigned>(rgb[2]));
}

const char* zone_shape_name(u32 shape) {
    switch (shape) {
        case LOC_ZONE_RECT: return "rect";
        case LOC_ZONE_CIRCLE: return "circle";
        case LOC_ZONE_RING: return "ring";
        default: return "?";
    }
}

int check_file(const char* path) {
    static LocationDesc d;
    LocError e;
    if (!loc_parse_file(path, d, e)) {
        char text[LOC_PATH_MAX + LOC_MSG_MAX];
        std::printf("FAIL  %s\n", path);
        std::fprintf(stderr, "%s\n", loc_error_string(e, text, sizeof text));
        return 1;
    }
    std::printf("OK    %-32s hash 0x%016llX  %-16s %s/%s\n",
                path, static_cast<unsigned long long>(loc_hash(d)), d.name,
                loc_archetype_name(d.archetype), loc_terrain_mode_name(d.terrain_mode));
    return 0;
}

int check_dir(const char* dir) {
    DIR* dp = opendir(dir);
    if (!dp) {
        std::fprintf(stderr, "%s: не удалось открыть каталог\n", dir);
        return 1;
    }
    static char paths[CHECK_MAX_FILES][LOC_PATH_MAX];
    u32 n = 0;
    u32 overflow = 0;
    const size_t dir_len = std::strlen(dir);
    const bool slash = dir_len > 0 && (dir[dir_len - 1] == '/' || dir[dir_len - 1] == '\\');
    while (struct dirent* ent = readdir(dp)) {
        if (!is_loc_name(ent->d_name)) continue;
        if (n >= CHECK_MAX_FILES) {
            ++overflow;
            continue;
        }
        const int len = std::snprintf(paths[n], LOC_PATH_MAX, "%s%s%s", dir,
                                      slash ? "" : "/", ent->d_name);
        if (len < 0 || len >= static_cast<int>(LOC_PATH_MAX)) {
            ++overflow;
            continue;
        }
        ++n;
    }
    closedir(dp);
    if (n == 0) {
        std::fprintf(stderr, "%s: нет .loc файлов\n", dir);
        return 1;
    }
    // Детерминированный порядок таблицы: readdir отдаёт файлы как угодно.
    for (u32 i = 1; i < n; ++i) {
        char tmp[LOC_PATH_MAX];
        std::memcpy(tmp, paths[i], LOC_PATH_MAX);
        u32 j = i;
        while (j > 0 && std::strcmp(paths[j - 1], tmp) > 0) {
            std::memcpy(paths[j], paths[j - 1], LOC_PATH_MAX);
            --j;
        }
        std::memcpy(paths[j], tmp, LOC_PATH_MAX);
    }
    u32 bad = 0;
    for (u32 i = 0; i < n; ++i) bad += check_file(paths[i]) ? 1u : 0u;
    std::printf("\n%u файлов, %u ошибок%s\n", static_cast<unsigned>(n),
                static_cast<unsigned>(bad),
                overflow ? " (часть файлов не проверена: лимит)" : "");
    return (bad || overflow) ? 1 : 0;
}

int check_path(const char* path) {
    if (!path || !path[0]) {
        std::fprintf(stderr, "не задан путь для --loc-check\n");
        return 1;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        std::fprintf(stderr, "%s: не удалось открыть\n", path);
        return 1;
    }
    if (S_ISDIR(st.st_mode)) return check_dir(path);
    return check_file(path);
}

int export_loc(const LocCliOptions& o) {
    static LocationDesc d;
    LocError e;
    if (!loc_parse_file(o.export_file, d, e)) {
        char text[LOC_PATH_MAX + LOC_MSG_MAX];
        std::fprintf(stderr, "%s\n", loc_error_string(e, text, sizeof text));
        return 1;
    }
    loc_cli_print_summary(d, o.export_file);
    if (!loc_cli_export_txt(d, o.export_out)) return 1;
    std::printf("экспорт: %s\n", o.export_out);
    return 0;
}

} // namespace

bool loc_cli_parse(int argc, char** argv, LocCliOptions& out, char* err, u32 cap) {
    out = LocCliOptions{nullptr, nullptr, nullptr, nullptr, false};
    if (err && cap) err[0] = 0;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strncmp(a, "--loc=", 6) == 0) {
            if (out.loc_file) return set_err(err, cap, "--loc задан дважды");
            if (!a[6]) return set_err(err, cap, "пустое значение --loc=<file>");
            out.loc_file = a + 6;
        } else if (std::strncmp(a, "--loc-check=", 12) == 0) {
            if (out.check_path) return set_err(err, cap, "--loc-check задан дважды");
            if (!a[12]) return set_err(err, cap, "пустое значение --loc-check=<dir|file>");
            out.check_path = a + 12;
        } else if (std::strncmp(a, "--loc-export-out=", 17) == 0) {
            if (out.export_out) return set_err(err, cap, "--loc-export-out задан дважды");
            if (!a[17]) return set_err(err, cap, "пустое значение --loc-export-out=<txt>");
            out.export_out = a + 17;
        } else if (std::strncmp(a, "--loc-export=", 13) == 0) {
            if (out.export_file) return set_err(err, cap, "--loc-export задан дважды");
            if (!a[13]) return set_err(err, cap, "пустое значение --loc-export=<file>");
            out.export_file = a + 13;
        } else if (std::strcmp(a, "--loc-watch") == 0) {
            if (out.watch) return set_err(err, cap, "--loc-watch задан дважды");
            out.watch = true;
        } else if (std::strncmp(a, "--loc", 5) == 0) {
            return set_err(err, cap,
                "неизвестная опция локации: ожидалось --loc=, --loc-check=, "
                "--loc-export=, --loc-export-out= или --loc-watch");
        }
        // Прочие аргументы (--bench=, --hud=0, --record=, --replay=,
        // --no-vsync и т.п.) здесь не разбираются и ошибкой не считаются.
    }
    if (out.watch && !out.loc_file)
        return set_err(err, cap, "--loc-watch требует --loc=<file>");
    if (out.loc_file && out.check_path)
        return set_err(err, cap, "--loc и --loc-check взаимоисключающие");
    if (out.check_path && out.watch)
        return set_err(err, cap, "--loc-watch относится только к --loc");
    if (out.export_file && (out.loc_file || out.check_path))
        return set_err(err, cap, "--loc-export не сочетается с --loc/--loc-check");
    if (out.export_file && !out.export_out)
        return set_err(err, cap, "--loc-export требует --loc-export-out=<txt>");
    if (out.export_out && !out.export_file)
        return set_err(err, cap, "--loc-export-out задан без --loc-export");
    return true;
}

bool loc_cli_headless(const LocCliOptions& o) {
    if (o.check_path || o.export_file) return true;
    return o.loc_file != nullptr && !o.watch;
}

int loc_cli_run(const LocCliOptions& o) {
    if (o.check_path) return check_path(o.check_path);
    if (o.export_file) return export_loc(o);
    if (o.loc_file && !o.watch) {
        static LocationDesc d;
        return loc_cli_summary_file(o.loc_file, d) ? 0 : 1;
    }
    return 0;
}

bool loc_cli_summary_file(const char* path, LocationDesc& out) {
    LocError e;
    if (!loc_parse_file(path, out, e)) {
        char text[LOC_PATH_MAX + LOC_MSG_MAX];
        std::fprintf(stderr, "%s\n", loc_error_string(e, text, sizeof text));
        return false;
    }
    loc_cli_print_summary(out, path);
    return true;
}

void loc_cli_print_summary(const LocationDesc& d, const char* path) {
    std::printf("location \"%s\"\n", d.name);
    if (path) std::printf("  file:       %s\n", path);
    std::printf("  schema:     %u\n", static_cast<unsigned>(d.schema));
    std::printf("  seed:       0x%08X (%u)\n", static_cast<unsigned>(d.seed),
                static_cast<unsigned>(d.seed));
    std::printf("  archetype:  %s\n", loc_archetype_name(d.archetype));
    std::printf("  hash:       0x%016llX\n",
                static_cast<unsigned long long>(loc_hash(d)));
    std::printf("  terrain:    %s (cell %g, height_max %g)\n",
                loc_terrain_mode_name(d.terrain_mode),
                static_cast<double>(d.terrain_cell),
                static_cast<double>(d.terrain_height_max));
    std::printf("  lighting:   %s\n", loc_lighting_mode_name(d.light_mode));
    std::printf("  kit:        %s\n", d.kit[0] ? d.kit : "-");
    std::printf("  counts:     zones %u  rules %u  anchors %u  sectors %u  gates %u  pins %u\n",
                static_cast<unsigned>(d.zone_count),
                static_cast<unsigned>(d.rule_count),
                static_cast<unsigned>(d.anchor_count),
                static_cast<unsigned>(d.sector_count),
                static_cast<unsigned>(d.gate_count),
                static_cast<unsigned>(d.pin_count));
    if (d.route_has_start)
        std::printf("  route:      start (%g, %g, %g) heading %g\n",
                    static_cast<double>(d.route_start.x),
                    static_cast<double>(d.route_start.y),
                    static_cast<double>(d.route_start.z),
                    static_cast<double>(d.route_heading));
    else
        std::printf("  route:      нет start\n");
}

bool loc_cli_export_txt(const LocationDesc& d, const char* path) {
    if (!path || !path[0]) {
        std::fprintf(stderr, "не задан путь экспорта\n");
        return false;
    }
    std::FILE* f = std::fopen(path, "wb");
    if (!f) {
        std::fprintf(stderr, "%s: не удалось открыть для записи\n", path);
        return false;
    }
    char c_ground[8], c_rock[8], c_track[8], c_accent[8];
    char c_glow[8], c_sky[8], c_foliage[8], c_metal[8];
    color_hex(d.pal_ground, c_ground, sizeof c_ground);
    color_hex(d.pal_rock, c_rock, sizeof c_rock);
    color_hex(d.pal_track, c_track, sizeof c_track);
    color_hex(d.pal_accent, c_accent, sizeof c_accent);
    color_hex(d.pal_glow, c_glow, sizeof c_glow);
    color_hex(d.pal_sky, c_sky, sizeof c_sky);
    color_hex(d.pal_foliage, c_foliage, sizeof c_foliage);
    color_hex(d.pal_metal, c_metal, sizeof c_metal);

    std::fprintf(f, "# A4-13: нормализованное описание локации (loc_dsl)\n");
    std::fprintf(f, "location \"%s\"\n", d.name);
    std::fprintf(f, "schema %u\n", static_cast<unsigned>(d.schema));
    std::fprintf(f, "seed 0x%08X\n", static_cast<unsigned>(d.seed));
    std::fprintf(f, "archetype %s\n", loc_archetype_name(d.archetype));
    std::fprintf(f, "terrain { mode %s cell %g height_max %g base %g "
                    "corridor_flat_in %g corridor_flat_out %g floor_z %g ceiling_z %g }\n",
                 loc_terrain_mode_name(d.terrain_mode),
                 static_cast<double>(d.terrain_cell),
                 static_cast<double>(d.terrain_height_max),
                 static_cast<double>(d.terrain_base),
                 static_cast<double>(d.corridor_flat_in),
                 static_cast<double>(d.corridor_flat_out),
                 static_cast<double>(d.floor_z),
                 static_cast<double>(d.ceiling_z));
    std::fprintf(f, "palette { ground %s rock %s track %s accent %s glow %s sky %s "
                    "foliage %s metal %s fog %g }\n",
                 c_ground, c_rock, c_track, c_accent, c_glow, c_sky,
                 c_foliage, c_metal, static_cast<double>(d.pal_fog));
    std::fprintf(f, "lighting { mode %s key_dir %g %g %g key %g ambient %g fog_density %g }\n",
                 loc_lighting_mode_name(d.light_mode),
                 static_cast<double>(d.light_key_dir.x),
                 static_cast<double>(d.light_key_dir.y),
                 static_cast<double>(d.light_key_dir.z),
                 static_cast<double>(d.light_key),
                 static_cast<double>(d.light_ambient),
                 static_cast<double>(d.light_fog_density));
    std::fprintf(f, "kit \"%s\"\n", d.kit);

    for (u32 i = 0; i < d.zone_count; ++i) {
        const LocZone& z = d.zones[i];
        std::fprintf(f, "zone %s { %s %g %g %g %g floor %g ceiling %g overlap %u "
                        "theme \"%s\" tag \"%s\" }\n",
                     z.name, zone_shape_name(z.shape),
                     static_cast<double>(z.p[0]), static_cast<double>(z.p[1]),
                     static_cast<double>(z.p[2]), static_cast<double>(z.p[3]),
                     static_cast<double>(z.floor), static_cast<double>(z.ceiling),
                     static_cast<unsigned>(z.overlap), z.theme, z.tag);
    }
    for (u32 i = 0; i < d.rule_count; ++i) {
        const LocRule& r = d.rules[i];
        std::fprintf(f, "rule %s { kit %s count %u place %s zone %s grid %g %g "
                        "jitter %g scale_min %g scale_max %g material %s cluster %g clearance %g }\n",
                     r.name, r.kit, static_cast<unsigned>(r.count),
                     loc_place_name(r.place), r.zone[0] ? r.zone : "-",
                     static_cast<double>(r.grid_dx), static_cast<double>(r.grid_dy),
                     static_cast<double>(r.jitter),
                     static_cast<double>(r.scale_min), static_cast<double>(r.scale_max),
                     r.material[0] ? r.material : "-",
                     static_cast<double>(r.cluster), static_cast<double>(r.clearance));
    }
    for (u32 i = 0; i < d.anchor_count; ++i) {
        const LocAnchor& a = d.anchors[i];
        std::fprintf(f, "anchor %s { pos %g %g %g normal %g %g %g up %u }\n",
                     a.name,
                     static_cast<double>(a.pos.x), static_cast<double>(a.pos.y),
                     static_cast<double>(a.pos.z),
                     static_cast<double>(a.normal.x), static_cast<double>(a.normal.y),
                     static_cast<double>(a.normal.z), static_cast<unsigned>(a.up));
    }
    if (d.route_has_start || d.sector_count || d.gate_count) {
        std::fprintf(f, "route {\n");
        if (d.route_has_start)
            std::fprintf(f, "  start (%g, %g, %g) heading %g\n",
                         static_cast<double>(d.route_start.x),
                         static_cast<double>(d.route_start.y),
                         static_cast<double>(d.route_start.z),
                         static_cast<double>(d.route_heading));
        for (u32 i = 0; i < d.sector_count; ++i) {
            const LocSector& s = d.sectors[i];
            std::fprintf(f, "  sector \"%s\" { from %g to %g style %s palette %d }\n",
                         s.name, static_cast<double>(s.from), static_cast<double>(s.to),
                         s.style, static_cast<int>(s.palette));
        }
        for (u32 i = 0; i < d.gate_count; ++i) {
            const LocGate& g = d.gates[i];
            std::fprintf(f, "  gate %s { at %g height %g size %g %g angle %g anchor %s }\n",
                         g.type, static_cast<double>(g.at),
                         static_cast<double>(g.height),
                         static_cast<double>(g.size_w), static_cast<double>(g.size_h),
                         static_cast<double>(g.angle), g.anchor[0] ? g.anchor : "-");
        }
        std::fprintf(f, "}\n");
    }
    for (u32 i = 0; i < d.pin_count; ++i) {
        const LocPin& p = d.pins[i];
        std::fprintf(f, "pin %s (%g, %g, %g)\n", p.name,
                     static_cast<double>(p.pos.x), static_cast<double>(p.pos.y),
                     static_cast<double>(p.pos.z));
    }
    std::fprintf(f, "constraints { corridor_clear %g gate_clear %g max_verts %u "
                    "max_gates %u min_gate_spacing %g max_turn_deg %g climb_max_deg %g }\n",
                 static_cast<double>(d.corridor_clear),
                 static_cast<double>(d.gate_clear),
                 static_cast<unsigned>(d.max_verts),
                 static_cast<unsigned>(d.max_gates),
                 static_cast<double>(d.min_gate_spacing),
                 static_cast<double>(d.max_turn_deg),
                 static_cast<double>(d.climb_max_deg));
    std::fprintf(f, "hash 0x%016llX\n",
                 static_cast<unsigned long long>(loc_hash(d)));
    const bool ok = std::fclose(f) == 0;
    if (!ok) std::fprintf(stderr, "%s: ошибка записи\n", path);
    return ok;
}

} // namespace fs
