/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_JOBLOADIMAGE_H
#define BRAKEZA3D_JOBLOADIMAGE_H

#include <string>

#include "ThreadJobBase.h"
#include "../Render/Image.h"
#include "../Misc/FilePaths.h"

class ThreadJobLoadImage : public ThreadJobBase
{
    FilePath::ImageFile filename;
    Image* image = nullptr;
public:
    ThreadJobLoadImage(Image* image, const FilePath::ImageFile& filename)
    :
        filename(filename),
        image(image)
    {
        function = [this](){ fnProcess(); };
        callback = [this](){ fnCallback(); };
    }

    void fnProcess()
    {
        image->setImage(filename);
    }

    void fnCallback()
    {
        if (image->getSurface() == nullptr) {
            LOG_ERROR("[ThreadJobLoadImage] Surface is null, skipping '%s'", filename.c_str());
            return;
        }

        // Sin SDL_Texture: el renderer de SDL es de software (ver ComponentWindow) y nadie dibuja esas texturas; era otra copia
        // completa de cada imagen en RAM
        image->MakeAutoOGLImage();
        image->setAlreadyLoaded();

        LOG_MESSAGE("[ThreadJobLoadImage] Callback END");
    }
};

#endif //BRAKEZA3D_JOBLOADIMAGE_H