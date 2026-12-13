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
// TASK-15r: запись/воспроизведение входного таймлайна. record=true пишет
// record в path, иначе проигрывает path. nullptr/пусто выключает replay.
void sim_set_replay(const char* path, bool record);
// A4-13/A4-14: мир из `.loc`-файла вместо дефолтной open-локации от seed.
// watch=true перечитывает файл при изменении mtime и пересобирает мир.
void sim_set_location(const char* path, bool watch);

} // namespace fs
