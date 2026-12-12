#include "sim/stepper.h"
#include "core/constants.h"
#include "core/log.h"

namespace fs {

void FixedStepper::reset() { acc_ = 0.0; }

u32 FixedStepper::advance(f64 delta_s) {
    if (delta_s < 0.0) delta_s = 0.0;
    if (delta_s > static_cast<f64>(MAX_FRAME_DELTA_S))
        delta_s = static_cast<f64>(MAX_FRAME_DELTA_S);

    acc_ += delta_s;
    u32 steps = 0;
    while (acc_ >= static_cast<f64>(PHYS_DT) && steps < MAX_CATCHUP_STEPS) {
        acc_ -= static_cast<f64>(PHYS_DT);
        ++steps;
    }
    if (steps == MAX_CATCHUP_STEPS) {
        FS_LOG(LogLevel::Warn, "fixed stepper: catchup limit, dropping %.1f ms",
               acc_ * 1000.0);
        acc_ = 0.0;   // spiral of death: дроп
    }
    return steps;
}

f32 FixedStepper::alpha() const {
    return static_cast<f32>(acc_ / static_cast<f64>(PHYS_DT));
}

f64 FixedStepper::accumulator() const { return acc_; }

} // namespace fs
