/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Render/ProfilerZones.h"
#include "../../include/Render/GeometryLOD.h"
#include "../../include/Render/CrowdLOD.h"
#include "imgui.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include "../../include/3D/Vector3D.h"
#include "../../include/Components/ComponentRender.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/GUI/Windows/ShadersGUI.h"
#include "../../include/OpenGL/Code/ShaderOGLCustomCodePostprocessing.h"
#include "../../include/OpenGL/Code/ShaderOGLCustomCodeMesh3D.h"
#include "../../include/OpenGL/ShaderOGLShadowPass.h"
#include "../../include/OpenGL/Nodes/ShaderNodesMesh3D.h"
#include "../../include/OpenGL/Nodes/ShaderNodesPostProcessing.h"
#include <limits>
#include <unordered_map>
#include <map>
#include <cstdint>
#include <iostream>
#include "../../include/Render/Profiler.h"
#include "../../include/Render/Transforms.h"
#include "../../include/3D/LightPoint.h"
#include "../../include/3D/Mesh3DAnimation.h"
#include "../../include/3D/ParticleEmitter.h"
#include "../../include/Render/EngineObserver.h"
#include "../../include/Cache/ImageCache.h"
#include "../../include/Cache/ModelDataCache.h"
#include "../../include/Cache/AnimationDataCache.h"
#include "../../include/Cache/ScriptDataCache.h"

// ── Selection forwarding ──────────────────────────────────────────────────
void ComponentRender::setSelectedObject(Object3D *o)                  { selection.setSelectedObject(o); }
void ComponentRender::addToSelection(Object3D *o)                     { selection.addToSelection(o); }
void ComponentRender::removeFromSelection(const Object3D *o)          { selection.removeFromSelection(o); }
void ComponentRender::clearSelection()                                 { selection.clearSelection(); }
void ComponentRender::DrawSelectionBox() const                         { selection.DrawSelectionBox(); }
void ComponentRender::DrawSelectionRectFill() const                    { selection.DrawSelectionRectFill(); }

Object3D* ComponentRender::getSelectedObject() const                   { return selection.getSelectedObject(); }
const std::vector<Object3D*>& ComponentRender::getSelectedObjects() const { return selection.getSelectedObjects(); }
bool ComponentRender::isObjectInSelection(const Object3D *o) const    { return selection.isObjectInSelection(o); }
bool ComponentRender::hasMultipleSelected() const                      { return selection.hasMultipleSelected(); }

Object3D* ComponentRender::getLastRightClickedObject() const           { return selection.getLastRightClickedObject(); }
std::string ComponentRender::getLastRightClickedSubmeshName() const    { return selection.getLastRightClickedSubmeshName(); }
void ComponentRender::clearRightClickedObject()
{
    selection.clearRightClickedObject();
    selection.clearRightClickedSubmeshName();
}

Object3D* ComponentRender::getLastLeftClickedObject() const            { return selection.getLastLeftClickedObject(); }
std::string ComponentRender::getLastLeftClickedSubmeshName() const     { return selection.getLastLeftClickedSubmeshName(); }
void ComponentRender::clearLeftClickedObject()                         { selection.clearLeftClickedObject(); }

// ── Submesh registry ──────────────────────────────────────────────────────
void ComponentRender::registerSubmesh(unsigned int id, Mesh3D *mesh, const std::string &name)
{
    submeshRegistry[id] = {mesh, name};
}

void ComponentRender::unregisterSubmeshes(Mesh3D *mesh)
{
    for (auto it = submeshRegistry.begin(); it != submeshRegistry.end(); ) {
        it = (it->second.first == mesh) ? submeshRegistry.erase(it) : std::next(it);
    }
}

std::pair<Mesh3D*, std::string> ComponentRender::getSubmeshEntry(unsigned int id) const
{
    auto it = submeshRegistry.find(id);
    return (it != submeshRegistry.end()) ? it->second : std::make_pair(nullptr, std::string{});
}

// ─────────────────────────────────────────────────────────────────────────

void ComponentRender::onStart()
{
    Component::onStart();

    setEnabled(true);

    auto window = Components::get()->Window();
    textWriter = new TextWriter(window->getRenderer(), window->getFontDefault());

    // Build glyph atlas for batched text rendering
    glyphAtlas = new GlyphAtlas();
    if (!glyphAtlas->build(window->getFontDefault(), 512)) {
        Logging::Warning("[ComponentRender] GlyphAtlas build failed");
    }
    textWriter->setGlyphAtlas(glyphAtlas);

    RegisterShaders();
    CreateCameraUBO();

    uiManager = new UIManager();
    uiManager->init(this, Config::get()->UI_WIDGETS_FOLDER);
}

void ComponentRender::RegisterShaders()
{
    shaders.shaderOGLRender = new ShaderOGLRenderForward();
    shaders.shaderOGLImage = new ShaderOGLImage();
    shaders.shaderOGLLine = new ShaderOGLLine();
    shaders.shaderOGLWireframe = new ShaderOGLWire();
    shaders.shaderOGLLine3D = new ShaderOGLLine3D();
    shaders.shaderOGLShading = new ShaderOGLShading();
    shaders.shaderOGLPoints = new ShaderOGLPoints();
    shaders.shaderOGLOutline = new ShaderOGLOutline();
    shaders.shaderOGLColor = new ShaderOGLColor();
    shaders.shaderOGLSurfaceMask = new ShaderOGLSurfaceMask();
    shaders.shaderOGLParticles = new ShaderOGLParticles();
    shaders.shaderOGLDepthMap = new ShaderOGLDepthMap();
    shaders.shaderOGLBonesTransforms = new ShaderOGLBonesTransforms();
    shaders.shaderOGLGBuffer = new ShaderOGLRenderDeferred();
    shaders.shaderOGLLightPass = new ShaderOGLLightPass();
    shaders.shaderShadowPass = new ShaderOGLShadowPass();
    shaders.shaderShadowPassDebugLight = new ShaderOGLShadowPassDebugLight();
    shaders.shaderOGLGrid = new ShaderOGLGrid();
    shaders.shaderGroundCircle = new ShaderOGLGroundCircle();
    shaders.shaderGroundCircles = new ShaderOGLGroundCircles();
    shaders.shaderGroundDecal  = new ShaderOGLGroundDecal();
    shaders.shaderAxisQuad     = new ShaderOGLAxisQuad();
    shaders.shaderOGLRect      = new ShaderOGLRect();
    shaders.shaderComputeParticles = new ShaderOGLComputeParticles();
    shaders.shaderGPUParticles     = new ShaderOGLGPUParticles();
    shaders.shaderCircle2D         = new ShaderOGLCircle2D();
    shaders.shaderUIBatch          = new ShaderOGLUIBatch();

    std::vector<ShaderBaseOpenGL*> allShaders;
        allShaders.push_back(shaders.shaderOGLRender);
        allShaders.push_back(shaders.shaderOGLImage);
        allShaders.push_back(shaders.shaderOGLLine);
        allShaders.push_back(shaders.shaderOGLWireframe);
        allShaders.push_back(shaders.shaderOGLLine3D);
        allShaders.push_back(shaders.shaderOGLShading);
        allShaders.push_back(shaders.shaderOGLPoints);
        allShaders.push_back(shaders.shaderOGLOutline);
        allShaders.push_back(shaders.shaderOGLColor);
        allShaders.push_back(shaders.shaderOGLSurfaceMask);
        allShaders.push_back(shaders.shaderOGLParticles);
        allShaders.push_back(shaders.shaderOGLDepthMap);
        allShaders.push_back(shaders.shaderOGLBonesTransforms);
        allShaders.push_back(shaders.shaderOGLGBuffer);
        allShaders.push_back(shaders.shaderOGLLightPass);
        allShaders.push_back(shaders.shaderShadowPass);
        allShaders.push_back(shaders.shaderShadowPassDebugLight);
        allShaders.push_back(shaders.shaderOGLGrid);
        allShaders.push_back(shaders.shaderGroundCircle);
        allShaders.push_back(shaders.shaderGroundCircles);
        allShaders.push_back(shaders.shaderGroundDecal);
        allShaders.push_back(shaders.shaderAxisQuad);
        allShaders.push_back(shaders.shaderOGLRect);
        allShaders.push_back(shaders.shaderComputeParticles);
        allShaders.push_back(shaders.shaderGPUParticles);
        allShaders.push_back(shaders.shaderCircle2D);
        allShaders.push_back(shaders.shaderUIBatch);

    for (auto &s : allShaders) {
        s->PrepareSync();
    }

    for (auto &s : allShaders) {
        LOG_MESSAGE("[Render] Register programID=%d (%s)", s->getProgramID(), s->getVertexFilename().c_str());
    }
}

void ComponentRender::preUpdate()
{
    DeleteRemovedObjects();
    ClearShadowMaps();
    UpdateFPS();
}

void ComponentRender::onUpdate()
{
    if (!isEnabled()) return;

    // Fase 3: un solo snapshot de escena para las dos cosas que lo necesitan aquí (extracción de
    // luces + scripts/GBuffer) -- antes cada una hacía su propio copySceneObjects(). Seguro
    // porque no corre nada entre medias que añada/quite objetos de la escena.
    auto sceneObjects = Brakeza::get()->copySceneObjects();

    shaders.shaderOGLRender->CreateUBOFromLights(sceneObjects);
    UpdateCameraUBO();

    auto numSpotLights = shaders.shaderOGLRender->getNumSpotLights();

    selection.update();
    onUpdateSceneObjects(sceneObjects);

    if (Brakeza::get()->GUI()->isWindowOpen(GUIType::DEPTH_LIGHTS_MAPS)) {
        shaders.shaderShadowPassDebugLight->CreateFramebuffer();
        shaders.shaderShadowPassDebugLight->createArrayTextures(numSpotLights);
        shaders.shaderShadowPassDebugLight->updateDebugTextures(numSpotLights);
    }

    if (SETUP->ENABLE_GRID_BACKGROUND && !Components::get()->Scripting()->isExecuting()) {
        shaders.shaderOGLGrid->render(Components::get()->Window()->getBackgroundFramebuffer());
    }
}

void ComponentRender::postUpdate()
{
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "Transparencies");
    Profiler::get()->StartGpuMeasure("Transparencies");
    auto sceneObjects = Brakeza::get()->copySceneObjects();

    // Fase 1.1.1: este bucle también dibuja vía ShaderOGLRenderForward (objetos transparentes),
    // que comparte la misma caché de estado GL que el bucle de GBuffer -- invalidar antes (por si
    // RunShadowPass()/LightPass(), que corren entre medias, tocaron algo) y restaurar a un estado
    // conocido al salir, ya que justo después vienen FlipBuffersToGlobal()/
    // PostProcessingShadersChain() (FogOfWar incluido), que no participan de la caché.
    InvalidateRenderStateCache();
    for (auto &o: sceneObjects) {
        if (!o->isEnabled() || o->isRenderHidden()) continue;
        if (!isInFrustum(o)) continue;
        o->postUpdate();
    }
    RestoreDefaultRenderState();
    Profiler::get()->EndGpuMeasure("Transparencies");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "Transparencies");

    RenderAvatars();
    textWriter->flushTextBatchToFB("foreground");

    // Tooltips de la UI de juego, lo ÚLTIMO del frame en la capa "ui": los componentes se ejecutan
    // en orden fijo (Scripting antes que Render), así que aquí ya corrieron todos los onUpdate/
    // postUpdate de Lua y ningún widget se pinta encima. Antes lo llamaba HUDManager.lua a mitad de
    // frame y lo tapaba lo que otros scripts dibujaban después (y los widgets de otras capas).
    if (uiManager) uiManager->flushTooltip(Brakeza::get()->getDeltaTime());
}

void ComponentRender::RenderAvatars()
{
    if (!Config::get()->SHOW_AVATARS) return;
    if (!Config::get()->ENABLE_IMGUI) return;
    if (Components::get()->Scripting()->isExecuting()) return;

    auto* gui = Brakeza::get()->GUI();
    if (!gui) return;
    auto* atlas = gui->getTextureAtlas();
    if (!atlas) return;

    auto* window = Components::get()->Window();
    if (!window) return;

    const int screenW = Config::get()->screenWidth;
    const int screenH = Config::get()->screenHeight;
    const GLuint uiFBO = window->getUIFramebuffer();

    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto* obj : sceneObjects) {
        if (!obj->isEnabled() || obj->isRemoved()) continue;
        if (!obj->showAvatar) continue;
        if (!isAvatarTypeEnabled(obj->getTypeObject())) continue;

        GUIType::Sheet icon = obj->getIcon();
        Image* iconImage = atlas->getTextureByXY(icon.x, icon.y);
        if (!iconImage || !iconImage->isLoaded()) continue;

        glm::vec4 clip = Components::get()->Camera()->getGLMMat4ProjectionMatrix()
            * Components::get()->Camera()->getGLMMat4ViewMatrix()
            * glm::vec4(obj->getPosition().toGLM(), 1.0f);
        if (clip.w <= 0.0f) continue;

        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        int sx = (int)((ndc.x + 1.0f) * 0.5f * (float)screenW);
        int sy = (int)((1.0f - ndc.y) * 0.5f * (float)screenH);

        if (sx < -32 || sx > screenW + 32 || sy < -32 || sy > screenH + 32) continue;

        const int avatarSize = 24;

        iconImage->DrawFlatAlpha(
            sx - avatarSize / 2,
            sy - avatarSize / 2,
            avatarSize, avatarSize,
            1.0f, uiFBO
        );
    }
}

bool ComponentRender::isAvatarTypeEnabled(ObjectType type)
{
    auto* cfg = Config::get();
    switch (type) {
        case ObjectType::Object3D:             return cfg->SHOW_AVATAR_OBJECT3D;
        case ObjectType::Mesh3D:               return cfg->SHOW_AVATAR_MESH3D;
        case ObjectType::Mesh3DAnimation:      return cfg->SHOW_AVATAR_MESH3D_ANIMATION;
        case ObjectType::LightPoint:           return cfg->SHOW_AVATAR_LIGHT_POINT;
        case ObjectType::LightSpot:            return cfg->SHOW_AVATAR_LIGHT_SPOT;
        case ObjectType::ParticleEmitter:      return cfg->SHOW_AVATAR_PARTICLE_EMITTER;
        case ObjectType::Image3DAnimation:     return cfg->SHOW_AVATAR_IMAGE3D_ANIMATION;
        case ObjectType::Image3DAnimation360:  return cfg->SHOW_AVATAR_IMAGE3D_ANIMATION360;
        case ObjectType::Image2DAnimation:     return cfg->SHOW_AVATAR_IMAGE2D_ANIMATION;
        case ObjectType::Image3D:              return cfg->SHOW_AVATAR_IMAGE3D;
        case ObjectType::Image2D:              return cfg->SHOW_AVATAR_IMAGE2D;
        case ObjectType::Swarm:                return cfg->SHOW_AVATAR_SWARM;
        case ObjectType::Sound3D:              return cfg->SHOW_AVATAR_SOUND3D;
    }
    return true;
}

