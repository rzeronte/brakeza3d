// Funciones de OpenGL de escritorio que el motor llama y que WebGL2 no tiene. Solo se compila en la build web.
// Cada una hace lo más parecido posible en WebGL2 o, si no hay equivalente, nada (y lo avisa una vez por consola).
// Lo que depende de ellas (compute de partículas/UnitSim, TBO de instancing) hay que resolverlo en su sitio.
#ifdef __EMSCRIPTEN__
#include <GL/glew.h>
#include <cstdio>
#include <unordered_map>
#include <vector>
#include <cstring>
#include <unordered_set>

#define WEBGL_UNSUPPORTED(name) do { static bool warned = false; if (!warned) { warned = true; \
    std::printf("[WebGL] %s is not available in WebGL2: ignored\n", name); } } while (0)

extern "C" {

// Ver WebGLFixups.h: aquí no se incluye, así que glTexImage2D es la función real de WebGL2
// Las texturas de profundidad (DEPTH_COMPONENT24/32F) no son filtrables en WebGL2: con LINEAR quedan "incompletas" y
// se leen como 0, y todas las sombras saldrían negras. Se recuerdan aquí y se fuerzan a NEAREST.
static std::unordered_set<GLuint> bzDepthTextures;

static GLenum bz_binding_query(GLenum target)
{
    switch (target) {
        case GL_TEXTURE_2D_ARRAY: return GL_TEXTURE_BINDING_2D_ARRAY;
        case GL_TEXTURE_3D: return GL_TEXTURE_BINDING_3D;
        case GL_TEXTURE_CUBE_MAP: return GL_TEXTURE_BINDING_CUBE_MAP;
        default: return GL_TEXTURE_BINDING_2D;
    }
}

static GLuint bz_bound_texture(GLenum target)
{
    GLint id = 0;
    glGetIntegerv(bz_binding_query(target), &id);
    return static_cast<GLuint>(id);
}

static void bz_track_depth(GLenum target, GLint internalFormat)
{
    if (target != GL_TEXTURE_2D && target != GL_TEXTURE_2D_ARRAY) return;
    const bool depth = internalFormat == GL_DEPTH_COMPONENT24 || internalFormat == GL_DEPTH_COMPONENT32F
        || internalFormat == GL_DEPTH_COMPONENT16 || internalFormat == GL_DEPTH24_STENCIL8 || internalFormat == GL_DEPTH32F_STENCIL8;
    const GLuint tex = bz_bound_texture(target);
    if (tex == 0) return;
    if (!depth) { bzDepthTextures.erase(tex); return; }
    bzDepthTextures.insert(tex);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void bz_web_glTexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLint border,
                         GLenum format, GLenum type, const void *data)
{
    if (internalFormat == GL_RGB16F && data == nullptr) {             // RGB16F no es renderizable en WebGL2
        internalFormat = GL_RGBA16F; format = GL_RGBA;
    } else if (internalFormat == GL_RGBA && type == GL_FLOAT) {        // RGBA sin tamaño + float
        internalFormat = data == nullptr ? GL_RGBA16F : GL_RGBA32F;
    } else if (internalFormat == GL_RGB && type == GL_FLOAT) {
        internalFormat = GL_RGB32F;
    } else if (internalFormat == GL_DEPTH_COMPONENT && type == GL_FLOAT) {
        internalFormat = GL_DEPTH_COMPONENT32F;
    } else if (internalFormat == GL_DEPTH_COMPONENT32) {
        internalFormat = GL_DEPTH_COMPONENT32F; type = GL_FLOAT;
    } else if (internalFormat == GL_DEPTH_COMPONENT && type == GL_UNSIGNED_BYTE) {
        internalFormat = GL_DEPTH_COMPONENT24; type = GL_UNSIGNED_INT;
    }
    glTexImage2D(target, level, internalFormat, width, height, border, format, type, data);
    if (level == 0) bz_track_depth(target, internalFormat);
}

void bz_web_glTexImage3D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLsizei depth,
                         GLint border, GLenum format, GLenum type, const void *data)
{
    if (internalFormat == GL_DEPTH_COMPONENT32 || (internalFormat == GL_DEPTH_COMPONENT && type == GL_FLOAT)) {
        internalFormat = GL_DEPTH_COMPONENT32F; type = GL_FLOAT;
    } else if (internalFormat == GL_DEPTH_COMPONENT) {
        internalFormat = GL_DEPTH_COMPONENT24; type = GL_UNSIGNED_INT;
    } else if (internalFormat == GL_RGBA && type == GL_FLOAT) {
        internalFormat = data == nullptr ? GL_RGBA16F : GL_RGBA32F;
    }
    glTexImage3D(target, level, internalFormat, width, height, depth, border, format, type, data);
    if (level == 0) bz_track_depth(target, internalFormat);
}

