#pragma once
#include "core/types.h"

namespace fs {

bool audio_init();                 // SDL audio, 44.1 кГц, один callback
void audio_shutdown();

// Вызывается из главного цикла после физики: rpm в оборотах/мин.
void audio_set_motors(const f32 rpm[4], const f32 throttle[4], f32 airspeed);
void audio_impact(f32 strength);   // короткий noise burst
u32  audio_underruns();

} // namespace fs