Object3D* ComponentRender::hitTestAvatar(int screenX, int screenY) const
{
    if (!Config::get()->SHOW_AVATARS) return nullptr;
    if (!Config::get()->ENABLE_IMGUI) return nullptr;

    auto* window = Components::get()->Window();
    const int screenW = Config::get()->screenWidth;
    const int screenH = Config::get()->screenHeight;
    const int renderW = window->getWidthRender();
    const int renderH = window->getHeightRender();
    const int winW = window->getWidth();
    const int winH = window->getHeight();
    const int avatarSize = 24;

    Object3D* best = nullptr;
    float bestDepth = std::numeric_limits<float>::max();

    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto* obj : sceneObjects) {
        if (!obj->isEnabled() || obj->isRemoved()) continue;
        if (!obj->showAvatar) continue;
        if (!isAvatarTypeEnabled(obj->getTypeObject())) continue;

        glm::vec4 clip = Components::get()->Camera()->getGLMMat4ProjectionMatrix()
            * Components::get()->Camera()->getGLMMat4ViewMatrix()
            * glm::vec4(obj->getPosition().toGLM(), 1.0f);
        if (clip.w <= 0.0f) continue;

        glm::vec3 ndc = glm::vec3(clip) / clip.w;
        int sx = (int)((ndc.x + 1.0f) * 0.5f * (float)screenW);
        int sy = (int)((1.0f - ndc.y) * 0.5f * (float)screenH);

        // Compute window-space rect matching DrawFlat + FlipGlobalToWindow truncation chain
        int screenRectX = sx - avatarSize / 2;
        int screenRectY = sy - avatarSize / 2;
        int renderRectX = screenRectX * renderW / screenW;
        int renderRectY = screenRectY * renderH / screenH;
        int renderRectW = avatarSize * renderW / screenW;
        int renderRectH = avatarSize * renderH / screenH;
        int winRectX = renderRectX * winW / renderW;
        int winRectY = renderRectY * winH / renderH;
        int winRectW = renderRectW * winW / renderW;
        int winRectH = renderRectH * winH / renderH;

        if (screenX >= winRectX && screenX < winRectX + winRectW &&
            screenY >= winRectY && screenY < winRectY + winRectH)
        {
            float depth = ndc.z;
            if (depth < bestDepth) {
                bestDepth = depth;
                best = obj;
            }
        }
    }
    return best;
}

void ComponentRender::onEnd()
{
}

void ComponentRender::onSDLPollEvent(SDL_Event *event, bool &finish)
{
    selection.processSDLEvent(event);
    // Pulsacion nueva: picking fresco en este frame. La suelta se lee al llegar su evento, antes de dibujar; si llega
    // en un frame posterior (lo normal) encuentra la imagen de este, no una de hasta PICKING_MAX_AGE_MS atras
    if (event->type == SDL_MOUSEBUTTONDOWN) requestPickingPass();
}

void ComponentRender::updateFrustum()
{
    auto* cam = Components::get()->Camera();
    const glm::mat4 proj = cam->getGLMMat4ProjectionMatrix();
    glm::mat4 vp = proj * cam->getGLMMat4ViewMatrix();
    lodProjScale = proj[1][1] * static_cast<float>(Components::get()->Window()->getHeightRender());
    lodProjOrtho = proj[3][3] == 1.0f;
    Mesh3DAnimation::LodBeginFrame();
    GeometryLOD::BeginFrame();
    CrowdLOD::BeginFrame();

    // Gribb-Hartmann: extract 6 frustum pla     nes from the VP matrix (GLM column-major)
    auto extract = [&](float sign, int row) {
        FrustumPlane p;
        p.nx = vp[0][3] + sign * vp[0][row];
        p.ny = vp[1][3] + sign * vp[1][row];
        p.nz = vp[2][3] + sign * vp[2][row];
        p.d  = vp[3][3] + sign * vp[3][row];
        float len = sqrtf(p.nx*p.nx + p.ny*p.ny + p.nz*p.nz);
        if (len > 1e-5f) { p.nx /= len; p.ny /= len; p.nz /= len; p.d /= len; }
        return p;
    };

    frustumPlanes[0] = extract(+1.f, 0); // Left
    frustumPlanes[1] = extract(-1.f, 0); // Right
    frustumPlanes[2] = extract(+1.f, 1); // Bottom
    frustumPlanes[3] = extract(-1.f, 1); // Top
    frustumPlanes[4] = extract(+1.f, 2); // Near
    frustumPlanes[5] = extract(-1.f, 2); // Far
}

bool ComponentRender::isInFrustum(const Object3D *o, float radiusOverride)
{
    if (!Config::get()->ENABLE_FRUSTUM_CULLING) return true;

    auto type = o->getTypeObject();

    // Image2D is screen-space — never cull
    if (type == ObjectType::Image2D)
        return true;

    // Lights: cull by sphere radius (auto or manual)
    if (type == ObjectType::LightPoint || type == ObjectType::LightSpot) {
        auto *light = static_cast<const LightPoint*>(o);
        if (!light) return true;

        float lr;
        if (radiusOverride >= 0.0f) {
            lr = radiusOverride;
        } else if (light->frustumCullingEnabled) {
            lr = light->frustumCullingOffset;
        } else {
            return true;
        }

        const Vertex3D &lpos = o->getPosition();
        for (const auto& p : frustumPlanes) {
            if (p.nx * lpos.x + p.ny * lpos.y + p.nz * lpos.z + p.d < -lr)
                return false;
        }
        return true;
    }

    if (!o->getRenderSettings().frustumCulling)
        return true;

    const Vertex3D &pos = o->getPosition();
    float r = o->getBoundingRadius();

    // A particle emitter is a point, but its particles travel away from it: culling by the point alone made the whole effect vanish
    // as soon as the camera got close and the origin left the view. Use the distance the particles can reach as the radius.
    if (type == ObjectType::ParticleEmitter) {
        const auto &c = const_cast<ParticleEmitter*>(static_cast<const ParticleEmitter*>(o))->getContextPointer();
        const float life = std::max(0.0f, c.PARTICLE_LIFESPAN);
        float reach = c.MAX_VELOCITY * life + 0.5f * std::fabs(c.GRAVITY) * life * life + c.POSITION_NOISE;
        reach += std::max({c.SHAPE_RADIUS + c.SHAPE_TUBE_RADIUS, c.SHAPE_HEIGHT, c.SHAPE_SIZE_X, c.SHAPE_SIZE_Y, c.SHAPE_SIZE_Z});
        r = std::max(r, std::min(reach, 80.0f));
    }

    for (const auto& p : frustumPlanes) {
        if (p.nx * pos.x + p.ny * pos.y + p.nz * pos.z + p.d < -r)
            return false;
    }
    return true;
}

void ComponentRender::onUpdateSceneObjects(std::vector<Object3D*> &sceneObjects)
{
    sortFrameTime += Brakeza::get()->getDeltaTimeMS();
    if (sortFrameTime >= Config::get()->SORT_OBJECTS_INTERVAL_MS) {
        std::sort(sceneObjects.begin(), sceneObjects.end(), compareDistances);
        sortFrameTime -= Config::get()->SORT_OBJECTS_INTERVAL_MS;
    }

    { BZ_ZONE_N("Render: sort + updateFrustum"); updateFrustum(); }

    // UnitSimGPU: posiciones y eventos del frame anterior a los Object3D antes de que los scripts los lean
    if (Components::get()->Scripting()->getStateLUAScripts() == Config::LUA_PLAY) {
        BZ_ZONE_N("UnitSimGPU: readback");
        Brakeza::get()->getUnitSim().beginFrame();
    }

    // Pasada 1: scripts en TODOS los objetos activos, independientemente del frustum
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "Scripts");
    for (const auto &o : sceneObjects) {
        if (!o->isEnabled()) continue;
        o->onUpdateScripts();
    }
    // Scripts con ritmo externo (Object3D::setScriptExternalTick): su sistema central los ejecuta aqui, en el mismo punto del frame
    // en que habrian corrido sus onUpdate (tras los scripts globales y de objeto, antes del CrowdSolver)
    if (Components::get()->Scripting()->getStateLUAScripts() == Config::LUA_PLAY) ScriptLUA::RunExternalHandlers();
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "Scripts");

    // CrowdSolver: tras TODOS los scripts (globales y de objeto) separa los agentes con las posiciones finales de este fotograma;
    // antes corria con los scripts globales y corregia el movimiento de las unidades con UnitController un fotograma tarde.
    if (Components::get()->Scripting()->getStateLUAScripts() == Config::LUA_PLAY) {
        auto &measures = Profiler::get()->getComponentMeasures();
        Profiler::StartMeasure(measures, "CrowdStep");
        Brakeza::get()->getCrowd().step(Brakeza::get()->getScriptDeltaTime());
        Profiler::EndMeasure(measures, "CrowdStep");
        // UnitSimGPU: sube lo que ha cambiado la CPU y lanza los pases de compute (el resultado se lee al empezar el frame siguiente)
        Profiler::StartMeasure(measures, "UnitSimGPU");
        { BZ_ZONE_N("UnitSimGPU: step"); Brakeza::get()->getUnitSim().step(Brakeza::get()->getScriptDeltaTime()); }
        Profiler::EndMeasure(measures, "UnitSimGPU");
    }

    // Pasada 2: render solo para objetos visibles (scripts ya ejecutados, no se repiten)
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "GBuffer");
    Profiler::get()->StartGpuMeasure("GBuffer");
    // Fase 1.1.1: Deferred/Forward comparten una caché de estado GL (ApplyBlend/ApplyDepthTest/...)
    // dentro de este bucle -- invalidar aquí para no fiarnos de lo que dejara el frame anterior
    // (o cualquier otro paso), y restaurar a un estado por defecto conocido al salir para que
    // RunShadowPass()/LightPass(), que no participan de la caché, sigan viendo lo mismo que veían
    // antes de esta optimización.
    // onUpdateSceneObjects() es static (sin `this`) -- pasar por la instancia, como ya hace
    // el resto del motor (ChangeOpenGLFramebuffer/ChangeOpenGLProgram) para llamar a métodos
    // no estáticos de ComponentRender desde aquí.
    Components::get()->Render()->InvalidateRenderStateCache();
    int visible = 0, culled = 0;
    {
    BZ_ZONE_N("GBuffer: object loop (frustum + onUpdate + enqueue)");
    Mesh3DAnimation::deferPoses = true;   // poses en paralelo tras el bucle (Mesh3DAnimation::FlushDeferredPoses)
    for (const auto &o: sceneObjects) {
        if (!o->isEnabled()) continue;
        // renderHidden (niebla de guerra): igual que fuera de cámara -- scripts ya corrieron arriba
        const bool inFrustum = !o->isRenderHidden() && isInFrustum(o);
        o->setVisibleInFrustum(inFrustum);
        if (!inFrustum) { ++culled; o->onUpdateCulled(); continue; }
        ++visible;
        o->onUpdate();
    }
    }
    Mesh3DAnimation::FlushDeferredPoses();   // antes de vaciar las colas: leen las matrices de huesos por puntero
    // Fase 3 (Etapa 1): los Mesh3D estáticos/Deferred se encolaron durante el bucle de arriba
    // (Mesh3D::onUpdate() -> EnqueueOpaque) en vez de dibujarse al instante -- se dibujan todos
    // aquí, ordenados. RestoreDefaultRenderState() se mueve a DESPUÉS del flush a propósito: es
    // el flush quien hace ahora el último draw antes de RunShadowPass()/LightPass(), no el
    // último objeto del bucle.
    { BZ_ZONE_N("GBuffer: FlushOpaqueQueue"); Components::get()->Render()->FlushOpaqueQueue(); }
    // Los custom shaders de objeto (WaterRTS, etc.) van DESPUES del flush opaco a propósito: si
    // corrieran entrelazados por objeto (como antes de Fase 3), el flush opaco -- que se ejecuta
    // una sola vez al final para TODOS los objetos -- repintaría encima el material sin animar de
    // cualquier objeto procesado antes que el último de sceneObjects (visible como una "capa"
    // blanca estática y sin desplazar por encima del agua animada).
    Components::get()->Render()->BeginEmission();
    { BZ_ZONE_N("GBuffer: FlushObjectShaderQueue"); Components::get()->Render()->FlushObjectShaderQueue(); }
    // Emisivos SIEMPRE los últimos en escribir el G-Buffer -- ver comentario de FlushEmissiveQueue.
    { BZ_ZONE_N("GBuffer: FlushEmissiveQueue"); Components::get()->Render()->FlushEmissiveQueue(); }
    { BZ_ZONE_N("GBuffer: FlushSurfaceMaskQueue"); Components::get()->Render()->FlushSurfaceMaskQueue(); }
    Components::get()->Render()->RestoreDefaultRenderState();
    // Fase 4b: picking (MOUSE_CLICK_SELECT_OBJECT3D) se encoló igual que el G-Buffer -- se dibuja
    // aquí, agrupado. Va después de RestoreDefaultRenderState() a propósito: escribe en su propio
    // FBO (picking, no el GBuffer) fijando su propio estado GL de forma incondicional en cada
    // draw, así que el orden respecto al resto de este bloque no cambia el resultado.
    { BZ_ZONE_N("GBuffer: FlushPickingQueue"); Components::get()->Render()->FlushPickingQueue(); }
    lastFrameVisible = visible;
    lastFrameCulled  = culled;
    Profiler::get()->EndGpuMeasure("GBuffer");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "GBuffer");
}

void ComponentRender::UpdateFPS()
{
    // DRAW_FPS_RENDER solo debe controlar si se DIBUJA el contador (ver StatusBarGUI::
    // DrawFPSCounter), no si se CALCULA -- antes, desactivar "Show FPS" en el menú ImGui del
    // editor congelaba también el contador in-game del RTS (HUDManager.lua -> render:getFps()),
    // que depende de este mismo `fps` pero se activa con un toggle propio (RTSConfig.showFPS)
    // sin ninguna relación con DRAW_FPS_RENDER. El cálculo es un incremento + comparación por
    // frame, coste nulo -- no hay motivo para condicionarlo.
    frameTime += Brakeza::get()->getDeltaTimeMS();
    ++fpsFrameCounter;

    if (frameTime >= 1000.0f) {
        fps = fpsFrameCounter;
        frameTime -= 1000.0f;
        fpsFrameCounter = 0;
    }
}


void ComponentRender::DeleteRemovedObjects()
{
    auto &sceneObjects = Brakeza::get()->getSceneObjects();
    auto lock = Brakeza::get()->uniqueLockObjects();

    // Fase 1: liberar de verdad lo que quedó pendiente del frame anterior. Diferir el delete
    // real un frame completo evita un use-after-free conocido: este método corre en
    // ComponentRender::preUpdate(), que se ejecuta ANTES del onUpdate() de este mismo frame
    // (Render es el último componente en preUpdate, Scripting es el segundo en onUpdate).
    // Sin este retraso, un objeto marcado removed=true durante el onUpdate() del frame N se
    // borraba aquí mismo al principio del frame N+1, justo antes de que el onUpdate() de ESE
    // frame corriera — dejando sin ninguna ventana segura a cualquier otro objeto que guarde un
    // puntero crudo hacia él (p.ej. ParticleEmitter::followTarget / attachedLight, que llaman
    // ->isRemoved() cada frame para saber si deben soltar la referencia).
    if (!pendingDeleteObjects.empty()) {
        // Una sola línea de resumen en vez de 2-3 por objeto (esas van ahora a LOG_VERBOSE).
        const auto t0 = std::chrono::steady_clock::now();
        // Un mismo puntero repetido (alta duplicada en la escena) se liberaría dos veces
        std::sort(pendingDeleteObjects.begin(), pendingDeleteObjects.end());
        pendingDeleteObjects.erase(std::unique(pendingDeleteObjects.begin(), pendingDeleteObjects.end()), pendingDeleteObjects.end());
        const size_t count = pendingDeleteObjects.size();
        for (Object3D *object : pendingDeleteObjects) {
            delete object;
        }
        pendingDeleteObjects.clear();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        LOG_MESSAGE("[Render] Deleted %zu removed objects in %.1f ms", count, ms);
    }

    // Fase 2: los recién marcados removed=true salen ya de sceneObjects y del índice por nombre
    // (para que Brakeza:getObjectByName siga devolviendo nil de inmediato, como ya asumen los
    // scripts Lua), pero el delete se pospone a la Fase 1 de la PRÓXIMA llamada.
    sceneObjects.erase(
        std::remove_if(
            sceneObjects.begin(),
            sceneObjects.end(), [](Object3D* object) {
                if (object->isRemoved()) {
                    auto *render = Components::get()->Render();
                    if (render->isObjectInSelection(object)) {
                        render->removeFromSelection(object);
                    }
                    Brakeza::get()->removeObjectFromIndex(object);
                    pendingDeleteObjects.push_back(object);
                    return true;
                }
                return false;
            }
        ),
        sceneObjects.end()
    );
}

