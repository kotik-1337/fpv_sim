#include "sim/loop.h"
#include "sim/stepper.h"
#include "core/platform.h"
#include "core/timer.h"
#include "core/constants.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdio>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace fs {

namespace {
FrameStats g_stats = {0, 0, 0, 0, 0, 0, 0, 1.0f};
FixedStepper g_stepper;
bool g_vsync = true;
u32 g_bench_seconds = 0;

u64 g_last = 0, g_hud_start = 0, g_bench_start = 0;
u32 g_frames = 0, g_ticks = 0;
u64 g_bench_frames = 0, g_bench_ticks = 0;
}

void sim_set_vsync(bool enabled) { g_vsync = enabled; }
void sim_set_bench_seconds(u32 seconds) { g_bench_seconds = seconds; }

static void sim_frame() {
    const u64 now = timer_now_us();
    const f64 delta = static_cast<f64>(now - g_last) * 1e-6;
    g_last = now;

    const u64 render_start = now;
    const u32 steps = g_stepper.advance(delta);
    g_ticks += steps;
    g_stats.steps = steps;

    // TASK-04+: phys_step / fc_step / HID
    glViewport(0, 0, 1280, 720);
    glClearColor(0.05f, 0.07f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    platform_window_swap();

    g_stats.render_ms = static_cast<f32>(timer_now_us() - render_start) * 1e-3f;
    ++g_frames;

    if (g_bench_seconds) {
        ++g_bench_frames;
        g_bench_ticks += steps;
        if (now - g_bench_start >= static_cast<u64>(g_bench_seconds) * 1000000ull) {
            const f64 fps = static_cast<f64>(g_bench_frames) * 1000000.0 /
                            static_cast<f64>(now - g_bench_start);
            std::fprintf(stderr, "BENCH vsync=%d fps=%.1f frames=%llu ticks=%llu\n",
                         g_vsync ? 1 : 0, fps,
                         static_cast<unsigned long long>(g_bench_frames),
                         static_cast<unsigned long long>(g_bench_ticks));
            g_bench_seconds = 0;
        }
    }

    if (now - g_hud_start >= 500000ull) {
        const f64 fps = static_cast<f64>(g_frames) * 1000000.0 /
                        static_cast<f64>(now - g_hud_start);
        char title[160];
        std::snprintf(title, sizeof(title),
            "ACE FPV Sim | FPS %.0f | ticks %u | alpha %.3f | steps/frame %u",
            fps, g_ticks, static_cast<double>(g_stepper.alpha()), steps);
        platform_window_set_title(title);
        g_hud_start = now;
        g_frames = 0;
    }
}

void sim_run() {
    WindowDesc desc = {1280, 720, "ACE FPV Sim — fixed 1 kHz", g_vsync};
    if (!platform_window_init(desc)) {
        std::fprintf(stderr, "window init failed: %s\n", SDL_GetError());
        return;
    }

    g_last = timer_now_us();
    g_hud_start = g_last;
    g_bench_start = g_last;
    g_frames = 0; g_ticks = 0;
    g_bench_frames = 0; g_bench_ticks = 0;

#ifdef __EMSCRIPTEN__
    // Браузер требует возврата управления в event loop — use rAF через main loop.
    emscripten_set_main_loop([]() {
        if (platform_window_poll_quit()) {
            emscripten_cancel_main_loop();
            platform_window_shutdown();
            return;
        }
        sim_frame();
    }, 0, 1);
#else
    while (!platform_window_poll_quit()) sim_frame();
    platform_window_shutdown();
#endif
}

const FrameStats& sim_stats() { return g_stats; }

} // namespace fs
