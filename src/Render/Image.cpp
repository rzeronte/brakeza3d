/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <SDL2/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <thread>
#include <mutex>

#include "../../include/Render/Image.h"
#include "../../include/Brakeza.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Misc/ToolsMaths.h"
#include "../../include/Components/Components.h"
#include "../../include/Threads/ThreadJobLoadImage.h"

Image::Image(const FilePath::ImageFile& filename)
:
    fileName(filename)
{
    auto job = std::make_shared<ThreadJobLoadImage>(this, filename);
    Brakeza::get()->PoolImages().enqueueWithMainThreadCallback(job);
}

Image::Image(SDL_Surface *surface, SDL_Texture *texture)
:
    loaded(true),
    textureId(MakeOGLImage(surface)),
    fileName("BySDLTexture"),
    surface(surface),
    texture(texture)
{
}

Image::Image(GLuint externalTextureId, int width, int height)
    : loaded(true)
    , alpha(1.0f)
    , textureId(externalTextureId)
    , fileName(FilePath::ImageFile("[External Texture]"))
{
    // Crear una superficie SDL vacía solo para almacenar dimensiones
    // (necesaria porque otros métodos usan surface->w y surface->h)
    surface = SDL_CreateRGBSurface(0, width, height, 32, 0, 0, 0, 0);

    if (!surface) {
        LOG_MESSAGE("Warning: Could not create dummy SDL_Surface for external texture");
    }
}

