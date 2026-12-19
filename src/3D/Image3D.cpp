/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/3D/Image3D.h"
#include "../../include/Components/Components.h"
#include "../../include/Render/Transforms.h"
#include "../../include/Brakeza.h"
#include "../../include/GUI/Inspectors/Image3DGUI.h"

Image3D::Image3D(const Vertex3D &position, float width, float height, const std::string &filePath)
:
    width(width),
    height(height),
    source(filePath)
{
    setPosition(position);
}

Image3D::Image3D(const Vertex3D &position, float width, float height, Image* image)
:
    width(width),
    height(height),
    image(image)
{
    if (image != nullptr) {
        source = image->getFileName();
    }
    setPosition(position);
}

void Image3D::ResetBuffersToSize(float width, float height)
{
    setWidth(width);
    setHeight(height);

    vertices.clear(); uvs.clear(); normals.clear();

    float hw = width / 2.0f;
    float hh = height / 2.0f;

    Q1.x =  hw; Q1.y =  hh; Q1.z = 0.0f; // top-right
    Q2.x = -hw; Q2.y =  hh; Q2.z = 0.0f; // top-left
    Q3.x = -hw; Q3.y = -hh; Q3.z = 0.0f; // bottom-left
    Q4.x =  hw; Q4.y = -hh; Q4.z = 0.0f; // bottom-right

    Q1.u = 1.0f; Q1.v = 1.0f;
    Q2.u = 0.0f; Q2.v = 1.0f;
    Q3.u = 0.0f; Q3.v = 0.0f;
    Q4.u = 1.0f; Q4.v = 0.0f;

    // Triangle 1: Q1 -> Q2 -> Q3
    vertices.emplace_back(Q1.x, Q1.y, Q1.z, 1.0f);
    vertices.emplace_back(Q2.x, Q2.y, Q2.z, 1.0f);
    vertices.emplace_back(Q3.x, Q3.y, Q3.z, 1.0f);

    uvs.emplace_back(Q1.u, Q1.v);
    uvs.emplace_back(Q2.u, Q2.v);
    uvs.emplace_back(Q3.u, Q3.v);

    // Triangle 2: Q1 -> Q3 -> Q4
    vertices.emplace_back(Q1.x, Q1.y, Q1.z, 1.0f);
    vertices.emplace_back(Q3.x, Q3.y, Q3.z, 1.0f);
    vertices.emplace_back(Q4.x, Q4.y, Q4.z, 1.0f);

    uvs.emplace_back(Q1.u, Q1.v);
    uvs.emplace_back(Q3.u, Q3.v);
    uvs.emplace_back(Q4.u, Q4.v);

    for (int i = 0; i < 6; ++i)
        normals.emplace_back(0.0f, 0.0f, 1.0f);

    FillBuffers();
}

void Image3D::onUpdate()
{
    Object3D::onUpdate();
    if (!image->isLoaded() || !isEnabled()) return;

    if (towardsCamera) {
        LookAtBillboard();
    }

    auto render = Components::get()->Render();
    auto window = Components::get()->Window();

    // Este glEnable/glDisable directo (y Outline más abajo) tocan GL_CULL_FACE/BLEND/DEPTH_TEST
    // fuera de la caché compartida de Fase 1.1.1 (Deferred/Forward, más abajo en esta función) --
    // invalidarla para que el próximo Apply* no se fíe de un valor obsoleto.
    if (getRenderSettings().culling) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    render->InvalidateRenderStateCache();

    if (isGUISelected()) {
        render->getShaders()->shaderOGLOutline->drawOutlineImage3D(
            this,
            Color::green(),
            0.1f,
            window->getUIFramebuffer()
        );
        render->InvalidateRenderStateCache();
    }

    if (render->getLastRightClickedObject() == this && !isGUISelected()) {
        render->getShaders()->shaderOGLOutline->drawOutlineImage3D(this, Color(1.0f, 0.5f, 0.0f, 1.0f), 0.1f, window->getForegroundFramebuffer());
        render->InvalidateRenderStateCache();
    }

    GLuint fbo = Config::get()->ENABLE_LIGHTS ? window->getGBuffer().FBO : window->getSceneFramebuffer();

    if (Config::get()->TRIANGLE_MODE_TEXTURIZED) {
        if (!isTransparent()) {
            if (Config::get()->ENABLE_LIGHTS) {
                render->getShaderOGLRenderDeferred()->render(
                    this,
                    image->getOGLTextureID(),
                    image->getOGLTextureID(),
                    vertexBuffer,
                    uvBuffer,
                    normalBuffer,
                    (int) vertices.size(),
                    alpha,
                    fbo
                );
                if (Config::get()->ENABLE_SHADOW_MAPPING && getRenderSettings().shadowMap) {
                    ShadowMappingPass();
                }
            } else {
                render->getShaders()->shaderOGLRender->render(
                  this,
                  image->getOGLTextureID(),
                  image->getOGLTextureID(),
                  vertexBuffer,
                  uvBuffer,
                  normalBuffer,
                  (int) vertices.size(),
                  fbo
                );
            }
        }
    }

    if (Config::get()->TRIANGLE_MODE_WIREFRAME) {
        render->getShaders()->shaderOGLWireframe->render(
            getModelMatrix(),
            vertexBuffer,
            uvBuffer,
            normalBuffer,
            static_cast<int>(vertices.size()),
            Color::gray(),
            fbo
        );
        render->InvalidateRenderStateCache();
    }

    if (Config::get()->TRIANGLE_MODE_PIXELS) {
        render->getShaders()->shaderOGLPoints->render(
            getModelMatrix(),
            vertexBuffer,
            (int) vertices.size(),
            Color::green(),
            fbo
        );
    }

    if (Config::get()->TRIANGLE_MODE_SHADING) {
        render->getShaders()->shaderOGLShading->render(
            getModelMatrix(),
            vertexBuffer,
            uvBuffer,
            normalBuffer,
            false,
            fbo
        );
        render->InvalidateRenderStateCache();
    }

    if (Config::get()->MOUSE_CLICK_SELECT_OBJECT3D && isPickable() && render->isPickingPassThisFrame())  {
        render->getShaders()->shaderOGLColor->RenderColor(
            getModelMatrix(),
            vertexBuffer,
            uvBuffer,
            normalBuffer,
            (int) vertices.size(),
            getPickingColor(),
            false,
            window->getPickingColorFramebuffer().FBO
        );
        render->InvalidateRenderStateCache();
    }

    glEnable(GL_CULL_FACE);
    render->InvalidateRenderStateCache();
}

