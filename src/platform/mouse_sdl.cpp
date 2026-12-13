#include "platform/mouse.h"

namespace fs {

namespace {
// Накопитель между событиями SDL и кадровым опросом UI.
MouseState g_mouse = {0.0f, 0.0f, false, false, false, 0.0f};
} // namespace

void platform_mouse_motion(float x, float y) {
    g_mouse.x = x;
    g_mouse.y = y;
}

void platform_mouse_button(bool down) {
    if (down && !g_mouse.down) g_mouse.clicked = true;
    g_mouse.down = down;
}

void platform_mouse_wheel(float dy) {
    g_mouse.wheel = true;
    g_mouse.wheel_dy += dy;
}

MouseState platform_mouse_poll() {
    const MouseState out = g_mouse;
    g_mouse.clicked = false;
    g_mouse.wheel = false;
    g_mouse.wheel_dy = 0.0f;
    return out;
}

} // namespace fs
