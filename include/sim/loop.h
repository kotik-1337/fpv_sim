#pragma once
#include "core/types.h"

namespace fs {

struct FrameStats {
    f32 physics_ms, fc_ms, render_ms, audio_ms;
    u32 steps, draw_calls, input_lag_us;
    f32 scale;
};

void sim_run();                        // цикл до SDL_QUIT / ESC
const FrameStats& sim_stats();
void sim_set_vsync(bool enabled);      // true (по умолчанию) = 60 Гц; false = без лимита
void sim_set_bench_seconds(u32 seconds); // >0 — бенчмарк: печать FPS в stderr и выход
void sim_set_hud(bool enabled);          // отладочный слой (F1)

} // namespace fs