void Image::CreateSDLTexture()
{
    if (!surface) {
        LOG_ERROR("[Image] CreateSDLTexture: surface is null");
        return;
    }
    texture = SDL_CreateTextureFromSurface(Components::get()->Window()->getRenderer(), surface);
    if (!texture) {
        LOG_ERROR("[Image] SDL_CreateTextureFromSurface failed for '%s'", fileName.c_str());
        return;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
}

void Image::LoadSDLSurface()
{
    surface = Tools::SafeIMGLoad(fileName);
}

void Image::setImage(const FilePath::ImageFile &filename)
{
    if (!Tools::FileExists(filename.c_str())) {
        LOG_ERROR("[Image] Error loading file '%s'", filename.c_str());
        return;
    }

    fileName = filename;

    LoadSDLSurface();
}

void Image::DrawFlatAlpha(int pos_x, int pos_y, float alpha, GLuint fbo)
{
    setAlpha(alpha);
    DrawFlat(pos_x, pos_y, fbo);
}

void Image::DrawFlatAlpha(int x, int y, int w, int h, float alpha, GLuint fbo)
{
    setAlpha(alpha);
    DrawFlat(x, y, w, h, fbo);
}

void Image::DrawFlat(int x, int y, int w, int h, GLuint fbo) const
{
    if (!loaded) return;

    auto window = Components::get()->Window();

    // Tamaño del DESTINO: la capa de UI mide como la ventana; el resto, como el render. Antes se
    // usaba siempre el de render sin fijar el viewport, y solo cuadraba heredando el de la ventana
    // del frame anterior (p. ej. el vídeo de intro, Image2D en la capa de UI): con una resolución
    // de render distinta de la ventana ocupaba solo una parte hasta redimensionar.
    const bool toUI = (fbo == window->getUIFramebuffer());
    const int renderW = toUI ? window->getWidth()  : window->getWidthRender();
    const int renderH = toUI ? window->getHeight() : window->getHeightRender();
    ComponentRender::ScopedTargetViewport vp(renderW, renderH);

    SDL_Rect dstRect;
    dstRect.x = x * renderW / Config::get()->screenWidth;
    dstRect.y = y * renderH / Config::get()->screenHeight;
    dstRect.w = w * renderW / Config::get()->screenWidth;
    dstRect.h = h * renderH / Config::get()->screenHeight;

    Components::get()->Render()->getShaders()->shaderOGLImage->renderTexture(
        textureId,
        dstRect.x, dstRect.y,
        dstRect.w, dstRect.h,
        renderW, renderH,
        alpha,
        false,
        fbo
    );
}

void Image::DrawFlat(int pos_x, int pos_y, GLuint fbo) const
{
    if (!loaded) return;

    auto window = Components::get()->Window();

    int windowWidth = window->getWidth();
    int windowHeight = window->getHeight();

    /*SDL_Rect srcRect;
    srcRect.x = 0;
    srcRect.y = 0;
    srcRect.w = surface->w;
    srcRect.h = surface->h;*/

    SDL_Rect dstRect;
    dstRect.x = pos_x * windowWidth / Config::get()->screenWidth;
    dstRect.y = pos_y * windowHeight / Config::get()->screenHeight;
    dstRect.w = width() * windowWidth / Config::get()->screenWidth;
    dstRect.h = height() * windowHeight / Config::get()->screenHeight;

    Components::get()->Render()->getShaders()->shaderOGLImage->renderTexture(
        textureId,
        dstRect.x, dstRect.y,
        dstRect.w, dstRect.h,
        dstRect.w, dstRect.h,
        alpha,
        false,
        fbo
    );
}

void Image::LoadFromRaw(const unsigned int *texture, int w, int h)
{
    this->surface = SDL_CreateRGBSurface(0, h, w, 32, 0, 0, 0, 0);

    for (int x = 0; x < w; x++) {
        for (int y = 0; y < h; y++) {
            Tools::SurfacePutPixel(surface, x, y, texture[y + x * w]);
        }
    }
}

float Image::getAreaForVertices(const Vertex3D &A, const Vertex3D &B, const Vertex3D &C) const
{
    ensureCPUPixels();
    float tx0 = Tools::getXTextureFromUV(surface, A.u / (float) surface->w);
    float ty0 = Tools::getYTextureFromUV(surface, A.v / (float) surface->h);

    float tx1 = Tools::getXTextureFromUV(surface, B.u / (float) surface->w);
    float ty1 = Tools::getYTextureFromUV(surface, B.v / (float) surface->h);

    float tx2 = Tools::getXTextureFromUV(surface, C.u / (float) surface->w);
    float ty2 = Tools::getYTextureFromUV(surface, C.v / (float) surface->h);

    float area = ToolsMaths::TriangleArea(tx0, ty0, tx1, ty1, tx2, ty2);

    return area;
}

Color Image::getPixelColor(const int x, const int y) const
{
    auto pixels = static_cast<uint32_t *>(this->pixels());
    if (pixels == nullptr) return Color();

    const int index = y * this->surface->w + x;

    return Color(pixels[index]);
}

void Image::MakeAutoOGLImage()
{
    if (textureId != 0) {
        glDeleteTextures(1, &textureId);
    }
    if (!surface) {
        LOG_ERROR("[Image] MakeAutoOGLImage: surface is null");
        return;
    }
    textureId = MakeOGLImage(surface, mipmaps);
    if (releaseCPUAfterUpload) releaseCPUPixels();
}

void Image::setReleaseCPUAfterUpload(bool v)
{
    releaseCPUAfterUpload = v;
    // Ya subida (otra peticion la cargo antes, o se pide de nuevo desde la cache): soltarla ya. Solo en el hilo principal,
    // que es el que sube y lee texturas; si no, la soltara MakeAutoOGLImage
    if (v && textureId != 0 && surface != nullptr && std::this_thread::get_id() == Brakeza::get()->getMainThreadId())
        releaseCPUPixels();
}

void Image::releaseCPUPixels()
{
    if (surface == nullptr || textureId == 0) return;
    cpuW = surface->w;
    cpuH = surface->h;
    SDL_FreeSurface(surface);
    surface = nullptr;
    cpuReleased = true;
}

void Image::ensureCPUPixels() const
{
    if (surface != nullptr || !cpuReleased) return;
    static std::mutex reloadMutex;
    std::lock_guard<std::mutex> lock(reloadMutex);
    if (surface != nullptr) return;
    LOG_MESSAGE("[Image] Pixels of '%s' were released after upload; reloading them from file", fileName.c_str());
    surface = Tools::SafeIMGLoad(fileName);
    if (surface != nullptr) cpuReleased = false;
}

void Image::setMipmaps(bool value)
{
    mipmaps = value;
    if (textureId == 0 || std::this_thread::get_id() != Brakeza::get()->getMainThreadId()) return;
    ApplyMipmapState(textureId, value);
}

void Image::ApplyMipmapState(GLuint texId, bool enabled)
{
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(GL_TEXTURE_2D, texId);
    if (enabled) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        if (GLEW_EXT_texture_filter_anisotropic) {
            GLfloat maxAniso = 1.0f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAniso);
            glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(8.0f, maxAniso));
        }
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        if (GLEW_EXT_texture_filter_anisotropic) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 1.0f);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint) previous);
}

