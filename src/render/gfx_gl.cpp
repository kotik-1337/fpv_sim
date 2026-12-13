#include "render/gfx.h"
#include "render/gfx_ext.h"
#include "core/math.h"
#include "core/constants.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdio>

namespace fs {

namespace {

// Windows gl.h — только OpenGL 1.1. Грусим GL 2.0 entry points вручную,
// чтобы не тащить GLEW и сохранить бинарник маленьким.
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif

#ifndef APIENTRY
#define APIENTRY
#endif
#define FS_GL_PROC(ret, name, args) typedef ret (APIENTRY *PFN_##name) args; static PFN_##name name = nullptr
FS_GL_PROC(GLuint, glCreateShader, (GLenum));
FS_GL_PROC(void, glShaderSource, (GLuint, GLsizei, const char* const*, const GLint*));
FS_GL_PROC(void, glCompileShader, (GLuint));
FS_GL_PROC(void, glGetShaderiv, (GLuint, GLenum, GLint*));
FS_GL_PROC(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, char*));
FS_GL_PROC(void, glDeleteShader, (GLuint));
FS_GL_PROC(GLuint, glCreateProgram, ());
FS_GL_PROC(void, glAttachShader, (GLuint, GLuint));
FS_GL_PROC(void, glBindAttribLocation, (GLuint, GLuint, const char*));
FS_GL_PROC(void, glLinkProgram, (GLuint));
FS_GL_PROC(void, glGetProgramiv, (GLuint, GLenum, GLint*));
FS_GL_PROC(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, char*));
FS_GL_PROC(void, glDeleteProgram, (GLuint));
FS_GL_PROC(GLint, glGetUniformLocation, (GLuint, const char*));
FS_GL_PROC(void, glUseProgram, (GLuint));
FS_GL_PROC(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*));
FS_GL_PROC(void, glUniform3f, (GLint, GLfloat, GLfloat, GLfloat));
FS_GL_PROC(void, glUniform1i, (GLint, GLint));
FS_GL_PROC(void, glUniform1f, (GLint, GLfloat));
FS_GL_PROC(void, glUniform2f, (GLint, GLfloat, GLfloat));
FS_GL_PROC(void, glGenBuffers, (GLsizei, GLuint*));
FS_GL_PROC(void, glBindBuffer, (GLenum, GLuint));
FS_GL_PROC(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum));
FS_GL_PROC(void, glDeleteBuffers, (GLsizei, const GLuint*));
FS_GL_PROC(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*));
FS_GL_PROC(void, glEnableVertexAttribArray, (GLuint));
FS_GL_PROC(void, glActiveTexture, (GLenum));
FS_GL_PROC(void, glGenTextures, (GLsizei, GLuint*));
FS_GL_PROC(void, glBindTexture, (GLenum, GLuint));
FS_GL_PROC(void, glTexParameteri, (GLenum, GLenum, GLint));
FS_GL_PROC(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint,
                               GLenum, GLenum, const void*));
FS_GL_PROC(void, glDeleteTextures, (GLsizei, const GLuint*));
FS_GL_PROC(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint,
                                   GLsizei, GLsizei, GLenum, GLenum, const void*));
// A3-09: glGenFramebuffers/glGenRenderbuffers возвращают void; неверный GLuint
// в typedef ломал WASM (trap "function signature mismatch" в таблице функций).
FS_GL_PROC(void, glGenFramebuffers, (GLsizei, GLuint*));
FS_GL_PROC(void, glDeleteFramebuffers, (GLsizei, const GLuint*));
FS_GL_PROC(void, glBindFramebuffer, (GLenum, GLuint));
FS_GL_PROC(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint));
FS_GL_PROC(GLenum, glCheckFramebufferStatus, (GLenum));
FS_GL_PROC(void, glGenRenderbuffers, (GLsizei, GLuint*));
FS_GL_PROC(void, glBindRenderbuffer, (GLenum, GLuint));
FS_GL_PROC(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei));
FS_GL_PROC(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint));
#undef FS_GL_PROC

#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_DEPTH_COMPONENT16
#define GL_DEPTH_COMPONENT16 0x81A5
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif

