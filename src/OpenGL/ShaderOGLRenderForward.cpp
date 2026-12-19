/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#define GL_GLEXT_PROTOTYPES

#include <algorithm>
#include <glm/gtc/type_ptr.hpp>
#include "../../include/OpenGL/ShaderOGLRenderForward.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/Render/Profiler.h"

ShaderOGLRenderForward::ShaderOGLRenderForward()
:
    ShaderBaseOpenGL(
        Config::get()->SHADERS_FOLDER + "Render.vs",
        Config::get()->SHADERS_FOLDER + "Render.fs",
        false
    )
{
}

void ShaderOGLRenderForward::LoadUniforms()
{
    matrixModelUniform = glGetUniformLocation(programID, "model");

    materialTextureDiffuseUniform = glGetUniformLocation(programID, "material.diffuse");
    materialTextureSpecularUniform = glGetUniformLocation(programID, "material.specular");
    materialShininessUniform = glGetUniformLocation(programID, "material.shininess");

    alphaUniform = glGetUniformLocation(programID, "alpha");

    //---
    viewPositionUniform = glGetUniformLocation(programID, "viewPos");
    numLightPointsUniform = glGetUniformLocation(programID, "numLights");
    numSpotLightsUniform = glGetUniformLocation(programID, "numSpotLights");
    enableLightsUniform = glGetUniformLocation(programID, "enableLights");

    directionalLightDirectionUniform = glGetUniformLocation(programID, "dirLight.direction");
    directionalLightAmbientUniform = glGetUniformLocation(programID, "dirLight.ambient");
    directionalLightDiffuseUniform = glGetUniformLocation(programID, "dirLight.diffuse");
    directionalLightSpecularUniform = glGetUniformLocation(programID, "dirLight.specular");

    //--

    directionalLightMatrixUniform = glGetUniformLocation(programID, "dirLightMatrix");

    dirLightShadowMapTextureUniform = glGetUniformLocation(programID, "dirLightShadowMap");

    numSpotLightShadowMapsUniform = glGetUniformLocation(programID, "numShadowMaps");
    debugShadowMappingUniform = glGetUniformLocation(programID, "debugShadowMapping");
    shadowMappingIntensityUniform = glGetUniformLocation(programID, "shadowIntensity");

    shadowMapArrayUniform = glGetUniformLocation(programID, "shadowMapArray");

    enableDirectionalLightShadowMapUniform = glGetUniformLocation(programID, "enableDirectionalLightShadowMapping");

    pcfKernelSizeUniform = glGetUniformLocation(programID, "pcfKernelSize");

    // Los uniform blocks se asocian al programa, no al draw: antes se repetia esta llamada
    // (con su glGetUniformBlockIndex, una busqueda por nombre) en cada submesh dibujado.
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "PointLightsBlock"), 0);
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "SpotLightsBlock"), 1);
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "SpotLightsShadowMapDepthTexturesBlock"), 2);

    // projection/view ya no son uniforms sueltos: se leen de CameraBlock (binding 3),
    // relleno una vez por frame en ComponentRender::UpdateCameraUBO().
    glUniformBlockBinding(programID, glGetUniformBlockIndex(programID, "CameraBlock"), 3);
}

void ShaderOGLRenderForward::PrepareMainThread()
{
    ShaderBaseOpenGL::PrepareMainThread();
    glGenVertexArrays(1, &VertexArrayID);
    glBindVertexArray(VertexArrayID);
    LoadUniforms();
    InitLightBuffers();
}

