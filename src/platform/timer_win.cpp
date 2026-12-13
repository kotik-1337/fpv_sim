#include "core/timer.h"
#if defined(_WIN32) && !defined(__EMSCRIPTEN__)   // A4-02: не мешаем Linux-ветке
#include <windows.h>

namespace fs {

u64 timer_now_us() {
    static const LARGE_INTEGER freq = []() {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    if (freq.QuadPart == 0) return 0;
    return static_cast<u64>(counter.QuadPart * 1000000LL / freq.QuadPart);
}

} // namespace fs
#endif // _WIN32 && !__EMSCRIPTEN__
