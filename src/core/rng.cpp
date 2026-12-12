#include "core/rng.h"

namespace fs {

namespace {
constexpr u64 PCG_INC = 1442695040888963407ull;
constexpr u64 PCG_MUL = 6364136223846793005ull;
}

Rng32::Rng32(u32 seed) : state_(0u) {
    (void)next_u32();
    state_ += static_cast<u64>(seed);
    (void)next_u32();
}

u32 Rng32::next_u32() {
    const u64 old = state_;
    state_ = old * PCG_MUL + PCG_INC;
    const u32 xorshifted = static_cast<u32>(((old >> 18u) ^ old) >> 27u);
    const u32 rot = static_cast<u32>(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((-rot) & 31u));
}

f32 Rng32::next_f32() {
    return static_cast<f32>(next_u32() >> 8u) * (1.0f / 16777216.0f);
}

f32 Rng32::range(f32 lo, f32 hi) {
    return lo + (hi - lo) * next_f32();
}

i32 Rng32::range_i(i32 lo, i32 hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<i32>(next_u32() % static_cast<u32>(hi - lo + 1));
}

} // namespace fs
