#include "sim/loop.h"
#include "sim/stepper.h"
#include "core/platform.h"
#include "core/timer.h"
#include "core/constants.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdio>

namespace fs {

namespace {
FrameStats g_stats = {0, 0, 0, 0, 0, 0, 0, 1.0f};
FixedStepper g_stepper;
bool g_vsync = true;
u32 g_bench_seconds = 0;
}

void sim_set_vsync(bool enabled) { g_vsync = enabled; }
void sim_set_bench_seconds(u32 seconds) { g_bench_seconds = seconds; }

void sim_run() {
    WindowDesc desc = {1280, 720, "ACE FPV Sim — TASK-02 (fixed 1 kHz)", g_vsync};
    if (!platform_window_init(desc)) {
        std::fprintf(stderr, "window init failed: %s\n", SDL_GetError());
        return;
    }

    u64 last = timer_now_us();
    u64 hud_start = last;
    u64 bench_start = last;
    u32 frames = 0, ticks = 0;
    u64 bench_frames = 0, bench_ticks = 0;

    while (!platform_window_poll_quit()) {
        const u64 now = timer_now_us();
        const f64 delta = static_cast<f64>(now - last) * 1e-6;
        last = now;

        const u64 render_start = now;
        const u32 steps = g_stepper.advance(delta);
        ticks += steps;

        // TASK-03…: phys_step / fc_step / HID отсутствуют — только счётчик тиков.
        g_stats.steps = steps;

        glViewport(0, 0, 1280, 720);
        glClearColor(0.05f, 0.07f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        platform_window_swap();

        g_stats.render_ms = static_cast<f32>(timer_now_us() - render_start) * 1e-3f;
        ++frames;

        if (g_bench_seconds) {
            ++bench_frames;
            bench_ticks += steps;
            if (now - bench_start >= static_cast<u64>(g_bench_seconds) * 1000000ull) {
                const f64 bench_fps = static_cast<f64>(bench_frames) * 1000000.0 /
                                      static_cast<f64>(now - bench_start);
                std::fprintf(stderr, "BENCH vsync=%d fps=%.1f frames=%llu ticks=%llu\n",
                             g_vsync ? 1 : 0, bench_fps,
                             static_cast<unsigned long long>(bench_frames),
                             static_cast<unsigned long long>(bench_ticks));
                break;
            }
        }

        if (now - hud_start >= 500000ull) {
            const f64 fps = static_cast<f64>(frames) * 1000000.0 /
                            static_cast<f64>(now - hud_start);
            char title[160];
            std::snprintf(title, sizeof(title),
                "ACE FPV Sim | FPS %.0f | ticks %u | alpha %.3f | steps/frame %u",
                fps, ticks, static_cast<double>(g_stepper.alpha()), steps);
            platform_window_set_title(title);
            hud_start = now;
            frames = 0;
        }
    }

    platform_window_shutdown();
}

const FrameStats& sim_stats() { return g_stats; }

} // namespace fs
