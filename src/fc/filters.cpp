/* Алгоритмы основаны на публичной документации Betaflight 4.x.
 * LICENSE: GPL-3.0-or-later (совместимость с upstream). */
#include "fc/filters.h"
#include "core/math.h"
#include "core/constants.h"
#include <algorithm>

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

DynNotch::DynNotch()
    : fs_(1000.0f), q_(1.5f), last_center_(-1.0f),
      b0_(1), b1_(0), b2_(1), a1_(0), a2_(0),
      x1_(0), x2_(0), y1_(0), y2_(0) {}

void DynNotch::coefficients(f32 center_hz) {
    const f32 f = clampf(center_hz, NOTCH_MIN_HZ, NOTCH_MAX_HZ);
    const f32 w0 = 2.0f * PI * f / fs_;
    const f32 c = cosf(w0), alpha = sinf(w0) / (2.0f * q_);
    const f32 a0 = 1.0f + alpha;
    b0_ = 1.0f / a0;
    b1_ = (-2.0f * c) / a0;
    b2_ = 1.0f / a0;
    a1_ = (-2.0f * c) / a0;
    a2_ = (1.0f - alpha) / a0;
    last_center_ = f;
}

void DynNotch::init(f32 sample_rate, f32 q) {
    fs_ = sample_rate;
    q_ = q;
    last_center_ = -1.0f;
    x1_ = x2_ = y1_ = y2_ = 0.0f;
    coefficients(200.0f);
}

f32 DynNotch::apply(f32 x, f32 center_hz) {
    const f32 f = clampf(center_hz, NOTCH_MIN_HZ, NOTCH_MAX_HZ);
    if (std::fabs(f - last_center_) > 5.0f) {
        coefficients(f);
        // Сброс состояния при смене коэффициентов: иначе Direct Form I
        // даёт огромные переходные процессы при скачке RPM.
        x1_ = x2_ = y1_ = y2_ = 0.0f;
    }
    const f32 y = b0_*x + b1_*x1_ + b2_*x2_ - a1_*y1_ - a2_*y2_;
    x2_ = x1_; x1_ = x;
    y2_ = y1_; y1_ = y;
    return y;
}

void DynNotch::reset() {
    last_center_ = -1.0f;
    x1_ = x2_ = y1_ = y2_ = 0.0f;
    coefficients(200.0f);
}

void RpmNotchBank::init(f32 sample_rate) {
    for (u32 a = 0; a < 3; ++a)
        for (u32 m = 0; m < 4; ++m)
            notch_[a][m].init(sample_rate, 0.7f);   // Q<1 — широкий, без резонанса
}

f32 RpmNotchBank::apply(u32 axis, f32 x, const f32 rpm[4]) {
    // BUG-06: если все центры совпали (например, все зажаты в 400 Гц),
    // параллельная схема sum-3x инвертирует и усиливает сигнал. В этом случае
    // применяем один notch вместо четырёх.
    f32 centers[4];
    f32 lo = 1e9f, hi = -1e9f;
    for (u32 m = 0; m < 4; ++m) {
        centers[m] = clampf(rpm[m] * static_cast<f32>(PROP_BLADES * NOTCH_HARMONIC) / 60.0f,
                            NOTCH_MIN_HZ, NOTCH_MAX_HZ);
        lo = std::min(lo, centers[m]);
        hi = std::max(hi, centers[m]);
    }
    if (hi - lo < 10.0f)
        return notch_[axis][0].apply(x, centers[0]);

    f32 sum = 0.0f;
    for (u32 m = 0; m < 4; ++m)
        sum += notch_[axis][m].apply(x, centers[m]);
    return sum - 3.0f * x;
}

void RpmNotchBank::reset() {
    for (u32 a = 0; a < 3; ++a)
        for (u32 m = 0; m < 4; ++m)
            notch_[a][m].reset();
}

} // namespace fs
