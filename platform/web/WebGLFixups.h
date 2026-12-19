// Se incluye a la fuerza (-include) en todas las fuentes del motor en la build web, antes que ninguna cabecera de GL.
// Redirige las llamadas que en escritorio usan formatos que WebGL2 no acepta (RGB16F no renderizable, profundidad sin
// tamaño, DEPTH_COMPONENT32...) a versiones de platform/web/WebGLCompat.cpp que los cambian por su equivalente ES 3.0.
#ifndef BRAKEZA3D_WEBGL_FIXUPS_H
#define BRAKEZA3D_WEBGL_FIXUPS_H
#ifdef __EMSCRIPTEN__
#define glTexImage2D bz_web_glTexImage2D
#define glRenderbufferStorage bz_web_glRenderbufferStorage
#define glUseProgram bz_web_glUseProgram
#define glTexImage3D bz_web_glTexImage3D
#define glTexParameteri bz_web_glTexParameteri
#define glTexParameterfv bz_web_glTexParameterfv
#define glBindTexture bz_web_glBindTexture
#define glBindBuffer bz_web_glBindBuffer
#define glBufferData bz_web_glBufferData
#define glBufferSubData bz_web_glBufferSubData
#endif
#endif