GLuint Image::MakeOGLImage(const SDL_Surface *surfaceTTF, bool mipmaps)
{
    if (!surfaceTTF) {
        LOG_ERROR("[Image] MakeOGLImage: surface is null, returning 0");
        return 0;
    }

    if (surfaceTTF->w <= 0 || surfaceTTF->h <= 0 || !surfaceTTF->format || !surfaceTTF->pixels) {
        LOG_ERROR("[Image] MakeOGLImage: invalid surface (w=%d h=%d fmt=%p px=%p)",
                  surfaceTTF->w, surfaceTTF->h,
                  (void*)surfaceTTF->format, surfaceTTF->pixels);
        return 0;
    }

    // El driver GL espera bytes-per-pixel coherente con el formato que le declaremos.
    // Formatos que no sean RGB (3 bpp) ni RGBA (4 bpp) — paletted 8bpp, 16bpp, etc —
    // los convertimos a RGBA32 para no leer fuera del buffer y no depender de la paleta.
    const SDL_Surface* uploadSurf = surfaceTTF;
    SDL_Surface* converted  = nullptr;
    const Uint8 srcBpp = surfaceTTF->format->BytesPerPixel;
    // Una surface RGB (3 bpp) de SDL trae las filas rellenadas a 4 bytes (pitch = ceil(w*3/4)*4). Con un ancho cuyo w*3 no es multiplo de 4 (p. ej. 1254:
    // 3762 -> pitch 3764) y GL_UNPACK_ALIGNMENT = 1 (abajo), GL lee las filas SIN relleno y la imagen sale desplazada fila a fila (cizalla / basura / blanco).
    // Se convierte a RGBA32, que siempre esta compacta, cuando el pitch no coincide con w*bpp.
    const bool paddedRows = (surfaceTTF->pitch != surfaceTTF->w * (int)srcBpp);
    if ((srcBpp != 3 && srcBpp != 4) || paddedRows) {
        converted = SDL_ConvertSurfaceFormat(const_cast<SDL_Surface*>(surfaceTTF), SDL_PIXELFORMAT_RGBA32, 0);
        if (!converted) {
            LOG_ERROR("[Image] MakeOGLImage: SDL_ConvertSurfaceFormat failed for bpp=%u: %s",
                      (unsigned)srcBpp, SDL_GetError());
            return 0;
        }
        uploadSurf = converted;
    }

    const int sw = uploadSurf->w;
    const int sh = uploadSurf->h;
    const Uint8 bpp = uploadSurf->format->BytesPerPixel;

    GLuint texID;
    glGenTextures(1, &texID);
    glBindTexture(GL_TEXTURE_2D, texID);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    // Cubre padding no múltiplo de 4 en surfaces bpp=3.
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const GLint Mode = (bpp == 4) ? GL_RGBA : GL_RGB;

    glTexImage2D(GL_TEXTURE_2D, 0, Mode, sw, sh, 0, Mode, GL_UNSIGNED_BYTE, uploadSurf->pixels);

    if (converted) SDL_FreeSurface(converted);

    if (mipmaps) ApplyMipmapState(texID, true);

    return texID;
}

void Image::setAlpha(float alpha)
{
    Image::alpha = alpha;
}

void Image::setOGLTextureID(GLuint value)
{
    textureId = value;
}

void Image::setAlreadyLoaded()
{
    loaded = true;
}

void Image::setFilePath(const FilePath::ImageFile &path)
{
    fileName = path;
}

Image* Image::createEmpty(int w, int h)
{
    auto* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_FillRect(surface, nullptr, 0);
    return new Image(surface, nullptr);
}

