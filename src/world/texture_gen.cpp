#include "world/texture_gen.h"
#include "core/rng.h"
#include "core/math.h"
#include "core/constants.h"

namespace fs {

namespace {

u8 g_tex[TEX_SIZE * TEX_SIZE * 4];
bool g_ready = false;

u32 hash2(i32 x, i32 y) {
    u32 h = static_cast<u32>(x) * 374761393u + static_cast<u32>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

f32 value_noise(f32 x, f32 y) {
    const i32 ix = static_cast<i32>(std::floor(x));
    const i32 iy = static_cast<i32>(std::floor(y));
    const f32 fx = x - ix, fy = y - iy;
    const f32 sx = fx*fx*(3.0f-2.0f*fx), sy = fy*fy*(3.0f-2.0f*fy);
    const f32 a = static_cast<f32>(hash2(ix,iy))   * (1.0f/4294967296.0f);
    const f32 b = static_cast<f32>(hash2(ix+1,iy)) * (1.0f/4294967296.0f);
    const f32 c = static_cast<f32>(hash2(ix,iy+1)) * (1.0f/4294967296.0f);
    const f32 d = static_cast<f32>(hash2(ix+1,iy+1))*(1.0f/4294967296.0f);
    return lerp(lerp(a,b,sx), lerp(c,d,sx), sy);
}

f32 fbm(f32 x, f32 y) {
    f32 sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (u32 o = 0; o < NOISE_OCTAVES; ++o) {
        sum += value_noise(x, y) * amp;
        norm += amp;
        x *= 2.0f; y *= 2.0f; amp *= 0.5f;
    }
    return sum / norm;
}

} // namespace

const u8* texture_ground() {
    if (g_ready) return g_tex;
    for (u32 y = 0; y < TEX_SIZE; ++y) {
        for (u32 x = 0; x < TEX_SIZE; ++x) {
            const f32 n = fbm(static_cast<f32>(x) / 24.0f, static_cast<f32>(y) / 24.0f);
            const f32 m = fbm(static_cast<f32>(x) / 6.0f + 13.0f, static_cast<f32>(y) / 6.0f);
            const f32 v = 0.65f + 0.35f * n;
            const u32 i = (y * TEX_SIZE + x) * 4;
            g_tex[i+0] = static_cast<u8>(clampf((0.22f + 0.30f*m) * v * 255.0f, 0.0f, 255.0f));
            g_tex[i+1] = static_cast<u8>(clampf((0.32f + 0.28f*n) * v * 255.0f, 0.0f, 255.0f));
            g_tex[i+2] = static_cast<u8>(clampf((0.20f + 0.18f*m) * v * 255.0f, 0.0f, 255.0f));
            g_tex[i+3] = 255;
        }
    }
    g_ready = true;
    return g_tex;
}

} // namespace fs
