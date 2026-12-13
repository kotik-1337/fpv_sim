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

// Число f32 в тексте DSL: 9 значащих цифр. Для binary32 этого достаточно,
// чтобы повторный разбор дал побитово то же значение (и тот же loc_hash).
void write_num(std::FILE* f, f32 v) {
    std::fprintf(f, "%.9g", static_cast<double>(v));
}

// Строка DSL в кавычках. Экранируются только кавычка и обратный слэш:
// лексер не закрывает строку на \" , а read_ident_text снимает экранирование.
// Переводы строк в именах невозможны: лексер не пускает '\n' в строку, а
// escape "\n" читается как пробел.
void write_str(std::FILE* f, const char* s) {
    std::fputc('"', f);
    for (u32 i = 0; s[i]; ++i) {
        const char c = s[i];
        if (c == '"' || c == '\\') std::fputc('\\', f);
        std::fputc(c, f);
    }
    std::fputc('"', f);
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

    // Формат: полный документ loc_dsl, который loc_parse принимает без
    // потерь: все хэшируемые поля пишутся явно, имена — в кавычках с
    // экранированием, числа f32 — с 9 значащими цифрами. Порядок секций
    // фиксирован, поэтому выгрузка детерминирована.
    std::fprintf(f, "# A4-18: нормализованное описание локации (loc_dsl).\n");
    std::fprintf(f, "# Повторный разбор даёт тот же loc_hash (round-trip).\n");
    std::fprintf(f, "location ");
    write_str(f, d.name);
    std::fprintf(f, " {\n");
    std::fprintf(f, "  schema %u\n", static_cast<unsigned>(d.schema));
    std::fprintf(f, "  seed 0x%08X\n", static_cast<unsigned>(d.seed));
    std::fprintf(f, "  archetype %s\n", loc_archetype_name(d.archetype));

    std::fprintf(f, "  terrain { mode %s cell ", loc_terrain_mode_name(d.terrain_mode));
    write_num(f, d.terrain_cell);
    std::fprintf(f, " height_max ");
    write_num(f, d.terrain_height_max);
    std::fprintf(f, " base ");
    write_num(f, d.terrain_base);
    std::fprintf(f, " corridor_flat_in ");
    write_num(f, d.corridor_flat_in);
    std::fprintf(f, " corridor_flat_out ");
    write_num(f, d.corridor_flat_out);
    std::fprintf(f, " floor_z ");
    write_num(f, d.floor_z);
    std::fprintf(f, " ceiling_z ");
    write_num(f, d.ceiling_z);
    std::fprintf(f, " }\n");

    std::fprintf(f, "  palette { ground %s rock %s track %s accent %s glow %s "
                    "sky %s foliage %s metal %s fog ",
                 c_ground, c_rock, c_track, c_accent, c_glow, c_sky,
                 c_foliage, c_metal);
    write_num(f, d.pal_fog);
    std::fprintf(f, " }\n");

    std::fprintf(f, "  lighting { mode %s key_dir ", loc_lighting_mode_name(d.light_mode));
    write_num(f, d.light_key_dir.x);
    std::fprintf(f, " ");
    write_num(f, d.light_key_dir.y);
    std::fprintf(f, " ");
    write_num(f, d.light_key_dir.z);
    std::fprintf(f, " key ");
    write_num(f, d.light_key);
    std::fprintf(f, " ambient ");
    write_num(f, d.light_ambient);
    std::fprintf(f, " fog_density ");
    write_num(f, d.light_fog_density);
    std::fprintf(f, " }\n");

    std::fprintf(f, "  kit ");
    write_str(f, d.kit);
    std::fprintf(f, "\n");

    for (u32 i = 0; i < d.zone_count; ++i) {
        const LocZone& z = d.zones[i];
        std::fprintf(f, "  zone ");
        write_str(f, z.name);
        std::fprintf(f, " { %s", zone_shape_name(z.shape));
        u32 n = 3;
        if (z.shape == LOC_ZONE_RECT) n = 4;
        else if (z.shape == LOC_ZONE_RING) n = 2;
        for (u32 k = 0; k < n; ++k) {
            std::fprintf(f, " ");
            write_num(f, z.p[k]);
        }
        std::fprintf(f, " floor ");
        write_num(f, z.floor);
        std::fprintf(f, " ceiling ");
        write_num(f, z.ceiling);
        std::fprintf(f, " overlap %u theme ", static_cast<unsigned>(z.overlap));
        write_str(f, z.theme);
        std::fprintf(f, " tag ");
        write_str(f, z.tag);
        std::fprintf(f, " }\n");
    }

    for (u32 i = 0; i < d.rule_count; ++i) {
        const LocRule& r = d.rules[i];
        std::fprintf(f, "  rule ");
        write_str(f, r.name);
        std::fprintf(f, " { kit ");
        write_str(f, r.kit);
        std::fprintf(f, " count %u place %s zone ", static_cast<unsigned>(r.count),
                     loc_place_name(r.place));
        write_str(f, r.zone);
        std::fprintf(f, " grid ");
        write_num(f, r.grid_dx);
        std::fprintf(f, " ");
        write_num(f, r.grid_dy);
        std::fprintf(f, " jitter ");
        write_num(f, r.jitter);
        std::fprintf(f, " scale_min ");
        write_num(f, r.scale_min);
        std::fprintf(f, " scale_max ");
        write_num(f, r.scale_max);
        std::fprintf(f, " material ");
        write_str(f, r.material);
        std::fprintf(f, " cluster ");
        write_num(f, r.cluster);
        std::fprintf(f, " clearance ");
        write_num(f, r.clearance);
        std::fprintf(f, " }\n");
    }

    for (u32 i = 0; i < d.anchor_count; ++i) {
        const LocAnchor& a = d.anchors[i];
        std::fprintf(f, "  anchor ");
        write_str(f, a.name);
        std::fprintf(f, " { pos ");
        write_num(f, a.pos.x);
        std::fprintf(f, " ");
        write_num(f, a.pos.y);
        std::fprintf(f, " ");
        write_num(f, a.pos.z);
        std::fprintf(f, " normal ");
        write_num(f, a.normal.x);
        std::fprintf(f, " ");
        write_num(f, a.normal.y);
        std::fprintf(f, " ");
        write_num(f, a.normal.z);
        std::fprintf(f, " up %u }\n", static_cast<unsigned>(a.up));
    }

    if (d.route_has_start || d.sector_count || d.gate_count) {
        std::fprintf(f, "  route {\n");
        if (d.route_has_start) {
            std::fprintf(f, "    start (");
            write_num(f, d.route_start.x);
            std::fprintf(f, ", ");
            write_num(f, d.route_start.y);
            std::fprintf(f, ", ");
            write_num(f, d.route_start.z);
            std::fprintf(f, ") heading ");
            write_num(f, d.route_heading);
            std::fprintf(f, "\n");
        }
        for (u32 i = 0; i < d.sector_count; ++i) {
            const LocSector& s = d.sectors[i];
            std::fprintf(f, "    sector ");
            write_str(f, s.name);
            std::fprintf(f, " { from ");
            write_num(f, s.from);
            std::fprintf(f, " to ");
            write_num(f, s.to);
            std::fprintf(f, " style ");
            write_str(f, s.style);
            std::fprintf(f, " palette %d }\n", static_cast<int>(s.palette));
        }
        for (u32 i = 0; i < d.gate_count; ++i) {
            const LocGate& g = d.gates[i];
            std::fprintf(f, "    gate ");
            write_str(f, g.type);
            std::fprintf(f, " { at ");
            write_num(f, g.at);
            std::fprintf(f, " height ");
            write_num(f, g.height);
            std::fprintf(f, " size ");
            write_num(f, g.size_w);
            std::fprintf(f, " ");
            write_num(f, g.size_h);
            std::fprintf(f, " angle ");
            write_num(f, g.angle);
            std::fprintf(f, " anchor ");
            write_str(f, g.anchor);
            std::fprintf(f, " }\n");
        }
        std::fprintf(f, "  }\n");
    }

    for (u32 i = 0; i < d.pin_count; ++i) {
        const LocPin& p = d.pins[i];
        std::fprintf(f, "  pin ");
        write_str(f, p.name);
        std::fprintf(f, " (");
        write_num(f, p.pos.x);
        std::fprintf(f, ", ");
        write_num(f, p.pos.y);
        std::fprintf(f, ", ");
        write_num(f, p.pos.z);
        std::fprintf(f, ")\n");
    }

    std::fprintf(f, "  constraints { corridor_clear ");
    write_num(f, d.corridor_clear);
    std::fprintf(f, " gate_clear ");
    write_num(f, d.gate_clear);
    std::fprintf(f, " max_verts %u max_gates %u min_gate_spacing ",
                 static_cast<unsigned>(d.max_verts),
                 static_cast<unsigned>(d.max_gates));
    write_num(f, d.min_gate_spacing);
    std::fprintf(f, " max_turn_deg ");
    write_num(f, d.max_turn_deg);
    std::fprintf(f, " climb_max_deg ");
    write_num(f, d.climb_max_deg);
    std::fprintf(f, " track_length ");
    write_num(f, d.track_length);
    std::fprintf(f, " }\n");
    std::fprintf(f, "}\n");
    // Хэш — только комментарий: 'hash' не ключ схемы, парсер его отверг бы.
    std::fprintf(f, "# hash 0x%016llX\n",
                 static_cast<unsigned long long>(loc_hash(d)));
    const bool ok = std::fclose(f) == 0;
    if (!ok) std::fprintf(stderr, "%s: ошибка записи\n", path);
    return ok;
}

} // namespace fs
