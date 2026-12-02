/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Render/GlyphAtlas.h"
#include "../../include/Components/Components.h"
#include "../../include/Misc/Logging.h"

GlyphAtlas::GlyphAtlas()
{
}

GlyphAtlas::~GlyphAtlas()
{
    if (atlasTexture != 0) {
        glDeleteTextures(1, &atlasTexture);
    }
    delete atlas;
}

bool GlyphAtlas::build(TTF_Font* font, int atlasSize)
{
    // ASCII + Latin-1 = ~190 glifos: 512x512 se queda corto con fuentes grandes (35 px)
    if (atlasSize < 1024) atlasSize = 1024;
    LOG_MESSAGE("[GlyphAtlas] Building glyph atlas (size: %dx%d)...", atlasSize, atlasSize);

    atlas = new TextureAtlas(atlasSize, atlasSize);

    lineHeight = TTF_FontHeight(font);
    ascent = TTF_FontAscent(font);
    LOG_MESSAGE("[GlyphAtlas] Font metrics: lineHeight=%d, ascent=%d", lineHeight, ascent);

    int packed = 0, failed = 0;
    for (int c = 32; c <= 255; c++) {
        if (c > 126 && c < 160) continue;   // DEL + controles C1: sin glifo
        SDL_Color white = {255, 255, 255, 255};
        SDL_Surface* glyphSurf = TTF_RenderGlyph_Blended(font, (Uint16)c, white);
        if (!glyphSurf) {
            LOG_WARNING("[GlyphAtlas] TTF_RenderGlyph_Blended failed for char %d ('%c')", c, (char)c);
            failed++;
            continue;
        }

        SDL_Surface* formatSurf = glyphSurf;
#ifdef _WIN32
        formatSurf = SDL_ConvertSurfaceFormat(glyphSurf, SDL_PIXELFORMAT_BGRA32, 0);
#endif

        auto* renderer = Components::get()->Window()->getRenderer();
        SDL_Texture* sdlTex = SDL_CreateTextureFromSurface(renderer, formatSurf);
        if (!sdlTex) {
            LOG_WARNING("[GlyphAtlas] SDL_CreateTextureFromSurface failed for char %d ('%c')", c, (char)c);
            if (formatSurf != glyphSurf) SDL_FreeSurface(formatSurf);
            SDL_FreeSurface(glyphSurf);
            failed++;
            continue;
        }

        auto* img = new Image(formatSurf, sdlTex);
        std::string name = "glyph_" + std::to_string(c);

        if (atlas->AddToAtlas(img, name)) {
            TextureAtlasImageInfo info = atlas->getAtlasTextureInfoForName(name);

            GlyphInfo& gi = glyphs[c];
            gi.u = info.x / (float)atlasSize;
            gi.vTop = info.y / (float)atlasSize;
            gi.uw = info.width / (float)atlasSize;
            gi.vh = info.height / (float)atlasSize;
            gi.width = (int)info.width;
            gi.height = (int)info.height;

            int minx, maxx, miny, maxy, adv;
            TTF_GlyphMetrics(font, (Uint16)c, &minx, &maxx, &miny, &maxy, &adv);
            gi.bearingX = minx;
            gi.bearingY = maxy;
            gi.minY     = miny;
            gi.advance = adv;
            gi.valid = true;
            packed++;
        }

        if (formatSurf != glyphSurf) SDL_FreeSurface(formatSurf);
        SDL_FreeSurface(glyphSurf);
    }

    atlas->uploadAtlasToGL();
    atlasTexture = atlas->getAtlasGLTexture();

    // El texto se dibuja casi siempre MUY por debajo del tamaño del atlas (glifos de 35 px; con fontScale 0.4 salen a ~14 px): con GL_LINEAR
    // a secas el muestreo se salta píxeles y las letras salen pixeladas. Con mipmaps se promedian. El sesgo de LOD negativo recupera nitidez.
    glBindTexture(GL_TEXTURE_2D, atlasTexture);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, -0.25f);
    glBindTexture(GL_TEXTURE_2D, 0);

    built = true;
    LOG_MESSAGE("[GlyphAtlas] Done: %d glyphs packed, %d failed (GL texture ID: %u)", packed, failed, atlasTexture);
    return true;
}

const GlyphInfo& GlyphAtlas::getGlyphInfo(unsigned int codepoint) const
{
    if (codepoint < 32 || codepoint > 255) {
        static GlyphInfo invalid;
        return invalid;
    }
    return glyphs[codepoint];
}
