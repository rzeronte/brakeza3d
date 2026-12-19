/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#include "../../../include/OpenGL/Quad/ShaderOGLLightPass.h"
#include "../../../include/OpenGL/GLSLPlatform.h"
#include "../../../include/Components/Components.h"
#include "../../../include/Brakeza.h"
#include <glm/gtc/type_ptr.hpp>

#define GL_GLEXT_PROTOTYPES

ShaderOGLLightPass::ShaderOGLLightPass()
:
    ShaderBaseOpenGL(
        Config::get()->SHADERS_FOLDER + "LightingPass.vs",
        Config::get()->SHADERS_FOLDER + "LightingPass.fs",
        false
    )
{
}

void ShaderOGLLightPass::LoadUniforms()
{
    gPositionUniform = glGetUniformLocation(programID, "gPosition");
    gNormalUniform = glGetUniformLocation(programID, "gNormal");
    gEmissionUniform = glGetUniformLocation(programID, "gEmission");
    hasEmissionUniform = glGetUniformLocation(programID, "hasEmission");
    viewPosUniform = glGetUniformLocation(programID, "viewPos");

    numPointLightsUniform = glGetUniformLocation(programID, "numPointLights");
    numSpotLightsUniform = glGetUniformLocation(programID, "numSpotLights");

    directionalLightDirectionUniform = glGetUniformLocation(programID, "dirLight.direction");
    directionalLightAmbientUniform = glGetUniformLocation(programID, "dirLight.ambient");
    directionalLightDiffuseUniform = glGetUniformLocation(programID, "dirLight.diffuse");
    directionalLightSpecularUniform = glGetUniformLocation(programID, "dirLight.specular");
    directionalLightMatrixUniform = glGetUniformLocation(programID, "dirLightMatrix");

    dirLightShadowMapTextureUniform = glGetUniformLocation(programID, "dirLightShadowMap");

    materialTextureDiffuseUniform = glGetUniformLocation(programID, "material.diffuse");
    materialTextureSpecularUniform = glGetUniformLocation(programID, "material.specular");
    materialShininessUniform = glGetUniformLocation(programID, "material.shininess");

    numSpotLightShadowMapsUniform = glGetUniformLocation(programID, "numShadowMaps");
    debugShadowMappingUniform = glGetUniformLocation(programID, "debugShadowMapping");
    shadowMappingIntensityUniform = glGetUniformLocation(programID, "shadowIntensity");

    shadowMapArrayUniform = glGetUniformLocation(programID, "shadowMapArray");

    enableDirectionalLightShadowMapUniform = glGetUniformLocation(programID, "enableDirectionalLightShadowMapping");

    pcfKernelSizeUniform = glGetUniformLocation(programID, "pcfKernelSize");
}

void ShaderOGLLightPass::PrepareMainThread()
{
    ShaderBaseOpenGL::PrepareMainThread();
    LoadUniforms();
    CreateQuadVBO();
    SetupQuadUniforms(programID);

    glGenBuffers(1, &bufferSpotLightsMatricesUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, bufferSpotLightsMatricesUBO);
#ifdef __EMSCRIPTEN__
    // El bloque del shader declara NR_SPOT_LIGHTS matrices; WebGL2 exige que el buffer cubra el bloque entero
    glBufferData(GL_UNIFORM_BUFFER, std::max(MAX_SHADOW_CASTERS, GLSLPlatform::WEB_MAX_LIGHTS) * sizeof(glm::mat4), nullptr, GL_DYNAMIC_DRAW);
#else
    glBufferData(GL_UNIFORM_BUFFER, MAX_SHADOW_CASTERS * sizeof(glm::mat4), nullptr, GL_DYNAMIC_DRAW);
#endif
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, bufferSpotLightsMatricesUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    spotMatricesBufferReady = true;
}