// WebGL2 no tiene CLAMP_TO_BORDER ni color de borde: se usa CLAMP_TO_EDGE (las sombras fuera del mapa toman el texel
// del borde en vez del color de borde)
void bz_web_glTexParameteri(GLenum target, GLenum pname, GLint param)
{
    if (param == GL_CLAMP_TO_BORDER) param = GL_CLAMP_TO_EDGE;
    if ((pname == GL_TEXTURE_MIN_FILTER || pname == GL_TEXTURE_MAG_FILTER) && param != GL_NEAREST
        && bzDepthTextures.count(bz_bound_texture(target)) != 0) {
        param = GL_NEAREST;
    }
    glTexParameteri(target, pname, param);
}

void bz_web_glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params)
{
    if (pname == GL_TEXTURE_BORDER_COLOR) return;
    glTexParameterfv(target, pname, params);
}

void bz_web_glRenderbufferStorage(GLenum target, GLenum internalFormat, GLsizei width, GLsizei height)
{
    if (internalFormat == GL_DEPTH_COMPONENT) internalFormat = GL_DEPTH_COMPONENT24;
    else if (internalFormat == GL_DEPTH_COMPONENT32) internalFormat = GL_DEPTH_COMPONENT32F;
    glRenderbufferStorage(target, internalFormat, width, height);
}

// WebGL2 rechaza el dibujado si un atributo desactivado tiene un valor genérico de otro tipo que el del shader
// (p. ej. "in ivec4 BoneIDs" en una malla sin huesos: el valor por defecto es float). Al activar un programa se pone
// un valor genérico del tipo correcto en cada uno de sus atributos; solo cuenta mientras el atributo está desactivado.
struct BzAttrDefault { GLint location; int kind; };   // kind: 0 float, 1 int, 2 uint

static int bz_attr_kind(GLenum type)
{
    switch (type) {
        case GL_INT: case GL_INT_VEC2: case GL_INT_VEC3: case GL_INT_VEC4: return 1;
        case GL_UNSIGNED_INT: case GL_UNSIGNED_INT_VEC2: case GL_UNSIGNED_INT_VEC3: case GL_UNSIGNED_INT_VEC4: return 2;
        default: return 0;
    }
}

void bz_web_glUseProgram(GLuint program)
{
    glUseProgram(program);
    if (program == 0) return;

    static std::unordered_map<GLuint, std::vector<BzAttrDefault>> cache;
    auto it = cache.find(program);
    if (it == cache.end()) {
        std::vector<BzAttrDefault> list;
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked == GL_TRUE) {
            GLint count = 0;
            glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &count);
            for (GLint i = 0; i < count; i++) {
                char name[128]; GLsizei len = 0; GLint size = 0; GLenum type = 0;
                glGetActiveAttrib(program, i, sizeof(name), &len, &size, &type, name);
                GLint loc = glGetAttribLocation(program, name);
                if (loc < 0) continue;
                int kind = bz_attr_kind(type);
                int slots = (type == GL_FLOAT_MAT4) ? 4 : (type == GL_FLOAT_MAT3) ? 3 : (type == GL_FLOAT_MAT2) ? 2 : 1;
                for (int s = 0; s < slots * size; s++) list.push_back({loc + s, kind});
            }
        }
        it = cache.emplace(program, std::move(list)).first;   // los programas que se reenlazan cambian de id
    }
    for (const auto &a : it->second) {
        if (a.kind == 1) glVertexAttribI4i(a.location, 0, 0, 0, 0);
        else if (a.kind == 2) glVertexAttribI4ui(a.location, 0, 0, 0, 0);
        else glVertexAttrib4f(a.location, 0.0f, 0.0f, 0.0f, 1.0f);
    }
}

void glDrawBuffer(GLenum buf)
{
    // WebGL2 solo tiene glDrawBuffers; para el framebuffer por defecto vale GL_BACK o GL_NONE
    glDrawBuffers(1, &buf);
}

