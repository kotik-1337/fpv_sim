#pragma once
#include <cstdint>
#include <type_traits>

namespace fs {

using f32 = float;
using f64 = double;
using u8  = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i8  = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;

// POD-типы: без конструкторов, trivially copyable — можно копировать в snapshot'ы.
struct Vec3 { f32 x, y, z; };
struct Quat { f32 w, x, y, z; };   // w-first, Hamilton
struct Mat3 { f32 m[9]; };          // row-major
struct Mat4 { f32 m[16]; };         // column-major (OpenGL)

constexpr f32 PI      = 3.14159265359f;
constexpr f32 DEG2RAD = PI / 180.0f;
constexpr f32 RAD2DEG = 180.0f / PI;

static_assert(sizeof(Vec3) == 12, "Vec3 layout");
static_assert(sizeof(Quat) == 16, "Quat layout");
static_assert(sizeof(Mat3) == 36, "Mat3 layout");
static_assert(sizeof(Mat4) == 64, "Mat4 layout");
static_assert(std::is_trivially_copyable<Vec3>::value, "Vec3 must be POD");
static_assert(std::is_trivially_copyable<Quat>::value, "Quat must be POD");

} // namespace fs
