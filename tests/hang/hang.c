// hang <mode>: headless GLES 3.1 GPU hang test.
//   frag         full-screen draw whose fragment shader never ends
//   compute      dispatch whose compute shader never ends
//   vert         draw whose vertex shader never ends (TA stage hang)
//   queued       heavy render, frag hang, then 4 heavy renders, each flushed: renders
//                already published behind the hung one (the 11-23 fail-stop shape)
//   vert-queued  the same around a vertex-shader hang
//   repeat       three hanging frag draws in a row, each flushed (a bad shader used every
//                frame: the render queued behind the hang hangs too)
//   grow         one render of GROW_TRIS (env, default 512) full-screen triangles on a
//                GROW_SIZE^2 (env, default 2048) target: needs more than the initial PB, so
//                the firmware asks for PB growth. No hang: safe calibration.
//   grow-queued  heavy render (fits the initial PB), frag hang, then 4 grow renders, each
//                flushed: renders that need PB growth published behind the hung one (11-23 candidate: growth during the drain)
// HANG_NEXT_FRAME=1: if GL reports nothing right after a hang, render one more frame and
//   check again (on G15 the reset shows on the next submission, as a game sees it).
//   ok       a normal draw read back: the GPU still works
//   okloop   normal draws for ~4 s in one process (one VM): an innocent bystander. Exit 0
//            if its last frame is still right (its VM survived other clients' hangs)
// Exit: 0 ok mode passed, or the hang was ended with a reset/error (expected);
//       1 ok mode read wrong pixels;
//       3 the hang mode returned with no reset reported to GL (the kernel may still have
//         ended it: run.sh checks the kernel log for that);
//       2 setup failed.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <GLES2/gl2ext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// u is 0 at run time; the compiler can't prove the loop ends or drop it.
static const char *vs =
    "#version 310 es\n"
    "void main(){ vec2 p = vec2((gl_VertexID<<1)&2, gl_VertexID&2);"
    " gl_Position = vec4(p*2.0-1.0, 0.0, 1.0); }\n";
// Many overlapping triangles across the target: tiler/PB work.
#define HEAVY 300000
static const char *vs_heavy =
    "#version 310 es\n"
    "void main(){ int t = gl_VertexID / 3, k = gl_VertexID % 3; float a = float(t) * 0.618;"
    " vec2 c = fract(vec2(a, a * 1.37)) * 2.0 - 1.0;"
    " vec2 o = vec2(k == 1 ? 0.3 : 0.0, k == 2 ? 0.3 : 0.0);"
    " gl_Position = vec4(c + o - 0.15, 0.0, 1.0); }\n";
// Full-screen triangles with a per-triangle depth: every tile bins every triangle.
static const char *vs_grow =
    "#version 310 es\n"
    "void main(){ int t = gl_VertexID / 3, k = gl_VertexID % 3;"
    " vec2 p = vec2((k<<1)&2, k&2);"
    " gl_Position = vec4(p*2.0-1.0, fract(float(t) * 0.618) * 0.5, 1.0); }\n";
/* GROW_VS=huge: the grow triangles scaled 1e6 (far past the guard band). GROW_VS=garbage: every
 * position component is a hashed bit pattern read as a float (huge, NaN, inf, w near 0), like
 * vertex data read from junk memory. */
static const char *vs_grow_huge =
    "#version 310 es\n"
    "void main(){ int t = gl_VertexID / 3, k = gl_VertexID % 3;"
    " vec2 p = vec2((k<<1)&2, k&2) * 2.0 - 1.0 + vec2(fract(float(t) * 0.618) - 0.5);"
    " gl_Position = vec4(p * 1e6, fract(float(t) * 0.618) * 0.5, 1.0); }\n";
static const char *vs_grow_garbage =
    "#version 310 es\n"
    "uint h(uint x){ x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }\n"
    "void main(){ uint v = uint(gl_VertexID) * 4u;"
    " gl_Position = vec4(uintBitsToFloat(h(v)), uintBitsToFloat(h(v + 1u)),"
    " uintBitsToFloat(h(v + 2u)), uintBitsToFloat(h(v + 3u))); }\n";
static const char *vs_hang =
    "#version 310 es\nuniform int u;\n"
    "void main(){ float a = 0.0; while (u == 0) { a += 1.0; if (a < 0.0) break; }"
    " vec2 p = vec2((gl_VertexID<<1)&2, gl_VertexID&2);"
    " gl_Position = vec4(p*2.0-1.0 + vec2(a * 1e-30), 0.0, 1.0); }\n";
static const char *fs_hang =
    "#version 310 es\nprecision highp float; uniform int u; out vec4 c;\n"
    "void main(){ float a = 0.0; while (u == 0) { a += 1.0; if (a < 0.0) break; }"
    " c = vec4(a); }\n";