void ShaderOGLRenderForward::render(
    Object3D *o,
    GLuint textureID,
    GLuint textureSpecularID,
    GLuint vertexbuffer,
    GLuint uvbuffer,
    GLuint normalbuffer,
    int size,
    GLuint fbo,
    GLuint indexBuffer,
    GLsizei indexCount
) const
{
    Components::get()->Render()->ChangeOpenGLFramebuffer(fbo);
    Components::get()->Render()->ChangeOpenGLProgram(programID);

    glBindVertexArray(VertexArrayID);

    auto camera = Components::get()->Camera();

    setFloatUniform(alphaUniform, o->getAlpha());

    // projection/view: CameraBlock (binding 3), no hace falta subirlas aqui.
    setMat4Uniform(matrixModelUniform, o->getModelMatrix());

    setVec3Uniform(viewPositionUniform, camera->getCamera()->getPosition().toGLM());

    auto shaders = Components::get()->Render()->getShaders();
    //_-
    setMat4Uniform(directionalLightMatrixUniform, getDirectionalLightMatrix(directionalLight));
    setBoolUniform(enableDirectionalLightShadowMapUniform, Config::get()->SHADOW_MAPPING_ENABLE_DIRECTIONAL_LIGHT);
    setIntUniform(numSpotLightShadowMapsUniform, (int) shaders->shaderOGLRender->getShadowMappingSpotLights().size());
    setBoolUniform(debugShadowMappingUniform, (Config::get()->SHADOW_MAPPING_DEBUG && Config::get()->ENABLE_SHADOW_MAPPING));
    setFloatUniform(shadowMappingIntensityUniform, Config::get()->SHADOW_MAPPING_INTENSITY);
    setBoolUniform(enableLightsUniform, o->isEnableLights()),
    setIntUniform(pcfKernelSizeUniform, Config::get()->SHADOW_MAPPING_PCF_KERNEL_SIZE),

        // textures
    setIntUniform(materialTextureDiffuseUniform, 0);
    setIntUniform(materialTextureSpecularUniform, 1);
    setFloatUniform(materialShininessUniform, 32.0f);

    setVec3Uniform(directionalLightDirectionUniform, directionalLight.direction);
    setVec3Uniform(directionalLightAmbientUniform, directionalLight.ambient);
    setVec3Uniform(directionalLightDiffuseUniform, directionalLight.diffuse);
    setVec3Uniform(directionalLightSpecularUniform, directionalLight.specular);

    setIntUniform(numLightPointsUniform, (int) pointsLights.size());
    setIntUniform(numSpotLightsUniform, (int) spotLights.size());

    setVec3("drawOffset", o->getDrawOffset().toGLM());

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureID);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, textureSpecularID);

    setTextureArrayUniform(shadowMapArrayUniform, shaders->shaderShadowPass->getSpotLightsShadowMapArrayTextures(), 4);
    setTextureUniform(dirLightShadowMapTextureUniform, shaders->shaderShadowPass->getDirectionalLightDepthTexture(), 5);

    setVAOAttributes(vertexbuffer, uvbuffer, normalbuffer);

    auto settings = o->getRenderSettings();
    auto* render = Components::get()->Render();

    render->ApplyBlend(settings.blend);
    render->ApplyBlendFunc(settings.mode_src, settings.mode_dst);
    render->ApplyDepthTest(settings.depthTest);
    render->ApplyDepthMask(settings.writeDepth);
    render->ApplyCulling(settings.culling);

    Profiler::setDrawObject(&o->getName());
    DrawMeshGeometry(GL_TRIANGLES, indexBuffer, indexCount, size, "RenderForward:149");
    Profiler::setDrawObject(nullptr);

    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);

    Components::get()->Render()->ChangeOpenGLFramebuffer(0);
}

