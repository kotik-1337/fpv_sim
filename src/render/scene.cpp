#include "render/scene.h"
#include "render/gfx.h"
#include "render/gfx_ext.h"
#include "render/dynres.h"
#include "render/camera.h"
#include "world/lap.h"
#include "world/gate_pass.h"
#include "world/structures.h"
#include "world/texture_gen.h"
#include "world/world_gen.h"
#include "world/world_bake.h"
#include "world/terrain.h"
#include "core/constants.h"
#include "core/math.h"
#include "core/timer.h"
#include "physics/params.h"
#include <cstdio>
#include <cstdlib>

namespace fs {

namespace {

struct Vertex {
    f32 p[3], n[3], uv[2], c[3];
};

Vertex g_verts[MAX_VERTS];
u32 g_count = 0;
u32 g_static_vbo = 0, g_drone_vbo = 0, g_tex = 0, g_drone_tex = 0;
u32 g_shadow_vbo = 0, g_shadow_tex = 0;
u32 g_static_count = 0, g_drone_count = 0;
Mat4 g_static_model = mat4_identity();

// A3-37: индикация ворот. Один квад в плоскости ворот на цвет состояния
// (эмиссивная палитра A3-34) + белая 1x1 текстура.
enum IndSlot : u32 {
    IND_NEXT_OK = 0,     // NEXT, подлёт с правильной стороны
    IND_NEXT_BACK,       // NEXT, с обратной стороны
    IND_FINISH,          // старт/финиш
    IND_PASSED,          // PASSED (приглушённый)
    IND_FLASH_WHITE,     // вспышка PASS
    IND_FLASH_WRONG,     // вспышка WRONG
    IND_SLOT_COUNT
};
u32 g_ind_vbo[IND_SLOT_COUNT] = {0};
u32 g_ind_tex = 0;

// A3-13: проекция точки мира в NDC через VP-матрицу (column-major).
Vec3 project_ndc(const Mat4& vp, Vec3 p) {
    const f32* m = vp.m;
    const f32 x = m[0]*p.x + m[4]*p.y + m[8]*p.z + m[12];
    const f32 y = m[1]*p.x + m[5]*p.y + m[9]*p.z + m[13];
    const f32 w = m[3]*p.x + m[7]*p.y + m[11]*p.z + m[15];
    const f32 iw = (w != 0.0f) ? 1.0f / w : 0.0f;
    return Vec3{x * iw, y * iw, 0.0f};
}

void push(Vec3 p, Vec3 n, f32 u, f32 v, Vec3 c) {
    if (g_count >= MAX_VERTS) return;
    Vertex& o = g_verts[g_count++];
    o.p[0]=p.x; o.p[1]=p.y; o.p[2]=p.z;
    o.n[0]=n.x; o.n[1]=n.y; o.n[2]=n.z;
    o.uv[0]=u; o.uv[1]=v;
    o.c[0]=c.x; o.c[1]=c.y; o.c[2]=c.z;
}

void push_quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n, Vec3 col) {
    push(a,n,0,0,col); push(b,n,1,0,col); push(c,n,1,1,col);
    push(a,n,0,0,col); push(c,n,1,1,col); push(d,n,0,1,col);
}

Vec3 box_corner(Vec3 p, Quat q, Vec3 h, u32 i) {
    const Vec3 local = {
        (i & 1) ? h.x : -h.x,
        (i & 2) ? h.y : -h.y,
        (i & 4) ? h.z : -h.z
    };
    return v3_add(p, q_rotate(q, local));
}

void push_box(Vec3 p, Quat q, Vec3 h, Vec3 col) {
    const Vec3 v[8] = {
        box_corner(p,q,h,0), box_corner(p,q,h,1), box_corner(p,q,h,3), box_corner(p,q,h,2),
        box_corner(p,q,h,4), box_corner(p,q,h,5), box_corner(p,q,h,7), box_corner(p,q,h,6)
    };
    static const u32 faces[6][4] = {
        {0,1,2,3}, {4,5,6,7}, {0,1,5,4}, {3,2,6,7}, {0,4,7,3}, {1,2,6,5}
    };
    static const Vec3 dirs[6] = {
        {0,0,-1},{0,0,1},{0,-1,0},{0,1,0},{-1,0,0},{1,0,0}
    };
    for (u32 f = 0; f < 6; ++f) {
        const Vec3 n = q_rotate(q, dirs[f]);
        push_quad(v[faces[f][0]], v[faces[f][1]], v[faces[f][2]], v[faces[f][3]], n, col);
    }
}

const Vec3 palette[4] = {
    {0.85f,0.55f,0.20f}, {0.20f,0.70f,0.85f},
    {0.85f,0.25f,0.30f}, {0.55f,0.85f,0.35f}
};

// A3-14: текущее состояние камеры. Дефолты продублированы в camera_defaults().
CameraSettings g_camera = {95.0f, 0.0f, 0.07f, 0.0f, 0.015f};
f32 g_aspect = 1280.0f / 720.0f;

// ── A3-03: динамическое разрешение ─────────────────────────────────────
DynResState g_dynres;
u32 g_level_tex[DYN_LEVELS] = {0};
u32 g_level_fbo[DYN_LEVELS] = {0};
u32 g_level_w[DYN_LEVELS] = {0};
u32 g_level_h[DYN_LEVELS] = {0};
u32 g_base_w = 0, g_base_h = 0;    // размер целевого FBO (viewport вызывающего)
u32 g_upscale_vbo = 0;             // полноэкранный квад для апскейла
f32 g_forced_scale = 0.0f;         // ACE_RENDER_SCALE > 0: фиксированный масштаб
u32 g_extra_draws = 0;             // ACE_LOAD_DRAWS: искусственная нагрузка
u64 g_last_frame_us = 0;
u32 g_last_level = DYN_LEVELS - 1;

// Уровень FBO создаётся лениво: в обычном режиме живёт только 1.0, под
// нагрузкой добавляются нужные. Размер уровня привязан к целевому viewport.
bool ensure_level(u32 level) {
    if (level >= DYN_LEVELS) return false;
    const f32 k = dynres_level_scale(level);
    const u32 w = static_cast<u32>(static_cast<f32>(g_base_w) * k + 0.5f);
    const u32 h = static_cast<u32>(static_cast<f32>(g_base_h) * k + 0.5f);
    if (w == 0 || h == 0) return false;
    if (g_level_fbo[level]) return g_level_w[level] == w && g_level_h[level] == h;
    g_level_tex[level] = gfx_texture_empty(w, h);
    g_level_fbo[level] = gfx_fbo_create(g_level_tex[level], w, h, true);
    g_level_w[level] = w;
    g_level_h[level] = h;
    return g_level_fbo[level] != 0;
}

// clamp с явной обработкой NaN: NaN не проходит сравнения и без этого остался бы в настройках.
f32 clamp_or(f32 v, f32 lo, f32 hi, f32 def) {
    if (v != v) return def;
    return clampf(v, lo, hi);
}

} // namespace

