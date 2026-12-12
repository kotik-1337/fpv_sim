#pragma once
#include "core/types.h"

namespace fs {

constexpr u32 WT_SAMPLES = 256;
constexpr u32 WT_MIPS = 4;
constexpr u32 WT_HARMONICS = 8;

// Таблица с ограничением полосы: уровень m содержит гармоники 1..(8>>m).
const f32* wavetable(u32 mip);

} // namespace fs