ShaderBaseCustom* ComponentRender::LoadShaderIntoScene(const std::string &filePath)
{
    auto metaInfo = ShadersGUI::ExtractShaderCustomCodeMetainfo(filePath);

    if (ShaderBaseCustom::getShaderTypeFromString(metaInfo.type) == SHADER_POSTPROCESSING ||
        ShaderBaseCustom::getShaderTypeFromString(metaInfo.type) == SHADER_NODE_POSTPROCESSING
    ) {
        auto shader = CreateCustomShaderFromDisk(metaInfo, nullptr);

        if (shader != nullptr) {
            AddShaderToScene(shader);
            return shader;
        }
    }

    LOG_ERROR("[Render] Error: Cannot apply shader to scene...");
    return nullptr;
}

ShaderBaseCustom* ComponentRender::CreateCustomShaderFromDisk(const ShaderBaseCustomMetaInfo &info, Mesh3D* mesh)
{
    if (ShaderBaseCustom::getShaderTypeFromString(info.type) == SHADER_POSTPROCESSING) {
        auto s = new ShaderOGLCustomCodePostprocessing(info.name, info.typesFile, info.vsFile, info.fsFile);
        s->PrepareSync();
        return s;
    }

    if (ShaderBaseCustom::getShaderTypeFromString(info.type) == SHADER_OBJECT) {
        auto s = new ShaderOGLCustomCodeMesh3D(mesh, info.name, info.typesFile, info.vsFile, info.fsFile);
        s->PrepareSync();
        return s;
    }

    if (ShaderBaseCustom::getShaderTypeFromString(info.type) == SHADER_NODE_OBJECT) {
        auto manager = new ShaderNodeEditorManager(SHADER_NODE_OBJECT);
        manager->LoadFromFile(info.typesFile.c_str());

        auto s = new ShaderNodesMesh3D(info.name, info.typesFile, SHADER_NODE_OBJECT, manager, mesh);
        s->PrepareSync();
        return s;
    }

    if (ShaderBaseCustomOGLCode::getShaderTypeFromString(info.type) == SHADER_NODE_POSTPROCESSING) {
        auto manager = new ShaderNodeEditorManager(SHADER_NODE_POSTPROCESSING);
        manager->LoadFromFile(info.typesFile.c_str());
        auto s = new ShaderNodesPostProcessing(info.name, info.typesFile, SHADER_NODE_POSTPROCESSING, manager);
        s->PrepareSync();
        return s;
    }

    return nullptr;
}

void ComponentRender::AddShaderToScene(ShaderBaseCustom *shader)
{
    sceneShaders.push_back(shader);
}

void ComponentRender::PostProcessingShadersChain()
{
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "PostProcessingShadersChain");
    Profiler::get()->StartGpuMeasure("PostProcessingShadersChain");

    auto window = Components::get()->Window();
    auto w = window->getWidthRender();
    auto h = window->getHeightRender();

    if (w <= 0 || h <= 0) {
        Profiler::get()->EndGpuMeasure("PostProcessingShadersChain");
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "PostProcessingShadersChain");
        return;
    }

    if (!Config::get()->ENABLE_POST_PROCESSING_CHAIN) {
        Components::get()->Render()->getShaders()->shaderOGLImage->renderTexture(
            window->getSceneTexture(), 0, 0, w, h, w, h, 1, true,
            window->getGlobalFramebuffer()
        );
        Profiler::get()->EndGpuMeasure("PostProcessingShadersChain");
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "PostProcessingShadersChain");
        return;
    }

    window->getPostProcessingManager()->SetSceneTextures(
        window->getSceneTexture(),
        window->getGBuffer().depth
    );

    window->getPostProcessingManager()->processChain(
        window->getSceneTexture(),
        window->getGlobalFramebuffer()
    );

    Profiler::get()->EndGpuMeasure("PostProcessingShadersChain");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "PostProcessingShadersChain");
}

void ComponentRender::RemoveSceneShaderByIndex(int index) {

    if (index >= 0 && static_cast<size_t>(index) < sceneShaders.size()) {
        sceneShaders.erase(sceneShaders.begin() + index);
    }
}

void ComponentRender::RemoveSceneShader(const ShaderBaseCustom *shader)
{
    LOG_MESSAGE("Removing SCENE script %s", shader->getLabel().c_str());

    for (auto it = sceneShaders.begin(); it != sceneShaders.end(); ++it) {
        if (*it == shader) {
            delete *it;
            sceneShaders.erase(it);
            return;
        }
    }
}

void ComponentRender::clearSceneShaders()
{
    for (auto s : sceneShaders) delete s;
    sceneShaders.clear();
    LOG_MESSAGE("[ComponentRender] clearSceneShaders: all scene shaders removed");
}

ShaderBaseCustom *ComponentRender::getSceneShaderByLabel(const std::string& name) const
{
    for (auto &s: sceneShaders) {
        if (s->getLabel() == name) {
            return s;
        }
    }

    return nullptr;
}

void ComponentRender::MakeScreenShot(std::string filename)
{
    if (filename.empty()) {
        filename = Config::get()->SCREENSHOTS_FOLDER + Brakeza::UniqueObjectLabel("screenshot_") + std::string(".png");
    }

    Tools::saveTextureToFile(
        Components::get()->Window()->getGlobalTexture(),
        Components::get()->Window()->getWidthRender(),
        Components::get()->Window()->getHeightRender(),
        filename.c_str()
    );

    LOG_MESSAGE("[Render] Saving screenshot to file '%s'...", filename.c_str());
}

bool ComponentRender::compareDistances(const Object3D* obj1, const Object3D* obj2)
{
    return obj1->getDistanceToCamera() > obj2->getDistanceToCamera();
}

void ComponentRender::setGlobalIlluminationDirection(Vertex3D v) const
{
    shaders.shaderOGLRender->setGlobalIlluminationDirection(v);
}

void ComponentRender::setGlobalIlluminationAmbient(Vertex3D v) const
{
    shaders.shaderOGLRender->setGlobalIlluminationAmbient(v);
}

void ComponentRender::setGlobalIlluminationDiffuse(Vertex3D v) const
{
    shaders.shaderOGLRender->setGlobalIlluminationDiffuse(v);
}

void ComponentRender::setGlobalIlluminationSpecular(Vertex3D v) const
{
    shaders.shaderOGLRender->setGlobalIlluminationSpecular(v);
}

Vertex3D ComponentRender::getGlobalIlluminationDirection() const
{
    return Vertex3D::fromGLM(shaders.shaderOGLRender->getDirectionalLight().direction);
}

Vertex3D ComponentRender::getGlobalIlluminationAmbient() const
{
    return Vertex3D::fromGLM(shaders.shaderOGLRender->getDirectionalLight().ambient);
}

Vertex3D ComponentRender::getGlobalIlluminationDiffuse() const
{
    return Vertex3D::fromGLM(shaders.shaderOGLRender->getDirectionalLight().diffuse);
}

Vertex3D ComponentRender::getGlobalIlluminationSpecular() const
{
    return Vertex3D::fromGLM(shaders.shaderOGLRender->getDirectionalLight().specular);
}

void ComponentRender::DrawLine(const Vertex3D &from, const Vertex3D &to, const Color &c) const
{
    shaders.shaderOGLLine3D->render(
        from,
        to,
        Components::get()->Window()->getForegroundFramebuffer(),
        c
    );
}

void ComponentRender::DrawLine2D(int x1, int y1, int x2, int y2, const Color &c, float weight) const
{
    flushUIBatch();
    // Viewport del destino (capa "ui", tamaño de VENTANA), como el resto de dibujos 2D: sin esto se
    // heredaba el de la pasada anterior (tamaño de RENDER) y, con una resolución de render distinta
    // de la ventana, las líneas (p. ej. el recuadro de cámara del minimapa) salían desplazadas.
    int vw, vh;
    getTargetSize("ui", vw, vh);
    ScopedTargetViewport vp(vw, vh);
    auto *win = Components::get()->Window();
    const float sx = (float)Config::get()->screenWidth  / (float)win->getWidth();
    const float sy = (float)Config::get()->screenHeight / (float)win->getHeight();
    shaders.shaderOGLLine->render(
        Point2D((int)(x1 * sx), (int)(y1 * sy)),
        Point2D((int)(x2 * sx), (int)(y2 * sy)),
        c,
        weight * (sx + sy) * 0.5f,
        win->getUIFramebuffer()
    );
}

void ComponentRender::DrawFilledRect(int x, int y, int w, int h, const Color &c) const
{
    auto *win = Components::get()->Window();
    const int rw = win->getWidthRender();
    const int rh = win->getHeightRender();
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    shaders.shaderOGLRect->renderRect(
        (int)(x * rx), (int)(y * ry),
        (int)(w * rx), (int)(h * ry),
        rw, rh,
        c,
        win->getForegroundFramebuffer()
    );
}


void ComponentRender::DrawCircle2D(int x, int y, int size, float r, float g, float b, float a, float numWaves, float speed, float thickness, bool additive) const
{
    auto *win = Components::get()->Window();
    const int rw = win->getWidthRender();
    const int rh = win->getHeightRender();
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    const int px = (int)((x - size / 2) * rx);
    const int py = (int)((y - size / 2) * ry);
    const int ps = (int)(size * rx);
    shaders.shaderCircle2D->renderCircle2D(
        px, py, ps, ps,
        rw, rh,
        Color(r, g, b, a),
        numWaves, speed, thickness,
        additive,
        win->getForegroundFramebuffer()
    );
}


void ComponentRender::DrawImage2D(const std::string &path, int x, int y, int w, int h)
{
    Image* img = getOrLoadImage(path);
    if (!img || !img->isLoaded()) return;

    auto *win = Components::get()->Window();
    const int rw = win->getWidthRender();
    const int rh = win->getHeightRender();
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    shaders.shaderOGLImage->renderTexture(
        img->getOGLTextureID(),
        (int)(x * rx), (int)(y * ry),
        (int)(w * rx), (int)(h * ry),
        rw, rh,
        1.0f,
        false,
        win->getForegroundFramebuffer()
    );
}


GLuint ComponentRender::getImageGLTexture(const std::string& path)
{
    Image* img = imageCache.getOrLoad(path);
    if (!img || !img->isLoaded()) return 0;
    return img->getOGLTextureID();
}

void ComponentRender::DrawImage2DFromImage(Image *img, int x, int y, int w, int h) const
{
    if (img == nullptr || !img->isLoaded()) return;
    auto *win = Components::get()->Window();
    const int rw = win->getWidthRender();
    const int rh = win->getHeightRender();
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    shaders.shaderOGLImage->renderTexture(
        img->getOGLTextureID(),
        (int)(x * rx), (int)(y * ry),
        (int)(w * rx), (int)(h * ry),
        rw, rh,
        1.0f,
        false,
        win->getUIFramebuffer()
    );
    glDisable(GL_BLEND);
}

static GLuint s_fboOverride = 0;
static int    s_overrideW = 0, s_overrideH = 0;

// Cambiar el destino con lotes de UI pendientes los mandaría al FBO equivocado: se vacían antes
static void flushUIBatchIfAny()
{
    auto* r = Components::get()->Render();
    if (r) r->flushUIBatch();
}

void ComponentRender::setFBOOverride(GLuint fbo, int w, int h) { flushUIBatchIfAny(); s_fboOverride = fbo; s_overrideW = w; s_overrideH = h; }
void ComponentRender::clearFBOOverride()                        { flushUIBatchIfAny(); s_fboOverride = 0; s_overrideW = 0; s_overrideH = 0; }

void ComponentRender::flushUIBatch() const
{
    if (shaders.shaderUIBatch) shaders.shaderUIBatch->flush();
}

void ComponentRender::getTargetSize(const std::string& fb, int& w, int& h)
{
    auto* win = Components::get()->Window();
    if (s_fboOverride && s_overrideW > 0 && s_overrideH > 0) { w = s_overrideW; h = s_overrideH; return; }
    if (fb == "ui") { w = win->getWidth(); h = win->getHeight(); return; }
    w = win->getWidthRender();
    h = win->getHeightRender();
}

ComponentRender::ScopedTargetViewport::ScopedTargetViewport(int w, int h)
{
    auto* win = Components::get()->Window();
    rw = win->getWidthRender();
    rh = win->getHeightRender();
    // Fijar SIEMPRE el viewport del destino: antes solo se fijaba si difería del tamaño de render,
    // dando por hecho que el viewport actual ya era ese. No lo es al principio de los scripts (el
    // frame anterior termina con el de la VENTANA en FlipGlobalToWindow): con una resolución de
    // render distinta de la ventana, un dibujo a "foreground" que fuera el primero del frame
    // heredaba el viewport de la ventana y salía ampliado desde la esquina inferior izquierda
    // (p. ej. el marco del menú en la pantalla de opciones). Al salir se deja el de render.
    changed = true;
    glViewport(0, 0, w, h);
}

ComponentRender::ScopedTargetViewport::~ScopedTargetViewport()
{
    if (changed) glViewport(0, 0, rw, rh);
}

static GLuint resolveFB(const std::string& fb)
{
    if (s_fboOverride) return s_fboOverride;
    auto* win = Components::get()->Window();
    if (fb == "scene")      return win->getSceneFramebuffer();
    if (fb == "background") return win->getBackgroundFramebuffer();
    if (fb == "ui")         return win->getUIFramebuffer();
    if (fb == "global")     return win->getGlobalFramebuffer();
    return win->getForegroundFramebuffer();
}

GLuint ComponentRender::resolveEffectiveFBO(const std::string& fb) { return resolveFB(fb); }

void ComponentRender::DrawWidgetCacheToFB(GLuint tex, int rW, int rH, const std::string& fb, float alpha) const
{
    flushUIBatch();
    // The cache texture has the size of its target layer (UIManager creates it with getTargetSize)
    int tw, th;
    getTargetSize(fb, tw, th);
    ScopedTargetViewport vp(tw, th);
    shaders.shaderOGLImage->renderTexture(tex, 0, 0, tw, th, tw, th, alpha, true, resolveFB(fb));
}

void ComponentRender::DrawUITextureRegionToFB(GLuint tex, int x, int y, int w, int h,
                                              float u0, float v0, float u1, float v1, const std::string& fb, float alpha) const
{
    if (tex == 0 || w <= 0 || h <= 0) return;
    int rw, rh;
    getTargetSize(fb, rw, rh);
    if (batchUIQuads()) {
        ShaderOGLUIBatch::Key key;
        key.fbo = resolveFB(fb); key.rw = rw; key.rh = rh;
        key.texture = tex;
        key.blend   = ShaderOGLUIBatch::Blend::Image;
        shaders.shaderUIBatch->appendQuad(key, (float)x, (float)y, (float)w, (float)h, u0, v0, u1, v1,
                                          Color(1.0f, 1.0f, 1.0f, alpha));
        return;
    }
    flushUIBatch();
    ScopedTargetViewport vp(rw, rh);
    shaders.shaderOGLImage->renderTextureRegion(tex, x, y, w, h, rw, rh, u0, v0, u1, v1, alpha, resolveFB(fb));
}

bool ComponentRender::batchUIQuads() const
{
    return uiDeferDepth > 0 && uiQuadBatchingEnabled && uiBatchingEnabled && shaders.shaderUIBatch != nullptr;
}

void ComponentRender::DrawFilledRectToFB(int x, int y, int w, int h, const Color &c, const std::string &fb) const
{
    auto *win = Components::get()->Window();
    int rw, rh;
    getTargetSize(fb, rw, rh);
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    if (batchUIQuads()) {
        // Mismo redondeo que el camino inmediato; color del vértice * textura blanca = rectColor
        ShaderOGLUIBatch::Key key;
        key.fbo = resolveFB(fb); key.rw = rw; key.rh = rh;
        key.texture = shaders.shaderUIBatch->getWhiteTexture();
        key.blend   = (c.a <= 0.0f || c.a >= 1.0f) ? ShaderOGLUIBatch::Blend::RectAny
                    : uiRectOverBlend              ? ShaderOGLUIBatch::Blend::Image
                                                   : ShaderOGLUIBatch::Blend::Rect;
        shaders.shaderUIBatch->appendQuad(key, (float)(int)(x * rx), (float)(int)(y * ry),
                                          (float)(int)(w * rx), (float)(int)(h * ry), 0.f, 0.f, 1.f, 1.f, c);
        return;
    }
    flushUIBatch();
    ScopedTargetViewport vp(rw, rh);   // renderRect sets the viewport itself; this puts it back
    shaders.shaderOGLRect->renderRect(
        (int)(x * rx), (int)(y * ry),
        (int)(w * rx), (int)(h * ry),
        rw, rh,
        c,
        resolveFB(fb)
    );
}