// A3-37: определена ниже, после render_init (используется при инициализации
// ресурсов индикации).
void make_ind_quad(u32 slot, Vec3 col);

bool render_init(const Track& track) {
    g_count = 0;
    // A3-06: ворота-триггеры lap timer (копия геометрии ворот, POD).
    lap_init(track);
    // A3-03: динамическое разрешение; env-ручки фиксируют масштаб и создают
    // искусственную нагрузку для замеров FPS до/после (см. отчёт A3-22).
    dynres_init(g_dynres);
    g_forced_scale = 0.0f;
    g_extra_draws = 0;
    if (const char* v = std::getenv("ACE_RENDER_SCALE"))
        g_forced_scale = clampf(static_cast<f32>(std::atof(v)), RENDER_SCALE_MIN, 1.0f);
    if (const char* v = std::getenv("ACE_LOAD_DRAWS"))
        g_extra_draws = static_cast<u32>(std::atoi(v));
    g_last_level = DYN_LEVELS - 1;
    g_last_frame_us = 0;
    const WorldBaked& baked = world_bake_result();
    // A3-20: мир [1]..[6] уже сгенерирован в sim_run. Признак мира: слой [1]
    // заполнил секторы Track и [6] отдал merged static mesh. Иначе — старый
    // путь (fallback), который остаётся полностью рабочим.
    const bool use_world = track.sector_count == SECTOR_COUNT &&
                           baked.verts != nullptr && baked.vert_count > 0;
    if (use_world) {
        // Один VBO на весь мир: все 16 материалов живут в одном атласе [5],
        // поэтому статика рисуется одним draw call (§6.7.7).
        static_assert(sizeof(Vertex) == sizeof(WorldVertex),
                      "Vertex должен совпадать с WorldVertex (GFX_STRIDE = 44)");
        for (u32 i = 0; i < baked.vert_count; ++i) {
            const WorldVertex& w = baked.verts[i];
            Vertex& o = g_verts[i];
            o.p[0] = w.pos.x; o.p[1] = w.pos.y; o.p[2] = w.pos.z;
            o.n[0] = w.normal.x; o.n[1] = w.normal.y; o.n[2] = w.normal.z;
            o.uv[0] = w.u; o.uv[1] = w.v;
            o.c[0] = w.color.x; o.c[1] = w.color.y; o.c[2] = w.color.z;
        }
        // Builder и [6] хранят UV в метрах мира; тайл атласа выбирается по
        // материалу секции (3e: world_atlas_uv). Секции merged VBO непрерывны.
        for (u32 s = 0; s < baked.section_count; ++s) {
            const WorldSection& sec = baked.sections[s];
            const u32 end = sec.first + sec.count;
            for (u32 i = sec.first; i < end; ++i) {
                f32 au = 0.0f, av = 0.0f;
                world_atlas_uv(sec.material, g_verts[i].uv[0], g_verts[i].uv[1], au, av);
                g_verts[i].uv[0] = au;
                g_verts[i].uv[1] = av;
            }
        }
        g_static_count = baked.vert_count;
        g_static_vbo = gfx_vbo(g_verts, g_static_count * sizeof(Vertex));
        // Базовый уровень атласа: мипмапы требуют gfx_texture_rgba_mips (gfx.h
        // заморожен, отдельный major change).
        g_tex = gfx_texture_rgba(world_atlas_rgba(), world_atlas_size(), world_atlas_size());
        g_static_model = mat4_identity();
    } else {
        // Земля: сетка 24×24
        const f32 R = track.arena_radius;
        const u32 N = 24;
        for (u32 y = 0; y < N; ++y)
            for (u32 x = 0; x < N; ++x) {
                const f32 x0 = -R + 2.0f*R*x/N, x1 = -R + 2.0f*R*(x+1)/N;
                const f32 y0 = -R + 2.0f*R*y/N, y1 = -R + 2.0f*R*(y+1)/N;
                push({x0,y0,0},{0,0,1}, x0/8.0f, y0/8.0f, {1,1,1});
                push({x1,y0,0},{0,0,1}, x1/8.0f, y0/8.0f, {1,1,1});
                push({x1,y1,0},{0,0,1}, x1/8.0f, y1/8.0f, {1,1,1});
                push({x0,y0,0},{0,0,1}, x0/8.0f, y0/8.0f, {1,1,1});
                push({x1,y1,0},{0,0,1}, x1/8.0f, y1/8.0f, {1,1,1});
                push({x0,y1,0},{0,0,1}, x0/8.0f, y1/8.0f, {1,1,1});
            }

        // Препятствия
        for (u32 i = 0; i < track.obs_count; ++i) {
            const Obstacle& o = track.obs[i];
            push_box(o.p, o.q, o.half, palette[o.type & 3]);
        }

        // Гейты: две стойки + верхняя перекладина
        for (u32 i = 0; i < track.gate_count; ++i) {
            const Gate& g = track.gate[i];
            const Vec3 col = palette[g.type & 3];
            push_box(v3_add(g.p, q_rotate(g.q, Vec3{-2.5f,0,0})), g.q, {0.10f,0.10f,2.2f}, col);
            push_box(v3_add(g.p, q_rotate(g.q, Vec3{ 2.5f,0,0})), g.q, {0.10f,0.10f,2.2f}, col);
            push_box(v3_add(g.p, q_rotate(g.q, Vec3{ 0,0,2.2f})), g.q, {2.6f,0.10f,0.10f}, col);
        }
        g_static_count = g_count;
        g_static_vbo = gfx_vbo(g_verts, g_count * sizeof(Vertex));
        g_tex = gfx_texture_rgba(texture_ground(), TEX_SIZE, TEX_SIZE);
        g_static_model = mat4_identity();
    }

    // Дрон не входит в атлас мира: ему остаётся отдельный тайл земли.
    g_drone_tex = gfx_texture_rgba(texture_ground(), TEX_SIZE, TEX_SIZE);

    // TASK-12: blob shadow — radial alpha texture + quad в плоскости XZ
    {
        static u8 shadow[64*64*4];
        for (u32 y = 0; y < 64; ++y)
            for (u32 x = 0; x < 64; ++x) {
                const f32 dx = (static_cast<f32>(x) - 31.5f) / 32.0f;
                const f32 dy = (static_cast<f32>(y) - 31.5f) / 32.0f;
                const f32 r = std::sqrt(dx*dx + dy*dy);
                const u32 i = (y*64 + x)*4;
                shadow[i] = 10; shadow[i+1] = 12; shadow[i+2] = 15;
                shadow[i+3] = static_cast<u8>(clampf(1.0f - r, 0.0f, 1.0f)*255.0f);
            }
        g_shadow_tex = gfx_texture_rgba(shadow, 64, 64);
        struct V { f32 p[3], n[3], uv[2], c[3]; };
        // A3-37: Z вверх, поэтому пятно тени лежит в плоскости XY (нормаль +Z),
        // а не XZ - иначе квад вставал вертикальной стеной.
        const V quad[6] = {
            {{-0.5f,-0.5f,0},{0,0,1},{0,0},{1,1,1}}, {{ 0.5f,-0.5f,0},{0,0,1},{1,0},{1,1,1}},
            {{ 0.5f, 0.5f,0},{0,0,1},{1,1},{1,1,1}}, {{-0.5f,-0.5f,0},{0,0,1},{0,0},{1,1,1}},
            {{ 0.5f, 0.5f,0},{0,0,1},{1,1},{1,1,1}}, {{-0.5f, 0.5f,0},{0,0,1},{0,1},{1,1,1}}
        };
        g_shadow_vbo = gfx_vbo(quad, sizeof(quad));
    }

    // A3-37: ресурсы индикации ворот - квады цветов состояний (эмиссивная
    // палитра A3-34) и белая 1x1 текстура.
    {
        // A3-34: цвета состояний из общей палитры (не зависят от сектора);
        // вспышка PASS - белый.
        const Vec3 cols[IND_SLOT_COUNT] = {
            gate_state_color(GATE_STATE_NEXT),    // NEXT: правильная сторона
            gate_state_color(GATE_STATE_WRONG),   // NEXT: обратная сторона
            gate_state_color(GATE_STATE_FINISH),
            gate_state_color(GATE_STATE_PASSED),
            Vec3{1.00f, 1.00f, 1.00f},             // вспышка PASS
            gate_state_color(GATE_STATE_WRONG)    // вспышка WRONG
        };
        for (u32 i = 0; i < IND_SLOT_COUNT; ++i) make_ind_quad(i, cols[i]);
        const u8 white[4] = {255, 255, 255, 255};
        g_ind_tex = gfx_texture_rgba(white, 1, 1);
    }

    // A3-03: полноэкранный квад для апскейла сцены пониженного разрешения.
    // Нормаль параллельна направлению света gfx_draw → dot = 1, цвет = белый,
    // т.е. шейдер сцены работает как обычный блит текстуры.
    {
        struct V { f32 p[3], n[3], uv[2], c[3]; };
        const f32 nx = 0.45f, ny = 0.35f, nz = 0.82f;
        const V quad[6] = {
            {{-1,-1,0},{nx,ny,nz},{0,0},{1,1,1}}, {{ 1,-1,0},{nx,ny,nz},{1,0},{1,1,1}},
            {{ 1, 1,0},{nx,ny,nz},{1,1},{1,1,1}}, {{-1,-1,0},{nx,ny,nz},{0,0},{1,1,1}},
            {{ 1, 1,0},{nx,ny,nz},{1,1},{1,1,1}}, {{-1, 1,0},{nx,ny,nz},{0,1},{1,1,1}}
        };
        g_upscale_vbo = gfx_vbo(quad, sizeof(quad));
    }

    // Дрон (в body frame): корпус + лучи + винты
    g_count = 0;
    push_box(Vec3{0,0,0}, Quat{1,0,0,0}, Vec3{0.055f,0.045f,0.018f}, {0.9f,0.9f,0.95f});
    const f32 A = physics_params().arm * 0.70710678f;
    const Vec3 arms[4] = {{A,-A,0},{-A,-A,0},{-A,A,0},{A,A,0}};
    for (u32 i = 0; i < 4; ++i) {
        const Vec3 mid = v3_scale(arms[i], 0.5f);
        push_box(mid, Quat{1,0,0,0}, Vec3{std::fabs(arms[i].x)*0.5f+0.01f,
                                           std::fabs(arms[i].y)*0.5f+0.01f, 0.008f},
                 {0.15f,0.15f,0.18f});
        const f32 pr = physics_params().prop_r;
        push_box(arms[i], Quat{1,0,0,0}, Vec3{pr,pr,0.003f}, {0.25f,0.28f,0.32f});
    }
    g_drone_count = g_count;
    g_drone_vbo = gfx_vbo(g_verts, g_count * sizeof(Vertex));
    return g_static_vbo && g_drone_vbo && g_tex && g_drone_tex;
}

