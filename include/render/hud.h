#pragma once
#include "physics/physics.h"
#include "platform/hid.h"

namespace fs {

// A5-14: HUD рисуется в canvas фиксированного размера, который растягивается
// на окно. UI-слой использует те же координаты (см. ui_scale_input).
constexpr i32 HUD_CANVAS_W = 512;
constexpr i32 HUD_CANVAS_H = 256;

bool hud_init();
// HUD + draw list UI (если UI что-то нарисовал в этом кадре).
void hud_draw(const BodyState& s, const StickSample& in, bool armed);
void hud_shutdown();

} // namespace fs
