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

} // namespace fs
