// [1] Макро-грамматика трассы (A3-16, ТЗ §6.7.2).
//
// seed ──► грамматика секторов (start, sweeper, chicane, elevation)
//      ──► контрольные точки в полярных координатах (угол строго растёт)
//      ──► замкнутый сплайн Catmull-Rom (центростремительный)
//      ──► проверка простоты (монотонность угла + мин. зазор) с затуханием
//      ──► равномерная arc-length таблица
//      ──► ворота вдоль сплайна, спавн, секторы, арена.
//
// Кривая строится как r(θ) с монотонным θ: такая кривая звездообразна
// относительно центра арены и потому не имеет самопересечений. Проверка
// минимальной дистанции между несоседними участками страхует от выбросов
// Catmull-Rom; при провале амплитуды детерминированно затухают вплоть до
// окружности.
#include "world/track.h"
#include "world/world_gen.h"
#include "world/world_detmath.h"
#include "world/terrain.h"
#include "core/math.h"
#include "core/rng.h"
#include "core/constants.h"
#include <cmath>

namespace fs {

namespace {

// ── Параметры грамматики ──────────────────────────────────────────────
constexpr f32 LAYOUT_ARENA_R  = 70.0f;  // WORLD_ARENA_R (ТЗ §6.7.2)
constexpr f32 LAYOUT_BASE_R   = 48.0f;  // базовый радиус кольца
constexpr f32 LAYOUT_MIN_R    = 24.0f;  // защита от вырождения
constexpr f32 LAYOUT_MAX_R    = 66.0f;  // ≤ арена − 4 м
constexpr u32 LAYOUT_CTRL_PER_SECTOR = 8;
constexpr u32 LAYOUT_CTRL_MAX = SECTOR_COUNT * LAYOUT_CTRL_PER_SECTOR;
constexpr u32 LAYOUT_SUBDIV   = 32;     // сегментов Catmull-Rom на точку
constexpr u32 LAYOUT_SAMPLES  = LAYOUT_CTRL_MAX * LAYOUT_SUBDIV;
constexpr u32 LAYOUT_TABLE_N = 1024;    // равномерная arc-length таблица
constexpr u32 LAYOUT_ATTEMPTS = 4;      // попытки с затуханием амплитуд
constexpr f32 LAYOUT_CLEARANCE = 5.0f;  // мин. зазор между несоседними участками, м
constexpr f32 LAYOUT_MIN_SEP = 10.0f;   // «несоседние» по длине дуги, м

// Клиренс спавна над поверхностью, м (A3-16f). Нижняя точка корпуса дрона —
// центральная сфера DRONE_SPHERE_R = 0.03 м под центром (лучевые сферы
// ARM_SPHERE_R = 0.022 м, камера 0.018 м на +0.015 м), поэтому 0.5 м дают
// ≥ 0.47 м посадочного запаса и совпадают с нижней границей зажима высоты
// спавна в sim/loop.cpp (ground + 0.5 м).
constexpr f32 LAYOUT_SPAWN_CLEARANCE = 0.5f;

// Роли секторов: порядок совпадает с Track::sector[].
enum SectorRole { SEC_START = 0, SEC_SWEEPER = 1, SEC_CHICANE = 2, SEC_ELEVATION = 3 };

// Полуширина коридора по сектору, м: узкий в шиканах, широкий на старте.
f32 sector_corridor(u32 role) {
    switch (role) {
        case SEC_START:     return 3.0f;
        case SEC_SWEEPER:   return 2.6f;
        case SEC_CHICANE:   return 1.6f;
        case SEC_ELEVATION: return 2.2f;
        default:            return 2.0f;
    }
}

// ── Кэш последней построенной трассы ─────────────────────────────────
// Единый экземпляр на процесс: мир генерируется один раз на старте из
// одного потока. Другие слои читают его через track_layout_at().
struct LayoutCache {
    bool valid;
    f32 length;
    Vec3 pos[LAYOUT_TABLE_N];
    Vec3 tan[LAYOUT_TABLE_N];
};
LayoutCache g_layout = {false, 0.0f, {}, {}};

struct Grammar {
    f32 span[SECTOR_COUNT];  // угловой размер сектора, сумма = 2π
    f32 start_angle;
    f32 carrier_amp;         // общая волна радиуса (целое число периодов)
    u32 carrier_k;
    f32 carrier_phase;
    f32 sweeper_amp;
    f32 chicane_amp;
    f32 elev_amp;
    f32 z_amp;               // волна высоты вдоль трассы
    u32 z_k;
    f32 z_phase;
};

struct PathBuild {
    Vec3 p[LAYOUT_SAMPLES];
    Vec3 tan[LAYOUT_SAMPLES];
    f32 s[LAYOUT_SAMPLES];      // длина дуги от начала
    f32 angle[LAYOUT_SAMPLES];  // раскрученный полярный угол
    f32 length;                // полная длина с замыкающим сегментом
};

struct SectorRange {
    f32 t0, t1;
};

Vec3 v3_lerp(Vec3 a, Vec3 b, f32 t) { return v3_add(a, v3_scale(v3_sub(b, a), t)); }

u32 sector_of_t(f32 t, const SectorRange* ranges) {
    for (u32 i = 0; i < SECTOR_COUNT; ++i)
        if (t >= ranges[i].t0 && t < ranges[i].t1) return i;
    return SECTOR_COUNT - 1;
}

// ── Кватернионы из ортонормированного базиса ──────────────────────────
// Колонки матрицы поворота x,y,z → кватернион (метод Шеппарда).
Quat quat_from_basis(Vec3 x, Vec3 y, Vec3 z) {
    const f32 m00 = x.x, m01 = y.x, m02 = z.x;
    const f32 m10 = x.y, m11 = y.y, m12 = z.y;
    const f32 m20 = x.z, m21 = y.z, m22 = z.z;
    const f32 tr = m00 + m11 + m22;
    Quat q = {1.0f, 0.0f, 0.0f, 0.0f};
    if (tr > 0.0f) {
        const f32 s = sqrtf(tr + 1.0f) * 2.0f;
        q = {0.25f * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s};
    } else if (m00 > m11 && m00 > m22) {
        const f32 s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q = {(m21 - m12) / s, 0.25f * s, (m01 + m10) / s, (m02 + m20) / s};
    } else if (m11 > m22) {
        const f32 s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q = {(m02 - m20) / s, (m01 + m10) / s, 0.25f * s, (m12 + m21) / s};
    } else {
        const f32 s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25f * s};
    }
    return q_norm(q);
}

// Ворота: локальные оси X = ширина, Y = направление полёта (нормаль
// плоскости ворот), Z = вверх. Совпадает с текущим рендером scene.cpp
// (стойки по ±X, перекладина по +Z).
Quat gate_quat(Vec3 f) {
    const Vec3 up = {0.0f, 0.0f, 1.0f};
    Vec3 x = v3_cross(f, up);
    if (v3_len2(x) < 1e-8f) x = Vec3{1.0f, 0.0f, 0.0f};
    x = v3_norm(x);
    const Vec3 z = v3_norm(v3_cross(x, f));
    return quat_from_basis(x, f, z);
}

// Спавн дрона: локальный +X (вперёд по scene.cpp) = направление трассы.
Quat spawn_quat(Vec3 f) {
    const Vec3 up = {0.0f, 0.0f, 1.0f};
    Vec3 y = v3_cross(up, f);
    if (v3_len2(y) < 1e-8f) y = Vec3{0.0f, 1.0f, 0.0f};
    y = v3_norm(y);
    const Vec3 z = v3_norm(v3_cross(f, y));
    return quat_from_basis(f, y, z);
}

// ── Грамматика ───────────────────────────────────────────────────────
void grammar_init(Rng32& rng, Grammar& g) {
    g.start_angle = rng.range(0.0f, 2.0f * PI);
    f32 sum = 0.0f;
    for (u32 i = 0; i < SECTOR_COUNT; ++i) {
        g.span[i] = PI * 0.5f + rng.range(-0.12f, 0.12f);
        sum += g.span[i];
    }
    const f32 k = (2.0f * PI) / sum;
    for (u32 i = 0; i < SECTOR_COUNT; ++i) g.span[i] *= k;

    g.carrier_amp = rng.range(4.5f, 6.0f);
    g.carrier_k = static_cast<u32>(rng.range_i(4, 6));
    g.carrier_phase = rng.range(0.0f, 2.0f * PI);
    g.sweeper_amp = rng.range(6.0f, 8.0f);
    g.chicane_amp = rng.range(2.5f, 3.5f);
    g.elev_amp = rng.range(4.5f, 6.0f);
    g.z_amp = rng.range(0.6f, 1.0f);
    g.z_k = static_cast<u32>(rng.range_i(2, 3));
    g.z_phase = rng.range(0.0f, 2.0f * PI);
}

// Радиальное смещение сектора: 0 на границах (непрерывность стыков).
f32 sector_radial(u32 role, f32 u, const Grammar& g) {
    // A3-21: детерминированные sin/cos вместо libm (бит-в-бит Win/Linux/WASM).
    const f32 bump = det_sin(PI * u);
    switch (role) {
        case SEC_START:     return -2.5f * bump;
        case SEC_SWEEPER:   return g.sweeper_amp * bump;
        case SEC_CHICANE:   return g.chicane_amp * det_sin(6.0f * PI * u);  // 3 S-поворота
        case SEC_ELEVATION: return 2.0f * det_sin(2.0f * PI * u);
        default:            return 0.0f;
    }
}

// Высотное смещение сектора: 0 на границах.
f32 sector_height(u32 role, f32 u, const Grammar& g) {
    const f32 bump = det_sin(PI * u);
    switch (role) {
        case SEC_START:     return -0.3f * bump;
        case SEC_SWEEPER:   return 0.5f * bump;
        case SEC_CHICANE:   return 0.6f * det_sin(4.0f * PI * u);
        case SEC_ELEVATION: return g.elev_amp * bump;
        default:            return 0.0f;
    }
}

u32 build_control_points(const Grammar& g, f32 amp_scale, Vec3* pts) {
    u32 n = 0;
    f32 angle = g.start_angle;
    for (u32 sec = 0; sec < SECTOR_COUNT; ++sec) {
        for (u32 j = 0; j < LAYOUT_CTRL_PER_SECTOR; ++j) {
            const f32 u = static_cast<f32>(j) / static_cast<f32>(LAYOUT_CTRL_PER_SECTOR);
            const f32 theta = angle + g.span[sec] * u;
            const f32 carrier =
                g.carrier_amp * det_sin(static_cast<f32>(g.carrier_k) * theta + g.carrier_phase);
            f32 r = LAYOUT_BASE_R + amp_scale * (carrier + sector_radial(sec, u, g));
            r = clampf(r, LAYOUT_MIN_R, LAYOUT_MAX_R);
            f32 z = 1.4f + g.z_amp * det_sin(static_cast<f32>(g.z_k) * theta + g.z_phase)
                    + amp_scale * sector_height(sec, u, g);
            if (z < 0.5f) z = 0.5f;
            f32 st, ct;
            det_sincos(theta, st, ct);
            pts[n++] = Vec3{r * ct, r * st, z};
        }
        angle += g.span[sec];
    }
    return n;
}

// ── Замкнутый центростремительный Catmull-Rom ─────────────────────────
Vec3 catmull_rom(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, f32 u) {
    const f32 t0 = 0.0f;
    const f32 t1 = t0 + sqrtf(v3_len(v3_sub(p1, p0))) + 1e-4f;
    const f32 t2 = t1 + sqrtf(v3_len(v3_sub(p2, p1))) + 1e-4f;
    const f32 t3 = t2 + sqrtf(v3_len(v3_sub(p3, p2))) + 1e-4f;
    const f32 t = t1 + (t2 - t1) * u;
    const Vec3 a1 = v3_lerp(p0, p1, (t - t0) / (t1 - t0));
    const Vec3 a2 = v3_lerp(p1, p2, (t - t1) / (t2 - t1));
    const Vec3 a3 = v3_lerp(p2, p3, (t - t2) / (t3 - t2));
    const Vec3 b1 = v3_lerp(a1, a2, (t - t0) / (t2 - t0));
    const Vec3 b2 = v3_lerp(a2, a3, (t - t1) / (t3 - t1));
    return v3_lerp(b1, b2, (t - t1) / (t2 - t1));
}

bool build_samples(const Vec3* pts, u32 n, PathBuild& out) {
    u32 k = 0;
    for (u32 i = 0; i < n; ++i) {
        const Vec3 p0 = pts[(i + n - 1) % n];
        const Vec3 p1 = pts[i];
        const Vec3 p2 = pts[(i + 1) % n];
        const Vec3 p3 = pts[(i + 2) % n];
        for (u32 j = 0; j < LAYOUT_SUBDIV; ++j) {
            out.p[k] = catmull_rom(p0, p1, p2, p3,
                                  static_cast<f32>(j) / static_cast<f32>(LAYOUT_SUBDIV));
            ++k;
        }
    }
    if (k != LAYOUT_SAMPLES) return false;

    // Длина дуги по сегментам (последний сегмент замыкает кольцо).
    out.s[0] = 0.0f;
    for (u32 i = 1; i < LAYOUT_SAMPLES; ++i)
        out.s[i] = out.s[i - 1] + v3_len(v3_sub(out.p[i], out.p[i - 1]));
    out.length = out.s[LAYOUT_SAMPLES - 1] +
                 v3_len(v3_sub(out.p[0], out.p[LAYOUT_SAMPLES - 1]));

    // Центральные разности для тангенсов.
    for (u32 i = 0; i < LAYOUT_SAMPLES; ++i) {
        const Vec3 a = out.p[(i + LAYOUT_SAMPLES - 1) % LAYOUT_SAMPLES];
        const Vec3 b = out.p[(i + 1) % LAYOUT_SAMPLES];
        out.tan[i] = v3_norm(v3_sub(b, a));
    }

    // Раскрученный полярный угол.
    f32 prev = det_atan2(out.p[0].y, out.p[0].x);
    out.angle[0] = prev;
    for (u32 i = 1; i < LAYOUT_SAMPLES; ++i) {
        const f32 a = det_atan2(out.p[i].y, out.p[i].x);
        f32 d = a - prev;
        while (d > PI) d -= 2.0f * PI;
        while (d <= -PI) d += 2.0f * PI;
        out.angle[i] = out.angle[i - 1] + d;
        prev = a;
    }
    return out.length > 1.0f;
}

// Простота и достижимость: угол строго растёт (звездообразность), зазор
// между несоседними участками не меньше LAYOUT_CLEARANCE.
bool validate_layout(const PathBuild& pb) {
    for (u32 i = 1; i < LAYOUT_SAMPLES; ++i)
        if (pb.angle[i] - pb.angle[i - 1] <= 0.0f) return false;

    for (u32 i = 0; i < LAYOUT_SAMPLES; ++i) {
        const Vec3 p = pb.p[i];
        if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))) return false;
        if (p.z < 0.0f) return false;
        if (sqrtf(p.x * p.x + p.y * p.y) > LAYOUT_MAX_R + 1.0f) return false;
    }

    const f32 clear2 = LAYOUT_CLEARANCE * LAYOUT_CLEARANCE;
    for (u32 i = 0; i < LAYOUT_SAMPLES; i += 2) {
        for (u32 j = i + 1; j < LAYOUT_SAMPLES; ++j) {
            f32 sep = pb.s[j] - pb.s[i];
            if (sep > pb.length - sep) sep = pb.length - sep;
            if (sep < LAYOUT_MIN_SEP) continue;
            if (v3_len2(v3_sub(pb.p[i], pb.p[j])) < clear2) return false;
        }
    }
    return true;
}