#define FS_LOAD(x) do { \
    x = reinterpret_cast<PFN_##x>(SDL_GL_GetProcAddress(#x)); \
    if (!x) { std::fprintf(stderr, "GL function missing: %s\n", #x); return false; } \
} while (0)

bool load_gl() {
    static bool done = false;
    if (done) return true;
    FS_LOAD(glCreateShader); FS_LOAD(glShaderSource); FS_LOAD(glCompileShader);
    FS_LOAD(glGetShaderiv); FS_LOAD(glGetShaderInfoLog); FS_LOAD(glDeleteShader);
    FS_LOAD(glCreateProgram); FS_LOAD(glAttachShader); FS_LOAD(glBindAttribLocation);
    FS_LOAD(glLinkProgram); FS_LOAD(glGetProgramiv); FS_LOAD(glGetProgramInfoLog);
    FS_LOAD(glDeleteProgram); FS_LOAD(glGetUniformLocation); FS_LOAD(glUseProgram);
    FS_LOAD(glUniformMatrix4fv); FS_LOAD(glUniform3f); FS_LOAD(glUniform1i);
    FS_LOAD(glUniform1f);
    FS_LOAD(glUniform2f);
    FS_LOAD(glGenBuffers); FS_LOAD(glBindBuffer); FS_LOAD(glBufferData);
    FS_LOAD(glDeleteBuffers); FS_LOAD(glVertexAttribPointer); FS_LOAD(glEnableVertexAttribArray);
    FS_LOAD(glActiveTexture); FS_LOAD(glGenTextures); FS_LOAD(glBindTexture);
    FS_LOAD(glTexParameteri); FS_LOAD(glTexImage2D); FS_LOAD(glDeleteTextures);
    FS_LOAD(glTexSubImage2D);
    FS_LOAD(glGenFramebuffers); FS_LOAD(glDeleteFramebuffers);
    FS_LOAD(glBindFramebuffer); FS_LOAD(glFramebufferTexture2D);
    FS_LOAD(glCheckFramebufferStatus);
    FS_LOAD(glGenRenderbuffers); FS_LOAD(glBindRenderbuffer);
    FS_LOAD(glRenderbufferStorage); FS_LOAD(glFramebufferRenderbuffer);
    done = true;
    return true;
}

GLuint g_prog = 0, g_post_prog = 0;
// BUG-04: отслеживаем все созданные VBO/текстуры для корректного shutdown.
// A3-03: уровни динамического разрешения занимают до 7 текстур/FBO сверх
// двух FBO post-прохода, поэтому массивов хватает с запасом.
// A6-18-5: сюда же регистрируются RGBA- и dynamic-текстуры (атлас мира, дрон,
// blob shadow, HUD): раньше их id писался в единственный g_tex/g_dyn_tex и
// затирал предыдущую текстуру (владелец терял учёт для shutdown).
GLuint g_buffers[16] = {0};
GLuint g_fbos[16] = {0}, g_extra_tex[32] = {0};
u32 g_buffer_count = 0, g_fbo_count = 0, g_extra_tex_count = 0;
GLint g_u_mvp = -1, g_u_light = -1, g_u_tex = -1, g_u_alpha = -1;
GLint g_post_u_mvp=-1, g_post_u_cur=-1, g_post_u_prev=-1,
      g_post_u_keep=-1, g_post_u_speed=-1, g_post_u_blur_start=-1, g_post_u_motion=-1;
// A3-13: экранный вектор движения камеры за кадр (UV), задаётся scene.cpp.
f32 g_motion_u = 0.0f, g_motion_v = 0.0f;
static f32 g_alpha = 1.0f;

const char* VS =
"attribute vec3 a_pos;\n"
"attribute vec3 a_normal;\n"
"attribute vec2 a_uv;\n"
"attribute vec3 a_color;\n"
"uniform mat4 u_mvp;\n"
"uniform vec3 u_light;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_col;\n"
"void main() {\n"
"  float d = max(dot(normalize(a_normal), normalize(u_light)), 0.0);\n"
"  v_col = a_color * (0.35 + 0.65 * d);\n"
"  v_uv = a_uv;\n"
"  gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
"}\n";

const char* POST_VS =
"attribute vec3 a_pos;\n"
"attribute vec2 a_uv;\n"
"varying vec2 v_uv;\n"
"uniform mat4 u_mvp;\n"
"void main() {\n"
"  v_uv = a_uv;\n"
"  gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
"}\n";

const char* POST_FS =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"uniform sampler2D u_cur, u_prev;\n"
"uniform float u_keep, u_speed, u_blur_start;\n"
"uniform vec2 u_motion;\n"
"void main() {\n"
"  vec3 cur = texture2D(u_cur, v_uv).rgb;\n"
"  vec3 prev = texture2D(u_prev, v_uv).rgb;\n"
"  vec3 c = mix(prev, cur, u_keep);\n"
// A3-11: плавное включение blur'а от MB_START_SPEED вместо жёсткого порога.
"  float w = smoothstep(u_blur_start, u_blur_start * 1.5, u_speed);\n"
"  if (w > 0.001) {\n"
// A3-13: 8 выборок вдоль реального вектора движения камеры (а не радиально от
// центра), треугольные веса, нормировка на сумму весов - средняя яркость
// сохраняется. При w=1 остаётся только пространственное размытие, без
// двойной экспозиции от feedback.
"    vec3 acc = vec3(0.0);\n"
"    float wsum = 0.0;\n"
"    for (int i = 0; i < 8; ++i) {\n"
"      float t = (float(i) + 0.5) / 8.0 - 0.5;\n"
"      float wgt = 1.0 - abs(t) * 1.6;\n"
"      acc += texture2D(u_cur, v_uv + u_motion * t).rgb * wgt;\n"
"      wsum += wgt;\n"
"    }\n"
"    c = mix(c, acc / wsum, w);\n"
"  }\n"
"  gl_FragColor = vec4(c * (1.0 - 0.25*dot(v_uv-0.5, v_uv-0.5)), 1.0);\n"
"}\n";

const char* FS_SRC =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_col;\n"
"uniform sampler2D u_tex;\n"
"uniform float u_alpha;\n"
"void main() {\n"
"  vec4 t = texture2D(u_tex, v_uv);\n"
"  gl_FragColor = vec4(v_col * t.rgb, t.a * u_alpha);\n"
"}\n";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512];
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        std::fprintf(stderr, "shader error: %s\n", buf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

bool gfx_init(u32, u32) {
    if (!load_gl()) return false;
    GLuint vs = compile(GL_VERTEX_SHADER, VS);
    GLuint fs = compile(GL_FRAGMENT_SHADER, FS_SRC);
    if (!vs || !fs) return false;
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glBindAttribLocation(g_prog, 0, "a_pos");
    glBindAttribLocation(g_prog, 1, "a_normal");
    glBindAttribLocation(g_prog, 2, "a_uv");
    glBindAttribLocation(g_prog, 3, "a_color");
    glLinkProgram(g_prog);
    GLint ok = 0;
    glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[512];
        glGetProgramInfoLog(g_prog, sizeof(buf), nullptr, buf);
        std::fprintf(stderr, "program error: %s\n", buf);
        return false;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    g_u_mvp = glGetUniformLocation(g_prog, "u_mvp");
    g_u_light = glGetUniformLocation(g_prog, "u_light");
    g_u_tex = glGetUniformLocation(g_prog, "u_tex");
    g_u_alpha = glGetUniformLocation(g_prog, "u_alpha");
    {
        GLuint pv = compile(GL_VERTEX_SHADER, POST_VS);
        GLuint pf = compile(GL_FRAGMENT_SHADER, POST_FS);
        if (pv && pf) {
            g_post_prog = glCreateProgram();
            glAttachShader(g_post_prog, pv);
            glAttachShader(g_post_prog, pf);
            glBindAttribLocation(g_post_prog, 0, "a_pos");
            glBindAttribLocation(g_post_prog, 2, "a_uv");
            glLinkProgram(g_post_prog);
            GLint ok2 = 0;
            glGetProgramiv(g_post_prog, GL_LINK_STATUS, &ok2);
            if (!ok2) {
                // A3-10: линковка молча обнуляла программу → чёрный экран без диагностики
                char buf[512];
                glGetProgramInfoLog(g_post_prog, sizeof(buf), nullptr, buf);
                std::fprintf(stderr, "post program error: %s\n", buf);
                glDeleteProgram(g_post_prog);
                g_post_prog = 0;
            } else {
                g_post_u_mvp = glGetUniformLocation(g_post_prog, "u_mvp");
                g_post_u_cur = glGetUniformLocation(g_post_prog, "u_cur");
                g_post_u_prev = glGetUniformLocation(g_post_prog, "u_prev");
                g_post_u_keep = glGetUniformLocation(g_post_prog, "u_keep");
                g_post_u_speed = glGetUniformLocation(g_post_prog, "u_speed");
                g_post_u_blur_start = glGetUniformLocation(g_post_prog, "u_blur_start");
                g_post_u_motion = glGetUniformLocation(g_post_prog, "u_motion");
            }
            glDeleteShader(pv); glDeleteShader(pf);
        } else {
            std::fprintf(stderr, "post shader compile failed (vs=%u fs=%u)\n",
                         static_cast<unsigned>(pv), static_cast<unsigned>(pf));
            if (pv) glDeleteShader(pv);
            if (pf) glDeleteShader(pf);
        }
    }
    glEnable(GL_DEPTH_TEST);
    return true;
}

void gfx_shutdown() {
    for (u32 i = 0; i < g_extra_tex_count; ++i)
        if (g_extra_tex[i]) glDeleteTextures(1, &g_extra_tex[i]);
    g_extra_tex_count = 0;
    for (u32 i = 0; i < g_fbo_count; ++i)
        if (g_fbos[i]) glDeleteFramebuffers(1, &g_fbos[i]);
    g_fbo_count = 0;
    for (u32 i = 0; i < g_buffer_count; ++i)
        if (g_buffers[i]) glDeleteBuffers(1, &g_buffers[i]);
    g_buffer_count = 0;
    if (g_prog) { glDeleteProgram(g_prog); g_prog = 0; }
}

u32 gfx_vbo(const void* vertices, u32 bytes) {
    GLuint id = 0;
    glGenBuffers(1, &id);
    if (g_buffer_count < 16) g_buffers[g_buffer_count++] = id;
    glBindBuffer(GL_ARRAY_BUFFER, id);
    glBufferData(GL_ARRAY_BUFFER, bytes, vertices, GL_STATIC_DRAW);
    return static_cast<u32>(id);
}

u32 gfx_texture_rgba(const u8* rgba, u32 w, u32 h) {
    // A6-18-5: каждый вызов создаёт НОВУЮ текстуру и регистрирует её для
    // shutdown. Вызывающий хранит свой id (atlas, drone, shadow, HUD) и не
    // зависит от того, сколько текстур создано после него.
    GLuint id = 0;
    glGenTextures(1, &id);
    if (g_extra_tex_count < 32) g_extra_tex[g_extra_tex_count++] = id;
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return static_cast<u32>(id);
}

u32 gfx_texture_dynamic(u32 w, u32 h) {
    GLuint id = 0;
    glGenTextures(1, &id);
    if (g_extra_tex_count < 32) g_extra_tex[g_extra_tex_count++] = id;
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return static_cast<u32>(id);
}

void gfx_texture_update(u32 tex, const u8* rgba, u32 w, u32 h) {
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

u32 gfx_texture_empty(u32 w, u32 h) {
    GLuint id = 0;
    glGenTextures(1, &id);
    if (g_extra_tex_count < 32) g_extra_tex[g_extra_tex_count++] = id;
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return static_cast<u32>(id);
}

void gfx_set_alpha(f32 alpha) { g_alpha = clampf(alpha, 0.0f, 1.0f); }

void gfx_post_draw(u32 vbo, u32 cur, u32 prev, f32 keep, f32 speed,
                   const Mat4& mvp) {
    if (!g_post_prog || !vbo) {
        // A3-10: без post-прохода экран оставался чёрным, а HUD каждый кадр
        // блендился поверх старого (наслоение). Логируем и даём чистое поле.
        static bool logged = false;
        if (!logged) {
            std::fprintf(stderr, "post-pass unavailable: program=%u vbo=%u\n",
                         static_cast<unsigned>(g_post_prog), static_cast<unsigned>(vbo));
            logged = true;
        }
        gfx_clear();
        return;
    }
    // A3-10: fullscreen quad не тестирует/не пишет глубину. Экранный depth-буфер
    // нигде не очищается, поэтому при включённом depth-test второй кадр не
    // проходил GL_LESS (z=0 против 0): post замирал, HUD наслаивался.
    const GLboolean depth_was = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean blend_was = glIsEnabled(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(g_post_prog);
    glUniformMatrix4fv(g_post_u_mvp, 1, GL_FALSE, mvp.m);
    // A3-11: на первом кадре prev-текстура ещё не инициализирована (мусор),
    // feedback применять не к чему - показываем текущий кадр как есть.
    static bool first_post = true;
    glUniform1f(g_post_u_keep, first_post ? 1.0f : clampf(keep, 0.05f, 1.0f));
    first_post = false;
    glUniform1f(g_post_u_speed, clampf(speed, 0.0f, 30.0f));
    glUniform1f(g_post_u_blur_start, MB_START_SPEED);
    glUniform2f(g_post_u_motion, g_motion_u, g_motion_v);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, cur);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, prev);
    glUniform1i(g_post_u_cur, 0);
    glUniform1i(g_post_u_prev, 1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(0));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(24));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(2);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    // Восстанавливаем состояние для HUD/следующего кадра
    if (blend_was) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    if (depth_was) glEnable(GL_DEPTH_TEST);
}