glm::mat4 ShaderOGLRenderForward::getDirectionalLightMatrix(const DirLightOpenGL& light)
{
    const float size = Config::get()->SHADOW_MAPPING_FRUSTUM_SIZE;

    glm::mat4 lightProjection = glm::ortho(
        -size, size,
        -size, size,
        Config::get()->SHADOW_MAPPING_DEPTH_NEAR_PLANE,
        Config::get()->SHADOW_MAPPING_DEPTH_FAR_PLANE
    );

    glm::vec3 forward = glm::normalize(light.direction);

    // Anclar la posición de la cámara de luz al centro de la escena proyectado
    // sobre el eje de la luz, en lugar de a la dirección opuesta fija.
    // Esto hace que el frustum siempre cubra la escena desde cualquier ángulo.
    glm::vec3 sceneCenter = Config::get()->SHADOW_MAPPING_FOCUS;
    float     halfFar = Config::get()->SHADOW_MAPPING_DEPTH_FAR_PLANE * 0.5f;
    glm::vec3 p       = sceneCenter - forward * halfFar;

    glm::vec3 up = (std::abs(forward.y) > 0.99f)
                 ? glm::vec3(0.0f, 0.0f, 1.0f)
                 : glm::vec3(0.0f, 1.0f, 0.0f);

    glm::mat4 lightView   = glm::lookAt(p, p + forward, up);
    glm::mat4 shadowMatrix = lightProjection * lightView;

    // ── Texel snapping: elimina el shadow shimmering ─────────────────────────
    // La cámara de luz se ancla a la cuadrícula de texels para que la sombra
    // solo se desplace en incrementos de un texel entero (sin drift sub-texel).
    float shadowRes = static_cast<float>(Config::get()->SHADOW_MAP_RESOLUTION);

    glm::vec4 shadowOrigin = shadowMatrix * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    shadowOrigin.x *= shadowRes * 0.5f;
    shadowOrigin.y *= shadowRes * 0.5f;

    glm::vec4 roundedOrigin = glm::round(shadowOrigin);
    glm::vec4 roundOffset   = roundedOrigin - shadowOrigin;
    roundOffset.x *= 2.0f / shadowRes;
    roundOffset.y *= 2.0f / shadowRes;
    roundOffset.z  = 0.0f;
    roundOffset.w  = 0.0f;

    lightProjection[3] += roundOffset;

    return lightProjection * lightView;
}

void ShaderOGLRenderForward::CreateUBOFromLights(const std::vector<Object3D*> &sceneObjects)
{
    pointsLights.resize(0);
    spotLights.resize(0);
    shadowMappingLights.resize(0);
    ComponentRender::setLastFrameLightsCulled(0);

    if (Config::get()->ENABLE_LIGHTS) {
        for (auto &o : sceneObjects) {
            if (!o->isEnabled()) continue;
            ExtractLights(o);
            for (auto &a: o->getAttached()) {
                if (!a->isEnabled()) continue;
                ExtractLights(a);
            }
        }
    }

    // Count visible vs culled from what ExtractLights actually added
    int totalEnabled = static_cast<int>(pointsLights.size() + spotLights.size());
    ComponentRender::setLastFrameLightsVisible(totalEnabled);
    // Culled = enabled lights in scene minus those that made it into the UBO
    // (approximation: we count during extraction below in ExtractLights)

    FillUBOLights();
}

DirLightOpenGL &ShaderOGLRenderForward::getDirectionalLight()
{
    return directionalLight;
}

void ShaderOGLRenderForward::Destroy()
{
}

void ShaderOGLRenderForward::renderMesh(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo) const
{
    for (const auto& m: o->getMeshData()) {
        if (!m.visibleInFrustum) continue;
        render(
            o,
            o->getModelTextures()[m.materialIndex]->getOGLTextureID(),
            o->getModelTextures()[m.materialIndex]->getOGLTextureID(),
            useFeedbackBuffer ? m.feedbackBuffer : m.vertexBuffer,
            m.uvBuffer,
            useFeedbackBuffer ? m.feedbackNormalBuffer : m.normalBuffer,
            static_cast<int>(m.vertices.size()),
            fbo,
            useFeedbackBuffer ? 0 : m.indexBuffer,
            useFeedbackBuffer ? 0 : m.indexCount
        );
    }
}

void ShaderOGLRenderForward::FillUBOLights()
{
    if (!buffersInitialized) {
        InitLightBuffers();
    }

    size_t numPointLights = std::min(pointsLights.size(), MAX_POINT_LIGHTS);
    if (numPointLights > 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, bufferUBOLightPoints);
        glBufferSubData(GL_UNIFORM_BUFFER, 0,numPointLights * sizeof(PointLightOpenGL), pointsLights.data());
    }
    if (pointsLights.size() > MAX_POINT_LIGHTS) {
        LOG_MESSAGE("Point lights exceed max: %zu > %zu", pointsLights.size(), MAX_POINT_LIGHTS);
    }

    size_t numSpotLights = std::min(spotLights.size(), MAX_SPOT_LIGHTS);
    if (numSpotLights > 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, bufferUBOSpotLights);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, numSpotLights * sizeof(SpotLightOpenGL),spotLights.data());
    }

    if (spotLights.size() > MAX_SPOT_LIGHTS) {
        LOG_MESSAGE("Spot lights exceed max: %zu > %zu", spotLights.size(), MAX_SPOT_LIGHTS);
    }
}