// ── Секторы ──────────────────────────────────────────────────────────
SectorRange g_ranges[SECTOR_COUNT] = {{0.0f, 0.25f}, {0.25f, 0.5f},
                                      {0.5f, 0.75f}, {0.75f, 1.0f}};

// Угловые границы секторов → доли длины дуги (угол монотонен).
void build_sector_ranges(const Grammar& g, const PathBuild& pb) {
    f32 cum = 0.0f;
    u32 seg = 0;
    g_ranges[0].t0 = 0.0f;
    for (u32 sec = 1; sec < SECTOR_COUNT; ++sec) {
        cum += g.span[sec - 1];
        f32 target = g.start_angle + cum;
        while (target < pb.angle[0]) target += 2.0f * PI;
        while (target > pb.angle[0] + 2.0f * PI) target -= 2.0f * PI;
        while (seg + 1 < LAYOUT_SAMPLES - 1 && pb.angle[seg + 1] < target) ++seg;
        const f32 d = pb.angle[seg + 1] - pb.angle[seg];
        const f32 f = d > 1e-6f ? (target - pb.angle[seg]) / d : 0.0f;
        const f32 arc = pb.s[seg] + f * (pb.s[seg + 1] - pb.s[seg]);
        const f32 t = clampf(arc / pb.length, 0.0f, 1.0f);
        g_ranges[sec - 1].t1 = t;
        g_ranges[sec].t0 = t;
    }
    g_ranges[SECTOR_COUNT - 1].t1 = 1.0f;
}