void ComponentRender::DrawCircle2DToFB(int x, int y, int size, float r, float g, float b, float a, float numWaves, float speed, float thickness, bool additive, const std::string &fb) const
{
    auto *win = Components::get()->Window();
    int rw, rh;
    getTargetSize(fb, rw, rh);
    ScopedTargetViewport vp(rw, rh);
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    const int px = (int)((x - size / 2) * rx);
    const int py = (int)((y - size / 2) * ry);
    const int ps = (int)(size * rx);
    shaders.shaderCircle2D->renderCircle2D(
        px, py, ps, ps,
        rw, rh,
        Color(r, g, b, a),
        numWaves, speed, thickness,
        additive,
        resolveFB(fb)
    );
}

Image* ComponentRender::getOrLoadImage(const std::string &path)
{
    auto it = renderImageCache.find(path);
    if (it != renderImageCache.end()) return it->second;
    Image* img = imageCache.getOrLoad(path);
    renderImageCache[path] = img;
    return img;
}

void ComponentRender::DrawImage2DToFB(const std::string &path, int x, int y, int w, int h, const std::string &fb, float alpha)
{
    DrawImage2DFromImageToFB(getOrLoadImage(path), x, y, w, h, fb, alpha);
}

void ComponentRender::DrawImage2DNineSliceToFB(Image *img, float x, float y, float w, float h,
                                               const float slice[4], float sliceScale, const std::string &fb, float alpha)
{
    const bool batched = batchUIQuads();
    if (!batched) flushUIBatch();
    if (!img || !img->isLoaded()) return;
    const float imgW = (float)img->width(), imgH = (float)img->height();
    if (imgW <= 0.0f || imgH <= 0.0f || w <= 0.0f || h <= 0.0f) return;

    auto *win = Components::get()->Window();
    int rw, rh;
    getTargetSize(fb, rw, rh);
    ScopedTargetViewport vp(rw, rh);
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();

    // Destination edges in TARGET px, each computed once and shared by the pieces on both sides
    // (piece width = next edge - edge) → no 1 px seams/overlaps from independent rounding.
    const float X0 = std::round(x * rx), X3 = std::round((x + w) * rx);
    const float Y0 = std::round(y * ry), Y3 = std::round((y + h) * ry);
    float bl = slice[0] * sliceScale * rx, br = slice[2] * sliceScale * rx;
    float bt = slice[1] * sliceScale * ry, bb = slice[3] * sliceScale * ry;
    // Panel smaller than two borders: shrink the borders proportionally so they don't overlap.
    if (bl + br > X3 - X0 && bl + br > 0.0f) { const float k = (X3 - X0) / (bl + br); bl *= k; br *= k; }
    if (bt + bb > Y3 - Y0 && bt + bb > 0.0f) { const float k = (Y3 - Y0) / (bt + bb); bt *= k; bb *= k; }
    const float X1 = X0 + std::round(bl), X2 = X3 - std::round(br);
    const float Y1 = Y0 + std::round(bt), Y2 = Y3 - std::round(bb);

    // Source cuts in UV (v from the top of the image, like the image quads).
    const float U[4] = { 0.0f, slice[0] / imgW, 1.0f - slice[2] / imgW, 1.0f };
    const float V[4] = { 0.0f, slice[1] / imgH, 1.0f - slice[3] / imgH, 1.0f };
    const float X[4] = { X0, X1, X2, X3 };
    const float Y[4] = { Y0, Y1, Y2, Y3 };

    const GLuint fbo = resolveFB(fb);
    ShaderOGLUIBatch::Key key;
    key.fbo = fbo; key.rw = rw; key.rh = rh;
    key.texture = img->getOGLTextureID();
    key.blend   = ShaderOGLUIBatch::Blend::Image;
    const Color tint(1.0f, 1.0f, 1.0f, alpha);   // Image.fs: vec4(1,1,1, alpha) * texture
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            const int pw = (int)(X[col + 1] - X[col]);
            const int ph = (int)(Y[row + 1] - Y[row]);
            if (pw <= 0 || ph <= 0) continue;
            if (batched) {
                shaders.shaderUIBatch->appendQuad(key, (float)(int)X[col], (float)(int)Y[row], (float)pw, (float)ph,
                                                  U[col], V[row], U[col + 1], V[row + 1], tint);
                continue;
            }
            shaders.shaderOGLImage->renderTextureRegion(
                img->getOGLTextureID(),
                (int)X[col], (int)Y[row], pw, ph,
                rw, rh,
                U[col], V[row], U[col + 1], V[row + 1],
                alpha, fbo
            );
        }
    }
}

void ComponentRender::DrawImage2DFromImageToFB(Image* img, int x, int y, int w, int h, const std::string &fb, float alpha,
                                               bool flipX, float tintR, float tintG, float tintB)
{
    const bool batched = batchUIQuads();
    if (!batched) flushUIBatch();
    if (!img || !img->isLoaded()) return;

    auto *win = Components::get()->Window();
    int rw, rh;
    getTargetSize(fb, rw, rh);
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();
    if (batched) {
        // Quad de renderTexture (inverse = false): UV (0,0) arriba-izquierda, (1,1) abajo-derecha
        ShaderOGLUIBatch::Key key;
        key.fbo = resolveFB(fb); key.rw = rw; key.rh = rh;
        key.texture = img->getOGLTextureID();
        key.blend   = ShaderOGLUIBatch::Blend::Image;
        shaders.shaderUIBatch->appendQuad(key, (float)(int)(x * rx), (float)(int)(y * ry),
                                          (float)(int)(w * rx), (float)(int)(h * ry),
                                          flipX ? 1.f : 0.f, 0.f, flipX ? 0.f : 1.f, 1.f, Color(tintR, tintG, tintB, alpha));
        return;
    }
    // Camino sin lotes: sin flipX ni tinte (solo lo usan los elementos de imagen de los widgets, que van por lotes)
    ScopedTargetViewport vp(rw, rh);
    shaders.shaderOGLImage->renderTexture(
        img->getOGLTextureID(),
        (int)(x * rx), (int)(y * ry),
        (int)(w * rx), (int)(h * ry),
        rw, rh,
        alpha,
        false,
        resolveFB(fb)
    );
}

void ComponentRender::DrawImage2DRotatedToFB(Image* img, float x, float y, float w, float h, float angleDeg,
                                             float pivotX, float pivotY, const std::string &fb, float alpha,
                                             bool flipX, float tintR, float tintG, float tintB)
{
    if (!img || !img->isLoaded() || !shaders.shaderUIBatch) return;
    const bool batched = batchUIQuads();
    if (!batched) flushUIBatch();

    auto *win = Components::get()->Window();
    int rw, rh;
    getTargetSize(fb, rw, rh);
    const float rx = (float)rw / (float)win->getWidth();
    const float ry = (float)rh / (float)win->getHeight();

    // Esquinas giradas en px de ventana (y hacia abajo: ángulo positivo = horario en pantalla)
    const float px = x + w * pivotX, py = y + h * pivotY;
    const float a = angleDeg * 0.017453292519943295f;
    const float c = cosf(a), s = sinf(a);
    auto rot = [&](float cx, float cy, float &ox, float &oy) {
        const float dx = cx - px, dy = cy - py;
        ox = px + dx * c - dy * s;
        oy = py + dx * s + dy * c;
    };
    float tlx, tly, trx, try_, blx, bly, brx, bry;
    rot(x,     y,     tlx, tly);
    rot(x + w, y,     trx, try_);
    rot(x,     y + h, blx, bly);
    rot(x + w, y + h, brx, bry);
    const float u0 = flipX ? 1.f : 0.f, u1 = flipX ? 0.f : 1.f;
    // Mismo orden de triángulos que appendQuad: (0,1)(1,0)(0,0) (0,1)(1,1)(1,0)
    const float q[6 * 4] = {
        blx, bly, u0, 1.f,
        trx, try_, u1, 0.f,
        tlx, tly, u0, 0.f,
        blx, bly, u0, 1.f,
        brx, bry, u1, 1.f,
        trx, try_, u1, 0.f,
    };
    ShaderOGLUIBatch::Key key;
    key.fbo = resolveFB(fb); key.rw = rw; key.rh = rh;
    key.texture = img->getOGLTextureID();
    key.blend   = ShaderOGLUIBatch::Blend::Image;
    shaders.shaderUIBatch->appendTriangles(key, q, 6, 0.f, 0.f, rx, ry, Color(tintR, tintG, tintB, alpha));
    if (!batched) flushUIBatch();
}

void ComponentRender::drawGroundCircle(Object3D* obj, float r, float g, float b, float a, float radius) const
{
    if (!obj) return;
    shaders.shaderGroundCircle->draw(obj, Color(r, g, b, a), radius, Components::get()->Window()->getForegroundFramebuffer());
}

void ComponentRender::drawGroundCircle(Object3D* obj, float r, float g, float b, float a, float radius, float thickness) const
{
    if (!obj) return;
    shaders.shaderGroundCircle->draw(obj, Color(r, g, b, a), radius, Components::get()->Window()->getForegroundFramebuffer(), thickness);
}

void ComponentRender::drawGroundCircleToFB(Object3D* obj, float r, float g, float b, float a, float radius, const std::string& fb) const
{
    if (!obj) return;
    shaders.shaderGroundCircle->draw(obj, Color(r, g, b, a), radius, resolveFB(fb));
}

void ComponentRender::drawGroundCircles(const float* data, size_t count, const std::string& fb, bool filled) const
{
    if (!data || count == 0) return;
    shaders.shaderGroundCircles->draw(data, count, resolveFB(fb), filled);
}

void ComponentRender::drawGroundBlob(Object3D* obj, float r, float g, float b, float a, float radius) const
{
    if (!obj) return;
    shaders.shaderGroundCircle->draw(obj, Color(r, g, b, a), radius, Components::get()->Window()->getForegroundFramebuffer(), 0.10f, true);
}

void ComponentRender::drawGroundBlobToFB(Object3D* obj, float r, float g, float b, float a, float radius, const std::string& fb) const
{
    if (!obj) return;
    shaders.shaderGroundCircle->draw(obj, Color(r, g, b, a), radius, resolveFB(fb), 0.10f, true);
}

void ComponentRender::drawGroundDecal(Object3D* obj, const std::string& texturePath, float r, float g, float b, float a, float radius) const
{
    if (!obj) return;
    shaders.shaderGroundDecal->draw(obj, texturePath, Color(r, g, b, a), radius, Components::get()->Window()->getForegroundFramebuffer());
}

void ComponentRender::drawGroundDecalToFB(Object3D* obj, const std::string& texturePath, float r, float g, float b, float a, float radius, const std::string& fb) const
{
    if (!obj) return;
    shaders.shaderGroundDecal->draw(obj, texturePath, Color(r, g, b, a), radius, resolveFB(fb));
}

void ComponentRender::drawAxisQuad(Object3D* obj, float r, float g, float b, float a, float halfSize, ShaderOGLAxisQuad::Axis axis) const
{
    if (!obj) return;
    shaders.shaderAxisQuad->draw(obj, Color(r, g, b, a), halfSize, Components::get()->Window()->getForegroundFramebuffer(), axis);
}

void ComponentRender::drawAxisQuadAt(const Vertex3D& pos, float r, float g, float b, float a, float halfSize, ShaderOGLAxisQuad::Axis axis) const
{
    shaders.shaderAxisQuad->drawAt(pos, Color(r, g, b, a), halfSize, Components::get()->Window()->getForegroundFramebuffer(), axis);
}

void ComponentRender::drawOutlineSubmesh(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a, float thickness) const
{
    if (!obj) return;
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return;
    UpdateCameraUBO();   // ver ComponentScripting::onUpdate: la cámara pudo moverse tras el último refresco
    shaders.shaderOGLOutline->drawOutlineSubmesh(mesh, submeshName, Color(r, g, b, a), thickness, Components::get()->Window()->getForegroundFramebuffer());
}

// Tinte translúcido de un submesh (ShaderOGLColor::RenderTint) sobre la capa foreground. Mismo
// criterio de nombre que el contorno (ShaderOGLOutline::drawOutlineSubmesh): "BUILDING_12" casa con
// "BUILDING_12", "BUILDING_12.001"...
void ComponentRender::drawFillSubmesh(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a) const
{
    if (!obj) return;
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return;

    std::string prefix = submeshName;
    const auto dot = submeshName.rfind('.');
    if (dot != std::string::npos) prefix = submeshName.substr(0, dot);

    UpdateCameraUBO();   // ver ComponentScripting::onUpdate: la cámara pudo moverse tras el último refresco
    const GLuint fbo = Components::get()->Window()->getForegroundFramebuffer();
    for (const auto& mm : mesh->getMeshData()) {
        if (mm.name.rfind(prefix, 0) != 0) continue;
        shaders.shaderOGLColor->RenderTint(mesh->getModelMatrix(), mm.vertexBuffer, mm.uvBuffer, mm.normalBuffer,
            static_cast<int>(mm.vertices.size()), Color(r, g, b, 1.0f), a, fbo, mm.indexBuffer, mm.indexCount);
    }
}

void ComponentRender::drawFillObject(Object3D* obj, float r, float g, float b, float a) const
{
    if (!obj || !obj->isEnabled()) return;
    UpdateCameraUBO();   // ver drawOutlineSubmesh
    const GLuint fbo = Components::get()->Window()->getForegroundFramebuffer();
    if (auto* anim = dynamic_cast<Mesh3DAnimation*>(obj)) {
        // mismo criterio que el flash de Mesh3DAnimation::onUpdate: pose horneada (feedbackBuffer). Se pide que se siga horneando
        // mientras se pinte (antes lo garantizaba la selección, que ya no fuerza la pose en juego)
        anim->requestBakedPose();
        for (const auto& mm : anim->getMeshData()) {
            shaders.shaderOGLColor->RenderTint(anim->getModelMatrix(), mm.feedbackBuffer, mm.uvBuffer, mm.feedbackNormalBuffer,
                static_cast<int>(mm.vertices.size()), Color(r, g, b, 1.0f), a, fbo, 0, 0);
        }
    } else if (auto* mesh = dynamic_cast<Mesh3D*>(obj)) {
        for (const auto& mm : mesh->getMeshData()) {
            shaders.shaderOGLColor->RenderTint(mesh->getModelMatrix(), mm.vertexBuffer, mm.uvBuffer, mm.normalBuffer,
                static_cast<int>(mm.vertices.size()), Color(r, g, b, 1.0f), a, fbo, mm.indexBuffer, mm.indexCount);
        }
    }
    const_cast<ComponentRender*>(this)->InvalidateRenderStateCache();   // RenderTint toca blend/depth por su cuenta (la funcion es const para Lua)
}

void ComponentRender::drawOutlineObject(Object3D* obj, float r, float g, float b, float a, float thickness) const
{
    if (!obj || !obj->isEnabled()) return;
    UpdateCameraUBO();   // ver drawOutlineSubmesh
    const GLuint fbo = Components::get()->Window()->getForegroundFramebuffer();
    if (auto* anim = dynamic_cast<Mesh3DAnimation*>(obj)) {
        shaders.shaderOGLOutline->drawOutline(anim, Color(r, g, b, a), thickness, fbo);
    } else if (auto* mesh = dynamic_cast<Mesh3D*>(obj)) {
        shaders.shaderOGLOutline->drawOutline(mesh, Color(r, g, b, a), thickness, fbo);
    }
}

void ComponentRender::clearOutlineBatch() const
{
    shaders.shaderOGLOutline->clearOutlineBatch();
}

void ComponentRender::drawOutlineSubmeshBatch(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a, float thickness) const
{
    if (!obj) return;
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return;
    shaders.shaderOGLOutline->drawOutlineSubmeshBatch(mesh, submeshName, Color(r, g, b, a), thickness);
}

