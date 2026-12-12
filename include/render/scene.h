#pragma once
#include "world/track.h"
#include "physics/physics.h"

namespace fs {

bool render_init(const Track& track);
void render_draw(const BodyState& state);
void render_shutdown();
u32 render_vertex_count();

} // namespace fs
