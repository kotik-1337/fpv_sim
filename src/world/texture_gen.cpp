#include "world/texture_gen.h"
#include "world/world_gen.h"   // контракт слоя [5]: world_gen_textures(Rng32&)
#include "core/math.h"
#include "core/timer.h"
#include <cmath>
#include <cstring>

namespace fs {

namespace {

// ── Геометрия атласа ──────────────────────────────────────────────────
constexpr u32 TILE      = TEX_TILE_SIZE;              // 256
constexpr u32 PAD       = TEX_PADDING;                // 4
constexpr u32 CONTENT   = TILE - 2 * PAD;             // 248
constexpr u32 ATLAS     = TEX_ATLAS_SIZE;             // 1024
constexpr u32 TILES_X   = ATLAS / TILE;               // 4
constexpr u32 MIP_LEVELS = TEX_MIP_LEVELS;            // 11 (1024 … 1)

static_assert(CONTENT == 248, "тайл: 256² минус padding 4 с двух сторон");
static_assert((ATLAS >> (MIP_LEVELS - 1)) == 1, "цепочка мипмапов должна дойти до 1×1");
static_assert((1u << (MIP_LEVELS - 1)) == ATLAS, "размер атласа должен быть степенью двойки");

constexpr u32 mip_dim(u32 level) { return ATLAS >> level; }
constexpr u32 mip_bytes(u32 level) { return mip_dim(level) * mip_dim(level) * 4u; }

// Смещение уровня в общем буфере: 0, 4 МБ, 4 МБ + 1 МБ, …
constexpr u32 mip_offset(u32 level) {
    u32 off = 0;
    for (u32 l = 0; l < level; ++l) off += mip_bytes(l);
    return off;
}
constexpr u32 ATLAS_TOTAL_BYTES = mip_offset(MIP_LEVELS);   // ≈ 5.33 MiB

// ── Память (обоснование в отчёте A3-18) ───────────────────────────────
// Уровень 0 + полная цепочка мипмапов: 5.33 MiB.
// Шумовые поля 248² общие для всех материалов: 2 × 246 КБ.
// Промежуточный тайл 248² и совместимый тайл земли 256²: 0.5 МБ.
u8  g_atlas[ATLAS_TOTAL_BYTES];
u8  g_ground_tile[TILE * TILE * 4];
// Шумовые поля, общие для всех материалов, упакованы попиксельно: [fbm, worley].
// 2 × 248² байт = 123 КБ: весь рабочий набор материалов помещается в L2.
u8  g_field[CONTENT * CONTENT * 2];
u32 g_content[CONTENT * CONTENT];   // упакованный RGBA8: запись u32, без aliasing-барьера
bool g_ready = false;
u64  g_last_gen_us = 0;

// ── Хэш и периодический шум ───────────────────────────────────────────
// Период шума в пикселях всегда 248 (CONTENT): паттерн бесшовно
// замыкается через рамку padding, а мипмапы не смешивают тайлы.
inline u32 hash_u32(u32 x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

inline u32 hash2(u32 x, u32 y) {
    return hash_u32(x * 0x9E3779B1u ^ hash_u32(y + 0x85EBCA77u));
}

inline f32 hash2f(u32 x, u32 y) {
    return static_cast<f32>(hash2(x, y) >> 8) * (1.0f / 16777216.0f);
}

// Периодический value noise: (x, y) в клетках, период cells по обеим осям.
// Координаты неотрицательны, поэтому floor = усечение (без вызова libm).
f32 pnoise(f32 x, f32 y, u32 cells) {
    const i32 ix = static_cast<i32>(x);
    const i32 iy = static_cast<i32>(y);
    const f32 fx = x - static_cast<f32>(ix);
    const f32 fy = y - static_cast<f32>(iy);
    const f32 sx = fx * fx * (3.0f - 2.0f * fx);
    const f32 sy = fy * fy * (3.0f - 2.0f * fy);
    const u32 x0 = static_cast<u32>(ix) % cells;
    const u32 y0 = static_cast<u32>(iy) % cells;
    const u32 x1 = (x0 + 1) % cells;
    const u32 y1 = (y0 + 1) % cells;
    const f32 a = hash2f(x0, y0), b = hash2f(x1, y0);
    const f32 c = hash2f(x0, y1), d = hash2f(x1, y1);
    return lerp(lerp(a, b, sx), lerp(c, d, sx), sy);
}

// Периодический fbm: u, v ∈ [0,1), base_cells клеток в базовой октаве.
f32 pfbm(f32 u, f32 v, u32 base_cells, u32 octaves) {
    f32 sum = 0.0f, amp = 0.5f, norm = 0.0f;
    u32 cells = base_cells;
    for (u32 o = 0; o < octaves; ++o) {
        sum += pnoise(u * static_cast<f32>(cells),
                      v * static_cast<f32>(cells), cells) * amp;
        norm += amp;
        cells <<= 1;
        amp *= 0.5f;
    }
    return sum / norm;
}

// Периодический Worley F1: расстояние до ближайшей точки в клетках, 0..1.
// Точки клеток предвычислены (fx/fy, размер cells²): в пиксельном цикле нет хэшей.
f32 pworley(f32 u, f32 v, u32 cells, const f32* fx, const f32* fy) {
    const f32 cx = u * static_cast<f32>(cells);
    const f32 cy = v * static_cast<f32>(cells);
    const i32 ix = static_cast<i32>(cx);   // u,v >= 0: усечение = floor
    const i32 iy = static_cast<i32>(cy);
    f32 best = 1e9f;
    for (i32 oy = -1; oy <= 1; ++oy) {
        for (i32 ox = -1; ox <= 1; ++ox) {
            const i32 gx = ix + ox;
            const i32 gy = iy + oy;
            const u32 wx = static_cast<u32>(gx) % cells;
            const u32 wy = static_cast<u32>(gy) % cells;
            // Позиция точки привязана к развёрнутой клетке, хэш — к свёрнутой:
            // на границе периода расстояние непрерывно.
            const u32 wi = wy * cells + wx;
            const f32 px = static_cast<f32>(gx) + fx[wi];
            const f32 py = static_cast<f32>(gy) + fy[wi];
            const f32 dx = px - cx, dy = py - cy;
            const f32 d = dx * dx + dy * dy;
            if (d < best) best = d;
        }
    }
    return clampf(std::sqrt(best), 0.0f, 1.0f);
}

// ── Поля 248² и их выборка с целочисленным сдвигом ────────────────────
// Данные общие (g_field), FieldView лишь задаёт сдвиг и частоту выборки.
struct FieldView {
    const u8* data;
    u32 ch;             // 0 = fbm, 1 = worley
    u16 col[CONTENT];
    u32 row[CONTENT];
    u16 col2[CONTENT];  // удвоенная частота (период 124 делит 248)
    u32 row2[CONTENT];
};

void field_view_init(FieldView& v, u32 ch, u32 ox, u32 oy) {
    v.data = g_field;
    v.ch = ch;
    for (u32 i = 0; i < CONTENT; ++i) {
        v.col[i]  = static_cast<u16>((i + ox) % CONTENT);
        v.row[i]  = ((i + oy) % CONTENT) * CONTENT;
        v.col2[i] = static_cast<u16>((2u * i + ox) % CONTENT);
        v.row2[i] = ((2u * i + oy) % CONTENT) * CONTENT;
    }
}

inline f32 field_at(const FieldView& f, u32 x, u32 y) {
    return static_cast<f32>(f.data[(f.row[y] + f.col[x]) * 2 + f.ch]) * (1.0f / 255.0f);
}
inline f32 field_at2(const FieldView& f, u32 x, u32 y) {
    return static_cast<f32>(f.data[(f.row2[y] + f.col2[x]) * 2 + f.ch]) * (1.0f / 255.0f);
}

void build_noise_fields(Rng32& rng) {
    const u32 fbm_cells    = 6u + (rng.next_u32() % 5u);   // 6..10
    const u32 worley_cells = 6u + (rng.next_u32() % 5u);   // 6..10
    // Точки Worley-клеток: предвычислены один раз на поле.
    f32 fx_tab[16 * 16], fy_tab[16 * 16];
    for (u32 cy = 0; cy < worley_cells; ++cy)
        for (u32 cx = 0; cx < worley_cells; ++cx) {
            fx_tab[cy * worley_cells + cx] = hash2f(cx, cy);
            fy_tab[cy * worley_cells + cx] = hash2f(cx + 7u, cy + 13u);
        }
    for (u32 y = 0; y < CONTENT; ++y) {
        for (u32 x = 0; x < CONTENT; ++x) {
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(CONTENT);
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(CONTENT);
            const u32 i = (y * CONTENT + x) * 2;
            g_field[i + 0] = static_cast<u8>(clampf(pfbm(u, v, fbm_cells, NOISE_OCTAVES), 0.0f, 1.0f) * 255.0f + 0.5f);
            g_field[i + 1] = static_cast<u8>(pworley(u, v, worley_cells, fx_tab, fy_tab) * 255.0f + 0.5f);
        }
    }
}

// ── Палитра материалов атласа ────────────────────────────────────────
// Нейтральные цвета: секторный оттенок накладывает 3b тинтом вершин
// (world_sector_palette / world_sector_tint), атлас общий для всех секторов.
const Vec3 C_GRASS     = {0.25f, 0.42f, 0.19f};
const Vec3 C_GRASS_DRY = {0.42f, 0.45f, 0.24f};
const Vec3 C_SAND      = {0.60f, 0.51f, 0.33f};   // A3-43: песчаные наносы
const Vec3 C_SANDSTONE = {0.56f, 0.42f, 0.27f};   // A3-43: пласты песчаника
const Vec3 C_DIRT      = {0.42f, 0.33f, 0.22f};
const Vec3 C_ROCK      = {0.47f, 0.45f, 0.41f};
const Vec3 C_ROCK_WARM = {0.52f, 0.44f, 0.33f};
const Vec3 C_CONCRETE  = {0.57f, 0.56f, 0.53f};
const Vec3 C_BRICK     = {0.56f, 0.29f, 0.21f};
const Vec3 C_METAL     = {0.55f, 0.58f, 0.62f};
const Vec3 C_ACCENT    = {0.93f, 0.73f, 0.15f};
const Vec3 C_FLAG      = {0.82f, 0.28f, 0.16f};
const Vec3 C_WOOD      = {0.44f, 0.31f, 0.18f};
const Vec3 C_LEAF      = {0.20f, 0.43f, 0.16f};
const Vec3 C_LEAF_DARK = {0.12f, 0.28f, 0.10f};
const Vec3 C_CARBON    = {0.13f, 0.14f, 0.16f};
const Vec3 C_DARK      = {0.15f, 0.15f, 0.16f};
const Vec3 C_WHITE     = {0.88f, 0.88f, 0.86f};
const Vec3 C_RUST      = {0.42f, 0.24f, 0.12f};

inline Vec3 mix3(Vec3 a, Vec3 b, f32 t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}
inline f32 fractf(f32 v) {
    // v >= 0 в материалах: дробная часть усечением, без вызова libm floorf.
    return v - static_cast<f32>(static_cast<u32>(v));
}
// Треугольная волна 0..1..0 с периодом 1.
inline f32 wave(f32 t) { return 1.0f - std::fabs(2.0f * fractf(t) - 1.0f); }

struct TileNoise {
    FieldView n1;   // fbm 1×
    FieldView n2;   // fbm 2×
    FieldView w1;   // worley 1×
    FieldView w2;   // worley 2×
    f32 jitter;     // [0,1) от rng: лёгкая вариация яркости тайла
};

// ── Материалы ────────────────────────────────────────────────────────
// Структура задаётся функцией материала, шум только модулирует (§6.7.6).
// Все аналитические периоды кратны 248/4 = 62 или 248/8 = 31, чтобы
// паттерн замыкался через padding без шва.

Vec3 mat_ground(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = v3_scale(C_GRASS, 0.70f + 0.45f * a + 0.20f * b);
    // сухие проплешины
    c = mix3(c, C_GRASS_DRY, clampf((w2 - 0.55f) * 1.6f, 0.0f, 0.45f));
    // A3-43: песчаные наносы Open Space (полупустыня): тёплые пятна поверх
    c = mix3(c, C_SAND, clampf((a - 0.55f) * 1.2f, 0.0f, 0.35f));
    // тёмные впадины
    if (w < 0.09f) c = v3_scale(c, 0.65f + 2.0f * w);
    // мелкие травинки
    const f32 blade = wave(static_cast<f32>(x * 3u + y) * (1.0f / 248.0f) + a * 3.0f);
    c = v3_mul_add(c, C_GRASS, 0.10f * blade * blade);
    return c;
}

Vec3 mat_ground_rock(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = v3_scale(C_ROCK, 0.62f + 0.50f * a);
    c = mix3(c, C_ROCK_WARM, 0.35f * b);
    // слоистые полосы
    c = v3_scale(c, 0.92f + 0.16f * wave(static_cast<f32>(y) * (4.0f / 248.0f) + a * 2.0f));
    // трещины
    if (w < 0.08f) c = v3_scale(c, 0.55f);
    // A3-43: галечник/осыпь — светлые камешки в низинах Worley
    if (w2 < 0.16f) c = mix3(c, C_SANDSTONE, 0.60f - 3.0f * w2);
    // наносная земля
    c = mix3(c, C_DIRT, clampf(0.35f - w2, 0.0f, 0.25f));
    return c;
}

Vec3 mat_track(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = v3_scale(C_DIRT, 0.72f + 0.35f * a);
    // колеи вдоль оси X
    c = v3_scale(c, 0.85f + 0.20f * wave(static_cast<f32>(y) * (2.0f / 248.0f)));
    // камешки
    if (w2 < 0.12f) c = mix3(c, C_ROCK, 0.8f - 6.0f * w2);
    // пыль
    c = mix3(c, C_CONCRETE, 0.12f * b);
    return c;
}

Vec3 mat_concrete(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    Vec3 c = v3_scale(C_CONCRETE, 0.78f + 0.28f * a);
    // заполнитель
    if (b > 0.63f) c = v3_scale(c, 1.10f);
    if (b < 0.34f) c = v3_scale(c, 0.90f);
    // поры и трещины
    if (w < 0.05f) c = v3_scale(c, 0.60f);
    // разводы грязи
    c = mix3(c, C_DARK, clampf((a - 0.72f) * 0.8f, 0.0f, 0.20f));
    return c;
}

Vec3 mat_brick(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    // Кладка: кирпич 31 × 15.5 px (периоды 31 и 31 делят 248).
    constexpr f32 BW = 31.0f, BH = 15.5f;
    const u32 row = static_cast<u32>(static_cast<f32>(y) / BH);   // y >= 0
    const f32 off = (row & 1u) ? BW * 0.5f : 0.0f;
    const f32 tx = static_cast<f32>(x) + off;
    const f32 bx = tx - static_cast<f32>(static_cast<u32>(tx / BW)) * BW;
    const f32 by = static_cast<f32>(y) - static_cast<f32>(static_cast<u32>(static_cast<f32>(y) / BH)) * BH;
    Vec3 c;
    if (bx < 2.2f || by < 1.8f) {
        // растворный шов
        c = v3_scale(C_CONCRETE, 0.72f + 0.15f * a);
    } else {
        const u32 id = hash2(row, static_cast<u32>(tx / BW));
        const f32 sh = 0.80f + 0.35f * (static_cast<f32>(id >> 8) * (1.0f / 16777216.0f));
        c = v3_scale(C_BRICK, sh);
        c = mix3(c, C_ROCK_WARM, 0.15f * a);
    }
    return c;
}

Vec3 mat_metal(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    Vec3 c = v3_scale(C_METAL, 0.52f + 0.30f * a + 0.25f * b);
    // царапины
    const f32 sc = wave((static_cast<f32>(x * 2u + y * 37u)) * (1.0f / 248.0f) + a * 4.0f);
    if (sc > 0.965f) c = v3_scale(c, 1.18f);
    // ржавые пятна
    c = mix3(c, C_RUST, clampf((0.14f - w) * 4.0f, 0.0f, 0.55f));
    // затенение панелей
    c = v3_scale(c, 0.90f + 0.15f * b);
    return c;
}

Vec3 mat_gate(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    Vec3 c = v3_scale(C_ACCENT, 0.82f + 0.22f * a);
    // панельные швы каждые 62 px
    if ((x % 62u) < 2u || (y % 62u) < 2u) c = v3_scale(c, 0.55f);
    // заклёпки на решётке 62
    {
        const f32 dx = static_cast<f32>(x % 62u) - 31.0f;
        const f32 dy = static_cast<f32>(y % 62u) - 31.0f;
        const f32 r2 = dx * dx + dy * dy;
        if (r2 < 9.0f) c = v3_scale(c, 1.30f - 0.03f * r2);
    }
    // потёртости до металла
    c = mix3(c, C_METAL, clampf((0.10f - w) * 5.0f, 0.0f, 0.50f));
    // грязь
    c = v3_scale(c, 0.90f + 0.10f * b);
    return c;
}

Vec3 mat_gate_flag(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    // тканевое переплетение
    const f32 weave = (((x & 1u) ^ (y & 1u)) != 0u) ? 0.05f : -0.03f;
    const f32 fold = wave(static_cast<f32>(x * 4u + y) * (1.0f / 248.0f) + a * 3.0f);
    Vec3 c = v3_scale(C_FLAG, 0.70f + 0.30f * a + weave + 0.15f * fold);
    // белая полоса (2 периода по Y)
    if (wave(static_cast<f32>(y) * (2.0f / 248.0f) + 0.25f) > 0.85f)
        c = mix3(c, C_WHITE, 0.65f);
    // тень складок
    c = v3_scale(c, 0.85f + 0.20f * b);
    return c;
}

Vec3 mat_tunnel(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    Vec3 c = v3_scale(C_CONCRETE, 0.45f + 0.25f * a);
    // арочный градиент
    const f32 arch = 1.0f - std::fabs(static_cast<f32>(y) * (2.0f / 248.0f) - 1.0f);
    c = v3_scale(c, 0.70f + 0.50f * arch);
    // потёки
    c = mix3(c, C_DARK, clampf((b - 0.60f) * 0.9f, 0.0f, 0.35f));
    // трещины
    if (w < 0.06f) c = v3_scale(c, 0.50f);
    // полоса разметки
    if (y > 118u && y < 130u) c = mix3(c, C_ACCENT, 0.35f);
    return c;
}

Vec3 mat_obstacle(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = v3_scale(C_METAL, 0.42f + 0.25f * a + 0.15f * b);
    // ржавчина
    c = mix3(c, C_RUST, clampf(0.50f - w * 1.5f, 0.0f, 0.70f));
    // потёртости
    if (w2 < 0.10f) c = v3_scale(c, 0.65f);
    // вертикальные разводы
    c = v3_scale(c, 0.90f + 0.20f * wave(static_cast<f32>(x * 5u) * (1.0f / 248.0f) + a * 6.0f));
    return c;
}

Vec3 mat_rock(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = v3_scale(C_ROCK, 0.60f + 0.45f * a);
    c = mix3(c, C_ROCK_WARM, 0.30f * b);
    // A3-43: слоистые напластования песчаника (меза/обрыв): чередование
    // светлых и тёмных пластов + тонкие слойки внутри.
    const f32 strata = wave(static_cast<f32>(y * 8u) * (1.0f / 248.0f) + a * 2.0f);
    c = mix3(c, C_SANDSTONE, 0.30f * strata);
    c = v3_scale(c, 0.88f + 0.20f * strata);
    // трещины
    if (w < 0.07f) c = v3_scale(c, 0.45f);
    if (w2 < 0.10f) c = v3_scale(c, 0.72f);
    // сухой лишайник (в Open Space меньше мха, чем в лесу)
    c = mix3(c, C_LEAF_DARK, clampf((b - 0.78f) * 1.6f, 0.0f, 0.18f));
    return c;
}

Vec3 mat_wood(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    // доски по 31 px (8 на тайл)
    constexpr f32 PW = 31.0f;
    const u32 pid = static_cast<u32>(static_cast<f32>(x) / PW);
    const f32 px = static_cast<f32>(x) - static_cast<f32>(pid) * PW;
    Vec3 c = v3_scale(C_WOOD, 0.72f + 0.30f * (static_cast<f32>(hash_u32(pid) >> 8) * (1.0f / 16777216.0f)));
    // волокна вдоль Y
    const f32 grain = wave(static_cast<f32>(x * 16u) * (1.0f / 248.0f) + a * 5.0f +
                           static_cast<f32>(y) * (1.0f / 248.0f));
    c = v3_scale(c, 0.80f + 0.35f * grain);
    // шов доски
    if (px < 1.5f) c = v3_scale(c, 0.45f);
    // сучки
    if (w < 0.06f) c = mix3(c, C_DARK, 0.50f);
    return c;
}

Vec3 mat_foliage(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    const f32 w2 = field_at2(t.w1, x, y);
    Vec3 c = mix3(C_LEAF_DARK, C_LEAF, clampf(a * 1.4f, 0.0f, 1.0f));
    // A3-43: сухие ветки кустарника Open Space
    c = mix3(c, C_WOOD, clampf((b - 0.62f) * 1.4f, 0.0f, 0.35f));
    // листья-пятна
    const f32 leaf = clampf((0.55f - w2) * 3.0f, 0.0f, 1.0f);
    c = mix3(c, C_LEAF, 0.50f * leaf);
    c = v3_scale(c, 0.70f + 0.50f * b);
    // просветы
    if (w < 0.05f) c = mix3(c, C_DARK, 0.60f);
    return c;
}

Vec3 mat_drone(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    Vec3 c = v3_scale(C_CARBON, 0.80f + 0.30f * a);
    // карбоновая саржа 2×2 (период 4 делит 248)
    const u32 cell = (((x >> 1) + (y >> 1)) & 1u);
    c = v3_scale(c, cell ? 1.18f : 0.88f);
    // блик
    c = v3_mul_add(c, C_METAL, 0.20f * b * b);
    // потёртости
    c = mix3(c, C_METAL, clampf((0.07f - w) * 5.0f, 0.0f, 0.30f));
    return c;
}

Vec3 mat_marker(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    // A3-34: LED-полоса/маркер. Тайл нейтрально-белый: hue состояния задаёт
    // вершинный цвет, текстура его не искажает. Тёмные зазоры каждые 31 px
    // (период делит 248) читаются как отдельные светодиоды.
    f32 lum = 0.86f + 0.14f * a;
    if ((x % 31u) < 3u || (y % 31u) < 2u) lum *= 0.40f;
    // Мягкая пульсация яркости вдоль полосы.
    lum *= 0.94f + 0.06f * b;
    return {lum, lum, lum};
}

Vec3 mat_hazard(u32 x, u32 y, const TileNoise& t) {
    const f32 a = field_at(t.n1, x, y);
    const f32 b = field_at2(t.n1, x, y);
    const f32 w = field_at(t.w1, x, y);
    // диагональные полосы 31 px (период 62 по x+y, 248/31 = 8 — чётно)
    const u32 band = static_cast<u32>((static_cast<f32>(x) + static_cast<f32>(y)) / 31.0f) & 1u;
    Vec3 c = band ? C_ACCENT : C_DARK;
    c = v3_scale(c, 0.75f + 0.30f * a);
    // потёртости
    c = mix3(c, C_METAL, clampf((0.10f - w) * 4.0f, 0.0f, 0.40f));
    c = v3_scale(c, 0.85f + 0.20f * b);
    return c;
}

// Диспетчеризация материала по константе времени компиляции: коммутатор
// схлопывается, функция материала инлайнится в пиксельный цикл.
template <u32 MAT> Vec3 shade_material(u32 x, u32 y, const TileNoise& t);

template <> Vec3 shade_material<WORLD_MAT_GROUND>     (u32 x, u32 y, const TileNoise& t) { return mat_ground(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_GROUND_ROCK>(u32 x, u32 y, const TileNoise& t) { return mat_ground_rock(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_TRACK>      (u32 x, u32 y, const TileNoise& t) { return mat_track(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_CONCRETE>   (u32 x, u32 y, const TileNoise& t) { return mat_concrete(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_BRICK>      (u32 x, u32 y, const TileNoise& t) { return mat_brick(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_METAL>      (u32 x, u32 y, const TileNoise& t) { return mat_metal(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_GATE>       (u32 x, u32 y, const TileNoise& t) { return mat_gate(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_GATE_FLAG>  (u32 x, u32 y, const TileNoise& t) { return mat_gate_flag(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_TUNNEL>     (u32 x, u32 y, const TileNoise& t) { return mat_tunnel(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_OBSTACLE>   (u32 x, u32 y, const TileNoise& t) { return mat_obstacle(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_ROCK>       (u32 x, u32 y, const TileNoise& t) { return mat_rock(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_WOOD>       (u32 x, u32 y, const TileNoise& t) { return mat_wood(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_FOLIAGE>    (u32 x, u32 y, const TileNoise& t) { return mat_foliage(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_DRONE>      (u32 x, u32 y, const TileNoise& t) { return mat_drone(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_MARKER>     (u32 x, u32 y, const TileNoise& t) { return mat_marker(x, y, t); }
template <> Vec3 shade_material<WORLD_MAT_HAZARD>     (u32 x, u32 y, const TileNoise& t) { return mat_hazard(x, y, t); }

inline u8 to_u8(f32 v) {
    return static_cast<u8>(clampf(v * 255.0f + 0.5f, 0.0f, 255.0f));
}

// Контент одного тайла 248² для материала MAT.
// Два пикселя за итерацию: две независимые FP-цепочки переплетаются (ILP),
// на -Os это ~15% быстрее, чем по одному.
template <u32 MAT>
void gen_tile_content(const TileNoise& tn) {
    const f32 jitter = 0.94f + 0.12f * tn.jitter;
    for (u32 y = 0; y < CONTENT; ++y) {
        u32* out = g_content + y * CONTENT;
        for (u32 x = 0; x < CONTENT; x += 2) {
            const Vec3 c0 = v3_scale(shade_material<MAT>(x, y, tn), jitter);
            const Vec3 c1 = v3_scale(shade_material<MAT>(x + 1, y, tn), jitter);
            out[x] = static_cast<u32>(to_u8(c0.x)) | (static_cast<u32>(to_u8(c0.y)) << 8) |
                     (static_cast<u32>(to_u8(c0.z)) << 16) | 0xFF000000u;
            out[x + 1] = static_cast<u32>(to_u8(c1.x)) | (static_cast<u32>(to_u8(c1.y)) << 8) |
                         (static_cast<u32>(to_u8(c1.z)) << 16) | 0xFF000000u;
        }
    }
}

// Генерация одного тайла 248² и блит в ячейку 256² с рамкой padding.
void generate_tile(u32 tile, Rng32& rng) {
    TileNoise tn;
    // Два сдвига на тайл: fbm и worley одного масштаба берутся из общей пары.
    const u32 ox1 = rng.next_u32() % CONTENT, oy1 = rng.next_u32() % CONTENT;
    const u32 ox2 = rng.next_u32() % CONTENT, oy2 = rng.next_u32() % CONTENT;
    field_view_init(tn.n1, 0u, ox1, oy1);
    field_view_init(tn.w1, 1u, ox1, oy1);
    field_view_init(tn.n2, 0u, ox2, oy2);
    field_view_init(tn.w2, 1u, ox2, oy2);
    tn.jitter = rng.next_f32();

    switch (tile) {
        case WORLD_MAT_GROUND:      gen_tile_content<WORLD_MAT_GROUND>(tn);      break;
        case WORLD_MAT_GROUND_ROCK: gen_tile_content<WORLD_MAT_GROUND_ROCK>(tn); break;
        case WORLD_MAT_TRACK:       gen_tile_content<WORLD_MAT_TRACK>(tn);       break;
        case WORLD_MAT_CONCRETE:    gen_tile_content<WORLD_MAT_CONCRETE>(tn);    break;
        case WORLD_MAT_BRICK:       gen_tile_content<WORLD_MAT_BRICK>(tn);       break;
        case WORLD_MAT_METAL:       gen_tile_content<WORLD_MAT_METAL>(tn);       break;
        case WORLD_MAT_GATE:        gen_tile_content<WORLD_MAT_GATE>(tn);        break;
        case WORLD_MAT_GATE_FLAG:   gen_tile_content<WORLD_MAT_GATE_FLAG>(tn);   break;
        case WORLD_MAT_TUNNEL:      gen_tile_content<WORLD_MAT_TUNNEL>(tn);      break;
        case WORLD_MAT_OBSTACLE:    gen_tile_content<WORLD_MAT_OBSTACLE>(tn);    break;
        case WORLD_MAT_ROCK:        gen_tile_content<WORLD_MAT_ROCK>(tn);        break;
        case WORLD_MAT_WOOD:        gen_tile_content<WORLD_MAT_WOOD>(tn);        break;
        case WORLD_MAT_FOLIAGE:     gen_tile_content<WORLD_MAT_FOLIAGE>(tn);     break;
        case WORLD_MAT_DRONE:       gen_tile_content<WORLD_MAT_DRONE>(tn);       break;
        case WORLD_MAT_MARKER:      gen_tile_content<WORLD_MAT_MARKER>(tn);      break;
        case WORLD_MAT_HAZARD:      gen_tile_content<WORLD_MAT_HAZARD>(tn);      break;
        default:                    gen_tile_content<WORLD_MAT_GROUND>(tn);      break;
    }

    // Блит в ячейку: строка = [хвост периода][период][начало периода].
    const u32 cx = (tile % TILES_X) * TILE;
    const u32 cy = (tile / TILES_X) * TILE;
    for (u32 y = 0; y < TILE; ++y) {
        const u32 sy = (y + CONTENT - PAD) % CONTENT;
        const u8* src = reinterpret_cast<const u8*>(g_content) + sy * CONTENT * 4;
        u8* dst = g_atlas + ((cy + y) * ATLAS + cx) * 4;
        std::memcpy(dst, src + (CONTENT - PAD) * 4, PAD * 4);
        std::memcpy(dst + PAD * 4, src, CONTENT * 4);
        std::memcpy(dst + (PAD + CONTENT) * 4, src, PAD * 4);
    }
}

// Один шаг ручной цепочки мипмапов: box 2×2 из уровня level-1 в level.
// WRITE=true строит уровень; WRITE=false только сверяет уже построенный
// (валидатор A3-53) и считает расхождения в v. Формула индексов ровно одна
// на обе роли, поэтому проверка не может разойтись с построением.
// Уровни с тайлом ≥ 1 px усредняются строго внутри тайла (без bleeding);
// когда тайл меньше пикселя (level ≥ 9), усредняется уровень целиком.
template <bool WRITE>
void mip_step(u32 level, TextureValidation* v) {
    const u32 prev_dim = mip_dim(level - 1);
    const u32 dim = mip_dim(level);
    const u8* src = g_atlas + mip_offset(level - 1);
    u8* dst = g_atlas + mip_offset(level);
    const u32 tile_prev = TILE >> (level - 1);
    const u32 tile_dim = TILE >> level;

    if (tile_dim == 0) {
        for (u32 y = 0; y < dim; ++y) {
            for (u32 x = 0; x < dim; ++x) {
                for (u32 ch = 0; ch < 4; ++ch) {
                    const u32 i00 = ((2 * y) * prev_dim + 2 * x) * 4 + ch;
                    const u32 i10 = i00 + 4;
                    const u32 i01 = i00 + prev_dim * 4;
                    const u32 i11 = i01 + 4;
                    const u32 s = static_cast<u32>(src[i00]) + src[i10] + src[i01] + src[i11];
                    const u8 want = static_cast<u8>((s + 2u) >> 2);
                    const u32 di = (y * dim + x) * 4 + ch;
                    if (WRITE) {
                        dst[di] = want;
                    } else {
                        ++v->mip_texels;
                        if (dst[di] != want) ++v->mip_failures;
                    }
                }
            }
        }
        return;
    }

    for (u32 ty = 0; ty < TILES_X; ++ty) {
        for (u32 tx = 0; tx < TILES_X; ++tx) {
            const u32 sx0 = tx * tile_prev, sy0 = ty * tile_prev;
            const u32 dx0 = tx * tile_dim, dy0 = ty * tile_dim;
            for (u32 y = 0; y < tile_dim; ++y) {
                for (u32 x = 0; x < tile_dim; ++x) {
                    for (u32 ch = 0; ch < 4; ++ch) {
                        const u32 i00 = ((sy0 + 2 * y) * prev_dim + (sx0 + 2 * x)) * 4 + ch;
                        const u32 i10 = i00 + 4;
                        const u32 i01 = i00 + prev_dim * 4;
                        const u32 i11 = i01 + 4;
                        const u32 s = static_cast<u32>(src[i00]) + src[i10] + src[i01] + src[i11];
                        const u8 want = static_cast<u8>((s + 2u) >> 2);
                        const u32 di = ((dy0 + y) * dim + dx0 + x) * 4 + ch;
                        if (WRITE) {
                            dst[di] = want;
                        } else {
                            ++v->mip_texels;
                            if (dst[di] != want) ++v->mip_failures;
                        }
                    }
                }
            }
        }
    }
}

// Ручная цепочка мипмапов: box 2×2 строго внутри тайла (без bleeding).
void build_mips() {
    for (u32 level = 1; level < MIP_LEVELS; ++level)
        mip_step<true>(level, nullptr);
}

// Совместимость: тайл земли 256² для текущего одиночного рендера.
void copy_ground_tile() {
    for (u32 y = 0; y < TILE; ++y)
        std::memcpy(g_ground_tile + y * TILE * 4, g_atlas + y * ATLAS * 4, TILE * 4);
}

// ── Палитры секторов (A3-18b · A3-43) ────────────────────────────────
// Open Space: 4 темы-сектора трассы. Порядок = SECTOR_COUNT (3a):
// старт/бассейн → разгон → техничный каньон → финиш на высоте.
// Значения подобраны по value-лестнице (world_luminance):
//   wood/cliff < mesa/foliage < rock < ground < track < sky < accent < glow.
const SectorPalette SECTOR_PALETTES[SECTOR_THEME_COUNT] = {
    // 0 · sandstone_day: тёплый песчаник, день
    { {0.66f, 0.56f, 0.35f}, {0.66f, 0.49f, 0.34f}, {0.77f, 0.64f, 0.42f},
      {0.95f, 0.71f, 0.25f}, {0.44f, 0.48f, 0.24f}, {0.42f, 0.29f, 0.18f},
      {1.00f, 0.98f, 0.94f}, 1.00f,
      {0.62f, 0.76f, 0.85f}, {0.85f, 0.80f, 0.69f}, {1.00f, 0.91f, 0.66f},
      {0.58f, 0.41f, 0.25f}, {0.43f, 0.33f, 0.25f} },
    // 1 · golden_ridge: золотой хребет, высокое солнце
    { {0.72f, 0.59f, 0.36f}, {0.69f, 0.51f, 0.31f}, {0.82f, 0.68f, 0.45f},
      {1.00f, 0.82f, 0.29f}, {0.49f, 0.51f, 0.25f}, {0.37f, 0.25f, 0.15f},
      {1.02f, 1.00f, 0.95f}, 1.04f,
      {0.66f, 0.78f, 0.86f}, {0.89f, 0.81f, 0.65f}, {1.00f, 0.94f, 0.75f},
      {0.63f, 0.44f, 0.24f}, {0.47f, 0.32f, 0.18f} },
    // 2 · shadow_canyon: холодный каньон в тени
    { {0.43f, 0.48f, 0.42f}, {0.40f, 0.44f, 0.48f}, {0.54f, 0.54f, 0.50f},
      {0.35f, 0.78f, 0.85f}, {0.24f, 0.35f, 0.26f}, {0.29f, 0.24f, 0.19f},
      {0.94f, 0.98f, 1.04f}, 0.90f,
      {0.42f, 0.53f, 0.63f}, {0.54f, 0.60f, 0.66f}, {0.66f, 0.91f, 0.94f},
      {0.35f, 0.39f, 0.44f}, {0.24f, 0.28f, 0.31f} },
    // 3 · sunset_finish: закат, старт/финиш
    { {0.48f, 0.35f, 0.28f}, {0.51f, 0.38f, 0.29f}, {0.63f, 0.48f, 0.34f},
      {1.00f, 0.69f, 0.23f}, {0.33f, 0.28f, 0.18f}, {0.24f, 0.17f, 0.13f},
      {1.04f, 0.96f, 0.92f}, 0.98f,
      {0.79f, 0.48f, 0.38f}, {0.79f, 0.56f, 0.45f}, {1.00f, 0.85f, 0.54f},
      {0.43f, 0.30f, 0.23f}, {0.29f, 0.20f, 0.17f} },
};

const char* const SECTOR_PALETTE_NAMES[SECTOR_THEME_COUNT] = {
    "sandstone_day", "golden_ridge", "shadow_canyon", "sunset_finish"};

// A3-53: палитры паркинга (бетон/неон/hazard) и стадиона (газон/трибуны/
// прожекторы). Порядок секторов тот же, что у Open Space: 4 темы трассы.
// Инварианты value-контраста те же (world_archetype_palette_contrast_ok).
const SectorPalette GARAGE_PALETTES[SECTOR_THEME_COUNT] = {
    // 0 · entry_ramp: въездная рампа, холодный бетон, янтарный hazard
    { {0.42f, 0.42f, 0.44f}, {0.50f, 0.50f, 0.52f}, {0.30f, 0.30f, 0.32f},
      {0.95f, 0.62f, 0.12f}, {0.20f, 0.30f, 0.20f}, {0.35f, 0.26f, 0.16f},
      {0.95f, 0.95f, 1.00f}, 0.90f,
      {0.08f, 0.09f, 0.10f}, {0.30f, 0.30f, 0.32f}, {1.00f, 0.75f, 0.35f},
      {0.45f, 0.44f, 0.43f}, {0.24f, 0.24f, 0.26f} },
    // 1 · neon_bay: парковочные места, бирюзовый неон, белый glow
    { {0.38f, 0.39f, 0.41f}, {0.46f, 0.47f, 0.49f}, {0.28f, 0.29f, 0.31f},
      {0.20f, 0.85f, 0.90f}, {0.18f, 0.28f, 0.22f}, {0.30f, 0.24f, 0.18f},
      {0.92f, 0.98f, 1.00f}, 0.85f,
      {0.05f, 0.07f, 0.09f}, {0.20f, 0.24f, 0.26f}, {0.75f, 1.00f, 1.00f},
      {0.42f, 0.42f, 0.44f}, {0.22f, 0.22f, 0.24f} },
    // 2 · service_tunnel: технический тоннель, тёплый hazard, оранжевый glow
    { {0.33f, 0.32f, 0.30f}, {0.41f, 0.40f, 0.38f}, {0.25f, 0.24f, 0.23f},
      {0.98f, 0.78f, 0.10f}, {0.16f, 0.22f, 0.14f}, {0.28f, 0.20f, 0.12f},
      {1.00f, 0.98f, 0.92f}, 0.80f,
      {0.06f, 0.05f, 0.04f}, {0.22f, 0.20f, 0.17f}, {1.00f, 0.85f, 0.45f},
      {0.37f, 0.36f, 0.34f}, {0.19f, 0.19f, 0.18f} },
    // 3 · exit_level: выездной уровень, магента-неон, светлый бетон
    { {0.45f, 0.44f, 0.46f}, {0.53f, 0.52f, 0.54f}, {0.33f, 0.32f, 0.34f},
      {1.00f, 0.50f, 0.80f}, {0.20f, 0.30f, 0.24f}, {0.34f, 0.26f, 0.20f},
      {1.00f, 0.95f, 1.00f}, 0.95f,
      {0.08f, 0.06f, 0.10f}, {0.28f, 0.26f, 0.30f}, {1.00f, 0.85f, 1.00f},
      {0.48f, 0.47f, 0.49f}, {0.26f, 0.25f, 0.28f} },
};

const char* const GARAGE_PALETTE_NAMES[SECTOR_THEME_COUNT] = {
    "entry_ramp", "neon_bay", "service_tunnel", "exit_level"};

const SectorPalette STADIUM_PALETTES[SECTOR_THEME_COUNT] = {
    // 0 · field_night: ночное поле, газон, красная дорожка, белый прожектор
    { {0.24f, 0.45f, 0.18f}, {0.52f, 0.52f, 0.54f}, {0.55f, 0.16f, 0.14f},
      {0.95f, 0.95f, 0.92f}, {0.18f, 0.36f, 0.14f}, {0.36f, 0.28f, 0.18f},
      {1.00f, 1.00f, 1.00f}, 1.00f,
      {0.10f, 0.12f, 0.20f}, {0.20f, 0.22f, 0.28f}, {1.00f, 0.97f, 0.80f},
      {0.46f, 0.46f, 0.48f}, {0.25f, 0.25f, 0.27f} },
    // 1 · west_stand: западная трибуна, бетон, красные сиденья
    { {0.34f, 0.34f, 0.36f}, {0.45f, 0.45f, 0.47f}, {0.24f, 0.24f, 0.26f},
      {1.00f, 0.40f, 0.33f}, {0.20f, 0.33f, 0.16f}, {0.32f, 0.24f, 0.16f},
      {1.00f, 0.96f, 0.94f}, 0.95f,
      {0.08f, 0.09f, 0.14f}, {0.24f, 0.22f, 0.24f}, {1.00f, 0.65f, 0.55f},
      {0.41f, 0.41f, 0.43f}, {0.22f, 0.22f, 0.24f} },
    // 2 · tunnel_gate: тоннель под трибунами, тёмный бетон, янтарь
    { {0.28f, 0.27f, 0.25f}, {0.38f, 0.37f, 0.35f}, {0.20f, 0.19f, 0.18f},
      {0.98f, 0.72f, 0.15f}, {0.14f, 0.20f, 0.12f}, {0.26f, 0.18f, 0.10f},
      {1.00f, 0.96f, 0.88f}, 0.80f,
      {0.05f, 0.05f, 0.06f}, {0.18f, 0.17f, 0.15f}, {1.00f, 0.82f, 0.40f},
      {0.34f, 0.33f, 0.31f}, {0.17f, 0.17f, 0.16f} },
    // 3 · floodlit_finish: финиш под прожекторами, яркий газон, золото
    { {0.30f, 0.48f, 0.22f}, {0.54f, 0.53f, 0.55f}, {0.62f, 0.20f, 0.18f},
      {1.00f, 0.90f, 0.45f}, {0.20f, 0.40f, 0.16f}, {0.38f, 0.30f, 0.20f},
      {1.00f, 1.00f, 0.98f}, 1.05f,
      {0.12f, 0.14f, 0.22f}, {0.25f, 0.26f, 0.30f}, {1.00f, 0.97f, 0.70f},
      {0.48f, 0.47f, 0.49f}, {0.27f, 0.26f, 0.28f} },
};

const char* const STADIUM_PALETTE_NAMES[SECTOR_THEME_COUNT] = {
    "field_night", "west_stand", "tunnel_gate", "floodlit_finish"};

// Таблицы палитр по архетипу: порядок = WorldPaletteArchetype.
const SectorPalette* const ARCHETYPE_PALETTES[WORLD_PAL_COUNT] = {
    SECTOR_PALETTES, GARAGE_PALETTES, STADIUM_PALETTES};
const char* const* const ARCHETYPE_PALETTE_NAMES[WORLD_PAL_COUNT] = {
    SECTOR_PALETTE_NAMES, GARAGE_PALETTE_NAMES, STADIUM_PALETTE_NAMES};

inline u32 palette_archetype(u32 archetype) {
    return archetype < WORLD_PAL_COUNT ? archetype : static_cast<u32>(WORLD_PAL_OPEN);
}

// Общие инварианты value-контраста одной палитры (A3-18b · A3-43 · A3-53).
bool palette_contrast_ok(const SectorPalette& p) {
    const f32 l_ground  = world_luminance(p.ground);
    const f32 l_rock    = world_luminance(p.rock);
    const f32 l_track   = world_luminance(p.track);
    const f32 l_accent  = world_luminance(p.accent);
    const f32 l_foliage = world_luminance(p.foliage);
    const f32 l_wood    = world_luminance(p.wood);
    const f32 l_mesa    = world_luminance(p.mesa);
    const f32 l_cliff   = world_luminance(p.cliff);
    const f32 l_glow    = world_luminance(p.glow);
    // Акцент читается на грунте.
    if (!(l_accent > l_ground * 1.15f)) return false;
    // Эмиссия не тусклее акцента.
    if (!(l_glow >= l_accent)) return false;
    // Глубина: обрыв темнее мезы, меза темнее скалы.
    if (!(l_cliff < l_mesa && l_mesa < l_rock)) return false;
    // Трасса отличима от грунта по value.
    if (!(std::fabs(l_track - l_ground) >= 0.04f)) return false;
    // Акцент — самый яркий из обычных поверхностей.
    const f32 surfaces[7] = {l_ground, l_rock, l_track, l_accent,
                             l_foliage, l_wood, l_mesa};
    for (u32 i = 0; i < 7; ++i)
        if (l_accent + 1e-6f < surfaces[i]) return false;
    return true;
}

// Плотность текстуры: метров мира на один период тайла.
const f32 MATERIAL_METERS[WORLD_MAT_TILE_COUNT] = {
    4.0f, 4.0f, 6.0f, 2.5f, 1.6f, 1.2f, 1.2f, 1.0f,
    3.0f, 2.0f, 3.0f, 1.5f, 2.0f, 0.35f, 0.8f, 1.6f
};

// ── A3-53: реестр «роль ↔ тайл» ──────────────────────────────────────
// Порядок = WorldMaterialRole. Значения обязаны покрыть все 16 тайлов
// ровно по одному разу: биекцию проверяет texture_validate (ROLES).
const char* const MATERIAL_NAMES[WORLD_MAT_TILE_COUNT] = {
    "ground", "ground_rock", "track", "concrete", "brick", "metal",
    "gate_frame", "flag", "tunnel", "obstacle", "rock", "wood",
    "foliage", "drone", "emissive", "hazard"};

const MaterialId ROLE_TILES[WORLD_ROLE_COUNT] = {
    WORLD_MAT_GROUND, WORLD_MAT_GROUND_ROCK, WORLD_MAT_TRACK,
    WORLD_MAT_CONCRETE, WORLD_MAT_BRICK, WORLD_MAT_METAL,
    WORLD_MAT_GATE, WORLD_MAT_GATE_FLAG, WORLD_MAT_TUNNEL,
    WORLD_MAT_OBSTACLE, WORLD_MAT_ROCK, WORLD_MAT_WOOD,
    WORLD_MAT_FOLIAGE, WORLD_MAT_DRONE, WORLD_MAT_MARKER,
    WORLD_MAT_HAZARD};

// Ожидаемый смысл эмиттеров материала: валидатор сверяет роль возвращённого
// тайла, а не его номер, поэтому перестановка тайлов ABI не ломает проверку
// смысла, а подмена смысла (ворота → дерево) ловится.
constexpr u32 ROLE_NONE = WORLD_ROLE_COUNT;
const u32 GATE_ROLES[4] = {
    WORLD_ROLE_GATE_FRAME, WORLD_ROLE_METAL, WORLD_ROLE_TUNNEL, WORLD_ROLE_FLAG};
const u32 OBSTACLE_ROLES[8] = {
    WORLD_ROLE_ROCK, WORLD_ROLE_WOOD, WORLD_ROLE_CONCRETE, WORLD_ROLE_BRICK,
    WORLD_ROLE_METAL, WORLD_ROLE_FOLIAGE, WORLD_ROLE_HAZARD, WORLD_ROLE_OBSTACLE};
const u32 DECOR_ROLES[4] = {
    WORLD_ROLE_FOLIAGE, WORLD_ROLE_WOOD, WORLD_ROLE_EMISSIVE, WORLD_ROLE_GROUND};
// Порядок = OpenPropKind: ground, ground_rock, rock, mesa, cliff, boulder,
// shrub, tree, marker, start_arch, flag.
const u32 OPEN_PROP_PRIMARY_ROLES[OPEN_PROP_COUNT] = {
    WORLD_ROLE_GROUND, WORLD_ROLE_GROUND_ROCK, WORLD_ROLE_ROCK, WORLD_ROLE_ROCK,
    WORLD_ROLE_ROCK, WORLD_ROLE_ROCK, WORLD_ROLE_FOLIAGE, WORLD_ROLE_WOOD,
    WORLD_ROLE_EMISSIVE, WORLD_ROLE_GATE_FRAME, WORLD_ROLE_FLAG};
const u32 OPEN_PROP_SECONDARY_ROLES[OPEN_PROP_COUNT] = {
    ROLE_NONE, ROLE_NONE, ROLE_NONE, ROLE_NONE, ROLE_NONE, ROLE_NONE,
    ROLE_NONE, WORLD_ROLE_FOLIAGE, WORLD_ROLE_WOOD, WORLD_ROLE_FLAG,
    WORLD_ROLE_WOOD};

// ── A3-34: таблица цветов состояний ──────────────────────────────────
// Порядок = GateState. Номиналы в [0,1]; вершинный цвет предкомпенсирован
// ambient-полом шейдера в gate_state_vertex_color().
const Vec3 GATE_STATE_COLORS[GATE_STATE_COUNT] = {
    {0.45f, 0.38f, 0.10f},   // LOCKED: тусклый жёлтый
    {0.10f, 0.75f, 0.18f},   // NEXT: яркий зелёный
    {0.12f, 0.32f, 0.14f},   // PASSED: приглушённый зелёный
    {0.85f, 0.08f, 0.05f},   // WRONG: красный
    {0.90f, 0.70f, 0.12f},   // FINISH: золотой
};

// A3-43: огни стартовой арки (светофор старта). Порядок = StartLight.
const Vec3 START_LIGHT_COLORS[START_LIGHT_COUNT] = {
    {0.85f, 0.08f, 0.05f},   // RED: старт закрыт
    {0.90f, 0.55f, 0.08f},   // AMBER: готовность
    {0.10f, 0.75f, 0.18f},   // GREEN: старт открыт
    {0.92f, 0.90f, 0.82f},   // WHITE: подсветка арки
};

// Невалидный индекс состояния трактуется как LOCKED (безопасный дефолт).
inline u32 gate_state_index(GateState s) {
    const u32 i = static_cast<u32>(s);
    return i < GATE_STATE_COUNT ? i : 0u;
}

// Невалидный индекс огня трактуется как RED (безопасный дефолт).
inline u32 start_light_index(StartLight s) {
    const u32 i = static_cast<u32>(s);
    return i < START_LIGHT_COUNT ? i : 0u;
}

} // namespace

// ── Палитра секторов ─────────────────────────────────────────────────
const SectorPalette& world_sector_palette(u32 sector) {
    return ARCHETYPE_PALETTES[WORLD_PAL_OPEN][sector % SECTOR_THEME_COUNT];
}

// A3-53: палитра конкретного архетипа мира (open/garage/stadium).
const SectorPalette& world_archetype_palette(u32 archetype, u32 sector) {
    return ARCHETYPE_PALETTES[palette_archetype(archetype)][sector % SECTOR_THEME_COUNT];
}

Vec3 world_sector_tint(u32 sector) {
    const SectorPalette& p = world_sector_palette(sector);
    return {p.tint.x * p.brightness, p.tint.y * p.brightness, p.tint.z * p.brightness};
}

// ── A3-43: Open Space палитра, небо и grayscale-читаемость ────────────
const char* world_sector_palette_name(u32 sector) {
    return SECTOR_PALETTE_NAMES[sector % SECTOR_THEME_COUNT];
}

const char* world_archetype_palette_name(u32 archetype, u32 sector) {
    return ARCHETYPE_PALETTE_NAMES[palette_archetype(archetype)][sector % SECTOR_THEME_COUNT];
}

f32 world_luminance(Vec3 c) {
    // Rec.709: зелёный весит больше всего, синий почти не влияет.
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

Vec3 world_sector_sky(u32 sector, f32 up) {
    const SectorPalette& p = world_sector_palette(sector);
    // Зенит: темнее горизонта и сдвинут к синему (атмосферная перспектива
    // читается и в тёплых закатных палитрах).
    const Vec3 dark = v3_scale(p.sky, 0.55f);
    const Vec3 zenith = mix3(dark, Vec3{0.18f, 0.26f, 0.42f}, 0.35f);
    const f32 t = clampf(up, 0.0f, 1.0f);
    return {lerp(p.sky.x, zenith.x, t), lerp(p.sky.y, zenith.y, t),
            lerp(p.sky.z, zenith.z, t)};
}

bool world_sector_palette_contrast_ok(u32 sector) {
    return palette_contrast_ok(world_sector_palette(sector));
}

bool world_archetype_palette_contrast_ok(u32 archetype, u32 sector) {
    return palette_contrast_ok(world_archetype_palette(archetype, sector));
}

// ── A3-34: LED ворот и цвета состояний ───────────────────────────────
Vec3 gate_state_color(GateState s) {
    return GATE_STATE_COLORS[gate_state_index(s)];
}

Vec3 emissive_vertex_color(Vec3 nominal) {
    // Деление на ambient-пол: даже при d = 0 шейдер вернёт номинал.
    return v3_scale(nominal, 1.0f / GATE_EMISSIVE_LIGHT_FLOOR);
}

Vec3 emissive_shade(Vec3 nominal, f32 light_dot) {
    const f32 d = clampf(light_dot, 0.0f, 1.0f);
    const f32 k = GATE_EMISSIVE_LIGHT_FLOOR +
                  (1.0f - GATE_EMISSIVE_LIGHT_FLOOR) * d;
    return v3_scale(emissive_vertex_color(nominal), k);
}

Vec3 gate_state_vertex_color(GateState s) {
    return emissive_vertex_color(gate_state_color(s));
}

Vec3 gate_emissive_shade(GateState s, f32 light_dot) {
    return emissive_shade(gate_state_color(s), light_dot);
}

MaterialId gate_state_material(GateState s) {
    // ABI атласа: 16 тайлов, LED-тайл один (WORLD_MAT_MARKER). Состояние
    // кодируется цветом вершины, а не текстурой; s оставлен в сигнатуре,
    // чтобы будущая раскладка тайлов не меняла вызовы [3]/HUD.
    (void)s;
    return WORLD_MAT_MARKER;
}

bool material_is_emissive(MaterialId id) {
    return id == WORLD_MAT_MARKER;
}

// ── A3-43: огни стартовой арки ───────────────────────────────────────
Vec3 start_light_color(StartLight s) {
    return START_LIGHT_COLORS[start_light_index(s)];
}

Vec3 start_light_vertex_color(StartLight s) {
    return emissive_vertex_color(start_light_color(s));
}

Vec3 start_light_shade(StartLight s, f32 light_dot) {
    return emissive_shade(start_light_color(s), light_dot);
}

MaterialId start_light_material(StartLight s) {
    // Как и LED ворот: ABI 16 тайлов, эмиссивный тайл один, цвет вершины
    // различает фазу. Функция остаётся точкой отображения для [3]/HUD.
    (void)s;
    return WORLD_MAT_MARKER;
}

// ── Слой [5] ─────────────────────────────────────────────────────────
void world_gen_textures(Rng32& rng) {
    const u64 t0 = timer_now_us();
    build_noise_fields(rng);
    for (u32 tile = 0; tile < WORLD_MAT_TILE_COUNT; ++tile)
        generate_tile(tile, rng);
    build_mips();
    copy_ground_tile();
    g_last_gen_us = timer_now_us() - t0;
    g_ready = true;
}

// ── Доступ к атласу ──────────────────────────────────────────────────
const u8* world_atlas_rgba() { return g_atlas; }
u32 world_atlas_size() { return ATLAS; }

const u8* world_atlas_mip(u32 level) {
    if (level >= MIP_LEVELS) return nullptr;
    return g_atlas + mip_offset(level);
}

u32 world_atlas_mip_size(u32 level) {
    if (level >= MIP_LEVELS) return 0;
    return mip_dim(level);
}

// ── UV ───────────────────────────────────────────────────────────────
void world_atlas_uv(MaterialId id, f32 u_m, f32 v_m, f32& out_u, f32& out_v) {
    const u32 tile = static_cast<u32>(id) < WORLD_MAT_TILE_COUNT ? static_cast<u32>(id) : 0u;
    const f32 scale = MATERIAL_METERS[tile];
    f32 fu = u_m / scale; fu -= std::floor(fu);
    f32 fv = v_m / scale; fv -= std::floor(fv);
    const f32 px = static_cast<f32>(PAD) + fu * static_cast<f32>(CONTENT);
    const f32 py = static_cast<f32>(PAD) + fv * static_cast<f32>(CONTENT);
    out_u = (static_cast<f32>((tile % TILES_X) * TILE) + px) * (1.0f / static_cast<f32>(ATLAS));
    out_v = (static_cast<f32>((tile / TILES_X) * TILE) + py) * (1.0f / static_cast<f32>(ATLAS));
}

void world_material_uv_rect(MaterialId id, f32& u0, f32& v0, f32& u1, f32& v1) {
    const u32 tile = static_cast<u32>(id) < WORLD_MAT_TILE_COUNT ? static_cast<u32>(id) : 0u;
    const f32 x0 = static_cast<f32>((tile % TILES_X) * TILE + PAD);
    const f32 y0 = static_cast<f32>((tile / TILES_X) * TILE + PAD);
    const f32 inv = 1.0f / static_cast<f32>(ATLAS);
    u0 = x0 * inv;
    v0 = y0 * inv;
    u1 = (x0 + static_cast<f32>(CONTENT)) * inv;
    v1 = (y0 + static_cast<f32>(CONTENT)) * inv;
}

// ── Архетип → материал ─────────────────────────────────────────────
MaterialId world_gate_material(u32 archetype) {
    // 4 архетипа ворот (§2.6): арка, рама, тоннель, флаги.
    switch (archetype & 3u) {
        case 0:  return WORLD_MAT_GATE;
        case 1:  return WORLD_MAT_METAL;
        case 2:  return WORLD_MAT_TUNNEL;
        default: return WORLD_MAT_GATE_FLAG;
    }
}

MaterialId world_obstacle_material(u32 archetype) {
    // 8 архетипов препятствий (§2.6): скалы, мачты, ангары, стены, деревья…
    switch (archetype & 7u) {
        case 0:  return WORLD_MAT_ROCK;
        case 1:  return WORLD_MAT_WOOD;
        case 2:  return WORLD_MAT_CONCRETE;
        case 3:  return WORLD_MAT_BRICK;
        case 4:  return WORLD_MAT_METAL;
        case 5:  return WORLD_MAT_FOLIAGE;
        case 6:  return WORLD_MAT_HAZARD;
        default: return WORLD_MAT_OBSTACLE;
    }
}

MaterialId world_decor_material(u32 archetype) {
    switch (archetype & 3u) {
        case 0:  return WORLD_MAT_FOLIAGE;
        case 1:  return WORLD_MAT_WOOD;
        case 2:  return WORLD_MAT_MARKER;
        default: return WORLD_MAT_GROUND;
    }
}

// ── A3-53: реестр смыслов тайлов ─────────────────────────────────────
const char* world_material_name(MaterialId id) {
    return id < WORLD_MAT_TILE_COUNT ? MATERIAL_NAMES[id] : nullptr;
}

u32 world_material_role(MaterialId id) {
    for (u32 r = 0; r < WORLD_ROLE_COUNT; ++r)
        if (ROLE_TILES[r] == id) return r;
    return WORLD_ROLE_COUNT;
}

MaterialId world_material_for_role(u32 role) {
    return role < WORLD_ROLE_COUNT ? ROLE_TILES[role] : WORLD_MAT_NONE;
}

// ── A3-43: Open Space кит → материалы атласа ─────────────────────────
MaterialId world_open_prop_material(u32 kind) {
    switch (kind) {
        case OPEN_PROP_GROUND:      return WORLD_MAT_GROUND;
        case OPEN_PROP_GROUND_ROCK: return WORLD_MAT_GROUND_ROCK;
        case OPEN_PROP_ROCK:        return WORLD_MAT_ROCK;
        // A3-53: меза — цельный слоистый камень, а не осыпь (GROUND_ROCK);
        // согласовано с декором KIT_MESA → ROCK.
        case OPEN_PROP_MESA:        return WORLD_MAT_ROCK;
        case OPEN_PROP_CLIFF:       return WORLD_MAT_ROCK;
        case OPEN_PROP_BOULDER:     return WORLD_MAT_ROCK;
        case OPEN_PROP_SHRUB:       return WORLD_MAT_FOLIAGE;
        case OPEN_PROP_TREE:        return WORLD_MAT_WOOD;         // ствол
        case OPEN_PROP_MARKER:      return WORLD_MAT_MARKER;       // эмиссивный LED
        // A3-53: акцентная рама старта, как у декора KIT_START_ARCH (GATE).
        case OPEN_PROP_START_ARCH:  return WORLD_MAT_GATE;         // рама арки
        case OPEN_PROP_FLAG:        return WORLD_MAT_GATE_FLAG;
        default:                    return WORLD_MAT_GROUND;
    }
}

MaterialId world_open_prop_secondary(u32 kind) {
    switch (kind) {
        case OPEN_PROP_TREE:       return WORLD_MAT_FOLIAGE;   // крона
        case OPEN_PROP_MARKER:     return WORLD_MAT_WOOD;      // столбик под LED
        case OPEN_PROP_START_ARCH: return WORLD_MAT_GATE_FLAG; // баннеры арки
        case OPEN_PROP_FLAG:       return WORLD_MAT_WOOD;      // древко
        default:                   return WORLD_MAT_NONE;
    }
}

// ── Совместимость и диагностика ─────────────────────────────────────
const u8* texture_ground() {
    if (!g_ready) {
        Rng32 rng(DEFAULT_SEED ^ 0x51ED270Bu);
        world_gen_textures(rng);
    }
    return g_ground_tile;
}

u64 world_atlas_last_gen_us() { return g_last_gen_us; }

// ── A3-53: валидатор атласа ─────────────────────────────────────────
TextureValidation texture_validate() {
    TextureValidation v;
    std::memset(&v, 0, sizeof(v));
    // Ленивая генерация, как у texture_ground: валидатор не требует
    // предварительного вызова world_gen_textures.
    if (!g_ready) (void)texture_ground();

    // LAYOUT: POT-размеры и геометрия. Константы компилируются, но проверка
    // ловит случайную правку constants.h (например, не-POT тайл).
    const bool pot = (TILE & (TILE - 1u)) == 0u && (ATLAS & (ATLAS - 1u)) == 0u;
    const bool layout = pot && TILE * TILES_X == ATLAS && PAD >= 2u &&
                        CONTENT + 2u * PAD == TILE &&
                        (ATLAS >> (MIP_LEVELS - 1u)) == 1u;
    if (!layout) v.errors |= TEX_CHECK_LAYOUT;

    // BORDER: рамка = продолжение периода контента (шва на краю нет).
    for (u32 tile = 0; tile < WORLD_MAT_TILE_COUNT; ++tile) {
        const u32 cx = (tile % TILES_X) * TILE;
        const u32 cy = (tile / TILES_X) * TILE;
        for (u32 y = 0; y < TILE; ++y) {
            const u32 sy = (y + CONTENT - PAD) % CONTENT;
            const bool y_border = y < PAD || y >= PAD + CONTENT;
            for (u32 x = 0; x < TILE; ++x) {
                const bool x_border = x < PAD || x >= PAD + CONTENT;
                if (!x_border && !y_border) continue;   // внутренность контента
                const u32 sx = (x + CONTENT - PAD) % CONTENT;
                const u8* a = g_atlas + ((cy + y) * ATLAS + cx + x) * 4u;
                const u8* b = g_atlas + ((cy + PAD + sy) * ATLAS + cx + PAD + sx) * 4u;
                ++v.border_texels;
                if (a[0] != b[0] || a[1] != b[1] || a[2] != b[2] || a[3] != b[3])
                    ++v.border_failures;
            }
        }
        // EMPTY: тайл не пуст, если яркость контента имеет разброс.
        u8 lo = 255, hi = 0;
        for (u32 y = 0; y < CONTENT; ++y) {
            for (u32 x = 0; x < CONTENT; ++x) {
                const u8* p = g_atlas + ((cy + PAD + y) * ATLAS + cx + PAD + x) * 4u;
                const u8 l = static_cast<u8>((static_cast<u32>(p[0]) * 54u +
                                             static_cast<u32>(p[1]) * 183u +
                                             static_cast<u32>(p[2]) * 19u) >> 8);
                if (l < lo) lo = l;
                if (l > hi) hi = l;
            }
        }
        if (static_cast<u32>(hi) - static_cast<u32>(lo) < 6u) ++v.empty_tiles;
        ++v.tiles_checked;
    }
    if (v.border_failures) v.errors |= TEX_CHECK_BORDER;
    if (v.empty_tiles) v.errors |= TEX_CHECK_EMPTY;

    // MIPS + ALPHA: каждый уровень сверяется с box-пересчётом из уровня 0
    // (та же формула, что у build_mips), альфа всех текселей = 255.
    u32 h = 2166136261u;
    for (u32 level = 0; level < MIP_LEVELS; ++level) {
        const u8* p = g_atlas + mip_offset(level);
        const u32 bytes = mip_bytes(level);
        for (u32 i = 0; i < bytes; ++i) {
            h ^= p[i];
            h *= 16777619u;
        }
        for (u32 i = 3; i < bytes; i += 4)
            if (p[i] != 255u) ++v.alpha_failures;
        if (level > 0) mip_step<false>(level, &v);
    }
    v.atlas_hash = h;
    if (v.mip_failures) v.errors |= TEX_CHECK_MIPS;
    if (v.alpha_failures) v.errors |= TEX_CHECK_ALPHA;

    // ROLES: «роль ↔ тайл» — биекция 16↔16.
    u32 seen[WORLD_MAT_TILE_COUNT];
    for (u32 t = 0; t < WORLD_MAT_TILE_COUNT; ++t) seen[t] = 0;
    for (u32 role = 0; role < WORLD_ROLE_COUNT; ++role) {
        const MaterialId id = world_material_for_role(role);
        if (id >= WORLD_MAT_TILE_COUNT) { ++v.role_failures; continue; }
        if (seen[id] != 0) ++v.role_failures;
        ++seen[id];
        if (world_material_role(id) != role) ++v.role_failures;
        if (world_material_name(id) == nullptr) ++v.role_failures;
    }
    for (u32 t = 0; t < WORLD_MAT_TILE_COUNT; ++t)
        if (seen[t] != 1) ++v.role_failures;
    if (v.role_failures) v.errors |= TEX_CHECK_ROLES;

    // EMITTERS: функции-эмиттеры возвращают тайл своего смысла.
    u32 ef = 0;
    for (u32 a = 0; a < 4; ++a)
        if (world_material_role(world_gate_material(a)) != GATE_ROLES[a]) ++ef;
    for (u32 a = 0; a < 8; ++a)
        if (world_material_role(world_obstacle_material(a)) != OBSTACLE_ROLES[a]) ++ef;
    for (u32 a = 0; a < 4; ++a)
        if (world_material_role(world_decor_material(a)) != DECOR_ROLES[a]) ++ef;
    for (u32 k = 0; k < OPEN_PROP_COUNT; ++k) {
        if (world_material_role(world_open_prop_material(k)) !=
            OPEN_PROP_PRIMARY_ROLES[k]) ++ef;
        const MaterialId sec = world_open_prop_secondary(k);
        const u32 want = OPEN_PROP_SECONDARY_ROLES[k];
        if (want == ROLE_NONE) {
            if (sec != WORLD_MAT_NONE) ++ef;
        } else if (world_material_role(sec) != want) {
            ++ef;
        }
    }
    for (u32 s = 0; s < GATE_STATE_COUNT; ++s) {
        const MaterialId id = gate_state_material(static_cast<GateState>(s));
        if (world_material_role(id) != WORLD_ROLE_EMISSIVE ||
            !material_is_emissive(id)) ++ef;
    }
    for (u32 s = 0; s < START_LIGHT_COUNT; ++s) {
        const MaterialId id = start_light_material(static_cast<StartLight>(s));
        if (world_material_role(id) != WORLD_ROLE_EMISSIVE ||
            !material_is_emissive(id)) ++ef;
    }
    v.emitter_failures = ef;
    if (ef) v.errors |= TEX_CHECK_EMITTERS;

    // PALETTE: 3 архетипа × 4 сектора: value-контраст и конечность.
    for (u32 a = 0; a < WORLD_PAL_COUNT; ++a) {
        for (u32 s = 0; s < SECTOR_THEME_COUNT; ++s) {
            if (!world_archetype_palette_contrast_ok(a, s)) ++v.palette_failures;
            if (world_archetype_palette_name(a, s) == nullptr) ++v.palette_failures;
            const SectorPalette& p = world_archetype_palette(a, s);
            const Vec3 fields[12] = {
                p.ground, p.rock, p.track, p.accent, p.foliage, p.wood,
                p.tint, p.sky, p.fog, p.glow, p.mesa, p.cliff};
            for (u32 i = 0; i < 12; ++i) {
                const Vec3 c = fields[i];
                if (!(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z)) ||
                    c.x < 0.0f || c.y < 0.0f || c.z < 0.0f ||
                    c.x > 1.3f || c.y > 1.3f || c.z > 1.3f) ++v.palette_failures;
            }
            if (!(p.brightness > 0.0f && p.brightness <= 1.2f)) ++v.palette_failures;
        }
    }
    if (v.palette_failures) v.errors |= TEX_CHECK_PALETTE;

    // TIME: бюджет §6.7.6 (< 100 мс).
    v.gen_us = g_last_gen_us;
    if (g_last_gen_us >= TEX_GEN_BUDGET_US) v.errors |= TEX_CHECK_TIME;
    return v;
}

} // namespace fs
