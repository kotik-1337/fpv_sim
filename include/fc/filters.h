#pragma once
#include "core/types.h"

namespace fs {

// Biquad lowpass (RBJ cookbook), Direct Form I. Без динамических аллокаций.
class BiquadLPF {
public:
    BiquadLPF();
    void init(f32 sample_rate, f32 cutoff_hz);
    f32 apply(f32 x);
    f32 last() const;
private:
    f32 b0_, b1_, b2_, a1_, a2_;
    f32 x1_, x2_, y1_, y2_, y_;
};

} // namespace fs