// A3-14: дефолты камеры (FOV 95°, без наклона, смещение как было в render_draw).
CameraSettings camera_defaults() {
    CameraSettings s;
    s.fov_deg = 95.0f;
    s.tilt_deg = 0.0f;
    s.offset_x = 0.07f;
    s.offset_y = 0.0f;
    s.offset_z = 0.015f;
    return s;
}

CameraSettings camera_clamp(CameraSettings s) {
    const CameraSettings d = camera_defaults();
    s.fov_deg  = clamp_or(s.fov_deg,  CAM_FOV_MIN,  CAM_FOV_MAX,  d.fov_deg);
    s.tilt_deg = clamp_or(s.tilt_deg, CAM_TILT_MIN, CAM_TILT_MAX, d.tilt_deg);
    s.offset_x = clamp_or(s.offset_x, -CAM_OFFSET_LIMIT, CAM_OFFSET_LIMIT, d.offset_x);
    s.offset_y = clamp_or(s.offset_y, -CAM_OFFSET_LIMIT, CAM_OFFSET_LIMIT, d.offset_y);
    s.offset_z = clamp_or(s.offset_z, -CAM_OFFSET_LIMIT, CAM_OFFSET_LIMIT, d.offset_z);
    return s;
}

CameraSettings camera_settings() { return g_camera; }
void camera_set(const CameraSettings& s) { g_camera = camera_clamp(s); }

