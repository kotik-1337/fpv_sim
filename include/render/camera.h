#pragma once
#include "core/types.h"
#include "core/math.h"

namespace fs {

// A3-14: настройки FPV-камеры. POD, без heap — можно хранить в статике и снапшотах.
struct CameraSettings {
    f32 fov_deg;   // вертикальный FOV, 60…120°
    f32 tilt_deg;  // наклон камеры вверх относительно корпуса, 0…45°
    f32 offset_x;  // смещение от центра дрона: вперёд, м
    f32 offset_y;  //                            вбок, м
    f32 offset_z;  //                            вверх, м
};

constexpr f32 CAM_FOV_MIN = 60.0f;
constexpr f32 CAM_FOV_MAX = 120.0f;
constexpr f32 CAM_TILT_MIN = 0.0f;
constexpr f32 CAM_TILT_MAX = 45.0f;
constexpr f32 CAM_OFFSET_LIMIT = 0.2f;
constexpr f32 CAM_NEAR = 0.04f;
constexpr f32 CAM_FAR = 400.0f;

CameraSettings camera_defaults();
CameraSettings camera_clamp(CameraSettings s);   // clamp диапазонов; NaN → дефолт
CameraSettings camera_settings();
void camera_set(const CameraSettings& s);        // сохраняет с clamp

// Aspect окна (ширина/высота) для проекции; по умолчанию 16:9.
void camera_set_aspect(f32 aspect);
f32 camera_aspect();

// Чистые функции проекции/view (без GL) — тестируются в tests/test_camera.cpp.
Mat4 camera_projection(const CameraSettings& s, f32 aspect);
Mat4 camera_view(Vec3 body_p, Quat body_q, const CameraSettings& s);

} // namespace fs
