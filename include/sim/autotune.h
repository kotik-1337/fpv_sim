#pragma once
#include "core/types.h"

namespace fs {

struct AutoTuneResult {
    bool ok;
    f32 p[3], i[3], d[3];   // в «конфигураторских» единицах Betaflight
};

// Twitch-автотюн по образцу ArduPilot: находит P/D с минимальным
// перерегулированием и bounce-back, затем применяет их через fc_set_pid.
AutoTuneResult autotune_run();

} // namespace fs