bool build_layout(Rng32& rng, PathBuild& pb) {
    Grammar g;
    grammar_init(rng, g);
    static const f32 scales[LAYOUT_ATTEMPTS] = {1.0f, 0.7f, 0.45f, 0.0f};
    Vec3 pts[LAYOUT_CTRL_MAX];
    for (u32 attempt = 0; attempt < LAYOUT_ATTEMPTS; ++attempt) {
        const u32 n = build_control_points(g, scales[attempt], pts);
        if (build_samples(pts, n, pb) && validate_layout(pb)) {
            build_sector_ranges(g, pb);
            return true;
        }
    }
    return false;
}

// ── Arc-length таблица ───────────────────────────────────────────────
void build_table(const PathBuild& pb) {
    g_layout.length = pb.length;
    u32 k = 0;
    for (u32 j = 0; j < LAYOUT_TABLE_N; ++j) {
        const f32 target = pb.length * static_cast<f32>(j) / static_cast<f32>(LAYOUT_TABLE_N);
        while (k + 1 < LAYOUT_SAMPLES - 1 && pb.s[k + 1] < target) ++k;
        const f32 d = pb.s[k + 1] - pb.s[k];
        const f32 f = d > 1e-6f ? (target - pb.s[k]) / d : 0.0f;
        g_layout.pos[j] = v3_lerp(pb.p[k], pb.p[k + 1], f);
        g_layout.tan[j] = v3_norm(v3_lerp(pb.tan[k], pb.tan[k + 1], f));
    }
    g_layout.valid = true;
}