void gfx_set_motion_vector(f32 du, f32 dv) { g_motion_u = du; g_motion_v = dv; }

void gfx_bind_screen() { glBindFramebuffer(GL_FRAMEBUFFER, 0); }

u32 gfx_fbo_create(u32 tex, u32 w, u32 h, bool with_depth) {
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (g_fbo_count < 16) g_fbos[g_fbo_count++] = fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (with_depth) {
        GLuint rbo = 0;
        glGenRenderbuffers(1, &rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16,
                              static_cast<GLsizei>(w), static_cast<GLsizei>(h));
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  GL_RENDERBUFFER, rbo);
    }
    const GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        // A3-10: молчаливый 0 маскировал неработающий FBO
        std::fprintf(stderr, "FBO incomplete: status=0x%04x tex=%u %ux%u depth=%d\n",
                     static_cast<unsigned>(st), static_cast<unsigned>(tex),
                     static_cast<unsigned>(w), static_cast<unsigned>(h),
                     with_depth ? 1 : 0);
        return 0;
    }
    return static_cast<u32>(fbo);
}

void gfx_bind_fbo(u32 fbo) { glBindFramebuffer(GL_FRAMEBUFFER, fbo); }

// A3-03: состояние, нужное внутренним проходам рендера (динамическое
// разрешение): текущий FBO и viewport вызывающего слоя.
u32 gfx_current_fbo() {
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif
    GLint id = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &id);
    return static_cast<u32>(id);
}

