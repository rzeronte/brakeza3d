/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/OpenGL/ShaderOGLSurfaceMask.h"
#include "../../include/Components/Components.h"

ShaderOGLSurfaceMask::ShaderOGLSurfaceMask()
:
    ShaderBaseOpenGL(
        Config::get()->SHADERS_FOLDER + "SurfaceMask.vs",
        Config::get()->SHADERS_FOLDER + "SurfaceMask.fs",
        false
    )
{
}

void ShaderOGLSurfaceMask::PrepareMainThread()
{
    ShaderBaseOpenGL::PrepareMainThread();
    glGenVertexArrays(1, &VertexArrayID);
    glBindVertexArray(VertexArrayID);
    LoadUniforms();
}

void ShaderOGLSurfaceMask::LoadUniforms()
{
    // projection/view: CameraBlock (binding 3), relleno una vez por frame en ComponentRender::UpdateCameraUBO().
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "CameraBlock"), 3);
}

void ShaderOGLSurfaceMask::Destroy()
{
    // el VAO no depende del tamaño de la ventana: nada que recrear al redimensionar
}

void ShaderOGLSurfaceMask::renderMesh(Mesh3D *o, float mask) const
{
    auto render = Components::get()->Render();
    render->ChangeOpenGLProgram(programID);

    // Estado fijo y explicito (no pasa por la cache de ComponentRender, que se invalida al terminar el pase): solo se pinta donde el
    // mesh coincide con lo que el G-Buffer dejo en profundidad, y sin tocarla.
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glBindVertexArray(VertexArrayID);

    setMat4("model", o->getModelMatrix());
    setVec3("drawOffset", o->getDrawOffset().toGLM());
    setFloat("surfaceMask", mask);

    // Mismas submeshes que dibuja el pase opaco (ShaderOGLRenderDeferred::renderMesh): visibles y con textura. Una submesh que el
    // G-Buffer no pinto no debe etiquetarse.
    const auto &textures = o->getModelTextures();
    const auto &specTextures = o->getModelSpecularTextures();
    for (const auto &m : o->getMeshData()) {
        if (!m.visibleInFrustum) continue;
        if (m.materialIndex < 0 || (size_t) m.materialIndex >= textures.size() ||
            (size_t) m.materialIndex >= specTextures.size()) continue;
        if (!textures[m.materialIndex] || !specTextures[m.materialIndex]) continue;

        setVAOAttributes(m.vertexBuffer, m.uvBuffer, m.normalBuffer);
        DrawMeshGeometry(GL_TRIANGLES, m.indexBuffer, m.indexCount, static_cast<int>(m.vertices.size()), "SurfaceMask");

        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        glDisableVertexAttribArray(2);
    }

    glBindVertexArray(0);
}
