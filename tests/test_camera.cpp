#include "render/camera.h"
#include "core/math.h"
#include <cstdio>
#include <cmath>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static bool near(f32 a, f32 b, f32 eps = 2e-5f) {
    return std::fabs(a - b) <= eps;
}

// A3-14: clamp диапазонов FOV/tilt/offset; NaN → дефолт.
static void test_clamp() {
    const CameraSettings d = camera_defaults();
    CHECK(near(d.fov_deg, 95.0f));
    CHECK(near(d.tilt_deg, 0.0f));
    CHECK(near(d.offset_x, 0.07f));
    CHECK(near(d.offset_y, 0.0f));
    CHECK(near(d.offset_z, 0.015f));

    CameraSettings hi = d;
    hi.fov_deg = 200.0f; hi.tilt_deg = 90.0f;
    hi.offset_x = 5.0f; hi.offset_y = -5.0f; hi.offset_z = 5.0f;
    hi = camera_clamp(hi);
    CHECK(near(hi.fov_deg, 120.0f));
    CHECK(near(hi.tilt_deg, 45.0f));
    CHECK(near(hi.offset_x, 0.2f));
    CHECK(near(hi.offset_y, -0.2f));
    CHECK(near(hi.offset_z, 0.2f));

    CameraSettings lo = d;
    lo.fov_deg = -10.0f; lo.tilt_deg = -10.0f;
    lo = camera_clamp(lo);
    CHECK(near(lo.fov_deg, 60.0f));
    CHECK(near(lo.tilt_deg, 0.0f));

    CameraSettings nan = d;
    nan.fov_deg = std::nanf(""); nan.tilt_deg = std::nanf(""); nan.offset_x = std::nanf("");
    nan = camera_clamp(nan);
    CHECK(near(nan.fov_deg, 95.0f));   // NaN → дефолт
    CHECK(near(nan.tilt_deg, 0.0f));
    CHECK(near(nan.offset_x, 0.07f));
}

// A3-14: сеттер сохраняет значения и клампит их.
static void test_get_set() {
    const CameraSettings saved = camera_settings();
    CameraSettings s = saved;
    s.fov_deg = 100.0f; s.tilt_deg = 10.0f;
    camera_set(s);
    CHECK(near(camera_settings().fov_deg, 100.0f));
    CHECK(near(camera_settings().tilt_deg, 10.0f));

    s.fov_deg = 1000.0f; s.tilt_deg = -1000.0f;
    camera_set(s);
    CHECK(near(camera_settings().fov_deg, 120.0f));
    CHECK(near(camera_settings().tilt_deg, 0.0f));
    camera_set(saved);
}

// A3-14: FOV → матрица проекции: крайние значения дают разные углы.
static void test_fov() {
    CameraSettings s = camera_defaults();
    const f32 a = 16.0f / 9.0f;
    s.fov_deg = 60.0f;  const Mat4 p60  = camera_projection(s, a);
    s.fov_deg = 95.0f;  const Mat4 p95  = camera_projection(s, a);
    s.fov_deg = 120.0f; const Mat4 p120 = camera_projection(s, a);

    // m[5] = 1 / tan(fovy/2)
    CHECK(near(p60.m[5],  1.0f / std::tan(30.0f * DEG2RAD)));
    CHECK(near(p95.m[5],  1.0f / std::tan(47.5f * DEG2RAD)));
    CHECK(near(p120.m[5], 1.0f / std::tan(60.0f * DEG2RAD)));
    CHECK(p60.m[5] > p95.m[5]);
    CHECK(p95.m[5] > p120.m[5]);
    // Узкий FOV «увеличивает» край кадра сильнее, чем широкий.
    CHECK(p60.m[5] > p120.m[5] * 2.0f);

    // Near/far: z=-NEAR → NDC -1, z=-FAR → NDC +1.
    const f32 zn = (p95.m[10] * -CAM_NEAR + p95.m[14]) / CAM_NEAR;
    const f32 zf = (p95.m[10] * -CAM_FAR + p95.m[14]) / CAM_FAR;
    CHECK(near(zn, -1.0f, 1e-4f));
    CHECK(near(zf,  1.0f, 1e-4f));
}

// A3-14: aspect берётся из окна; 16:9 vs 4:3 не растягивает картинку.
static void test_aspect() {
    const CameraSettings d = camera_defaults();
    const Mat4 p169 = camera_projection(d, 16.0f / 9.0f);
    const Mat4 p43  = camera_projection(d, 4.0f / 3.0f);

    // Вертикальный угол одинаков, m[0] = m[5]/aspect → пиксели не растянуты.
    CHECK(near(p169.m[5], p43.m[5]));
    CHECK(near(p169.m[0] * (16.0f / 9.0f), p43.m[0] * (4.0f / 3.0f)));
    CHECK(!near(p169.m[0], p43.m[0]));

    const f32 saved = camera_aspect();
    camera_set_aspect(4.0f / 3.0f);
    CHECK(near(camera_aspect(), 4.0f / 3.0f));
    camera_set_aspect(0.0f);                       // 0/NaN → дефолт 16:9
    CHECK(near(camera_aspect(), 1280.0f / 720.0f));
    camera_set_aspect(saved);
}

// A3-14: tilt 0 совпадает с прежней камерой; tilt>0 смотрит вверх.
static void test_tilt_view() {
    const Vec3 p{1.0f, 2.0f, 3.0f};
    const Quat q = q_axis_angle(Vec3{0, 1, 0}, 0.4f);
    const CameraSettings d = camera_defaults();   // tilt 0

    // Прежняя камера: eye = p + R*offset, fwd = R*x, up = R*z.
    const Vec3 eye = v3_add(p, q_rotate(q, Vec3{d.offset_x, d.offset_y, d.offset_z}));
    const Vec3 fwd = q_rotate(q, Vec3{1, 0, 0});
    const Vec3 up  = q_rotate(q, Vec3{0, 0, 1});
    const Mat4 old = mat4_look_at(eye, v3_add(eye, fwd), up);
    const Mat4 v0 = camera_view(p, q, d);
    for (u32 i = 0; i < 16; ++i) CHECK(near(v0.m[i], old.m[i]));

    // Tilt наклоняет вверх вокруг правой оси: f.z растёт, right не меняется.
    CameraSettings t = d;
    t.tilt_deg = 30.0f;
    const Mat4 vt = camera_view(Vec3{0, 0, 0}, Quat{1, 0, 0, 0}, t);
    const Vec3 fwd_t = {-vt.m[2], -vt.m[6], -vt.m[10]};
    CHECK(near(fwd_t.z, std::sin(30.0f * DEG2RAD), 1e-5f));
    CHECK(near(vt.m[0], 0.0f) && near(vt.m[4], -1.0f) && near(vt.m[8], 0.0f));
}

// A3-14: offset камеры от центра дрона попадает в view-матрицу.
static void test_offset() {
    const CameraSettings d = camera_defaults();
    const Mat4 v = camera_view(Vec3{0, 0, 0}, Quat{1, 0, 0, 0}, d);
    // Для identity-ориентации: m12 = offset_y, m13 = -offset_z, m14 = offset_x.
    CHECK(near(v.m[12], d.offset_y));
    CHECK(near(v.m[13], -d.offset_z));
    CHECK(near(v.m[14], d.offset_x));
}

int main() {
    test_clamp();
    test_get_set();
    test_fov();
    test_aspect();
    test_tilt_view();
    test_offset();
    if (failures) {
        std::printf("test_camera: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_camera: PASS\n");
    return 0;
}
