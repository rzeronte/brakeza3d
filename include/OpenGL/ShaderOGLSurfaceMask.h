/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_SHADEROGLSURFACEMASK_H
#define BRAKEZA3D_SHADEROGLSURFACEMASK_H

#include "Base/ShaderBaseOpenGL.h"
#include "../3D/Mesh3D.h"

// Pase de etiqueta de superficie: escribe Mesh3D::getSurfaceMask() en GBuffer.surfaceMask (R8) para los pixeles donde ese mesh es lo
// que se ve (test de profundidad GL_LEQUAL contra la profundidad del G-Buffer, sin escribirla). Lo orquesta
// ComponentRender::FlushSurfaceMaskQueue(); este shader solo dibuja un mesh.
// Solo meshes estaticos y sin instancias: el skinning y el instancing no estan soportados en este pase.
class ShaderOGLSurfaceMask : public ShaderBaseOpenGL
{
    GLuint VertexArrayID = 0;

public:
    ShaderOGLSurfaceMask();

    void PrepareMainThread() override;
    void LoadUniforms() override;
    void Destroy() override;

    // Dibuja todas las submeshes visibles (las mismas que el pase opaco) con la etiqueta `mask`.
    // El FBO (G-Buffer con COLOR_ATTACHMENT4 como unico draw buffer) y el viewport los fija quien llama.
    void renderMesh(Mesh3D *o, float mask) const;
};

#endif //BRAKEZA3D_SHADEROGLSURFACEMASK_H