bool layout_lookup(f32 t, Vec3& pos, Vec3& tan) {
    if (!g_layout.valid) return false;
    const f32 u = t - floorf(t);
    const f32 x = u * static_cast<f32>(LAYOUT_TABLE_N);
    u32 i = static_cast<u32>(x);
    if (i >= LAYOUT_TABLE_N) i = LAYOUT_TABLE_N - 1;
    const f32 f = x - static_cast<f32>(i);
    const u32 j = (i + 1) % LAYOUT_TABLE_N;
    pos = v3_lerp(g_layout.pos[i], g_layout.pos[j], f);
    tan = v3_norm(v3_lerp(g_layout.tan[i], g_layout.tan[j], f));
    return true;
}

// ── Секторы и ворота ─────────────────────────────────────────────────
void fill_sectors(const PathBuild& pb, Track& track, Rng32& rng) {
    static const u8 density[SECTOR_COUNT] = {90, 140, 210, 170};
    for (u32 sec = 0; sec < SECTOR_COUNT; ++sec) {
        const SectorRange& range = g_ranges[sec];
        // Центр влияния — средневзвешенный по длине дуги центр сектора.
        Vec3 sum = {0.0f, 0.0f, 0.0f};
        f32 weight = 0.0f;
        for (u32 i = 0; i < LAYOUT_SAMPLES; ++i) {
            const f32 t = pb.s[i] / pb.length;
            if (t < range.t0 || t >= range.t1) continue;
            const u32 j = (i + 1) % LAYOUT_SAMPLES;
            const f32 d = i + 1 < LAYOUT_SAMPLES ? pb.s[i + 1] - pb.s[i]
                                                : pb.length - pb.s[i];
            const Vec3 mid = v3_lerp(pb.p[i], pb.p[j], 0.5f);
            sum = v3_add(sum, v3_scale(mid, d));
            weight += d;
        }
        const Vec3 center = weight > 1e-6f ? v3_scale(sum, 1.0f / weight) : Vec3{0, 0, 0};
        f32 radius = 0.0f;
        for (u32 i = 0; i < LAYOUT_SAMPLES; ++i) {
            const f32 t = pb.s[i] / pb.length;
            if (t < range.t0 || t >= range.t1) continue;
            const f32 d2 = v3_len2(v3_sub(pb.p[i], center));
            if (d2 > radius) radius = d2;
        }
        radius = sqrtf(radius);
        Sector& s = track.sector[sec];
        s.center = center;
        s.radius = radius < 8.0f ? 8.0f : radius;
        s.palette = static_cast<u8>(sec);
        const i32 d = static_cast<i32>(density[sec]) + rng.range_i(-15, 15);
        s.density = static_cast<u8>(d < 0 ? 0 : (d > 255 ? 255 : d));
        s.style = static_cast<u16>(sec);
    }
    track.sector_count = SECTOR_COUNT;
}

