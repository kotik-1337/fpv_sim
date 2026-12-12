#include "audio/wavetable.h"
#include "core/math.h"

namespace fs {

namespace {
f32 g_tables[WT_MIPS][WT_SAMPLES];
bool g_ready = false;
}

const f32* wavetable(u32 mip) {
    if (!g_ready) {
        for (u32 m = 0; m < WT_MIPS; ++m) {
            const u32 max_h = WT_HARMONICS >> m;
            for (u32 i = 0; i < WT_SAMPLES; ++i) {
                const f32 phase = static_cast<f32>(i) / WT_SAMPLES;
                f32 s = 0.0f;
                for (u32 h = 1; h <= max_h; ++h)
                    s += sinf(2.0f * PI * static_cast<f32>(h) * phase) /
                         static_cast<f32>(h);
                g_tables[m][i] = s * 0.5f;
            }
        }
        g_ready = true;
    }
    const u32 m = static_cast<u32>(clampf(static_cast<f32>(mip), 0.0f,
                                          static_cast<f32>(WT_MIPS - 1)));
    return g_tables[m];
}

} // namespace fs