void Image3D::postUpdate()
{
    Object3D::postUpdate();

    auto render = Components::get()->Render();
    auto window = Components::get()->Window();

    if (Config::get()->TRIANGLE_MODE_TEXTURIZED) {
        if (isTransparent()) {
            render->getShaders()->shaderOGLRender->render(
                this,
                image->getOGLTextureID(),
                image->getOGLTextureID(),
                vertexBuffer,
                uvBuffer,
                normalBuffer,
                (int) vertices.size(),
                window->getSceneFramebuffer()
            );
        }
    }
}

void Image3D::DrawPropertiesGUI()
{
    Object3D::DrawPropertiesGUI();
    Image3DGUI::DrawPropertiesGUI(this);
}

void Image3D::FillBuffers()
{
    GLuint buffersToDelete[3] = {vertexBuffer, uvBuffer, normalBuffer};
    glDeleteBuffers(3, buffersToDelete);

    glGenBuffers(1, &vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(vertices.size() * sizeof(glm::vec4)), &vertices[0], GL_STATIC_DRAW);

    glGenBuffers(1, &uvBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, uvBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(uvs.size() * sizeof(glm::vec2)), &uvs[0], GL_STATIC_DRAW);

    glGenBuffers(1, &normalBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, normalBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(normals.size() * sizeof(glm::vec3)), &normals[0], GL_STATIC_DRAW);
}

void Image3D::ShadowMappingPass()
{
    auto render = Components::get()->Render();
    auto shaderShadowPass = render->getShaders()->shaderShadowPass;
    auto shaderRender = render->getShaders()->shaderOGLRender;

    shaderShadowPass->renderIntoDirectionalLightTexture(
        this,
        shaderRender->getDirectionalLight(),
        vertexBuffer,
        uvBuffer,
        normalBuffer,
        static_cast<int>(vertices.size()),
        shaderShadowPass->getDirectionalLightDepthMapFBO()
    );

    const auto shadowSpotLights = shaderRender->getShadowMappingSpotLights();
    const auto numSpotLights = static_cast<int>(shadowSpotLights.size());

    for (int i = 0; i < numSpotLights; i++) {
        shaderShadowPass->renderIntoArrayDepthTextures(
            this,
            shadowSpotLights[i],
            vertexBuffer,
            uvBuffer,
            normalBuffer,
            static_cast<int>(vertices.size()),
            shaderShadowPass->getSpotLightsShadowMapArrayTextures(),
            i,
            shaderShadowPass->getSpotLightsDepthMapsFBO()
        );
    }
}

void Image3D::LookAtBillboard()
{
    auto camera = Components::get()->Camera()->getCamera();
    LookAt(camera->getPosition());
}

void Image3D::setWidth(float value)
{
    width = value;
}

void Image3D::setSource(const std::string &source)
{
    this->source = source;
}

void Image3D::setHeight(float value)
{
    height = value;
}

void Image3D::setTowardsCamera(bool value)
{
    towardsCamera = value;
}

void Image3D::setImage(Image* value)
{
    image = value;
}

Image3D::~Image3D()
{
}