void Image::clearChannel(int channel, uint8_t value)
{
    auto* pixels = static_cast<uint8_t*>(surface->pixels);
    int total = surface->w * surface->h;
    for (int i = 0; i < total; i++) {
        pixels[i * 4 + channel] = value;
    }
}

void Image::fillCircle(int cx, int cy, int radius,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    auto* pixels = static_cast<uint8_t*>(surface->pixels);
    int w = surface->w, h = surface->h;
    int r2 = radius * radius;
    for (int dz = -radius; dz <= radius; dz++) {
        for (int dx = -radius; dx <= radius; dx++) {
            if (dx*dx + dz*dz > r2) continue;
            int nx = cx + dx, ny = cy + dz;
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            int idx = (ny * w + nx) * 4;
            pixels[idx + 0] = r;
            pixels[idx + 1] = g;
            pixels[idx + 2] = b;
            pixels[idx + 3] = a;
        }
    }
}

void Image::fillCircleGrad(int cx, int cy, int radius,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                           float falloffRatio, float power)
{
    auto* pixels = static_cast<uint8_t*>(surface->pixels);
    int w = surface->w, h = surface->h;
    int falloff = std::max(2, (int)(radius * falloffRatio));
    int r2 = radius * radius;

    // El alfa solo depende de d2 (radio, falloff y power casi nunca cambian): tabla por d2 en vez de sqrt+pow por pixel
    struct AlphaLut { int radius; int falloff; float power; std::vector<float> alpha; };
    static std::vector<AlphaLut> luts;
    const AlphaLut* lut = nullptr;
    for (const auto& l : luts) {
        if (l.radius == radius && l.falloff == falloff && l.power == power) { lut = &l; break; }
    }
    if (lut == nullptr) {
        if (luts.size() > 32) luts.clear();
        AlphaLut n{radius, falloff, power, std::vector<float>(r2 + 1, 1.0f)};
        int inner = radius - falloff;
        int innerR2 = inner * inner;
        for (int d2 = 0; d2 <= r2; d2++) {
            if (d2 <= innerR2) continue;
            float t = std::clamp((radius - std::sqrt(float(d2))) / float(falloff), 0.0f, 1.0f);
            n.alpha[d2] = std::pow(t, power);
        }
        luts.push_back(std::move(n));
        lut = &luts.back();
    }
    const float* alphaLut = lut->alpha.data();

    // Recorte previo del cuadrado al lienzo (sin comprobar limites por pixel)
    int z0 = std::max(-radius, -cy), z1 = std::min(radius, h - 1 - cy);
    int x0 = std::max(-radius, -cx), x1 = std::min(radius, w - 1 - cx);

    for (int dz = z0; dz <= z1; dz++) {
        uint8_t* row = pixels + ((cy + dz) * w + cx) * 4;
        int dz2 = dz * dz;
        for (int dx = x0; dx <= x1; dx++) {
            int d2 = dx*dx + dz2;
            if (d2 > r2) continue;
            float alpha = alphaLut[d2];
            uint8_t* p = row + dx * 4;
            p[0] = std::max(p[0], (uint8_t)(r * alpha));
            p[1] = std::max(p[1], (uint8_t)(g * alpha));
            p[2] = std::max(p[2], (uint8_t)(b * alpha));
            p[3] = std::max(p[3], (uint8_t)(a * alpha));
        }
    }
}

void Image::setClampToEdge()
{
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Image::upload()
{
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                    surface->w, surface->h,
                    GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Image::destroy()
{
    if (loaded) {
        if (textureId != 0) {
            glDeleteTextures(1, &textureId);
            textureId = 0;
        }
        if (surface != nullptr) {
            SDL_FreeSurface(surface);
            surface = nullptr;
        }
        if (texture != nullptr) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
        loaded = false;
    }
}

Image::~Image()
{
    if (texture != nullptr) SDL_DestroyTexture(texture);
    if (surface != nullptr) SDL_FreeSurface(surface);
    if (textureId != 0)     glDeleteTextures(1, &textureId);
}