void fill_gates(Track& track, Rng32& rng) {
    // Профиль высоты ворот над гоночной линией по сектору, м (§2.6: 1..6).
    static const f32 h_min[SECTOR_COUNT] = {1.2f, 1.2f, 1.0f, 2.0f};
    static const f32 h_max[SECTOR_COUNT] = {2.2f, 2.6f, 1.8f, 4.0f};

    for (u32 i = 0; i < GATE_COUNT; ++i) {
        const f32 t = (static_cast<f32>(i) + 0.5f) / static_cast<f32>(GATE_COUNT);
        Vec3 pos, tan;
        layout_lookup(t, pos, tan);
        const u32 sec = sector_of_t(t, g_ranges);
        const f32 corridor = sector_corridor(sec);

        Gate& gate = track.gate[i];
        gate.p = pos;
        const Vec3 up = {0.0f, 0.0f, 1.0f};
        Vec3 right = v3_cross(tan, up);
        right = v3_len2(right) > 1e-8f ? v3_norm(right) : Vec3{1.0f, 0.0f, 0.0f};
        gate.p = v3_add(gate.p, v3_scale(right, rng.range(-1.0f, 1.0f) * corridor * 0.6f));
        gate.p.z += rng.range(h_min[sec], h_max[sec]);
        gate.q = gate_quat(tan);
        gate.type = static_cast<u16>(sec);   // архетип ворот задаёт сектор
        gate.flags = 0;
    }
    track.gate_count = GATE_COUNT;
}

// ── A3-42: активный маршрут Open Space ────────────────────────────────
//
// Маршрут строится по тем же gate[100], что и бюджет мира: новые ворота не
// добавляются, геометрия существующих не меняется (golden-хэши A3-20/A3-21
// стабильны). Маршрут выбирает 24–36 ворот в порядке облёта и размечает вид
// элемента по секторам грамматики (старт/флаги/flow/tech/dive).
//
// Шаг обхода адаптивный: от ворот к воротам ищется достижимый пропуск
// (поворот ≤ ROUTE_TURN_MAX_DEG), который минимизирует набор высоты и
// отклонение от целевого шага. В шиканах ворота идут подряд, на прямых
// пропускаются; поэтому максимум поворота держится в пределах лимита, а
// число ворот получается само из кривизны кольца (320–355 м → 24–36).

