#include "core/platform.h"
#include "platform/mouse.h"
#include <SDL.h>

namespace fs {

namespace {
SDL_Window* g_window = nullptr;
SDL_GLContext g_gl = nullptr;
}

bool platform_window_init(const WindowDesc& desc) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) return false;

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    g_window = SDL_CreateWindow(desc.title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        static_cast<int>(desc.width), static_cast<int>(desc.height),
        SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
    if (!g_window) return false;

    g_gl = SDL_GL_CreateContext(g_window);
    if (!g_gl) return false;

    SDL_GL_SetSwapInterval(desc.vsync ? 1 : 0);   // 1 = vsync, 0 = без лимита
    return true;
}

void platform_window_shutdown() {
    if (g_gl) { SDL_GL_DeleteContext(g_gl); g_gl = nullptr; }
    if (g_window) { SDL_DestroyWindow(g_window); g_window = nullptr; }
    SDL_Quit();
}

void platform_window_swap() {
    if (g_window) SDL_GL_SwapWindow(g_window);
}

bool platform_window_poll_quit() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) return true;
        // A5-14: Esc больше не закрывает приложение здесь — он открывает/закрывает
        // меню UI (sim/loop.cpp), выход через пункт QUIT или закрытие окна.
        // A4-08: mouse plumbing для UI (координаты — экранные px окна).
        switch (e.type) {
        case SDL_MOUSEMOTION:
            platform_mouse_motion(static_cast<float>(e.motion.x),
                                  static_cast<float>(e.motion.y));
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT)
                platform_mouse_button(e.type == SDL_MOUSEBUTTONDOWN);
            break;
        case SDL_MOUSEWHEEL:
            platform_mouse_wheel(static_cast<float>(e.wheel.y));
            break;
        default:
            break;
        }
    }
    return false;
}

void platform_window_set_title(const char* title) {
    if (g_window) SDL_SetWindowTitle(g_window, title);
}

void platform_window_size(u32* w, u32* h) {
    int sw = 1280, sh = 720;
    if (g_window) SDL_GetWindowSize(g_window, &sw, &sh);
    if (w) *w = static_cast<u32>(sw > 0 ? sw : 1);
    if (h) *h = static_cast<u32>(sh > 0 ? sh : 1);
}

} // namespace fs