static const char *fs_ok =
    "#version 310 es\nprecision highp float; out vec4 c;\n"
    "void main(){ c = vec4(0.0, 1.0, 0.0, 1.0); }\n";
static const char *cs_hang =
    "#version 310 es\nlayout(local_size_x=64) in; uniform int u;\n"
    "layout(std430, binding=0) buffer B { float v[]; };\n"
    "void main(){ float a = 0.0; while (u == 0) { a += 1.0; if (a < 0.0) break; }"
    " v[gl_GlobalInvocationID.x] = a; }\n";

static GLuint shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    fprintf(stderr, "compile: %s\n", log);
  }
  return s;
}

static GLuint program(const char *a, GLenum ta, const char *b, GLenum tb) {
  GLuint p = glCreateProgram();
  glAttachShader(p, shader(ta, a));
  if (b) glAttachShader(p, shader(tb, b));
  glLinkProgram(p);
  GLint ok;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) { fprintf(stderr, "link failed\n"); return 0; }
  return p;
}

int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  int queued = !strcmp(mode, "queued") || !strcmp(mode, "vert-queued");
  int vert = !strcmp(mode, "vert") || !strcmp(mode, "vert-queued");
  int repeat = !strcmp(mode, "repeat");
  int okloop = !strcmp(mode, "okloop");
  int grow = !strcmp(mode, "grow"), grow_queued = !strcmp(mode, "grow-queued");
  const char *e;
  int grow_size = (e = getenv("GROW_SIZE")) ? atoi(e) : 2048;
  int grow_tris = (e = getenv("GROW_TRIS")) ? atoi(e) : 512;
  if (strcmp(mode, "frag") && strcmp(mode, "compute") && strcmp(mode, "ok") && !queued &&
      !vert && !repeat && !okloop && !grow && !grow_queued) {
    fprintf(stderr, "usage: hang <frag|compute|vert|queued|vert-queued|repeat|grow|grow-queued|ok|okloop>\n");
    return 2;
  }
  PFNEGLGETPLATFORMDISPLAYEXTPROC gpd =
      (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay d = gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
  if (!eglInitialize(d, NULL, NULL)) { fprintf(stderr, "no EGL display\n"); return 2; }
  eglBindAPI(EGL_OPENGL_ES_API);
  EGLint robust[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1,
                     EGL_CONTEXT_OPENGL_ROBUST_ACCESS, EGL_TRUE,
                     EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY,
                     EGL_LOSE_CONTEXT_ON_RESET, EGL_NONE};
  EGLint plain[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, robust);
  int is_robust = ctx != EGL_NO_CONTEXT;
  if (!is_robust) ctx = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, plain);
  if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
    fprintf(stderr, "no GLES 3.1 context\n");
    return 2;
  }
  PFNGLGETGRAPHICSRESETSTATUSEXTPROC reset_status =
      (void *)eglGetProcAddress("glGetGraphicsResetStatusEXT");
  printf("hang %s: pid=%d %s, robust=%d\n", mode, getpid(), glGetString(GL_RENDERER), is_robust);
  fflush(stdout);

  GLuint tex, fbo, vao, buf;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  glViewport(0, 0, 256, 256);
  glGenVertexArrays(1, &vao);
  glBindVertexArray(vao);

  double t0 = now();
  if (okloop) {
    GLuint p = program(vs, GL_VERTEX_SHADER, fs_ok, GL_FRAGMENT_SHADER);
    if (!p) return 2;
    glUseProgram(p);
    int frames = 0, bad = 0;
    unsigned char px[4] = {0};
    while (now() - t0 < 4.0) {
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
      glDrawArrays(GL_TRIANGLES, 0, 3);
      glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
      frames++;
      bad += px[1] != 255;
      usleep(5000);
    }
    GLenum st = reset_status ? reset_status() : 0;
    printf("  okloop: %d frames, %d bad, last pixel %u,%u,%u,%u reset_status=0x%x\n", frames,
           bad, px[0], px[1], px[2], px[3], st);
    return px[1] == 255 && px[0] == 0 ? 0 : 1;
  }
  if (!strcmp(mode, "compute")) {
    GLuint p = program(cs_hang, GL_COMPUTE_SHADER, NULL, 0);
    if (!p) return 2;
    glGenBuffers(1, &buf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 64 * 4, NULL, GL_DYNAMIC_DRAW);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u"), 0);
    glDispatchCompute(1, 1, 1);
  } else if (grow || grow_queued) {
    const char *gvs = vs_grow;
    if (getenv("GROW_VS") && !strcmp(getenv("GROW_VS"), "huge")) gvs = vs_grow_huge;
    if (getenv("GROW_VS") && !strcmp(getenv("GROW_VS"), "garbage")) gvs = vs_grow_garbage;
    GLuint gp = program(gvs, GL_VERTEX_SHADER, fs_ok, GL_FRAGMENT_SHADER);
    GLuint hang = program(vs, GL_VERTEX_SHADER, fs_hang, GL_FRAGMENT_SHADER);
    if (!gp || !hang) return 2;
    GLuint gtex, gfbo;
    glGenTextures(1, &gtex);
    glBindTexture(GL_TEXTURE_2D, gtex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, grow_size, grow_size);
    glGenFramebuffers(1, &gfbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gfbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gtex, 0);
    printf("  grow: %d triangles on %dx%d\n", grow_tris, grow_size, grow_size);
    if (grow_queued) {
      // A heavy render that fits the initial PB first, as in queued: the engine is busy, so
      // the hang and the grow renders behind it are published together (prefixes > 1).
      GLuint heavy = program(vs_heavy, GL_VERTEX_SHADER, fs_ok, GL_FRAGMENT_SHADER);
      if (!heavy) return 2;
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glViewport(0, 0, 256, 256);
      glUseProgram(heavy);
      glDrawArrays(GL_TRIANGLES, 0, HEAVY);
      glFlush();
      glUseProgram(hang);
      glUniform1i(glGetUniformLocation(hang, "u"), 0);
      glDrawArrays(GL_TRIANGLES, 0, 3);
      glFlush();
    }
    for (int i = 0; i < (grow_queued ? 4 : 1); i++) {
      glBindFramebuffer(GL_FRAMEBUFFER, gfbo);
      glViewport(0, 0, grow_size, grow_size);
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
      glUseProgram(gp);
      glDrawArrays(GL_TRIANGLES, 0, 3 * grow_tris);
      glFlush();
    }
    if (grow) {
      glFinish();
      unsigned char g[4] = {0};
      glReadPixels(grow_size / 2, grow_size / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, g);
      printf("  grow render: %.3f s, pixel %u,%u,%u,%u\n", now() - t0, g[0], g[1], g[2], g[3]);
      return g[1] == 255 ? 0 : 1;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  } else if (repeat) {
    GLuint hang = program(vs, GL_VERTEX_SHADER, fs_hang, GL_FRAGMENT_SHADER);
    if (!hang) return 2;
    glUseProgram(hang);
    glUniform1i(glGetUniformLocation(hang, "u"), 0);
    for (int i = 0; i < 3; i++) {
      glDrawArrays(GL_TRIANGLES, 0, 3);
      glFlush();
    }
  } else if (queued || vert) {
    GLuint heavy = program(vs_heavy, GL_VERTEX_SHADER, fs_ok, GL_FRAGMENT_SHADER);
    GLuint hang = vert ? program(vs_hang, GL_VERTEX_SHADER, fs_ok, GL_FRAGMENT_SHADER)
                       : program(vs, GL_VERTEX_SHADER, fs_hang, GL_FRAGMENT_SHADER);
    if (!heavy || !hang) return 2;
    if (queued) {
      glUseProgram(heavy);
      glDrawArrays(GL_TRIANGLES, 0, HEAVY);
      glFlush();
    }
    glUseProgram(hang);
    glUniform1i(glGetUniformLocation(hang, "u"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFlush();
    for (int i = 0; queued && i < 4; i++) {
      glUseProgram(heavy);
      glDrawArrays(GL_TRIANGLES, 0, HEAVY);
      glFlush();
    }
  } else {
    GLuint p = program(vs, GL_VERTEX_SHADER, !strcmp(mode, "ok") ? fs_ok : fs_hang,
                       GL_FRAGMENT_SHADER);
    if (!p) return 2;
    glUseProgram(p);
    if (strcmp(mode, "ok")) glUniform1i(glGetUniformLocation(p, "u"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
  }
  glFinish();
  unsigned char px[4] = {0};
  glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  double dt = now() - t0;
  GLenum st = reset_status ? reset_status() : 0;
  GLenum err = glGetError();
  printf("  %.3f s, reset_status=0x%x gl_error=0x%x pixel=%u,%u,%u,%u\n", dt, st, err,
         px[0], px[1], px[2], px[3]);

  if (!strcmp(mode, "ok"))
    return (st == 0 && px[1] == 255 && px[0] == 0) ? 0 : 1;
  if (!st && !err && getenv("HANG_NEXT_FRAME")) {
    // What a game does: render the next frame. Does the reset show up after one more
    // submission?
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    st = reset_status ? reset_status() : 0;
    err = glGetError();
    printf("  after one more frame: reset_status=0x%x gl_error=0x%x\n", st, err);
  }
  if (st || err) {
    printf("  PASS: hang ended by reset\n");
    return 0;
  }
  printf("  no reset reported to GL\n");
  return 3;
}
