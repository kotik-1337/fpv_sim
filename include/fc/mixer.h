#pragma once
#include "fc/fc_api.h"
#include "core/types.h"

namespace fs {

// QUADX: строки roll/pitch/yaw, столбцы моторы.
void fc_mix(const FCConfig& cfg, const f32 pidsum[3], f32 throttle,
            f32 out[4]);

} // namespace fs
