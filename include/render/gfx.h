#pragma once
#include "core/types.h"

namespace fs {

bool gfx_init(u32 width, u32 height);
void gfx_shutdown();

u32 gfx_vbo(const void* vertices, u32 bytes);
u32 gfx_texture_rgba(const u8* rgba, u32 w, u32 h);

// Рисует один батч 11-float вершин: pos3, normal3, uv2, color3.
void gfx_draw(u32 vbo, u32 tex, u32 vertex_count, const Mat4& mvp);
void gfx_clear();

constexpr u32 GFX_STRIDE = 11 * sizeof(f32);

} // namespace fs