void ShaderOGLRenderForward::ExtractLights(Object3D *o)
{
    auto type = o->getTypeObject();
    if (type != ObjectType::LightPoint && type != ObjectType::LightSpot)
        return;

    auto *light = static_cast<LightPoint*>(o);

    float lr = light->frustumCullingEnabled ? light->frustumCullingOffset : light->getRadius();
    if (lr > 0.0f && !Components::get()->Render()->isInFrustum(o, lr)) {
        ComponentRender::setLastFrameLightsCulled(ComponentRender::getLastFrameLightsCulled() + 1);
        return;
    }

    if (type == ObjectType::LightSpot) {
        auto s = static_cast<LightSpot*>(o);
        if (s->getCastsShadow())
            shadowMappingLights.push_back(s);
        spotLights.push_back(SpotLightOpenGL{
            o->getPosition().toGLM4(),
            s->getDirection(),
            s->ambient,
            s->diffuse,
            s->specular,
            s->constant,
            s->linear,
            s->quadratic,
            s->getCutOff(),
            s->getOuterCutOff(),
            lr
        });
        return;
    }

    if (o->getTypeObject() == ObjectType::LightPoint) {
        auto l = static_cast<LightPoint*>(o);
        pointsLights.push_back({
            glm::vec4(o->getPosition().toGLM(), 1),
            l->ambient,
            l->diffuse,
            l->specular,
            l->constant,
            l->linear,
            l->quadratic,
            lr
        });
    }
}

void ShaderOGLRenderForward::setGlobalIlluminationDirection(Vertex3D d)
{
    this->directionalLight.direction = d.toGLM();
}

void ShaderOGLRenderForward::setGlobalIlluminationAmbient(Vertex3D a)
{
    this->directionalLight.ambient = a.toGLM();
}

void ShaderOGLRenderForward::setGlobalIlluminationDiffuse(Vertex3D d)
{
    this->directionalLight.diffuse = d.toGLM();
}

void ShaderOGLRenderForward::setGlobalIlluminationSpecular(Vertex3D s)
{
    this->directionalLight.specular = s.toGLM();
}

int ShaderOGLRenderForward::getNumPointLights() const
{
    return static_cast<int>(pointsLights.size());
}

int ShaderOGLRenderForward::getNumSpotLights() const
{
    return static_cast<int>(spotLights.size());
}

[[nodiscard]] std::vector<LightSpot *> &ShaderOGLRenderForward::getShadowMappingSpotLights()
{
    return shadowMappingLights;
}

bool ShaderOGLRenderForward::hasSpotLightsChanged() const
{
    return shadowMappingLights.size() != lastSpotLightsSize;
}

bool ShaderOGLRenderForward::HasPointLightsChanged() const
{
    if (spotLights.size() != lastPointLightsSize) {
        return true;
    }

    return false;
}

void ShaderOGLRenderForward::setLastSpotLightsSize(int v)
{
    lastSpotLightsSize = v;
}

void ShaderOGLRenderForward::setLastPointLightsSize(int v)
{
    lastPointLightsSize = v;
}


void ShaderOGLRenderForward::InitLightBuffers()
{
    if (buffersInitialized) {
        return;
    }

    // Buffer de LightPoints
    glGenBuffers(1, &bufferUBOLightPoints);
    glBindBuffer(GL_UNIFORM_BUFFER, bufferUBOLightPoints);
    glBufferData(GL_UNIFORM_BUFFER, MAX_POINT_LIGHTS * sizeof(PointLightOpenGL), nullptr,GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, bufferUBOLightPoints);  // Binding point 0

    // Buffer de LightSpots
    glGenBuffers(1, &bufferUBOSpotLights);
    glBindBuffer(GL_UNIFORM_BUFFER, bufferUBOSpotLights);
    glBufferData(GL_UNIFORM_BUFFER, MAX_SPOT_LIGHTS * sizeof(SpotLightOpenGL), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, bufferUBOSpotLights);   // Binding point 1

    LOG_MESSAGE("[ShaderOGLRenderForward] Light Buffers created");
    buffersInitialized = true;
}