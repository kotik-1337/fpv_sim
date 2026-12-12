#pragma once
#include "physics/physics.h"
#include "platform/hid.h"

namespace fs {

bool hud_init();
void hud_draw(const BodyState& s, const StickSample& in, bool mode2);
void hud_shutdown();

} // namespace fs