void ShaderOGLLightPass::render(
    GLuint gPosition,
    GLuint gNormal,
    GLuint gAlbedoSpec,
    const DirLightOpenGL &directionalLight,
    GLuint dirLightShadowMapTexture,
    int numPointLights,
    int numSpotLights,
    GLuint spotLightsShadowMapTexturesArray,
    int numSpotLightsShadowMaps,
    GLuint fbo,
    GLuint gEmission,
    bool hasEmission
) {
    Components::get()->Render()->ChangeOpenGLFramebuffer(fbo);
    Components::get()->Render()->ChangeOpenGLProgram(programID);

    LoadQuadMatrixUniforms();

    auto camera = Components::get()->Camera();
    auto cameraPosition = camera->getCamera()->getPosition().toGLM();

    setVec3Uniform(viewPosUniform, cameraPosition);

    setTextureUniform(gPositionUniform, gPosition, 0);
    setTextureUniform(gNormalUniform, gNormal, 1);
    setTextureUniform(materialTextureDiffuseUniform, gAlbedoSpec, 2);
    setTextureUniform(materialTextureSpecularUniform, gAlbedoSpec, 3);
    setTextureArrayUniform(shadowMapArrayUniform, spotLightsShadowMapTexturesArray, 4);
    setTextureUniform(dirLightShadowMapTextureUniform, dirLightShadowMapTexture, 5);
    setTextureUniform(gEmissionUniform, gEmission, 6);
    setBoolUniform(hasEmissionUniform, hasEmission);

    setIntUniform(numSpotLightShadowMapsUniform, numSpotLightsShadowMaps);
    setBoolUniform(debugShadowMappingUniform, (Config::get()->SHADOW_MAPPING_DEBUG && Config::get()->ENABLE_SHADOW_MAPPING));
    setFloatUniform(shadowMappingIntensityUniform, Config::get()->SHADOW_MAPPING_INTENSITY);

    setFloatUniform(materialShininessUniform, 32.0f);

    setVec3Uniform(directionalLightDirectionUniform, directionalLight.direction);
    setVec3Uniform(directionalLightAmbientUniform, directionalLight.ambient);
    setVec3Uniform(directionalLightDiffuseUniform, directionalLight.diffuse);
    setVec3Uniform(directionalLightSpecularUniform, directionalLight.specular);

    setMat4Uniform(directionalLightMatrixUniform, ShaderOGLRenderForward::getDirectionalLightMatrix(directionalLight));

    setIntUniform(numPointLightsUniform, numPointLights);
    setIntUniform(numSpotLightsUniform, numSpotLights);

    setBoolUniform(enableDirectionalLightShadowMapUniform, Config::get()->SHADOW_MAPPING_ENABLE_DIRECTIONAL_LIGHT);
    setIntUniform(pcfKernelSizeUniform, Config::get()->SHADOW_MAPPING_PCF_KERNEL_SIZE);

    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "PointLightsBlock"), 0);
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "SpotLightsBlock"), 1);
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "SpotLightsShadowMapDepthTexturesBlock"), 2);

    glDisable(GL_DEPTH_TEST);
    DrawQuad();

    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

void ShaderOGLLightPass::Destroy()
{
    ResetQuadMatrix();
}

void ShaderOGLLightPass::FillSpotLightsMatricesUBO()
{
    if (!spotMatricesBufferReady) return;

    auto& spotLights = Components::get()->Render()->getShaders()->shaderOGLRender->getShadowMappingSpotLights();

    int n = static_cast<int>(std::min(spotLights.size(), static_cast<size_t>(MAX_SHADOW_CASTERS)));
    if (n == 0) return;

    std::vector<glm::mat4> matrices;
    matrices.reserve(n);
    for (int i = 0; i < n; i++)
        matrices.push_back(spotLights[i]->getLightSpaceMatrix());

    glBindBuffer(GL_UNIFORM_BUFFER, bufferSpotLightsMatricesUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, n * sizeof(glm::mat4), matrices.data());
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}