void gfx_get_viewport(i32& x, i32& y, i32& w, i32& h) {
    GLint v[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, v);
    x = static_cast<i32>(v[0]); y = static_cast<i32>(v[1]);
    w = static_cast<i32>(v[2]); h = static_cast<i32>(v[3]);
}

void gfx_viewport(i32 x, i32 y, i32 w, i32 h) {
    glViewport(static_cast<GLint>(x), static_cast<GLint>(y),
               static_cast<GLsizei>(w), static_cast<GLsizei>(h));
}

void gfx_depth_test(bool enabled) {
    if (enabled) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
}

void gfx_blend(bool enabled) {
    if (enabled) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glDisable(GL_BLEND);
    }
}

void gfx_clear() {
    glClearColor(0.20f, 0.28f, 0.38f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void gfx_draw(u32 vbo, u32 tex, u32 count, const Mat4& mvp) {
    if (!g_prog || !vbo) return;
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_u_mvp, 1, GL_FALSE, mvp.m);
    glUniform3f(g_u_light, 0.45f, 0.35f, 0.82f);
    glUniform1i(g_u_tex, 0);
    glUniform1f(g_u_alpha, g_alpha);
    g_alpha = 1.0f;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(0));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(12));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(24));
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, GFX_STRIDE, reinterpret_cast<void*>(32));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glDrawArrays(GL_TRIANGLES, 0, count);
}

} // namespace fs