void ComponentRender::flushOutlines() const
{
    shaders.shaderOGLOutline->flushOutlines(Components::get()->Window()->getForegroundFramebuffer());
}

Vertex3D ComponentRender::getSubmeshCenter(Object3D* obj, const std::string& submeshName) const
{
    if (!obj) return Vertex3D::zero();
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return obj->getPosition();

    for (const auto& md : mesh->getMeshData()) {
        if (md.name == submeshName) {
            Vertex3D localCenter = md.localAabb.getCenter();
            glm::mat4 model = mesh->getModelMatrix();
            glm::vec4 world = model * glm::vec4(localCenter.x, localCenter.y, localCenter.z, 1.0f);
            return Vertex3D(world.x, world.y, world.z);
        }
    }
    return obj->getPosition();
}

Vertex3D ComponentRender::getSubmeshSize(Object3D* obj, const std::string& submeshName) const
{
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return Vertex3D::zero();

    for (const auto& md : mesh->getMeshData()) {
        if (md.name != submeshName) continue;
        const glm::mat4 model = mesh->getModelMatrix();
        const Vertex3D& mn = md.localAabb.min;
        const Vertex3D& mx = md.localAabb.max;
        glm::vec3 wMin(std::numeric_limits<float>::max()), wMax(-std::numeric_limits<float>::max());
        for (int i = 0; i < 8; i++) {
            const glm::vec4 c((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z, 1.0f);
            const glm::vec3 w = glm::vec3(model * c);
            wMin = glm::min(wMin, w);
            wMax = glm::max(wMax, w);
        }
        return Vertex3D(wMax.x - wMin.x, wMax.y - wMin.y, wMax.z - wMin.z);
    }
    return Vertex3D::zero();
}

// Highest point of a submesh (world space) lying over its upper surface. See the declaration.
// The 8 corners of the local AABB are taken to world space, so it works with rotation/scale on the object.
// Cost: one pass over the submesh triangles per call (callers should not call it every frame).
Vertex3D ComponentRender::getSubmeshTop(Object3D* obj, const std::string& submeshName,
                                        float minHeightFraction, float minUpFacing) const
{
    if (!obj) return Vertex3D::zero();
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return obj->getPosition();
    mesh->EnsureModelTriangles();

    for (const auto& md : mesh->getMeshData()) {
        if (md.name != submeshName) continue;
        const glm::mat4 model = mesh->getModelMatrix();
        const Vertex3D& mn = md.localAabb.min;
        const Vertex3D& mx = md.localAabb.max;
        glm::vec3 wMin(std::numeric_limits<float>::max()), wMax(-std::numeric_limits<float>::max());
        for (int i = 0; i < 8; i++) {
            const glm::vec4 c((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z, 1.0f);
            const glm::vec3 w = glm::vec3(model * c);
            wMin = glm::min(wMin, w);
            wMax = glm::max(wMax, w);
        }
        const float cx = (wMin.x + wMax.x) * 0.5f;
        const float cz = (wMin.z + wMax.z) * 0.5f;
        const Vertex3D aabbTop(cx, wMax.y, cz);

        // Surface candidates: triangles facing up (|normal.y| >= minUpFacing) whose centroid lies in the upper
        // part of the submesh (centroid Y >= minY + minHeightFraction * height).
        const float yCut = wMin.y + (wMax.y - wMin.y) * minHeightFraction;
        auto toWorld = [&](const Vertex3D& v) { return glm::vec3(model * glm::vec4(v.x, v.y, v.z, 1.0f)); };
        // XZ distance from (cx,cz) to segment a-b
        auto distSeg = [&](const glm::vec3& a, const glm::vec3& b) {
            const float abx = b.x - a.x, abz = b.z - a.z;
            const float len2 = abx * abx + abz * abz;
            float t = len2 > 1e-9f ? ((cx - a.x) * abx + (cz - a.z) * abz) / len2 : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const float dx = cx - (a.x + abx * t), dz = cz - (a.z + abz * t);
            return std::sqrt(dx * dx + dz * dz);
        };
        auto inside = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
            auto side = [&](const glm::vec3& p, const glm::vec3& q) { return (q.x - p.x) * (cz - p.z) - (q.z - p.z) * (cx - p.x); };
            const float s1 = side(a, b), s2 = side(b, c), s3 = side(c, a);
            return !((s1 < 0 || s2 < 0 || s3 < 0) && (s1 > 0 || s2 > 0 || s3 > 0));
        };

        float best = std::numeric_limits<float>::max();
        glm::vec2 bestC(cx, cz);
        bool found = false;
        for (const Triangle* t : md.modelTriangles) {
            const glm::vec3 a = toWorld(t->A), b = toWorld(t->B), c = toWorld(t->C);
            if ((a.y + b.y + c.y) / 3.0f < yCut) continue;
            const glm::vec3 n = glm::cross(b - a, c - a);
            const float nl = glm::length(n);
            if (nl < 1e-9f || std::fabs(n.y) / nl < minUpFacing) continue;
            if (inside(a, b, c)) return aabbTop;                  // the AABB centre is already over the surface
            const float d = std::min({distSeg(a, b), distSeg(b, c), distSeg(c, a)});
            if (d < best) { best = d; bestC = glm::vec2((a.x + b.x + c.x) / 3.0f, (a.z + b.z + c.z) / 3.0f); found = true; }
        }
        return found ? Vertex3D(bestC.x, wMax.y, bestC.y) : aabbTop;
    }
    return obj->getPosition();
}

// Camino por la AZOTEA de un submesh desde (fromX, fromZ) hasta el punto alcanzable de ella más cercano, en XZ, a (targetX, targetZ).
// Azotea = triángulos que miran hacia arriba (|normal.y| >= minUpFacing) con el centroide a menos de heightTol de la cota máxima del
// submesh. Se rasteriza a una rejilla (celda 0,5; mayor si la azotea es enorme), se erosiona `inset` unidades desde el borde para no
// pisar el vacío, y se busca por la parte conectada con la salida (las azoteas no convexas, en L o con patios, no se atraviesan: se
// rodean). Devuelve los puntos de paso (y = cota de la azotea) SIN el de salida, ya simplificados: entre dos consecutivos la recta es
// transitable. Vacío si la azotea no se puede rasterizar o no hay celda transitable. Las rejillas se guardan en caché por submesh.
namespace {
struct RoofGrid {
    float minX = 0.0f, minZ = 0.0f, cell = 0.5f, topY = 0.0f;
    int w = 0, h = 0;
    std::vector<uint8_t> walk;   // 1 = transitable (azotea con `inset` de margen al borde)
    bool at(int x, int z) const { return x >= 0 && z >= 0 && x < w && z < h && walk[static_cast<size_t>(z) * w + x] != 0; }
};
}

std::vector<Vertex3D> ComponentRender::getSubmeshRoofPath(Object3D* obj, const std::string& submeshName, float fromX, float fromZ,
                                                          float targetX, float targetZ, float inset, float heightTol,
                                                          float minUpFacing) const
{
    std::vector<Vertex3D> out;
    if (!obj) return out;
    auto* mesh = dynamic_cast<Mesh3D*>(obj);
    if (!mesh) return out;

    static std::unordered_map<std::string, RoofGrid> cache;
    const RoofGrid* grid = nullptr;

    // Un edificio puede venir en varias partes de malla ("BUILDING_12", "BUILDING_12.001"...): la azotea suele estar en otra que la del nombre
    std::string prefix = submeshName;
    { const auto dot = prefix.rfind('.'); if (dot != std::string::npos) prefix = prefix.substr(0, dot); }
    auto isPart = [&](const std::string& n) {
        return n == prefix || (n.size() > prefix.size() && n.compare(0, prefix.size(), prefix) == 0 && n[prefix.size()] == '.');
    };
    mesh->EnsureModelTriangles();
    size_t totalTris = 0;
    std::string partNames;
    for (const auto& md : mesh->getMeshData()) {
        if (!isPart(md.name)) continue;
        totalTris += md.modelTriangles.size();
        partNames += md.name + "(" + std::to_string(md.modelTriangles.size()) + ") ";
    }
    if (totalTris > 0) {
        const std::string key = prefix + "@" + std::to_string(reinterpret_cast<uintptr_t>(mesh)) + "#" + std::to_string(totalTris)
                              + "/" + std::to_string(inset) + "/" + std::to_string(heightTol);
        auto it = cache.find(key);
        if (it == cache.end()) {
            if (cache.size() > 64) cache.clear();
            const glm::mat4 model = mesh->getModelMatrix();
            glm::vec3 wMin(std::numeric_limits<float>::max()), wMax(-std::numeric_limits<float>::max());
            for (const auto& part : mesh->getMeshData()) {
                if (!isPart(part.name)) continue;
                const Vertex3D& mn = part.localAabb.min;
                const Vertex3D& mx = part.localAabb.max;
                for (int i = 0; i < 8; i++) {
                    const glm::vec4 c((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z, 1.0f);
                    const glm::vec3 wv = glm::vec3(model * c);
                    wMin = glm::min(wMin, wv);
                    wMax = glm::max(wMax, wv);
                }
            }
            RoofGrid g;
            g.topY = wMax.y;
            g.cell = 0.5f;
            const float spanX = wMax.x - wMin.x, spanZ = wMax.z - wMin.z;
            while (spanX / g.cell > 400.0f || spanZ / g.cell > 400.0f) g.cell *= 2.0f;
            g.minX = wMin.x;
            g.minZ = wMin.z;
            g.w = static_cast<int>(std::ceil(spanX / g.cell)) + 1;
            g.h = static_cast<int>(std::ceil(spanZ / g.cell)) + 1;
            std::vector<uint8_t> roof(static_cast<size_t>(g.w) * g.h, 0);

            // Nivel de la azotea: la cota más alta con superficie plana de verdad. El punto más alto del submesh suele ser un aparato de la
            // azotea (aire acondicionado, caseta, antena) y el suelo de la azotea queda por debajo: con la cota máxima la rejilla salía vacía.
            // Se agrupa el área de los triángulos que miran hacia arriba (mitad superior del submesh) por cota (0,25) y se toma la cota más
            // alta cuyo área acumulada (con sus vecinas) llega al 30 % de la del mejor nivel.
            struct RoofTri { glm::vec3 a, b, c; float y; };
            std::vector<RoofTri> cands;
            std::map<int, float> areaByY;
            const float yHalf = wMin.y + (wMax.y - wMin.y) * 0.5f;
            for (const auto& part : mesh->getMeshData()) {
              if (!isPart(part.name)) continue;
              for (const Triangle* t : part.modelTriangles) {
                const glm::vec3 a = glm::vec3(model * glm::vec4(t->A.x, t->A.y, t->A.z, 1.0f));
                const glm::vec3 b = glm::vec3(model * glm::vec4(t->B.x, t->B.y, t->B.z, 1.0f));
                const glm::vec3 c = glm::vec3(model * glm::vec4(t->C.x, t->C.y, t->C.z, 1.0f));
                const float cy = (a.y + b.y + c.y) / 3.0f;
                if (cy < yHalf) continue;
                const glm::vec3 nrm = glm::cross(b - a, c - a);
                const float nl = glm::length(nrm);
                if (nl < 1e-9f || std::fabs(nrm.y) / nl < minUpFacing) continue;
                cands.push_back({a, b, c, cy});
                areaByY[static_cast<int>(std::lround(cy / 0.25f))] += 0.5f * std::fabs(nrm.y);   // área proyectada en XZ
              }
            }
            float bestSmooth = 0.0f;
            std::map<int, float> smooth;
            for (const auto& kv : areaByY) {
                float sum = 0.0f;
                for (int d = -1; d <= 1; d++) { auto f = areaByY.find(kv.first + d); if (f != areaByY.end()) sum += f->second; }
                smooth[kv.first] = sum;
                bestSmooth = std::max(bestSmooth, sum);
            }
            float roofY = g.topY;
            for (auto it2 = smooth.rbegin(); it2 != smooth.rend(); ++it2) {
                if (it2->second >= 0.3f * bestSmooth) { roofY = it2->first * 0.25f; break; }
            }
            g.topY = roofY;
            LOG_MESSAGE("[RoofPath] %s: partes %s| aabb y %.2f..%.2f, %zu triangulos candidatos, %zu niveles, nivel de azotea y=%.2f, rejilla %dx%d (celda %.2f)",
                prefix.c_str(), partNames.c_str(), wMin.y, wMax.y, cands.size(), areaByY.size(), roofY, g.w, g.h, g.cell);

            for (const RoofTri& t : cands) {
                if (std::fabs(t.y - roofY) > heightTol) continue;
                const glm::vec3 &a = t.a, &b = t.b, &c = t.c;
                const int x0 = std::max(0, static_cast<int>(std::floor((std::min({a.x, b.x, c.x}) - g.minX) / g.cell)));
                const int x1 = std::min(g.w - 1, static_cast<int>(std::ceil((std::max({a.x, b.x, c.x}) - g.minX) / g.cell)));
                const int z0 = std::max(0, static_cast<int>(std::floor((std::min({a.z, b.z, c.z}) - g.minZ) / g.cell)));
                const int z1 = std::min(g.h - 1, static_cast<int>(std::ceil((std::max({a.z, b.z, c.z}) - g.minZ) / g.cell)));
                for (int zi = z0; zi <= z1; zi++) {
                    for (int xi = x0; xi <= x1; xi++) {
                        const float px = g.minX + xi * g.cell, pz = g.minZ + zi * g.cell;
                        auto edge = [&](const glm::vec3& p, const glm::vec3& q) { return (q.x - p.x) * (pz - p.z) - (q.z - p.z) * (px - p.x); };
                        const float e1 = edge(a, b), e2 = edge(b, c), e3 = edge(c, a);
                        if (!((e1 < 0 || e2 < 0 || e3 < 0) && (e1 > 0 || e2 > 0 || e3 > 0))) roof[static_cast<size_t>(zi) * g.w + xi] = 1;
                    }
                }
            }

            // Erosión: una celda es transitable si ninguna celda a menos de `inset` es vacío (fuera de la rejilla cuenta como vacío)
            const int r = std::max(0, static_cast<int>(std::ceil(inset / g.cell)));
            g.walk.assign(roof.size(), 0);
            for (int zi = 0; zi < g.h; zi++) {
                for (int xi = 0; xi < g.w; xi++) {
                    if (!roof[static_cast<size_t>(zi) * g.w + xi]) continue;
                    bool ok = true;
                    for (int dz = -r; dz <= r && ok; dz++) {
                        for (int dx = -r; dx <= r; dx++) {
                            if (dx * dx + dz * dz > r * r) continue;
                            const int nx = xi + dx, nz = zi + dz;
                            if (nx < 0 || nz < 0 || nx >= g.w || nz >= g.h || !roof[static_cast<size_t>(nz) * g.w + nx]) { ok = false; break; }
                        }
                    }
                    g.walk[static_cast<size_t>(zi) * g.w + xi] = ok ? 1 : 0;
                }
            }
            {
                size_t roofCells = 0, walkCells = 0;
                for (uint8_t v : roof) roofCells += v;
                for (uint8_t v : g.walk) walkCells += v;
                LOG_MESSAGE("[RoofPath] %s: %zu celdas de azotea, %zu transitables tras erosion de %.2f", submeshName.c_str(), roofCells, walkCells, inset);
            }
            it = cache.emplace(key, std::move(g)).first;
        }
        grid = &it->second;
    }
    if (grid == nullptr || grid->w <= 0 || grid->h <= 0) {
        LOG_MESSAGE("[RoofPath] %s: sin rejilla (submesh desconocido o vacio)", submeshName.c_str());
        return out;
    }

    const RoofGrid& g = *grid;
    auto cellX = [&](float wx) { return static_cast<int>(std::lround((wx - g.minX) / g.cell)); };
    auto cellZ = [&](float wz) { return static_cast<int>(std::lround((wz - g.minZ) / g.cell)); };
    auto idx = [&](int x, int z) { return static_cast<size_t>(z) * g.w + x; };

    // Celda de salida: la propia si es transitable; si no, la transitable más cercana (corona creciente, hasta 6 celdas)
    int sx = std::clamp(cellX(fromX), 0, g.w - 1), sz = std::clamp(cellZ(fromZ), 0, g.h - 1);
    if (!g.at(sx, sz)) {
        bool found = false;
        for (int rad = 1; rad <= 6 && !found; rad++) {
            float bestD = std::numeric_limits<float>::max();
            for (int dz = -rad; dz <= rad; dz++) {
                for (int dx = -rad; dx <= rad; dx++) {
                    if (std::max(std::abs(dx), std::abs(dz)) != rad || !g.at(sx + dx, sz + dz)) continue;
                    const float d = static_cast<float>(dx * dx + dz * dz);
                    if (d < bestD) { bestD = d; found = true; }
                }
            }
            if (found) {
                bestD = std::numeric_limits<float>::max();
                int bx = sx, bz = sz;
                for (int dz = -rad; dz <= rad; dz++) {
                    for (int dx = -rad; dx <= rad; dx++) {
                        if (std::max(std::abs(dx), std::abs(dz)) != rad || !g.at(sx + dx, sz + dz)) continue;
                        const float d = static_cast<float>(dx * dx + dz * dz);
                        if (d < bestD) { bestD = d; bx = sx + dx; bz = sz + dz; }
                    }
                }
                sx = bx; sz = bz;
            }
        }
        if (!found) { LOG_MESSAGE("[RoofPath] %s: la salida (%.1f, %.1f) no esta cerca de ninguna celda transitable", submeshName.c_str(), fromX, fromZ); return out; }
    }

    // BFS de 8 vecinos (sin cortar esquinas) por la parte conectada; el destino es la celda alcanzable más cercana al objetivo
    std::vector<int> parent(g.walk.size(), -2);
    std::vector<int> queue;
    queue.reserve(g.walk.size());
    parent[idx(sx, sz)] = -1;
    queue.push_back(static_cast<int>(idx(sx, sz)));
    int goal = static_cast<int>(idx(sx, sz));
    float goalD = std::numeric_limits<float>::max();
    for (size_t head = 0; head < queue.size(); head++) {
        const int cur = queue[head];
        const int cx = cur % g.w, cz = cur / g.w;
        const float wx = g.minX + cx * g.cell, wz = g.minZ + cz * g.cell;
        const float d = (wx - targetX) * (wx - targetX) + (wz - targetZ) * (wz - targetZ);
        if (d < goalD) { goalD = d; goal = cur; }
        for (int dz = -1; dz <= 1; dz++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx == 0 && dz == 0) continue;
                const int nx = cx + dx, nz = cz + dz;
                if (!g.at(nx, nz) || parent[idx(nx, nz)] != -2) continue;
                if (dx != 0 && dz != 0 && (!g.at(cx + dx, cz) || !g.at(cx, cz + dz))) continue;
                parent[idx(nx, nz)] = cur;
                queue.push_back(static_cast<int>(idx(nx, nz)));
            }
        }
    }

    std::vector<int> cells;   // de la salida al destino
    for (int c = goal; c != -1; c = parent[c]) cells.push_back(c);
    std::reverse(cells.begin(), cells.end());

    // Simplificación: desde cada punto, el más lejano al que se llega en línea recta sin salir de las celdas transitables
    auto clear = [&](int a, int b) {
        const float ax = static_cast<float>(a % g.w), az = static_cast<float>(a / g.w);
        const float bx = static_cast<float>(b % g.w), bz = static_cast<float>(b / g.w);
        const float len = std::max(std::fabs(bx - ax), std::fabs(bz - az));
        const int steps = std::max(1, static_cast<int>(std::ceil(len * 2.0f)));
        for (int i = 1; i < steps; i++) {
            const float t = static_cast<float>(i) / steps;
            if (!g.at(static_cast<int>(std::lround(ax + (bx - ax) * t)), static_cast<int>(std::lround(az + (bz - az) * t)))) return false;
        }
        return true;
    };
    size_t i = 0;
    while (i + 1 < cells.size()) {
        size_t j = cells.size() - 1;
        while (j > i + 1 && !clear(cells[i], cells[j])) j--;
        const int c = cells[j];
        out.emplace_back(g.minX + (c % g.w) * g.cell, g.topY, g.minZ + (c / g.w) * g.cell);
        i = j;
    }
    return out;
}

