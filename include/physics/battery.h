#pragma once
#include "core/types.h"

namespace fs {

struct BatteryState {
    f32 soc;    // 0..1
    f32 vpol;   // polarization, В
    f32 vbat;   // pack voltage, В
};

// Линейная интерполяция таблицы BATT_OCV (soc 1.0 → 0.0).
f32 battery_ocv(f32 soc);

void battery_init(BatteryState& b);
// Thevenin + кулонометрия. Возвращает новое напряжение пакета.
f32 battery_step(BatteryState& b, f32 current, f32 dt);

} // namespace fs
