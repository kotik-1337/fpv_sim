#pragma once
#include "core/types.h"

namespace fs {

constexpr u32 TEX_SIZE = 256;

// Статический RGBA-буфер 256×256, сгенерированный один раз на старте.
const u8* texture_ground();

} // namespace fs