void ComponentRender::DrawCircle3D(Vertex3D center, float radius, float r, float g, float b, float a) const
{
    constexpr int SEGMENTS = 32;
    constexpr float TWO_PI = 6.28318530718f;
    std::vector<Vector3D> lines;
    lines.reserve(SEGMENTS);
    for (int i = 0; i < SEGMENTS; i++) {
        float a0 = (float)i       / SEGMENTS * TWO_PI;
        float a1 = (float)(i + 1) / SEGMENTS * TWO_PI;
        Vertex3D v0(center.x + radius * cosf(a0), center.y, center.z + radius * sinf(a0));
        Vertex3D v1(center.x + radius * cosf(a1), center.y, center.z + radius * sinf(a1));
        lines.push_back(Vector3D(v0, v1));
    }
    shaders.shaderOGLLine3D->renderLines(lines, Components::get()->Window()->getForegroundFramebuffer(), Color(r, g, b, a));
}

void ComponentRender::setLastFrameBufferUsed(GLuint value)
{
    lastFrameBufferUsed = value;
}

void ComponentRender::setLastProgramUsed(GLuint value)
{
    lastProgramUsed = value;
}

void ComponentRender::ChangeOpenGLFramebuffer(GLuint framebuffer)
{
    if (framebuffer == lastFrameBufferUsed) return;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    setLastFrameBufferUsed(framebuffer);
    Profiler::get()->incrementFboChanges();
}

void ComponentRender::ChangeOpenGLProgram(GLuint programID)
{
    if (programID == lastProgramUsed) return;
    glUseProgram(programID);
    setLastProgramUsed(programID);
    Profiler::get()->incrementProgramChanges();
}

void ComponentRender::ApplyDepthTest(bool value)
{
    if (rsValid && rsDepthTest == value) return;
    value ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST);
    rsDepthTest = value;
}

void ComponentRender::ApplyDepthFunc(GLenum value)
{
    if (rsValid && rsDepthFunc == value) return;
    glDepthFunc(value);
    rsDepthFunc = value;
}

void ComponentRender::ApplyDepthMask(bool value)
{
    if (rsValid && rsDepthMask == value) return;
    glDepthMask(value ? GL_TRUE : GL_FALSE);
    rsDepthMask = value;
}

void ComponentRender::ApplyBlend(bool value)
{
    if (rsValid && rsBlend == value) return;
    value ? glEnable(GL_BLEND) : glDisable(GL_BLEND);
    rsBlend = value;
}

void ComponentRender::ApplyBlendFunc(GLenum src, GLenum dst)
{
    if (rsValid && rsBlendSrc == src && rsBlendDst == dst) return;
    glBlendFunc(src, dst);
    rsBlendSrc = src;
    rsBlendDst = dst;
}

void ComponentRender::ApplyCulling(bool value)
{
    if (rsValid && rsCull == value) return;
    value ? glEnable(GL_CULL_FACE) : glDisable(GL_CULL_FACE);
    rsCull = value;
}

void ComponentRender::InvalidateRenderStateCache()
{
    rsValid = false;
}

// Fuerza el estado "por defecto" incondicionalmente (sin consultar la caché) y deja la caché
// reflejándolo. Se llama al SALIR de un bucle cacheado (GBuffer, transparencias) para que
// cualquier paso no migrado que corra después (ShadowPass, LightPass, PostProcessingShadersChain
// -- FogOfWar incluido) reciba exactamente el mismo estado que recibía antes de esta caché,
// sin importar qué RenderSettings tuviera el último objeto dibujado.
void ComponentRender::RestoreDefaultRenderState()
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);

    rsBlend = true;
    rsBlendSrc = GL_SRC_ALPHA;
    rsBlendDst = GL_ONE_MINUS_SRC_ALPHA;
    rsDepthTest = true;
    rsDepthFunc = GL_LESS;
    rsDepthMask = true;
    rsCull = true;
    rsValid = true;
}

// Fase 3 (Etapa 1 estático + Etapa 2 animado): un RenderQueueEntry por submesh visible, en vez
// de dibujar al instante como hacía ShaderOGLRenderDeferred::renderMesh(). useFeedbackBuffer=true
// (Mesh3DAnimation) ya NO usa feedbackBuffer aquí (Fase 1 de instancing con skinning, ver
// .claude/plans) -- ver el comentario dentro de la función. indexBuffer/indexCount se fuerzan a 0
// para unidades animadas porque su geometría quedó fuera del EBO deduplicado en Fase 2.2.
void ComponentRender::EnqueueOpaque(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo)
{
    // useFeedbackBuffer==true solo lo pasa Mesh3DAnimation::onUpdate() -- se reutiliza como señal
    // de "esto es una unidad animada" para el camino de instancing con skinning (Fase 1, ver
    // .claude/plans): en vez del feedbackBuffer horneado por-instancia (que bloqueaba el batching
    // porque nunca coincide entre instancias), se encola el vertexBuffer COMPARTIDO (bind-pose,
    // Fase 2.1) más las matrices de huesos de este frame, ya calculadas por UpdateOpenGLBones()
    // (que corre antes en Mesh3DAnimation::onUpdate(), sin coste CPU nuevo aquí). feedbackBuffer
    // sigue existiendo y sigue usándose sin cambios para picking/shadow/modos debug.
    auto* anim = useFeedbackBuffer ? dynamic_cast<Mesh3DAnimation*>(o) : nullptr;

    // Mesh3D con lista de instancias: sin ninguna visible este frame no hay nada que dibujar
    const bool instanced = o->hasInstances();
    if (instanced && o->getVisibleInstances().empty()) return;

    // Emisión desactivada por defecto: solo los Mesh3D que la activen explícitamente van a la cola
    // emisiva (ver FlushEmissiveQueue); el resto sigue exactamente el camino de siempre.
    // Si el mesh marca materiales emisivos, solo esas submeshes van a la cola emisiva (por-submesh mas abajo).
    // Si el emisivo lo escribe su propio shader de objeto de nodos, aqui va como opaco normal (la cola emisiva dibujaria la difusa estatica encima).
    const bool emissive = o->isEmissionEnabled() && o->getEmissionIntensity() > 0.0f && !o->emissionViaObjectShader();

    const auto& textures = o->getModelTextures();
    const auto& specTextures = o->getModelSpecularTextures();
    const auto& meshData = o->getMeshData();
    // LOD de geometría (ver GeometryLOD.h): nivel de este objeto. Con instancias no se aplica (cada instancia está a una distancia).
    const int geoLevel = instanced ? 0 : GeometryLOD::SelectLevel(o);
    for (size_t meshIdx = 0; meshIdx < meshData.size(); meshIdx++) {
        const auto& m = meshData[meshIdx];
        if (!m.visibleInFrustum) continue;
        if (m.materialIndex < 0 || (size_t)m.materialIndex >= textures.size() ||
            (size_t)m.materialIndex >= specTextures.size()) continue;
        auto* tex = textures[m.materialIndex];
        auto* specTex = specTextures[m.materialIndex];
        if (!tex || !specTex) continue;

        const GeometryLODLevel* lod = geoLevel > 0 ? o->resolveGeometryLOD(meshIdx, geoLevel) : nullptr;
        GeometryLOD::statsCur.trianglesFull += static_cast<long long>(m.vertices.size() / 3);
        GeometryLOD::statsCur.trianglesDrawn += lod ? lod->triangles : static_cast<long long>(m.vertices.size() / 3);

        RenderQueueEntry entry;
        entry.o = o;
        entry.texId = tex->getOGLTextureID();
        entry.specTexId = specTex->getOGLTextureID();
        entry.vertexBuffer = lod ? lod->vertexBuffer : m.vertexBuffer;
        entry.uvBuffer = lod ? lod->uvBuffer : m.uvBuffer;
        entry.normalBuffer = lod ? lod->normalBuffer : m.normalBuffer;
        entry.size = lod ? lod->vertexCount : static_cast<int>(m.vertices.size());
        entry.alpha = o->getAlpha();
        const bool subEmissive = emissive && o->isMaterialEmissive(m.materialIndex);
        auto &queue = subEmissive ? emissiveQueue : opaqueQueue;
        entry.emission = subEmissive ? o->getEmissionIntensity() : 0.0f;
        entry.fbo = fbo;
        entry.indexBuffer = anim ? 0 : (lod ? lod->indexBuffer : m.indexBuffer);
        entry.indexCount = anim ? 0 : (lod ? lod->indexCount : m.indexCount);
        if (instanced) entry.instances = &o->getVisibleInstances();
        if (anim) {
            const auto& boneCache = anim->getBoneTransformCache(meshIdx);
            // Un submesh sin huesos (adjunto estático a un esqueleto animado) no necesita
            // skinning -- se deja isSkinned=false y cae al camino normal (sin cambios visuales,
            // evita un renderInstancedSkinned con bonesPerInstance<=0 que no dibujaría nada).
            if (!boneCache.empty()) {
                entry.isSkinned = true;
                entry.vertexBoneDataBuffer = lod ? lod->vertexBoneDataBuffer : m.vertexBoneDataBuffer;
                entry.boneMatrices = &boneCache;
                entry.boneCount = static_cast<int>(boneCache.size());
            }
        }
        queue.push_back(entry);
    }
}

// Ordena por (vertexBuffer, texId) -- ya agrupa por modelo/material gracias a la geometría GPU
// compartida de Fase 2.1 (misma malla = mismo vertexBuffer) -- y dibuja llamando a
// ShaderOGLRenderDeferred::render() con los mismos argumentos que ya recibía antes de esta cola.
void ComponentRender::DrawRenderQueue(std::vector<RenderQueueEntry> &queue)
{
    std::sort(queue.begin(), queue.end(), [](const RenderQueueEntry &a, const RenderQueueEntry &b) {
        if (a.vertexBuffer != b.vertexBuffer) return a.vertexBuffer < b.vertexBuffer;
        return a.texId < b.texId;
    });

    // Fase 4: runs consecutivos (tras el sort de arriba) que comparten todo salvo la matriz de
    // modelo se dibujan con UNA llamada instanciada en vez de una por entrada. alpha/drawOffset
    // entran en la comparación a propósito -- si difieren, esos objetos simplemente no se
    // agrupan y siguen su camino individual de siempre, ningún objeto pierde su valor real.
    // Fase 1 (instancing con skinning): isSkinned/vertexBoneDataBuffer/boneCount también entran
    // en la comparación -- agrupar animación exige además mismo esqueleto (implícito por
    // vertexBuffer igual, pero se verifica explícito por seguridad).
    auto sameBatch = [](const RenderQueueEntry &a, const RenderQueueEntry &b) {
        if (a.instances != nullptr || b.instances != nullptr) return false;   // las entradas con lista de instancias van solas
        return a.vertexBuffer == b.vertexBuffer && a.uvBuffer == b.uvBuffer &&
               a.normalBuffer == b.normalBuffer && a.texId == b.texId &&
               a.specTexId == b.specTexId && a.indexBuffer == b.indexBuffer &&
               a.indexCount == b.indexCount && a.fbo == b.fbo && a.alpha == b.alpha &&
               a.o->getDrawOffset() == b.o->getDrawOffset() &&
               a.isSkinned == b.isSkinned && a.vertexBoneDataBuffer == b.vertexBoneDataBuffer &&
               a.boneCount == b.boneCount && a.emission == b.emission;
    };

    auto* deferred = getShaderOGLRenderDeferred();
    size_t i = 0;
    while (i < queue.size()) {
        size_t j = i + 1;
        while (j < queue.size() && sameBatch(queue[i], queue[j])) ++j;

        const auto &first = queue[i];
        Profiler::setDrawObject(&first.o->getName());
        if (first.instances != nullptr) {
            deferred->renderInstanced(
                first.texId, first.specTexId, first.vertexBuffer, first.uvBuffer, first.normalBuffer,
                first.size, first.alpha, first.o->getDrawOffset(), first.fbo, first.indexBuffer, first.indexCount,
                *first.instances, first.emission
            );
        } else if (first.isSkinned) {
            // Las entradas skinned van SIEMPRE por el camino instanciado, incluso un run de
            // tamaño 1 -- el feedbackBuffer horneado por-instancia ya no se usa aquí, así que no
            // hay un "render() sin skinning" válido para esta rama (ver ComponentRender::
            // EnqueueOpaque). gl_InstanceID vale 0 igual con un solo elemento en el TBO.
            std::vector<glm::mat4> models;
            std::vector<glm::mat4> allBoneMatrices;
            models.reserve(j - i);
            allBoneMatrices.reserve((j - i) * first.boneCount);
            for (size_t k = i; k < j; k++) {
                models.push_back(queue[k].o->getModelMatrix());
                const auto &bones = *queue[k].boneMatrices;
                allBoneMatrices.insert(allBoneMatrices.end(), bones.begin(), bones.end());
            }
            deferred->renderInstancedSkinned(
                first.texId, first.specTexId, first.vertexBuffer, first.uvBuffer, first.normalBuffer,
                first.vertexBoneDataBuffer, first.size, first.alpha, first.o->getDrawOffset(), first.fbo,
                first.boneCount, models, allBoneMatrices, first.emission
            );
        } else if (j - i == 1) {
            deferred->render(
                first.o, first.texId, first.specTexId, first.vertexBuffer, first.uvBuffer, first.normalBuffer,
                first.size, first.alpha, first.fbo, first.indexBuffer, first.indexCount, first.emission
            );
        } else {
            std::vector<glm::mat4> models;
            models.reserve(j - i);
            for (size_t k = i; k < j; k++) models.push_back(queue[k].o->getModelMatrix());
            deferred->renderInstanced(
                first.texId, first.specTexId, first.vertexBuffer, first.uvBuffer, first.normalBuffer,
                first.size, first.alpha, first.o->getDrawOffset(), first.fbo, first.indexBuffer, first.indexCount,
                models, first.emission
            );
        }
        i = j;
    }
    Profiler::setDrawObject(nullptr);

    queue.clear();
}

