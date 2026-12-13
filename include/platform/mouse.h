#pragma once
#include "core/types.h"

namespace fs {

// A4-08: состояние мыши за кадр. Координаты — экранные пиксели окна,
// origin в левом верхнем углу (как у SDL_MOUSEMOTION).
struct MouseState {
    float x, y;
    bool  down;      // левая кнопка удерживается
    bool  clicked;   // было нажатие с прошлого опроса (edge)
    bool  wheel;     // колесо двигалось с прошлого опроса
    float wheel_dy;  // суммарная вертикальная дельта колеса за кадр
};

// Забирает накопленное состояние и сбрасывает edge-флаги (clicked/wheel).
// Вызывается UI-слоем (Agent 5) раз в кадр; события копит window_sdl.cpp.
MouseState platform_mouse_poll();

// Поток событий SDL → накопитель. Вызывается только из platform_window_poll_quit().
void platform_mouse_motion(float x, float y);
void platform_mouse_button(bool down);
void platform_mouse_wheel(float dy);

} // namespace fs
