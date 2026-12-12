/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/filters.h"
#include "core/math.h"

namespace fs {

BiquadLPF::BiquadLPF()
    : b0_(1), b1_(0), b2_(0), a1_(0), a2_(0),
      x1_(0), x2_(0), y1_(0), y2_(0), y_(0) {}

void BiquadLPF::init(f32 sample_rate, f32 cutoff_hz) {
    if (cutoff_hz <= 0.0f || sample_rate <= 0.0f) {
        b0_ = 1; b1_ = b2_ = a1_ = a2_ = 0;
    } else {
        const f32 w0 = 2.0f * PI * cutoff_hz / sample_rate;
        const f32 cosw = cosf(w0);
        const f32 alpha = sinf(w0) / (2.0f * 0.70710678f);
        const f32 a0 = 1.0f + alpha;
        b0_ = ((1.0f - cosw) * 0.5f) / a0;
        b1_ = (1.0f - cosw) / a0;
        b2_ = b0_;
        a1_ = (-2.0f * cosw) / a0;
        a2_ = (1.0f - alpha) / a0;
    }
    x1_ = x2_ = y1_ = y2_ = y_ = 0.0f;
}

f32 BiquadLPF::apply(f32 x) {
    y_ = b0_*x + b1_*x1_ + b2_*x2_ - a1_*y1_ - a2_*y2_;
    x2_ = x1_; x1_ = x;
    y2_ = y1_; y1_ = y_;
    return y_;
}

f32 BiquadLPF::last() const { return y_; }

} // namespace fs