constexpr u32 ROUTE_STEP_MAX = 5;            // макс. пропуск ворот за шаг
constexpr u32 ROUTE_SEED_SALT = 0xA3A34242u;  // отдельный substream маршрута
constexpr f32 ROUTE_GATE_CLEAR = 0.30f;       // мин. зазор центра ворот над землёй, м
constexpr f32 ROUTE_DIVE_CLEAR = 0.50f;       // мин. клиренс сегмента dive, м

// Поворот между плоскостями ворот: угол между нормалями полёта (локальный +Y).
// det_atan2 вместо acosf: бит-в-бит одинаково на Win/Linux/WASM (A3-21).
f32 route_turn_deg(const Track& track, u32 a, u32 b) {
    const Vec3 fa = q_rotate(track.gate[a].q, Vec3{0.0f, 1.0f, 0.0f});
    const Vec3 fb = q_rotate(track.gate[b].q, Vec3{0.0f, 1.0f, 0.0f});
    return det_atan2(v3_len(v3_cross(fa, fb)), v3_dot(fa, fb)) * RAD2DEG;
}

// Угол набора высоты между центрами ворот (0 = ровно, 90 = стена).
f32 route_climb_deg(const Track& track, u32 a, u32 b) {
    const Vec3 d = v3_sub(track.gate[b].p, track.gate[a].p);
    return det_atan2(std::fabs(d.z), sqrtf(d.x * d.x + d.y * d.y)) * RAD2DEG;
}

// Следующий ворот: среди достижимых по повороту (≤ ROUTE_TURN_MAX_DEG)
// минимизируем набор высоты; k = 1 допустим всегда (соседние ворота сплайна
// гладкие), поэтому возвращается валидный шаг.
u32 route_pick_next(const Track& track, u32 from, u32 target_step) {
    u32 best_k = 1;
    f32 best = 1e30f;
    for (u32 k = 1; k <= ROUTE_STEP_MAX && from + k < GATE_COUNT; ++k) {
        if (route_turn_deg(track, from, from + k) > ROUTE_TURN_MAX_DEG) continue;
        const f32 climb = route_climb_deg(track, from, from + k);
        // Малый штраф за отклонение от целевого шага: ритм трассы ровнее,
        // но приоритет у набора высоты и достижимости.
        const f32 dev = std::fabs(static_cast<f32>(k) - static_cast<f32>(target_step));
        const f32 cost = climb + 0.1f * dev;
        if (cost < best) { best = cost; best_k = k; }
    }
    return best_k;
}

f32 route_measure_length(const Track& track) {
    const u32 n = track.route_count <= ROUTE_MAX ? track.route_count : ROUTE_MAX;
    f32 len = 0.0f;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = track.route[i];
        const u32 b = track.route[(i + 1) % n];
        len += v3_len(v3_sub(track.gate[b].p, track.gate[a].p));
    }
    return len;
}

// FNV-1a по элементам маршрута: стабильный отпечаток без padding.
// Побайтовый проход (стандарт FNV-1a) повторяется независимо в тесте.
u32 route_hash_u32(u32 h, u32 v) {
    for (u32 i = 0; i < 4; ++i) h = (h ^ ((v >> (i * 8u)) & 0xFFu)) * 16777619u;
    return h;
}

u32 route_hash_of(const Track& track) {
    const u32 n = track.route_count <= ROUTE_MAX ? track.route_count : ROUTE_MAX;
    u32 h = 2166136261u;
    h = route_hash_u32(h, track.route_count);
    for (u32 i = 0; i < n; ++i) {
        h = route_hash_u32(h, static_cast<u32>(track.route[i]));
        h = route_hash_u32(h, static_cast<u32>(track.route_kind[i]));
    }
    return h;
}

// Вид элемента по сектору: старт → флаги → flow в sweepers, tech в шиканах,
// dive на самом высоком сбросе высотного сектора (замыкание тоже учитывается).
void fill_route_kinds(Track& track) {
    u32 dive = ROUTE_MAX;
    f32 dive_drop = -1e30f;
    for (u32 i = 0; i < track.route_count; ++i) {
        const u32 g = track.route[i];
        const f32 t = (static_cast<f32>(g) + 0.5f) / static_cast<f32>(GATE_COUNT);
        const u32 sec = sector_of_t(t, g_ranges);
        u8 kind = ROUTE_KIND_FLOW;
        if (i == 0) kind = ROUTE_KIND_START;
        else if (i <= 2) kind = ROUTE_KIND_FLAG;      // флаги на старте
        else if (sec == SEC_CHICANE) kind = ROUTE_KIND_TECH;
        track.route_kind[i] = kind;

        if (sec == SEC_ELEVATION) {
            const u32 next = track.route[(i + 1) % track.route_count];
            const f32 drop = track.gate[g].p.z - track.gate[next].p.z;
            if (drop > dive_drop) { dive_drop = drop; dive = i; }
        }
    }
    if (dive < track.route_count) track.route_kind[dive] = ROUTE_KIND_DIVE;
}

