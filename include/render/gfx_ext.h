#pragma once
#include "core/types.h"

namespace fs {

// A3-03: служебные операции с GL-состоянием, которых нет в замороженном
// gfx.h. Нужны внутренним проходам рендера (динамическое разрешение):
// узнать FBO и viewport, выставленные вызывающим слоем, отрисовать сцену в
// промежуточный FBO уменьшенного разрешения и восстановить состояние.
u32 gfx_current_fbo();
void gfx_get_viewport(i32& x, i32& y, i32& w, i32& h);
void gfx_viewport(i32 x, i32 y, i32 w, i32 h);

} // namespace fs