void camera_set_aspect(f32 aspect) {
    g_aspect = (aspect > 0.0f) ? aspect : (1280.0f / 720.0f);   // NaN/0 → 16:9
}
f32 camera_aspect() { return g_aspect; }

Mat4 camera_projection(const CameraSettings& s, f32 aspect) {
    const f32 a = (aspect > 0.0f) ? clampf(aspect, 0.25f, 4.0f) : (1280.0f / 720.0f);
    return mat4_perspective(s.fov_deg * DEG2RAD, a, CAM_NEAR, CAM_FAR);
}

Vec3 camera_eye(Vec3 body_p, Quat body_q, const CameraSettings& s) {
    return v3_add(body_p, q_rotate(body_q, Vec3{s.offset_x, s.offset_y, s.offset_z}));
}

Mat4 camera_view_from_eye(Vec3 eye, Quat body_q, const CameraSettings& s) {
    // Tilt положительный = камера смотрит вверх: поворот вокруг правой оси (+Y)
    // на отрицательный угол (right-hand rule для +Y уводит нос вниз).
    const Quat tilt = q_axis_angle(Vec3{0.0f, -1.0f, 0.0f}, s.tilt_deg * DEG2RAD);
    const Quat cam_q = q_mul(body_q, tilt);
    const Vec3 fwd = q_rotate(cam_q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 up = q_rotate(cam_q, Vec3{0.0f, 0.0f, 1.0f});
    return mat4_look_at(eye, v3_add(eye, fwd), up);
}

Mat4 camera_view(Vec3 body_p, Quat body_q, const CameraSettings& s) {
    return camera_view_from_eye(camera_eye(body_p, body_q, s), body_q, s);
}

// A3-37: квад индикации в локальной плоскости ворот (XZ), нормаль совпадает
// с направлением света gfx_draw → dot = 1, цвет не зависит от освещения
// (эмиссия в Gouraud-конвейере, конвенция A3-34).
void make_ind_quad(u32 slot, Vec3 col) {
    struct V { f32 p[3], n[3], uv[2], c[3]; };
    const Vec3 L = v3_norm(Vec3{0.45f, 0.35f, 0.82f});
    const V v[6] = {
        {{-1,0,-1},{L.x,L.y,L.z},{0,0},{col.x,col.y,col.z}},
        {{ 1,0,-1},{L.x,L.y,L.z},{1,0},{col.x,col.y,col.z}},
        {{ 1,0, 1},{L.x,L.y,L.z},{1,1},{col.x,col.y,col.z}},
        {{-1,0,-1},{L.x,L.y,L.z},{0,0},{col.x,col.y,col.z}},
        {{ 1,0, 1},{L.x,L.y,L.z},{1,1},{col.x,col.y,col.z}},
        {{-1,0, 1},{L.x,L.y,L.z},{0,1},{col.x,col.y,col.z}}
    };
    g_ind_vbo[slot] = gfx_vbo(v, sizeof(v));
}

// Модельная матрица квада: локальный X → right·half_w, Z → up·half_h,
// перенос в центр ворот.
Mat4 gate_quad_model(const Gate& g, f32 half_w, f32 half_h) {
    const Mat3 r = q_to_mat3(g.q);
    Mat4 m;
    for (u32 row = 0; row < 3; ++row) {
        m.m[row]      = r.m[row*3 + 0] * half_w;
        m.m[4 + row]  = r.m[row*3 + 1];
        m.m[8 + row]  = r.m[row*3 + 2] * half_h;
    }
    m.m[3] = m.m[7] = m.m[11] = 0.0f;
    m.m[12] = g.p.x; m.m[13] = g.p.y; m.m[14] = g.p.z; m.m[15] = 1.0f;
    return m;
}

// A3-37: подсветка хит-зоны ТОЛЬКО у NEXT (зелёная с правильной стороны,
// красная с обратной) и вспышки PASS/WRONG на воротах события.
void draw_gate_indication(const Mat4& vp) {
    const u32 count = lap_gate_count();
    if (count == 0 || !g_ind_tex) return;

    struct Item { u32 gate; u32 slot; f32 alpha; };
    Item items[2];
    u32 n = 0;

    const u32 next = lap_info().next_gate;
    if (next < count) {
        const GateIndicator ind = lap_gate_indicator(next);
        u32 slot = IND_NEXT_OK;
        f32 alpha = 0.10f + 0.18f * ind.glow;
        switch (ind.state) {
        case GATE_STATE_FINISH:
            slot = IND_FINISH; alpha = 0.18f + 0.22f * ind.glow; break;
        case GATE_STATE_WRONG:
            slot = IND_FLASH_WRONG; alpha = 0.55f * ind.glow; break;
        case GATE_STATE_NEXT:
            slot = ind.approach ? IND_NEXT_OK : IND_NEXT_BACK; break;
        default: break;
        }
        items[n++] = Item{next, slot, alpha};
    }

    const u32 fg = lap_flash_gate();
    const f32 flash = lap_flash();
    if (flash > 0.0f && fg < count && fg != next) {
        const u32 slot = (lap_flash_kind() == GATE_PASS_FORWARD)
            ? IND_FLASH_WHITE : IND_FLASH_WRONG;
        items[n++] = Item{fg, slot, 0.55f * flash};
    }

    gfx_blend(true);
    for (u32 i = 0; i < n; ++i) {
        const Gate* g = lap_gate(items[i].gate);
        if (!g || !g_ind_vbo[items[i].slot]) continue;
        const GateClassSpec spec = gate_class_spec(g->type);
        gfx_set_alpha(clampf(items[i].alpha, 0.0f, 1.0f));
        gfx_draw(g_ind_vbo[items[i].slot], g_ind_tex, 6,
                 mat4_mul(vp, gate_quad_model(*g, spec.half_w, spec.half_h)));
    }
    gfx_blend(false);
}

static void draw_scene(const BodyState& s) {
    gfx_clear();
    // A3-03: искусственная нагрузка на закраску (ACE_LOAD_DRAWS) — N
    // полноэкранных проходов до сцены: depth off, сцена затем перекрывает их
    // полностью, картинка не меняется. Стоимость строго ∝ числу пикселей,
    // т.е. это именно та нагрузка, которую снимает динамическое разрешение.
    if (g_extra_draws && g_upscale_vbo) {
        gfx_depth_test(false);
        for (u32 i = 0; i < g_extra_draws; ++i)
            gfx_draw(g_upscale_vbo, g_drone_tex, 6, mat4_identity());
        gfx_depth_test(true);
    }
    const CameraSettings cam = camera_settings();
    // A3-15: глаз не ниже земли + запас. Near-plane перпендикулярен оси
    // взгляда, поэтому при тангаже вниз земля у нижнего края кадра
    // оказывается ближе CAM_NEAR и срезается, даже если дрон её не пробил.
    Vec3 eye = camera_eye(s.p, s.q, cam);
    const f32 ground = world_height_at(eye.x, eye.y);
    if (eye.z < ground + CAM_GROUND_MARGIN) eye.z = ground + CAM_GROUND_MARGIN;
    const Mat4 view = camera_view_from_eye(eye, s.q, cam);
    const Mat4 proj = camera_projection(cam, g_aspect);   // BUG-11: aspect = окно
    const Mat4 vp = mat4_mul(proj, view);
    // Направление взгляда камеры (с учётом tilt) — из третьей строки view-матрицы.
    const Vec3 fwd = {-view.m[2], -view.m[6], -view.m[10]};

    // A3-13: экранное смещение камеры за кадр для motion blur: проекция одной
    // точки мира на средней дистанции текущей и прошлой VP-матрицей. Учитывает
    // и скорость, и поворот/угловую скорость (в отличие от радиального зума).
    {
        static Mat4 prev_vp = mat4_identity();
        static bool prev_valid = false;
        const Vec3 p_ref = v3_add(eye, v3_scale(fwd, 8.0f));
        f32 du = 0.0f, dv = 0.0f;
        if (prev_valid) {
            const Vec3 n0 = project_ndc(prev_vp, p_ref);
            const Vec3 n1 = project_ndc(vp, p_ref);
            du = (n1.x - n0.x) * 0.5f;   // NDC -> UV
            dv = (n1.y - n0.y) * 0.5f;
            const f32 len2 = du*du + dv*dv;
            const f32 max_len = 0.05f;   // ~64 px при 1280: ограничиваем размытие
            if (len2 > max_len*max_len) {
                const f32 k = max_len / std::sqrt(len2);
                du *= k; dv *= k;
            }
        }
        gfx_set_motion_vector(du, dv);
        prev_vp = vp;
        prev_valid = true;
    }

    const Mat4 static_mvp = mat4_mul(vp, g_static_model);
    gfx_draw(g_static_vbo, g_tex, g_static_count, static_mvp);

    // A3-37: подсветка следующего ворот и вспышки PASS/WRONG.
    draw_gate_indication(vp);

    // Blob shadow под дроном (на высоте террейна, если мир сгенерирован)
    if (g_shadow_vbo) {
        Mat4 sm = mat4_identity();
        const f32 size = 0.8f + s.p.z * 0.18f;
        sm.m[0] = size; sm.m[5] = size; sm.m[10] = 1.0f;
        sm.m[12] = s.p.x; sm.m[13] = s.p.y; sm.m[14] = world_height_at(s.p.x, s.p.y) + 0.02f;
        gfx_blend(true);
        gfx_set_alpha(clampf(1.0f - s.p.z / 4.0f, 0.15f, 0.7f));
        gfx_draw(g_shadow_vbo, g_shadow_tex, 6, mat4_mul(vp, sm));
        gfx_blend(false);
    }
    const Mat4 model = q_to_mat4(s.q, s.p, 1.0f);
    gfx_draw(g_drone_vbo, g_drone_tex, g_drone_count, mat4_mul(vp, model));
}

void render_draw(const BodyState& s) {
    // A3-06/A3-03: render_draw вызывается ровно раз за кадр, поэтому интервал
    // между вызовами = время кадра (sim/loop.cpp при этом не меняется).
    const u64 now_us = timer_now_us();
    const f32 dt_s = g_last_frame_us
        ? static_cast<f32>(now_us - g_last_frame_us) * 1e-6f : 0.0f;
    g_last_frame_us = now_us;
    lap_update(s.p, dt_s);

    // Целевой FBO и viewport выставил вызывающий слой (sim/loop.cpp).
    // Запоминаем их, чтобы восстановить после рендера в промежуточный FBO.
    i32 vx = 0, vy = 0, vw = 0, vh = 0;
    gfx_get_viewport(vx, vy, vw, vh);
    if (vw <= 0 || vh <= 0) { vx = 0; vy = 0; vw = 1280; vh = 720; }
    g_base_w = static_cast<u32>(vw);
    g_base_h = static_cast<u32>(vh);
    const u32 target_fbo = gfx_current_fbo();

    // A3-03: масштаб по времени кадра. ACE_RENDER_SCALE фиксирует его для
    // замеров FPS «до/после» на искусственной нагрузке (ACE_LOAD_DRAWS).
    if (g_forced_scale > 0.0f) {
        g_dynres.scale = g_forced_scale;
    } else if (dt_s > 0.0f) {
        dynres_update(g_dynres, dt_s * 1000.0f, dt_s);
    }
    const u32 level = dynres_level(g_dynres.scale);
    dynres_set_applied(dynres_level_scale(level));
    if (level != g_last_level) {
        if (g_forced_scale <= 0.0f)
            std::fprintf(stderr, "[dynres] scale %.2f (frame %.1f ms)\n",
                         static_cast<double>(dynres_level_scale(level)),
                         static_cast<double>(dt_s * 1000.0f));
        g_last_level = level;
    }

    // При масштабе 1.0 рисуем прямо в целевой FBO, как раньше: без накладных
    // расходов и лишнего прохода.
    if (level != DYN_LEVELS - 1 && ensure_level(level)) {
        gfx_bind_fbo(g_level_fbo[level]);
        gfx_viewport(0, 0, static_cast<i32>(g_level_w[level]),
                     static_cast<i32>(g_level_h[level]));
        draw_scene(s);
        gfx_bind_fbo(target_fbo);
        gfx_viewport(vx, vy, vw, vh);
        // Апскейл: билинейно растягиваем сцену уровня на весь экран. HUD
        // рисуется после post-прохода в полном разрешении (hud.cpp).
        gfx_depth_test(false);
        gfx_blend(false);
        gfx_draw(g_upscale_vbo, g_level_tex[level], 6, mat4_identity());
        gfx_depth_test(true);
    } else {
        draw_scene(s);
    }
}

u32 render_vertex_count() { return g_static_count + g_drone_count; }

void render_shutdown() { gfx_shutdown(); }

} // namespace fs
