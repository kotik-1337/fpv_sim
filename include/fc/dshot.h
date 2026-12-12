#pragma once
#include "core/types.h"

namespace fs {

// DShot — цифровой протокол: команда уже нормализована 0..1,
// здесь только защита от выхода за диапазон и «мертвая зона» снизу.
f32 fc_dshot_clamp(f32 value);

} // namespace fs
