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

// Один динамический notch (RBJ), частота следует за RPM винта.
class DynNotch {
public:
    DynNotch();
    void init(f32 sample_rate, f32 q);
    f32 apply(f32 x, f32 center_hz);   // обновляет коэффициенты при смене > 5 Гц
    void reset();
private:
    f32 fs_, q_, last_center_;
    f32 b0_, b1_, b2_, a1_, a2_;
    f32 x1_, x2_, y1_, y2_;
    void coefficients(f32 center_hz);
};

// 3 оси × 4 мотора: по одному notch на каждый винт (как BF RPM filter).
class RpmNotchBank {
public:
    void init(f32 sample_rate);
    f32 apply(u32 axis, f32 x, const f32 rpm[4]);
    void reset();
private:
    DynNotch notch_[3][4];
};

} // namespace fs
