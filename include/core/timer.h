#pragma once
#include "types.h"

namespace fs {

// Монотонные часы в микросекундах. Реализация — TASK-02 (Win/posix/emscripten).
u64 timer_now_us();

} // namespace fs
