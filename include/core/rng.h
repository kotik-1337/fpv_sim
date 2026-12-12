#pragma once
#include "types.h"

namespace fs {

// PCG-XSH-RR: детерминированный, 64-bit состояние, период 2^64.
class Rng32 {
public:
    explicit Rng32(u32 seed);
    u32 next_u32();
    f32 next_f32();                 // [0,1), 24 бит мантиссы
    f32 range(f32 lo, f32 hi);
    i32 range_i(i32 lo, i32 hi);
private:
    u64 state_;
};

} // namespace fs
