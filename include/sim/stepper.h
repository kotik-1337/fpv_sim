#pragma once
#include "core/types.h"

namespace fs {

// Fixed-timestep accumulator. f64 только здесь (защита от дрейфа за часы).
class FixedStepper {
public:
    FixedStepper() : acc_(0.0) {}
    void reset();
    u32  advance(f64 delta_s);   // число шагов PHYS_DT в этом кадре
    f32  alpha() const;          // interp-коэффициент [0,1)
    f64  accumulator() const;
private:
    f64 acc_;
};

} // namespace fs