void glGetTexLevelParameteriv(GLenum, GLint, GLenum, GLint *params)
{
    WEBGL_UNSUPPORTED("glGetTexLevelParameteriv");
    if (params) *params = 0;
}

void *glMapBuffer(GLenum, GLenum)
{
    WEBGL_UNSUPPORTED("glMapBuffer");
    return nullptr;
}

// ---- Texture buffers (TBO) emulados ----------------------------------------------------------------------------
// WebGL2 no tiene GL_TEXTURE_BUFFER. GLSLPlatform convierte cada samplerBuffer en un sampler2D de WEB_TBO_WIDTH texels
// de ancho; aquí la "textura buffer" pasa a ser una textura 2D RGBA32F normal y los datos del buffer enlazado se suben
// a ella en cada glBufferData. El buffer de GL no se usa: sus datos viven solo en la textura.
static const int BZ_TBO_WIDTH = 4096;          // = GLSLPlatform::WEB_TBO_WIDTH
static GLuint bzBoundTextureBuffer = 0;                       // glBindBuffer(GL_TEXTURE_BUFFER, x)
static std::unordered_map<GLuint, GLuint> bzBufferToTexture;  // glTexBuffer: buffer -> textura

static void bz_tbo_upload(GLuint texture, const void *data, GLsizeiptr size)
{
    if (texture == 0) return;
    const GLsizei texels = static_cast<GLsizei>((size + 15) / 16);
    const GLsizei w = texels < BZ_TBO_WIDTH ? (texels > 0 ? texels : 1) : BZ_TBO_WIDTH;
    const GLsizei h = (texels + BZ_TBO_WIDTH - 1) / BZ_TBO_WIDTH > 0 ? (texels + BZ_TBO_WIDTH - 1) / BZ_TBO_WIDTH : 1;
    std::vector<float> padded;
    const void *pixels = data;
    if (data == nullptr || static_cast<GLsizeiptr>(w) * h * 16 != size) {
        padded.assign(static_cast<size_t>(w) * h * 4, 0.0f);
        if (data != nullptr) std::memcpy(padded.data(), data, static_cast<size_t>(size));
        pixels = padded.data();
    }
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
}

void bz_web_glBindTexture(GLenum target, GLuint texture)
{
    glBindTexture(target == GL_TEXTURE_BUFFER ? GL_TEXTURE_2D : target, texture);
}

void bz_web_glBindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_TEXTURE_BUFFER) { bzBoundTextureBuffer = buffer; return; }
    glBindBuffer(target, buffer);
}

void bz_web_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    if (target == GL_TEXTURE_BUFFER) {
        auto it = bzBufferToTexture.find(bzBoundTextureBuffer);
        if (it != bzBufferToTexture.end()) bz_tbo_upload(it->second, data, size);
        return;
    }
    glBufferData(target, size, data, usage);
}

void bz_web_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    if (target == GL_TEXTURE_BUFFER) {
        WEBGL_UNSUPPORTED("glBufferSubData(GL_TEXTURE_BUFFER)");
        return;
    }
    glBufferSubData(target, offset, size, data);
}

void glTexBuffer(GLenum, GLenum, GLuint buffer)
{
    // La textura enlazada ahora (glBindTexture(GL_TEXTURE_BUFFER) ya la puso en GL_TEXTURE_2D) recibe los datos del buffer
    GLint texture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    if (texture == 0) return;
    bzBufferToTexture[buffer] = static_cast<GLuint>(texture);
    bz_tbo_upload(static_cast<GLuint>(texture), nullptr, 16);
}

void glGetQueryObjectui64v(GLuint, GLenum, GLuint64 *params)
{
    WEBGL_UNSUPPORTED("glGetQueryObjectui64v");
    if (params) *params = 0;
}

void glDispatchCompute(GLuint, GLuint, GLuint)
{
    WEBGL_UNSUPPORTED("glDispatchCompute");
}

void glMemoryBarrier(GLbitfield)
{
    WEBGL_UNSUPPORTED("glMemoryBarrier");
}

void glClearBufferSubData(GLenum, GLenum, GLintptr, GLsizeiptr, GLenum, GLenum, const void *)
{
    WEBGL_UNSUPPORTED("glClearBufferSubData");
}

}
#endif
