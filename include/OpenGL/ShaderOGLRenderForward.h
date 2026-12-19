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
// Created by edu on 7/12/23.
//

#ifndef BRAKEZA3D_SHADEROPENGLRENDER_H
#define BRAKEZA3D_SHADEROPENGLRENDER_H


#include "Base/ShaderBaseOpenGL.h"
#include "Base/SharedOpenGLStructs.h"
#include "../3D/LightSpot.h"
#include "../3D/Mesh3D.h"
#include <glm/ext/matrix_float4x4.hpp>
#include <vector>

class ShaderOGLRenderForward: public ShaderBaseOpenGL
{
    GLuint VertexArrayID = 0;

    DirLightOpenGL directionalLight = DirLightOpenGL {
        glm::vec3(0, 0, 1),
        glm::vec3(0.3f, 0.3f, 0.3f),
        glm::vec3(0.4f, 0.4f, 0.4f),
        glm::vec3(0.5f, 0.5f, 0.5f)
    };

    std::vector<PointLightOpenGL> pointsLights;
    std::vector<SpotLightOpenGL> spotLights;
    std::vector<LightSpot*> shadowMappingLights;

    GLuint bufferUBOLightPoints = 0;
    GLuint bufferUBOSpotLights = 0;

    GLuint matrixModelUniform = 0;

    GLuint materialTextureDiffuseUniform = 0;
    GLuint materialTextureSpecularUniform = 0;
    GLuint materialShininessUniform = 0;
    GLuint alphaUniform = 0;

    size_t lastPointLightsSize = 0;
    size_t lastSpotLightsSize = 0;

    // refact
    GLint viewPositionUniform = 0;
    GLint numLightPointsUniform = 0;
    GLint numSpotLightsUniform = 0;

    GLint directionalLightDirectionUniform = 0;
    GLint directionalLightAmbientUniform = 0;
    GLint directionalLightDiffuseUniform = 0;
    GLint directionalLightSpecularUniform = 0;
    GLint enableLightsUniform = 0;

    //--
    GLint directionalLightMatrixUniform = 0;
    GLint dirLightShadowMapTextureUniform = 0;
    GLint numSpotLightShadowMapsUniform = 0;
    GLint debugShadowMappingUniform = 0;
    GLint shadowMappingIntensityUniform = 0;
    GLint shadowMapArrayUniform = 0;
    GLint enableDirectionalLightShadowMapUniform = 0;
    GLint pcfKernelSizeUniform = 0;

    // = NR_POINT_LIGHTS / NR_SPOT_LIGHTS de GLSL/Shared/RenderCommons.glsl (deben coincidir). Con 1024
    // los bloques medían 80 KB / 112 KB y no enlazaban en drivers con GL_MAX_UNIFORM_BLOCK_SIZE de
    // 64 KB (Mesa visto; NVIDIA probable): 512 -> 40 KB / 56 KB.
#ifdef __EMSCRIPTEN__
    // Web: con 512 el navegador (ANGLE -> Direct3D en Windows) tarda minutos en compilar los shaders de iluminación.
    // GLSLPlatform::Adapt baja también NR_POINT_LIGHTS / NR_SPOT_LIGHTS de los shaders a este valor
    static constexpr size_t MAX_POINT_LIGHTS = 32;
    static constexpr size_t MAX_SPOT_LIGHTS = 32;
#else
    static constexpr size_t MAX_POINT_LIGHTS = 512;
    static constexpr size_t MAX_SPOT_LIGHTS = 512;
#endif

    bool buffersInitialized = false;

public:
    ShaderOGLRenderForward();
    void LoadUniforms() override;

    void PrepareMainThread() override;

    void render(
        Object3D *o,
        GLuint textureID,
        GLuint textureSpecularID,
        GLuint vertexbuffer,
        GLuint uvbuffer,
        GLuint normalbuffer,
        int size,
        GLuint fbo,
        GLuint indexBuffer = 0,
        GLsizei indexCount = 0
    ) const;

    int getNumPointLights() const;
    void Destroy() override;
    void CreateUBOFromLights(const std::vector<Object3D*> &sceneObjects);
    void renderMesh(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo) const;
    void FillUBOLights();
    void ExtractLights(Object3D *o);
    void setGlobalIlluminationDirection(Vertex3D d);
    void setGlobalIlluminationAmbient(Vertex3D a);
    void setGlobalIlluminationDiffuse(Vertex3D d);
    void setGlobalIlluminationSpecular(Vertex3D s);
    bool hasSpotLightsChanged() const;
    bool HasPointLightsChanged() const;
    void setLastSpotLightsSize(int v);
    void setLastPointLightsSize(int v);
    void InitLightBuffers();
    DirLightOpenGL &getDirectionalLight();
    [[nodiscard]] int getNumSpotLights() const;
    [[nodiscard]] std::vector<LightSpot *> &getShadowMappingSpotLights();
    static glm::mat4 getDirectionalLightMatrix(const DirLightOpenGL& light);
};


#endif //BRAKEZA3D_SHADEROPENGLRENDER_H