void ComponentRender::FlushOpaqueQueue()
{
    DrawRenderQueue(opaqueQueue);
}

// Último escritor del G-Buffer del frame (va después de FlushObjectShaderQueue). Sin Mesh3D
// emisivos no hace nada: el G-Buffer se queda con sus 3 draw buffers de siempre y LightPass()
// no lee gEmission -- coste cero. Con emisivos: activa el 4º draw buffer, lo limpia a 0 (el
// resto de la escena queda sin emisión), dibuja solo los emisivos y restaura los 3 de siempre.
// Va ANTES de FlushObjectShaderQueue: los shaders de objeto de nodos escriben gEmission (location 3) y el clear tiene que ocurrir antes que ellos.
// FlushEmissiveQueue ya no limpia: deja lo que escribieron los shaders de objeto.
void ComponentRender::BeginEmission()
{
    objectShaderEmissionThisFrame = false;
    for (auto* o : objectShaderQueue) {
        if (o->emissionViaObjectShader()) { objectShaderEmissionThisFrame = true; break; }
    }
    if (emissiveQueue.empty() && !objectShaderEmissionThisFrame) return;

    const auto &gBuffer = Components::get()->Window()->getGBuffer();
    glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.FBO);
    setLastFrameBufferUsed(gBuffer.FBO);

    static const GLenum withEmission[4] = {
        GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3
    };
    glDrawBuffers(4, withEmission);
    static const GLfloat zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glClearBufferfv(GL_COLOR, 3, zero);   // índice 3 = 4º draw buffer = gBuffer.emission
    glDrawBuffers(3, withEmission);       // los shaders de objeto que no escriben emisión siguen con 3
}

void ComponentRender::FlushEmissiveQueue()
{
    emissionUsedThisFrame = !emissiveQueue.empty() || objectShaderEmissionThisFrame;
    objectShaderEmissionThisFrame = false;
    if (emissiveQueue.empty()) return;

    // Bind explícito, no ChangeOpenGLFramebuffer(): glDrawBuffers es estado DEL FBO enlazado y la
    // caché de lastFrameBufferUsed puede estar desfasada tras los custom shaders de objeto.
    const auto &gBuffer = Components::get()->Window()->getGBuffer();
    glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.FBO);
    setLastFrameBufferUsed(gBuffer.FBO);

    static const GLenum withEmission[4] = {
        GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3
    };
    glDrawBuffers(4, withEmission);       // gEmission ya la limpió BeginEmission() y los shaders de objeto escribieron la suya

    DrawRenderQueue(emissiveQueue);

    glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.FBO);   // mismo motivo que arriba
    setLastFrameBufferUsed(gBuffer.FBO);
    glDrawBuffers(3, withEmission);
}

// El G-Buffer del pase opaco (FlushOpaqueQueue) y el de los custom shaders de objeto (WaterRTS,
// etc.) se dibujan ahora en dos pasadas separadas por objeto (ver Mesh3D::onUpdate) -- este objeto
// solo se encola aquí, se dibuja en FlushObjectShaderQueue() DESPUES de FlushOpaqueQueue() para
// que su escritura (con vértices ya desplazados por su propio vertex shader) sea la que quede, y
// no al revés.
void ComponentRender::EnqueueObjectShaders(Mesh3D *o)
{
    objectShaderQueue.push_back(o);
}

// Etiqueta de superficie (Mesh3D::surfaceMask, 0..1): un pase propio DESPUES de todo el G-Buffer, en el mismo FBO, con
// COLOR_ATTACHMENT4 (R8) como unico draw buffer y la profundidad del G-Buffer en solo lectura (GL_LEQUAL, sin escribir). Asi un objeto
// que tape al etiquetado deja ese pixel a 0, sin que ningun otro escritor del G-Buffer tenga que saber de la etiqueta. Sin etiquetados
// no se dibuja nada; solo el frame siguiente a tener alguno borra la textura.
void ComponentRender::EnqueueSurfaceMask(Mesh3D *o)
{
    surfaceMaskQueue.push_back(o);
}

void ComponentRender::FlushSurfaceMaskQueue()
{
    if (surfaceMaskQueue.empty() && !surfaceMaskDirty) return;

    auto *window = Components::get()->Window();
    const auto &gBuffer = window->getGBuffer();
    glBindFramebuffer(GL_FRAMEBUFFER, gBuffer.FBO);   // bind explicito: glDrawBuffers es estado DEL FBO y la cache de FBO puede estar desfasada
    setLastFrameBufferUsed(gBuffer.FBO);
    glViewport(0, 0, window->getWidthRender(), window->getHeightRender());

    static const GLenum maskOnly[1] = { GL_COLOR_ATTACHMENT4 };
    static const GLenum gBufferAttachments[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
    static const GLfloat zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    glDrawBuffers(1, maskOnly);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, zero);   // indice 0 = el unico draw buffer activo = gBuffer.surfaceMask

    for (auto *o : surfaceMaskQueue) {
        Profiler::setDrawObject(&o->getName());
        shaders.shaderOGLSurfaceMask->renderMesh(o, o->getSurfaceMask());
    }
    Profiler::setDrawObject(nullptr);

    glDrawBuffers(3, gBufferAttachments);   // estado normal del G-Buffer
    surfaceMaskDirty = !surfaceMaskQueue.empty();
    surfaceMaskQueue.clear();
    InvalidateRenderStateCache();
}

// Ver comentario de EnqueueObjectShaders. Nada que agrupar/instanciar aquí -- cada Mesh3D con
// custom shaders tiene su propia shaderChain (ping-pong FBOs por instancia), no comparte estado
// con las demás entradas de la cola.
void ComponentRender::FlushObjectShaderQueue()
{
    for (auto* o : objectShaderQueue) {
        o->RunObjectShaders();
    }
    objectShaderQueue.clear();
}

// Fase 4b: mismo criterio que EnqueueOpaque, pero para el pase de picking (ShaderOGLColor).
// MOUSE_CLICK_SELECT_OBJECT3D suele estar activo permanentemente (hover picking) -- antes esto
// dibujaba cada submesh al instante, uno por objeto y frame; ahora se encola y se vacía junto al
// resto en FlushPickingQueue().
void ComponentRender::UpdatePickingPassNeeded()
{
    auto *input = Components::get()->Input();
    const glm::mat4 &view = Components::get()->Camera()->getGLMMat4ViewMatrix();
    const int mx = input->getRawMouseX(), my = input->getRawMouseY();
    const bool mouseMoved  = mx != lastPickingMouseX || my != lastPickingMouseY;
    const bool buttonHeld  = input->isLeftMouseButtonPressed() || input->isRightMouseButtonPressed();
    const bool cameraMoved = view != lastPickingView;
    const uint64_t now = SDL_GetTicks64();
    ++framesSincePicking;
    const bool tooOld = framesSincePicking >= PICKING_REFRESH_FRAMES || now - lastPickingTicks >= PICKING_MAX_AGE_MS;
    pickingPassThisFrame = pickingPassForced || mouseMoved || buttonHeld || cameraMoved || tooOld
                           || !Config::get()->MOUSE_CLICK_SELECT_OBJECT3D;
    if (pickingPassThisFrame) {
        pickingPassForced = false;
        framesSincePicking = 0;
        lastPickingTicks = now;
        lastPickingMouseX = mx; lastPickingMouseY = my;
        lastPickingView = view;
    }
}

void ComponentRender::EnqueuePicking(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo)
{
    if (!pickingPassThisFrame) return;
    const double enqueueStart = Profiler::Ticks();
    // Mismo mecanismo que EnqueueOpaque (Fase 1): useFeedbackBuffer==true solo lo pasa
    // Mesh3DAnimation::onUpdate(), señal de "unidad animada" para el picking instanciado con
    // skinning vía TBO (Fase 2) en vez de un feedbackBuffer por-instancia.
    auto* anim = useFeedbackBuffer ? dynamic_cast<Mesh3DAnimation*>(o) : nullptr;

    const auto& meshData = o->getMeshData();
    for (size_t meshIdx = 0; meshIdx < meshData.size(); meshIdx++) {
        const auto& m = meshData[meshIdx];
        if (!m.visibleInFrustum) continue;

        PickingQueueEntry entry;
        entry.o = o;
        entry.vertexBuffer = m.vertexBuffer;
        entry.uvBuffer = m.uvBuffer;
        entry.normalBuffer = m.normalBuffer;
        entry.size = static_cast<int>(m.vertices.size());
        // Unidades animadas: color de picking a nivel de OBJETO (getPickingColor()), no de
        // submesh -- mismo mecanismo que usaba el código antiguo (renderMesh con
        // getPickingColor()). submeshPickingColor (AnimationData::cloneInto) no está
        // garantizado no-cero para todas las instancias/submeshes animados -- un id=0 ahí se
        // interpreta como "nada" en el framebuffer de picking y la unidad queda inseleccionable
        // para siempre. Mesh3D estático sigue usando submeshPickingColor, que sí es fiable.
        entry.color = anim ? o->getPickingColor().toGLM() : m.submeshPickingColor.toGLM();
        entry.fbo = fbo;
        entry.indexBuffer = anim ? 0 : m.indexBuffer;
        entry.indexCount = anim ? 0 : m.indexCount;
        if (anim) {
            const auto& boneCache = anim->getBoneTransformCache(meshIdx);
            if (!boneCache.empty()) {
                entry.isSkinned = true;
                entry.vertexBoneDataBuffer = m.vertexBoneDataBuffer;
                entry.boneMatrices = &boneCache;
                entry.boneCount = static_cast<int>(boneCache.size());
            }
        }
        pickingQueue.push_back(entry);
    }
    pickingEnqueueSeconds += Profiler::Ticks() - enqueueStart;
}

// Ordena por vertexBuffer -- mismo motivo que en el opaco: misma malla compartida (Fase 2.1) =
// mismo vertexBuffer. El color NO entra en la comparación de batch (a diferencia de texId/alpha
// en FlushOpaqueQueue): es el dato POR-INSTANCIA que sube junto a la matriz de modelo para poder
// distinguir qué objeto concreto fue pulsado -- nunca se pierde, cada instancia sigue llevando el
// suyo aunque se dibuje en el mismo draw instanciado que otras.
void ComponentRender::FlushPickingQueue()
{
    // CPU del picking: construir la cola (acumulado de todos los EnqueuePicking del frame) y vaciarla.
    // Medidas "PickingEnqueue" / "PickingFlush" en ProfilerLua.snapshot().cpu
    auto &measures = Profiler::get()->getComponentMeasures();
    measures["PickingEnqueue"].diffTime = pickingEnqueueSeconds;
    pickingEnqueueSeconds = 0.0;
    Profiler::StartMeasure(measures, "PickingFlush");
    struct EndFlushMeasure { MeasuresMap &m; ~EndFlushMeasure() { Profiler::EndMeasure(m, "PickingFlush"); } } endFlushMeasure{measures};
    std::sort(pickingQueue.begin(), pickingQueue.end(), [](const PickingQueueEntry &a, const PickingQueueEntry &b) {
        return a.vertexBuffer < b.vertexBuffer;
    });

    auto sameBatch = [](const PickingQueueEntry &a, const PickingQueueEntry &b) {
        return a.vertexBuffer == b.vertexBuffer && a.uvBuffer == b.uvBuffer &&
               a.normalBuffer == b.normalBuffer && a.indexBuffer == b.indexBuffer &&
               a.indexCount == b.indexCount && a.fbo == b.fbo &&
               a.isSkinned == b.isSkinned && a.vertexBoneDataBuffer == b.vertexBoneDataBuffer &&
               a.boneCount == b.boneCount;
    };

    auto* colorShader = getShaders()->shaderOGLColor;
    size_t i = 0;
    while (i < pickingQueue.size()) {
        size_t j = i + 1;
        while (j < pickingQueue.size() && sameBatch(pickingQueue[i], pickingQueue[j])) ++j;

        const auto &first = pickingQueue[i];
        if (first.isSkinned) {
            // Igual que en FlushOpaqueQueue (Fase 1): las entradas skinned van siempre por el
            // camino instanciado, incluso un run de tamaño 1.
            std::vector<glm::mat4> models;
            std::vector<glm::vec3> colors;
            std::vector<glm::mat4> allBoneMatrices;
            models.reserve(j - i);
            colors.reserve(j - i);
            allBoneMatrices.reserve((j - i) * first.boneCount);
            for (size_t k = i; k < j; k++) {
                models.push_back(pickingQueue[k].o->getModelMatrix());
                colors.push_back(pickingQueue[k].color);
                const auto &bones = *pickingQueue[k].boneMatrices;
                allBoneMatrices.insert(allBoneMatrices.end(), bones.begin(), bones.end());
            }
            colorShader->RenderColorInstancedSkinned(
                first.vertexBuffer, first.uvBuffer, first.normalBuffer, first.vertexBoneDataBuffer,
                first.size, first.fbo, first.boneCount, models, colors, allBoneMatrices
            );
        } else if (j - i == 1) {
            colorShader->RenderColor(
                first.o->getModelMatrix(), first.vertexBuffer, first.uvBuffer, first.normalBuffer,
                first.size, Color(first.color.r, first.color.g, first.color.b, 1.0f), false, first.fbo,
                first.indexBuffer, first.indexCount
            );
        } else {
            std::vector<glm::mat4> models;
            std::vector<glm::vec3> colors;
            models.reserve(j - i);
            colors.reserve(j - i);
            for (size_t k = i; k < j; k++) {
                models.push_back(pickingQueue[k].o->getModelMatrix());
                colors.push_back(pickingQueue[k].color);
            }
            colorShader->RenderColorInstanced(
                first.vertexBuffer, first.uvBuffer, first.normalBuffer, first.size,
                first.fbo, first.indexBuffer, first.indexCount, models, colors
            );
        }
        i = j;
    }

    if (!pickingQueue.empty()) InvalidateRenderStateCache();
    pickingQueue.clear();
}

void ComponentRender::CreateCameraUBO()
{
    // projection + view, 2 mat4 (64 bytes c/u, alineado a 16 en std140) = 128 bytes, sin huecos.
    glGenBuffers(1, &cameraUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, cameraUBO);
    glBufferData(GL_UNIFORM_BUFFER, 2 * sizeof(glm::mat4), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, cameraUBO);
}

