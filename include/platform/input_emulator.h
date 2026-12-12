#pragma once
#include "core/types.h"

namespace fs {

// Чистая функция: SDL scan-code массив → целевые каналы 1000..2000.
// keys Индексируется SDL_SCANCODE_*, 1 = нажата.
void emulator_targets(const u8* keys, i16 out[4]);

constexpr i16 EMU_STEP = 40;   // скорость рампа стика за один poll (~1 кГц → 40 мс на ход)

} // namespace fs