// Выбор активного маршрута из готового кольца ворот.
void fill_route(Track& track) {
    RouteProfile prof;
    route_profile(0, prof);   // текущий слой [1] строит Open Space
    Rng32 rng(world_mix_u32(track.seed ^ ROUTE_SEED_SALT));
    const u32 target = prof.gate_min + static_cast<u32>(
        rng.range_i(0, static_cast<i32>(prof.gate_max - prof.gate_min)));
    const u32 target_step = GATE_COUNT / target;   // 2..4

    track.route[0] = 0;      // стартовые ворота открывают круг
    track.route_count = 1;
    while (track.route_count < ROUTE_MAX) {
        const u32 last = track.route[track.route_count - 1];
        if (last + ROUTE_STEP_MAX >= GATE_COUNT) break;
        track.route[track.route_count++] =
            static_cast<u16>(last + route_pick_next(track, last, target_step));
    }
    // Замыкание последний → первый: если дуга слишком кривая, добавляем
    // ворота, пока поворот на замыкании не станет достижимым.
    while (track.route_count < ROUTE_MAX) {
        const u32 last = track.route[track.route_count - 1];
        if (route_turn_deg(track, last, track.route[0]) <= ROUTE_TURN_MAX_DEG) break;
        const u32 k = route_pick_next(track, last, 1);
        if (last + k >= GATE_COUNT) break;
        track.route[track.route_count++] = static_cast<u16>(last + k);
    }
    fill_route_kinds(track);
    track.route_length = route_measure_length(track);
    track.route_hash = route_hash_of(track);
}

} // namespace

// ── Публичный helper для слоёв [2]..[6] ──────────────────────────────
bool track_layout_at(f32 t, Vec3& pos, Vec3& tangent) { return layout_lookup(t, pos, tangent); }

f32 track_layout_length() { return g_layout.valid ? g_layout.length : 0.0f; }

// ── A3-42: профиль, имена и аудит маршрута ────────────────────────────
void route_profile(u32 archetype, RouteProfile& out) {
    out.gate_min = ROUTE_COUNT_MIN;
    out.gate_max = ROUTE_COUNT_MAX;
    out.length_min = ROUTE_LENGTH_MIN;
    out.length_max = ROUTE_LENGTH_MAX;
    out.turn_max_deg = ROUTE_TURN_MAX_DEG;
    out.climb_max_deg = ROUTE_CLIMB_MAX_DEG;
    switch (archetype) {
        case 1:   // garage (A3-46): world-locations §7.1
            out.gate_min = 20; out.gate_max = 30;
            out.length_min = 180.0f; out.length_max = 300.0f;
            out.turn_max_deg = 90.0f; out.climb_max_deg = 25.0f;
            break;
        case 2:   // stadium (A3-50)
            out.gate_min = 24; out.gate_max = 34;
            out.length_min = 250.0f; out.length_max = 400.0f;
            out.turn_max_deg = 90.0f; out.climb_max_deg = 35.0f;
            break;
        default:  // open
            break;
    }
}

const char* route_gate_kind_name(u8 kind) {
    switch (kind) {
        case ROUTE_KIND_START: return "start";
        case ROUTE_KIND_FLAG:  return "flag";
        case ROUTE_KIND_FLOW:  return "flow";
        case ROUTE_KIND_TECH:  return "tech";
        case ROUTE_KIND_DIVE:  return "dive";
        default:              return "?";
    }
}

