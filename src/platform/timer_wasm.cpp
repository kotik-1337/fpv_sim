#include "core/timer.h"
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

namespace fs {

u64 timer_now_us() {
    // emscripten_get_now() — монотонные миллисекунды с высоким разрешением
    return static_cast<u64>(emscripten_get_now() * 1000.0);
}

} // namespace fs
#endif // __EMSCRIPTEN__
