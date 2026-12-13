#pragma once
#include "core/types.h"

namespace fs {

bool gfx_init(u32 width, u32 height);
void gfx_shutdown();

u32 gfx_vbo(const void* vertices, u32 bytes);
u32 gfx_texture_rgba(const u8* rgba, u32 w, u32 h);
u32 gfx_texture_dynamic(u32 w, u32 h);
void gfx_texture_update(u32 tex, const u8* rgba, u32 w, u32 h);

// Рисует один батч 11-float вершин: pos3, normal3, uv2, color3.
void gfx_draw(u32 vbo, u32 tex, u32 vertex_count, const Mat4& mvp);
void gfx_clear();
void gfx_depth_test(bool enabled);
void gfx_blend(bool enabled);
void gfx_set_alpha(f32 alpha);

// FBO для feedback motion blur; tex — RGBA текстура нужного размера
u32 gfx_texture_empty(u32 w, u32 h);
u32 gfx_fbo_create(u32 tex, u32 w, u32 h, bool with_depth);
void gfx_bind_fbo(u32 fbo);
void gfx_bind_screen();

// Feedback motion blur post-pass (один fullscreen quad)
void gfx_post_draw(u32 vbo, u32 tex_cur, u32 tex_prev, f32 keep,
                   f32 speed, const Mat4& mvp);

// A3-13: экранный вектор движения камеры за кадр (в UV-единицах) для motion blur.
// Задаётся до gfx_post_draw; (0,0) = камера не двигалась.
void gfx_set_motion_vector(f32 du, f32 dv);

constexpr u32 GFX_STRIDE = 11 * sizeof(f32);

} // namespace fs
