/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
//
// Created by eduardo on 16/2/22.
//

#ifndef BRAKEDA3D_IMAGE_H
#define BRAKEDA3D_IMAGE_H

#include <string>
#include <SDL2/SDL_surface.h>
#include <GL/glew.h>
#include "../3D/Vertex3D.h"
#include "../Misc/FilePaths.h"
#include "Color.h"

class Image {

    bool loaded = false;
    float alpha = 1;
    GLuint textureId = 0;
    bool mipmaps = false;               // mipmaps + filtro trilineal (solo texturas de modelos 3D que lo piden)
    FilePath::ImageFile fileName;
    // Pixeles en RAM. En las texturas de material (getOrLoadMaterial) se liberan tras subirlas a GL: nadie las lee en CPU y
    // podían ser ~1 GB en un proyecto grande. Si algo los pide despues (pixels()/getSurface()), se vuelven a cargar del fichero (ensureCPUPixels).
    mutable SDL_Surface *surface = nullptr;
    SDL_Texture *texture = nullptr;
    int cpuW = 0, cpuH = 0;                 // tamano conservado cuando se liberan los pixeles
    bool releaseCPUAfterUpload = false;
    mutable bool cpuReleased = false;
    void ensureCPUPixels() const;
    void releaseCPUPixels();
public:
    explicit Image(const FilePath::ImageFile& filename);
    Image(SDL_Surface *surface, SDL_Texture *texture);

    Image(GLuint externalTextureId, int width, int height);

    virtual ~Image();

    void CreateSDLTexture();
    void LoadSDLSurface();
    void MakeAutoOGLImage();
    void LoadFromRaw(const unsigned int *texture, int w, int h);
    void DrawFlat(int, int, GLuint framebuffer) const;
    void DrawFlatAlpha(int pos_x, int pos_y, float alpha, GLuint framebuffer);
    void DrawFlatAlpha(int x, int y, int w, int h, float alpha, GLuint fbo);
    void DrawFlat(int x, int y, int width, int height, GLuint fbo) const;

    void setAlpha(float alpha);
    void setOGLTextureID(GLuint value);
    void setImage(const FilePath::ImageFile &basicString);
    void setAlreadyLoaded();
    void setFilePath(const FilePath::ImageFile &path);

    static Image* createEmpty(int w, int h);
    void destroy();
    void clearChannel(int channel, uint8_t value);
    void fillCircle(int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void fillCircleGrad(int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float falloffRatio, float power);
    void upload();
    void setClampToEdge();
    // Activa/desactiva mipmaps. Se recuerda aunque la textura GL aun no exista (carga asincrona):
    // MakeAutoOGLImage() lo aplica al crearla. Solo toca GL si se llama desde el hilo principal.
    void setMipmaps(bool value);
    [[nodiscard]] bool isMipmaps() const                        { return mipmaps; }

    [[nodiscard]] float getAreaForVertices(const Vertex3D &A, const Vertex3D &B, const Vertex3D &C) const;

    [[nodiscard]] float getAlpha() const                        { return alpha; }
    [[nodiscard]] bool isLoaded() const                         { return loaded; }
    [[nodiscard]] int height() const                            { return surface ? surface->h : cpuH; }
    [[nodiscard]] int width() const                             { return surface ? surface->w : cpuW; }
    [[nodiscard]] void* pixels() const                          { ensureCPUPixels(); return surface ? surface->pixels : nullptr; }
    [[nodiscard]] SDL_Texture *getTexture() const               { return texture; }
    [[nodiscard]] SDL_Surface *getSurface() const               { ensureCPUPixels(); return surface; }
    [[nodiscard]] bool hasCPUPixels() const                     { return surface != nullptr; }
    // Textura de material: al subirla a GL se sueltan los pixeles de RAM (ver surface)
    void setReleaseCPUAfterUpload(bool v);
    [[nodiscard]] ImTextureID getOGLImTexture() const           { return (ImTextureID)(intptr_t)textureId;; }
    [[nodiscard]] GLuint getOGLTextureID() const                { return textureId; }
    [[nodiscard]] const FilePath::ImageFile &getFileName() const { return fileName; }
    [[nodiscard]] Color getPixelColor(int x, int y) const;

    static GLuint MakeOGLImage(const SDL_Surface *surfaceTTF, bool mipmaps = false);
    static void ApplyMipmapState(GLuint texId, bool enabled);
};

#endif //BRAKEDA3D_IMAGE_H
