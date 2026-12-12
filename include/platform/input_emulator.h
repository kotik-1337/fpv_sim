#pragma once
#include "core/types.h"

namespace fs {

// Чистая функция: SDL scan-code массив → целевые каналы 1000..2000.
// keys Индексируется SDL_SCANCODE_*, 1 = нажата.
void emulator_targets(const u8* keys, i16 out[4]);

constexpr i16 EMU_STEP = 25;   // рамп: полный ход стика ~0.33 с (60 Гц × 25 count)

} // namespace fs
