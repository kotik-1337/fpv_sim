#include "render/gfx.h"
#include "core/math.h"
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
#undef FS_GL_PROC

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
    FS_LOAD(glGenBuffers); FS_LOAD(glBindBuffer); FS_LOAD(glBufferData);
    FS_LOAD(glDeleteBuffers); FS_LOAD(glVertexAttribPointer); FS_LOAD(glEnableVertexAttribArray);
    FS_LOAD(glActiveTexture); FS_LOAD(glGenTextures); FS_LOAD(glBindTexture);
    FS_LOAD(glTexParameteri); FS_LOAD(glTexImage2D); FS_LOAD(glDeleteTextures);
    FS_LOAD(glTexSubImage2D);
    done = true;
    return true;
}

GLuint g_prog = 0, g_tex = 0, g_dyn_tex = 0;
// BUG-04: отслеживаем все созданные VBO/текстуры для корректного shutdown
GLuint g_buffers[16] = {0};
u32 g_buffer_count = 0;
GLint g_u_mvp = -1, g_u_light = -1, g_u_tex = -1;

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

const char* FS_SRC =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_col;\n"
"uniform sampler2D u_tex;\n"
"void main() {\n"
"  vec4 t = texture2D(u_tex, v_uv);\n"
"  gl_FragColor = vec4(v_col * t.rgb, t.a);\n"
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
    glEnable(GL_DEPTH_TEST);
    return true;
}

void gfx_shutdown() {
    for (u32 i = 0; i < g_buffer_count; ++i)
        if (g_buffers[i]) glDeleteBuffers(1, &g_buffers[i]);
    g_buffer_count = 0;
    if (g_tex) { glDeleteTextures(1, &g_tex); g_tex = 0; }
    if (g_dyn_tex) { glDeleteTextures(1, &g_dyn_tex); g_dyn_tex = 0; }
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
    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return static_cast<u32>(g_tex);
}

u32 gfx_texture_dynamic(u32 w, u32 h) {
    glGenTextures(1, &g_dyn_tex);
    glBindTexture(GL_TEXTURE_2D, g_dyn_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return static_cast<u32>(g_dyn_tex);
}

void gfx_texture_update(u32 tex, const u8* rgba, u32 w, u32 h) {
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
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