void ComponentRender::UpdateCameraUBO() const
{
    auto camera = Components::get()->Camera();
    glm::mat4 projection = camera->getGLMMat4ProjectionMatrix();
    glm::mat4 view = camera->getGLMMat4ViewMatrix();

    glBindBuffer(GL_UNIFORM_BUFFER, cameraUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(glm::mat4), &projection[0][0]);
    glBufferSubData(GL_UNIFORM_BUFFER, sizeof(glm::mat4), sizeof(glm::mat4), &view[0][0]);
}

void ComponentRender::resizeShadersFramebuffers() const
{
    LOG_SUCCESS("[Render] Resizing framebuffers...");

    shaders.shaderOGLRender->Destroy();
    shaders.shaderOGLImage->Destroy();
    shaders.shaderOGLLine->Destroy();
    shaders.shaderOGLWireframe->Destroy();
    shaders.shaderOGLShading->Destroy();
    shaders.shaderOGLPoints->Destroy();
    shaders.shaderOGLOutline->Destroy();
    shaders.shaderOGLColor->Destroy();
    shaders.shaderOGLParticles->Destroy();
    shaders.shaderOGLDepthMap->Destroy();
    shaders.shaderOGLGBuffer->Destroy();
    shaders.shaderOGLLightPass->Destroy();
    shaders.shaderGroundCircle->Destroy();
    shaders.shaderGroundCircles->Destroy();
    shaders.shaderGroundDecal->Destroy();
    shaders.shaderAxisQuad->Destroy();
    // shaderComputeParticles and shaderGPUParticles own no size-dependent resources
    // (no FBOs). Destroying them here would null their programID/VAO with no
    // rebuild path — they must survive a resize unchanged.

    if (Config::get()->ENABLE_SHADOW_MAPPING) {
        shaders.shaderShadowPass->createSpotLightsDepthTextures((int) shaders.shaderOGLRender->getShadowMappingSpotLights().size());
        shaders.shaderShadowPass->ResetFramebuffers();
    }

    // Scene (post-processing) shaders — code-based ones own a resultFramebuffer
    // and internalTexture that are sized at init.  PostProcessingManager recreates
    // its own ping-pong FBOs separately, but the shader's own FBO/texture and quad
    // matrices must also be updated so the GL state stays consistent after resize.
    for (auto shader : sceneShaders) {
        if (auto *codeShader = dynamic_cast<ShaderOGLCustomCodePostprocessing*>(shader)) {
            codeShader->Destroy();
        }
    }

    // Object shader chains — each Mesh3D owns a Mesh3DShaderChain with its own
    // ping/pong FBOs that mirror the GBuffer layout.  These must be resized too.
    auto window = Components::get()->Window();
    int w = window->getWidthRender();
    int h = window->getHeightRender();
    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto *obj : sceneObjects) {
        auto *mesh = dynamic_cast<Mesh3D*>(obj);
        if (mesh && !mesh->getCustomShaders().empty()) {
            auto *chain = mesh->GetShaderChain();
            if (chain) {
                chain->Resize(w, h);
            }
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ComponentRender::BuildDedupedStaticGeometry(
    const std::vector<glm::vec4> &vertices,
    const std::vector<glm::vec3> &normals,
    const std::vector<glm::vec2> &uvs,
    GLuint &outVertexBuffer,
    GLuint &outUvBuffer,
    GLuint &outNormalBuffer,
    GLuint &outIndexBuffer,
    GLsizei &outIndexCount
)
{
    // Fase 2.2: el stream de entrada esta "expandido" (Assimp se importa sin
    // aiProcess_JoinIdenticalVertices, ver Mesh3D::AssimpLoadGeometryFromFile), asi que suele
    // haber vertices con posicion+uv+normal IDENTICOS repetidos en varias caras. Los deduplicamos
    // aqui por comparacion exacta (mismos floats, no aproximada) y generamos un EBO que preserva
    // el mismo orden/cantidad de triangulos que antes tenia glDrawArrays.
    struct VertexKey {
        glm::vec4 position;
        glm::vec3 normal;
        glm::vec2 uv;
        bool operator==(const VertexKey &o) const {
            return position == o.position && normal == o.normal && uv == o.uv;
        }
    };
    struct VertexKeyHash {
        size_t operator()(const VertexKey &k) const {
            std::hash<float> h;
            size_t seed = 0;
            auto combine = [&](float f) { seed ^= h(f) + 0x9e3779b9u + (seed << 6) + (seed >> 2); };
            combine(k.position.x); combine(k.position.y); combine(k.position.z); combine(k.position.w);
            combine(k.normal.x); combine(k.normal.y); combine(k.normal.z);
            combine(k.uv.x); combine(k.uv.y);
            return seed;
        }
    };

    std::vector<glm::vec4> dedupVertices;
    std::vector<glm::vec3> dedupNormals;
    std::vector<glm::vec2> dedupUvs;
    std::vector<GLuint> indices;
    indices.reserve(vertices.size());
    dedupVertices.reserve(vertices.size());
    dedupNormals.reserve(vertices.size());
    dedupUvs.reserve(vertices.size());

    std::unordered_map<VertexKey, GLuint, VertexKeyHash> lookup;
    lookup.reserve(vertices.size());

    for (size_t i = 0; i < vertices.size(); i++) {
        VertexKey key{vertices[i], normals[i], uvs[i]};
        auto it = lookup.find(key);
        if (it != lookup.end()) {
            indices.push_back(it->second);
            continue;
        }
        auto newIndex = static_cast<GLuint>(dedupVertices.size());
        dedupVertices.push_back(vertices[i]);
        dedupNormals.push_back(normals[i]);
        dedupUvs.push_back(uvs[i]);
        lookup.emplace(key, newIndex);
        indices.push_back(newIndex);
    }

    glGenBuffers(1, &outVertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, outVertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(dedupVertices.size() * sizeof(glm::vec4)), dedupVertices.data(), GL_STATIC_DRAW);

    glGenBuffers(1, &outUvBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, outUvBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(dedupUvs.size() * sizeof(glm::vec2)), dedupUvs.data(), GL_STATIC_DRAW);

    glGenBuffers(1, &outNormalBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, outNormalBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(dedupNormals.size() * sizeof(glm::vec3)), dedupNormals.data(), GL_STATIC_DRAW);

    glGenBuffers(1, &outIndexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, outIndexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLuint)), indices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    outIndexCount = static_cast<GLsizei>(indices.size());
}

void ComponentRender::FillOGLBuffers(std::vector<Mesh3DData> &meshes, bool withFeedbackBuffers)
{
    for (auto &m: meshes) {
        if (m.vertices.empty() || m.uvs.empty() || m.normals.empty()) {
            LOG_ERROR("[FillOGLBuffers] mesh with empty geometry (vertices=%zu uvs=%zu normals=%zu) — skipped",
                m.vertices.size(), m.uvs.size(), m.normals.size());
            continue;
        }

        if (!withFeedbackBuffers) {
            // Pipeline estatico (sin transform feedback): EBO deduplicado, Fase 2.2.
            BuildDedupedStaticGeometry(
                m.vertices, m.normals, m.uvs,
                m.vertexBuffer, m.uvBuffer, m.normalBuffer,
                m.indexBuffer, m.indexCount
            );
            continue;
        }

        glGenBuffers(1, &m.vertexBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, m.vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(m.vertices.size() * sizeof(glm::vec4)), m.vertices.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &m.uvBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, m.uvBuffer);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(m.uvs.size() * sizeof(glm::vec2)), m.uvs.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &m.normalBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, m.normalBuffer);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLuint>(m.normals.size() * sizeof(glm::vec3)), m.normals.data(), GL_STATIC_DRAW);

        // Solo se llega aqui con withFeedbackBuffers == true (el caso false hizo continue arriba).
        glGenBuffers(1, &m.feedbackBuffer);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, m.feedbackBuffer);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, static_cast<GLuint>(m.vertices.size() * sizeof(glm::vec4)), m.vertices.data(), GL_DYNAMIC_COPY);

        glGenBuffers(1, &m.feedbackNormalBuffer);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, m.feedbackNormalBuffer);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, static_cast<GLuint>(m.normals.size() * sizeof(glm::vec3)), m.normals.data(), GL_DYNAMIC_COPY);

        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);
    }
}

void ComponentRender::ClearShadowMaps() const
{
    auto numLights = (int) shaders.shaderOGLRender->getShadowMappingSpotLights().size();

    Components::get()->Render()->ChangeOpenGLFramebuffer(shaders.shaderShadowPass->getDirectionalLightDepthMapFBO());
    glClear(GL_DEPTH_BUFFER_BIT);

    if (numLights <= 0) return;

    Components::get()->Render()->ChangeOpenGLFramebuffer(shaders.shaderShadowPass->getSpotLightsDepthMapsFBO());
    glClear(GL_DEPTH_BUFFER_BIT);

    for (int i = 0; i < numLights; i++) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shaders.shaderShadowPass->getSpotLightsShadowMapArrayTextures(), 0, i);
        glClear(GL_DEPTH_BUFFER_BIT);
    }
}

void ComponentRender::RunShadowPass() const
{
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "ShadowPass");
    Profiler::get()->StartGpuMeasure("ShadowPass");

    if (!Config::get()->ENABLE_SHADOW_MAPPING || !Config::get()->ENABLE_LIGHTS) {
        Profiler::get()->EndGpuMeasure("ShadowPass");
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "ShadowPass");
        return;
    }

    auto shadowPass  = shaders.shaderShadowPass;
    auto shaderRender = shaders.shaderOGLRender;

    std::vector<Mesh3D*> casters;
    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto* obj : sceneObjects) {
        if (!obj->isEnabled() || obj->isRenderHidden()) continue;

        if (auto* anim = dynamic_cast<Mesh3DAnimation*>(obj)) {
            if (anim->isEnableLights() && anim->getRenderSettings().shadowMap)
                casters.push_back(anim);
            continue;
        }
        if (auto* mesh = dynamic_cast<Mesh3D*>(obj)) {
            if (mesh->hasInstances()) continue;   // con lista de instancias no proyecta sombra (v1)
            if (mesh->isEnableLights() && mesh->getRenderSettings().shadowMap)
                casters.push_back(mesh);
        }
    }

    if (!casters.empty()) {
        // AABB mundial por submesh, calculado una vez por caster/frame y reutilizado
        // para cullear contra el frustum de CADA luz (direccional y cada spot), en vez
        // del frustum de cámara: un caster fuera de cámara puede seguir proyectando
        // sombra sobre algo visible, así que la cámara no es el frustum correcto aquí.
        std::vector<std::vector<AABB3D>> casterSubmeshWorldAabbs;
        casterSubmeshWorldAabbs.reserve(casters.size());
        for (auto* mesh : casters) {
            // Mallas con geometría de sombra combinada: se cullean enteras (drawCastersInstanced)
            if (shadowMergeEnabled && dynamic_cast<Mesh3DAnimation*>(mesh) == nullptr && mesh->getShadowMerged() != nullptr) {
                casterSubmeshWorldAabbs.emplace_back();
                continue;
            }
            glm::mat4 model = mesh->getModelMatrix();
            std::vector<AABB3D> submeshAabbs;
            submeshAabbs.reserve(mesh->getMeshData().size());
            for (const auto& m : mesh->getMeshData()) {
                AABB3D worldAabb;
                for (int i = 0; i < 8; i++) {
                    glm::vec4 wp = model * glm::vec4(m.localAabb.vertices[i].toGLM(), 1.0f);
                    worldAabb.vertices[i] = Vertex3D(wp.x / wp.w, wp.y / wp.w, wp.z / wp.w);
                }
                submeshAabbs.push_back(worldAabb);
            }
            casterSubmeshWorldAabbs.push_back(std::move(submeshAabbs));
        }

        shadowPass->renderSceneDirectionalLight(casters, casterSubmeshWorldAabbs, shaderRender->getDirectionalLight());

        const auto& spotLights = shaderRender->getShadowMappingSpotLights();
        for (int i = 0; i < static_cast<int>(spotLights.size()); i++) {
            shadowPass->renderSceneSpotLight(casters, casterSubmeshWorldAabbs, spotLights[i], i);
        }
    }

    Profiler::get()->EndGpuMeasure("ShadowPass");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "ShadowPass");
}

void ComponentRender::LightPass() const
{
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "LightPass");
    Profiler::get()->StartGpuMeasure("LightPass");

    auto window = Components::get()->Window();
    auto gBuffer = window->getGBuffer();
    auto globalBuffer = window->getGlobalBuffers();

    int widthWindow = window->getWidthRender();
    int heightWindow = window->getHeightRender();
    glViewport(0,0, widthWindow, heightWindow);

    shaders.shaderOGLLightPass->FillSpotLightsMatricesUBO();

    if (Config::get()->ENABLE_LIGHTS) {
        shaders.shaderOGLLightPass->render(
            gBuffer.positions,
            gBuffer.normals,
            gBuffer.albedo,
            shaders.shaderOGLRender->getDirectionalLight(),
            shaders.shaderShadowPass->getDirectionalLightDepthTexture(),
            shaders.shaderOGLRender->getNumPointLights(),
            shaders.shaderOGLRender->getNumSpotLights(),
            shaders.shaderShadowPass->getSpotLightsShadowMapArrayTextures(),
            (int) shaders.shaderOGLRender->getShadowMappingSpotLights().size(),
            globalBuffer.sceneFBO,
            gBuffer.emission,
            emissionUsedThisFrame
        );
    }

    Profiler::get()->EndGpuMeasure("LightPass");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "LightPass");
}

void ComponentRender::FlipBuffersToGlobal() const
{
    Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), "FlipBuffersToGlobal");
    Profiler::get()->StartGpuMeasure("FlipBuffersToGlobal");

    auto window = Components::get()->Window();
    auto gBuffer = window->getGBuffer();
    auto globalBuffer = window->getGlobalBuffers();

    int w = window->getWidthRender();
    int h = window->getHeightRender();

    ComponentWindow::ResetOpenGLSettings();

    if (Config::get()->ENABLE_TRIANGLE_MODE_DEPTHMAP) {
        shaders.shaderOGLDepthMap->Render(gBuffer.depth, globalBuffer.foregroundFBO);
    }

    if (Config::get()->TRIANGLE_MODE_PICKING_COLORS) {
        shaders.shaderOGLImage->renderTexture(
            window->getPickingColorFramebuffer().rbgTexture, 0, 0, w, h, w, h, 1, true, globalBuffer.foregroundFBO
        );
    }

    Components::get()->Collisions()->DrawDebugCache();

    Profiler::get()->EndGpuMeasure("FlipBuffersToGlobal");
    Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), "FlipBuffersToGlobal");
}

void ComponentRender::MoveSceneShaderUp(ShaderBaseCustom* shader)
{
    if (!shader || sceneShaders.size() < 2)
        return;

    auto it = std::find(sceneShaders.begin(), sceneShaders.end(), shader);

    // No encontrado o ya está arriba
    if (it == sceneShaders.end() || it == sceneShaders.begin())
        return;

    std::iter_swap(it, it - 1);
}

void ComponentRender::MoveSceneShaderDown(ShaderBaseCustom* shader)
{
    if (!shader || sceneShaders.size() < 2)
        return;

    auto it = std::find(sceneShaders.begin(), sceneShaders.end(), shader);

    // No encontrado o ya está abajo
    if (it == sceneShaders.end() || it == sceneShaders.end() - 1)
        return;

    std::iter_swap(it, it + 1);
}

ComponentRender::~ComponentRender()
{
    for (auto &s: sceneShaders) {
        delete s;
    }

    delete uiManager;
    delete glyphAtlas;
    delete textWriter;
}

void ComponentRender::clearEngineCache()
{
    imageCache.resetStats();
    modelDataCache.resetStats();
    animationDataCache.resetStats();
    scriptDataCache.resetStats();
    imageCache.clear();
    modelDataCache.clear();
    animationDataCache.clear();
    scriptDataCache.clear();
}
