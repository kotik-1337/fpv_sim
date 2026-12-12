#pragma once
#include "types.h"

namespace fs {

// TASK-02: SDL2-окно и контекст OpenGL 2.1.
struct WindowDesc { u32 width, height; const char* title; bool vsync; };
bool platform_window_init(const WindowDesc& desc);
void platform_window_shutdown();
void platform_window_swap();
bool platform_window_poll_quit();
void platform_window_set_title(const char* title);
void platform_window_size(u32* w, u32* h);

u64 platform_now_us();

} // namespace fs