bool track_route_audit(const Track& track, RouteAudit& out) {
    out = RouteAudit{};
    out.nearest_mesa_m = 1e9f;
    out.gates = track.route_count;
    const u32 n = track.route_count <= ROUTE_MAX ? track.route_count : ROUTE_MAX;
    out.length = route_measure_length(track);
    out.hash = route_hash_of(track);
    out.valid = track.route_count > 0 && track.route_count <= ROUTE_MAX &&
                track.route[0] == 0 && track.route_kind[0] == ROUTE_KIND_START;

    // Целостность: индексы в диапазоне, без дублей, виды из перечисления.
    bool indices_ok = true;
    bool seen[GATE_COUNT] = {};
    for (u32 i = 0; i < n; ++i) {
        const u32 g = track.route[i];
        if (g >= track.gate_count || g >= GATE_COUNT || seen[g]) indices_ok = false;
        else seen[g] = true;
        if (track.route_kind[i] >= ROUTE_KIND_COUNT) out.valid = false;
        if (track.route_kind[i] == ROUTE_KIND_FLAG) ++out.flags;
        if (track.route_kind[i] == ROUTE_KIND_DIVE) ++out.dive;
    }
    out.valid = out.valid && indices_ok;
    if (!indices_ok) return false;   // дальше нельзя индексировать gate[]

    // Достижимость по замкнутому маршруту: поворот и набор высоты.
    for (u32 i = 0; i < n; ++i) {
        const u32 a = track.route[i];
        const u32 b = track.route[(i + 1) % n];
        const f32 turn = route_turn_deg(track, a, b);
        const f32 climb = route_climb_deg(track, a, b);
        if (turn > out.max_turn_deg) out.max_turn_deg = turn;
        if (climb > out.max_climb_deg) out.max_climb_deg = climb;
        if (track.route_kind[i] == ROUTE_KIND_DIVE) {
            const f32 drop = track.gate[a].p.z - track.gate[b].p.z;
            if (drop > out.dive_drop_m) out.dive_drop_m = drop;
        }
    }

    // Посадка проверяется по террейну, только когда слой [2] уже отработал:
    // в слое [1] рельефа текущего мира ещё нет (порядок пайплайна §6.7).
    out.terrain = terrain_ready();
    if (!out.terrain || !out.valid) return out.valid;

    for (u32 i = 0; i < n; ++i) {
        const Vec3 p = track.gate[track.route[i]].p;
        if (world_slope_at(p.x, p.y) > ROUTE_SLOPE_MAX) ++out.in_slope;
        if (p.z < world_height_at(p.x, p.y) + ROUTE_GATE_CLEAR) ++out.below_ground;
    }

    // Dive: клиренс сегмента над рельефом и контекст мезы-обрыва.
    for (u32 i = 0; i < n; ++i) {
        if (track.route_kind[i] != ROUTE_KIND_DIVE) continue;
        const Vec3 a = track.gate[track.route[i]].p;
        const Vec3 b = track.gate[track.route[(i + 1) % n]].p;
        for (u32 k = 0; k <= 8; ++k) {
            const Vec3 p = v3_lerp(a, b, static_cast<f32>(k) / 8.0f);
            if (p.z < world_height_at(p.x, p.y) + ROUTE_DIVE_CLEAR) ++out.dive_blocked;
        }
        f32 nearest = 1e9f;
        for (u32 pi = 0; pi < terrain_platform_count(); ++pi) {
            TerrainPlatform pl;
            if (!terrain_platform(pi, pl)) continue;
            const f32 dx = pl.center.x - a.x, dy = pl.center.y - a.y;
            const f32 d = sqrtf(dx * dx + dy * dy);
            if (d < nearest) nearest = d;
        }
        if (nearest < out.nearest_mesa_m) out.nearest_mesa_m = nearest;
        if (nearest <= ROUTE_MESA_SIGHT_M) ++out.dive_from_mesa;
    }
    return out.valid;
}

// ── Слой [1]: макро-грамматика ────────────────────────────────────────
void world_gen_layout(WorldBuilder& b, Rng32& rng, Track& track) {
    (void)b;  // слой [1] не эмитит геометрию: только Track и layout-кэш
    g_layout.valid = false;

    static PathBuild pb;   // ~80 КБ: генерация одноразовая, из одного потока
    if (!build_layout(rng, pb)) return;

    build_table(pb);

    // Арена: максимальный вылет трассы + запас, вписана в WORLD_ARENA_R.
    f32 max_r = 0.0f;
    for (u32 i = 0; i < LAYOUT_SAMPLES; ++i) {
        const f32 r = sqrtf(pb.p[i].x * pb.p[i].x + pb.p[i].y * pb.p[i].y);
        if (r > max_r) max_r = r;
    }
    track.arena_radius = clampf(max_r + 6.0f, 40.0f, LAYOUT_ARENA_R);

    fill_sectors(pb, track, rng);
    fill_gates(track, rng);

    // A3-42: активный маршрут отбирается из готового кольца ворот. Свой
    // substream (track.seed), поэтому поток rng слоя не меняется и
    // существующие golden-хэши мира остаются стабильными.
    fill_route(track);

    // Старт: начало гоночной линии (t=0), +X дрона вдоль трассы.
    // Коридор трассы и стартовая площадка по контракту слоя [2] плоские
    // (z = 0), поэтому высота спавна = клиренс, а не z сплайна: секторная
    // волна высоты строится для ворот и рельефа и на землю под стартом не
    // переносится (A3-16f: спавн 2.49 → 0.5 м).
    Vec3 spawn, tan;
    layout_lookup(0.0f, spawn, tan);
    track.spawn = Vec3{spawn.x, spawn.y, LAYOUT_SPAWN_CLEARANCE};
    track.spawn_q = spawn_quat(tan);

    // Фаза сетки heightfield для [2]: своя у каждого seed.
    track.terrain_origin = rng.next_u32();
}

} // namespace fs
