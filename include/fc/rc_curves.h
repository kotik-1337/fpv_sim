#pragma once
#include "fc/fc_api.h"
#include "core/types.h"

namespace fs {

// Максимальная угловая скорость (рад/с) для стика на 100%.
constexpr f32 FC_MAX_RATE = 8.0f;

// Expo + rate в стиле Betaflight. raw и result — [-1,1].
f32 fc_rc_command(f32 raw, f32 expo, f32 center, f32 rate);

} // namespace fs
