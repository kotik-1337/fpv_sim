#include "core/timer.h"

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
#include <time.h>

namespace fs {

// A4-02: монотонное время для шагов физики и timestamp HID-отчётов.
u64 timer_now_us() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<u64>(ts.tv_sec) * 1000000ull +
           static_cast<u64>(ts.tv_nsec) / 1000ull;
}

} // namespace fs

#endif // __linux__ && !__EMSCRIPTEN__
