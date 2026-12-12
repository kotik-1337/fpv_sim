#pragma once
#include "fc/fc_api.h"
#include "core/types.h"

namespace fs {

// Максимальная угловая скорость, °/с (Betaflight Actual rates = 670).
constexpr f32 FC_MAX_RATE = 670.0f;

// Expo + rate в стиле Betaflight. raw и result — [-1,1].
f32 fc_rc_command(f32 raw, f32 expo, f32 center, f32 rate);

// Betaflight RATES_TYPE_ACTUAL: center_dps + (max-center)*expo-кривая.
f32 fc_actual_rate_dps(f32 raw, f32 center_dps, f32 max_dps, f32 expo);

} // namespace fs
