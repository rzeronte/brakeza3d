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
// Created by darkhead on 8/1/20.
//

#ifndef BRAKEDA3D_COMPONENTRENDER_H
#define BRAKEDA3D_COMPONENTRENDER_H

#include <vector>
#include <map>
#include <unordered_map>
#include <string>
#include "Component.h"
#include "../Render/Image.h"
#include "../Render/Triangle3D.h"
#include "../Render/TextWriter.h"
#include "../Render/RenderQueueEntry.h"
#include "../Render/PickingQueueEntry.h"
#include "../Render/GlyphAtlas.h"
#include "../Render/SelectionManager.h"
#include "../Loaders/ProjectLoader.h"
#include "../Loaders/SceneLoader.h"
#include "../OpenGL/ShaderOGLImage.h"
#include "../OpenGL/ShaderOGLUIBatch.h"
#include "../OpenGL/ShaderOGLRenderForward.h"
#include "../OpenGL/Quad/ShaderOGLLine.h"
#include "../OpenGL/ShaderOGLWire.h"
#include "../OpenGL/ShaderOGLShading.h"
#include "../OpenGL/ShaderOGLPoints.h"
#include "../OpenGL/Quad/ShaderOGLOutline.h"
#include "../OpenGL/ShaderOGLColor.h"
#include "../OpenGL/ShaderOGLParticles.h"
#include "../OpenGL/Quad/ShaderOGLDepthMap.h"
#include "../OpenGL/Quad/ShaderOGLTint.h"
#include "../OpenGL/ShaderOGLLine3D.h"
#include "../OpenGL/ShaderOGLBonesTransforms.h"
#include "../OpenGL/Quad/ShaderOGLGrid.h"
#include "../OpenGL/ShaderOGLGroundCircle.h"
#include "../OpenGL/ShaderOGLGroundCircles.h"
#include "../OpenGL/ShaderOGLGroundDecal.h"
#include "../OpenGL/ShaderOGLAxisQuad.h"
#include "../OpenGL/ShaderOGLRect.h"
#include "../OpenGL/ShaderOGLCircle2D.h"
#include "../OpenGL/ShaderOGLRenderDeferred.h"
#include "../OpenGL/ShaderOGLSurfaceMask.h"
#include "../OpenGL/Quad/ShaderOGLLightPass.h"
#include "../OpenGL/ShaderOGLShadowPass.h"
#include "../OpenGL/Quad/ShaderOGLShadowPassDebugLight.h"
#include "../OpenGL/ShaderOGLComputeParticles.h"
#include "../OpenGL/ShaderOGLGPUParticles.h"
#include "../Render/UI/UIManager.h"

struct FrustumPlane {
    float nx, ny, nz, d;
};

struct Shaders {
    ShaderOGLRenderForward *shaderOGLRender = nullptr;
    ShaderOGLImage *shaderOGLImage = nullptr;
    ShaderOGLLine *shaderOGLLine = nullptr;
    ShaderOGLWire *shaderOGLWireframe = nullptr;
    ShaderOGLLine3D *shaderOGLLine3D = nullptr;
    ShaderOGLShading *shaderOGLShading = nullptr;
    ShaderOGLPoints *shaderOGLPoints = nullptr;
    ShaderOGLOutline *shaderOGLOutline = nullptr;
    ShaderOGLColor *shaderOGLColor = nullptr;
    ShaderOGLSurfaceMask *shaderOGLSurfaceMask = nullptr;
    ShaderOGLParticles *shaderOGLParticles = nullptr;
    ShaderOGLDepthMap *shaderOGLDepthMap = nullptr;
    ShaderOGLBonesTransforms *shaderOGLBonesTransforms = nullptr;
    ShaderOGLRenderDeferred *shaderOGLGBuffer = nullptr;
    ShaderOGLLightPass *shaderOGLLightPass = nullptr;
    ShaderOGLShadowPass *shaderShadowPass = nullptr;
    ShaderOGLShadowPassDebugLight *shaderShadowPassDebugLight = nullptr;
    ShaderOGLGrid *shaderOGLGrid = nullptr;
    ShaderOGLGroundCircle        *shaderGroundCircle      = nullptr;
    ShaderOGLGroundCircles       *shaderGroundCircles     = nullptr;
    ShaderOGLGroundDecal         *shaderGroundDecal       = nullptr;
    ShaderOGLAxisQuad            *shaderAxisQuad          = nullptr;
    ShaderOGLRect                *shaderOGLRect           = nullptr;
    ShaderOGLComputeParticles    *shaderComputeParticles  = nullptr;
    ShaderOGLGPUParticles        *shaderGPUParticles      = nullptr;
    ShaderOGLCircle2D            *shaderCircle2D          = nullptr;
    ShaderOGLUIBatch             *shaderUIBatch           = nullptr;   // UI por lotes (textos de widgets)
};

class ComponentRender : public Component
{
    int fps = 0;
    bool uiBatchingEnabled = true;
    bool uiQuadBatchingEnabled = true;   // imágenes/marcos/rects de widgets al lote (2026-10-10)
    bool shadowMergeEnabled = true;      // geometría de sombra combinada por modelo (ShadowMergedGeometry, ModelData.h)
    int  uiDeferDepth = 0;               // > 0 mientras UIManager pinta un widget (UIDeferScope)
    bool uiRectOverBlend = false;        // rects translúcidos con la mezcla de las imágenes (UIManager::drawWidgetInstances)
    [[nodiscard]] bool batchUIQuads() const;   // ¿imagen/rect de widget al lote ahora mismo?
    int fpsFrameCounter = 0;
    float frameTime = 0.f;
    inline static float sortFrameTime = 0.f;

    GLuint lastFrameBufferUsed = 0;
    GLuint lastProgramUsed = 0;

    // Caché de estado GL compartida SOLO entre ShaderOGLRenderDeferred/Forward (los dos que
    // dibujan por submesh, cientos/miles de veces por frame -- ver Fase 1.1.1 del plan de
    // rendimiento). rsValid=false fuerza el próximo Apply* a emitir la llamada GL real sin
    // fiarse del valor cacheado -- se pone a false en cada frontera real (antes del bucle de
    // GBuffer, antes del de transparencias) para no heredar estado de otro paso/frame.
    bool rsValid     = false;
    bool rsDepthTest = true;
    bool rsDepthMask = true;
    bool rsBlend     = true;
    bool rsCull      = true;
    GLenum rsDepthFunc = GL_LESS;
    GLenum rsBlendSrc  = GL_SRC_ALPHA;
    GLenum rsBlendDst  = GL_ONE_MINUS_SRC_ALPHA;

    // Fase 3 (Etapa 1): cola de opacos, solo Mesh3D estático/Deferred por ahora. Se vacía al
    // principio de la Pasada 2 de onUpdateSceneObjects() y se consume (ordenada) al final de esa
    // misma pasada -- nunca sobrevive entre frames, no hace falta limpiarla en ningún otro sitio.
    std::vector<RenderQueueEntry> opaqueQueue;

    // Mesh3D con emisión activa: se dibujan en el G-Buffer DESPUÉS de todo lo demás (opacos y
    // custom shaders de objeto), con el 4º draw buffer (gBuffer.emission) activado solo para ellos.
    // Al ser los últimos, el depth test garantiza que solo escriben emisión donde son lo más
    // cercano -- nadie puede taparlos después dejando emisión obsoleta en ese píxel.
    std::vector<RenderQueueEntry> emissiveQueue;
    bool emissionUsedThisFrame = false;   // lo lee LightPass() para saltarse la lectura de gEmission
    bool objectShaderEmissionThisFrame = false;   // algun mesh en objectShaderQueue escribe gEmission desde su shader de nodos

    // Fase 4b: misma idea que opaqueQueue pero para el pase de picking (ShaderOGLColor). Mismo
    // ciclo de vida -- vive solo dentro de un frame.
    std::vector<PickingQueueEntry> pickingQueue;
    // Pase de picking a demanda: solo se redibuja si el raton se movio, hay un boton pulsado, la camara cambio, se
    // recreo el FBO o la imagen tiene ya PICKING_REFRESH_FRAMES frames o PICKING_MAX_AGE_MS (lo que hay bajo un raton
    // quieto tambien se mueve: unidades andando, objetos que aparecen o se borran). Si no, el FBO de picking conserva
    // la imagen anterior (no se limpia) y los clics la leen: con raton y camara quietos solo puede diferir en lo que se
    // haya movido en ese intervalo, y nunca tiene mas de PICKING_MAX_AGE_MS.
    static constexpr int PICKING_REFRESH_FRAMES = 4;
    static constexpr uint64_t PICKING_MAX_AGE_MS = 100;
    bool pickingPassThisFrame = true;
    bool pickingPassForced = true;
    int framesSincePicking = 0;
    uint64_t lastPickingTicks = 0;
    int lastPickingMouseX = -1, lastPickingMouseY = -1;
    glm::mat4 lastPickingView = glm::mat4(0.0f);
    double pickingEnqueueSeconds = 0.0;   // CPU acumulada de EnqueuePicking en el frame (profiler: "PickingEnqueue")

    // Mesh3D con custom shaders (p.ej. WaterRTS) deben escribir su G-Buffer DESPUES del pase
    // opaco normal, no entrelazados objeto-a-objeto -- si no, un objeto que se procesa antes que
    // otros en sceneObjects pinta su shader custom y luego FlushOpaqueQueue() (al final de la
    // pasada) lo repinta encima con el material por defecto sin animar. Mismo ciclo de vida que
    // opaqueQueue/pickingQueue -- vive solo dentro de un frame.
    std::vector<Mesh3D*> objectShaderQueue;

    // Etiqueta de superficie (Mesh3D::surfaceMask): los Mesh3D con etiqueta > 0 se encolan en onUpdate y FlushSurfaceMaskQueue() los
    // dibuja una vez acabado el G-Buffer. surfaceMaskDirty = la textura del frame anterior tiene contenido y hay que borrarla aunque
    // este frame no haya ninguno.
    std::vector<Mesh3D*> surfaceMaskQueue;
    bool surfaceMaskDirty = false;

    // CameraBlock UBO (binding point 3; 0-2 los usan los UBOs de luces de ShaderOGLRenderForward).
    // Compartido por GBuffer/Render/Color: se rellena UNA vez por frame en vez de subir
    // projection/view como uniforms sueltos en cada draw.
    GLuint cameraUBO = 0;

    SelectionManager selection;

    TextWriter *textWriter = nullptr;
    GlyphAtlas *glyphAtlas = nullptr;
    SceneLoader sceneLoader;
    ProjectLoader projectLoader;
    std::map<std::string, ShaderCustomType> ShaderTypesMapping = {
        {"Postprocessing", SHADER_POSTPROCESSING},
        {"Mesh3D", SHADER_OBJECT},
        {"NodeMesh3D", SHADER_NODE_OBJECT},
        {"NodePostProcessing", SHADER_NODE_POSTPROCESSING},
    };

    std::vector<ShaderBaseCustom*> sceneShaders;
    std::unordered_map<unsigned int, std::pair<Mesh3D*, std::string>> submeshRegistry;
    std::unordered_map<std::string, Image*> renderImageCache;

    Shaders shaders;

    UIManager* uiManager{nullptr};
public:
    ComponentRender() = default;
    ~ComponentRender() override;

    void onStart() override;
    void preUpdate() override;
    void onUpdate() override;
    void postUpdate() override;
    void onEnd() override;
    void RegisterShaders();
    void onSDLPollEvent(SDL_Event *event, bool &finish) override;
    void UpdateFPS();
    void setSelectedObject(Object3D *o);
    void addToSelection(Object3D *o);
    void removeFromSelection(const Object3D *o);
    void clearSelection();
    void DrawSelectionBox() const;
    void DrawSelectionRectFill() const;
    void clearRightClickedObject();
    void clearLeftClickedObject();
    void registerSubmesh(unsigned int id, Mesh3D *mesh, const std::string &name);
    void unregisterSubmeshes(Mesh3D *mesh);
    ShaderBaseCustom* LoadShaderIntoScene(const std::string &name);
    void AddShaderToScene(ShaderBaseCustom *shader);
    void RemoveSceneShaderByIndex(int index);
    void RemoveSceneShader(const ShaderBaseCustom *);
    void clearSceneShaders();
    void setGlobalIlluminationDirection(Vertex3D d) const;
    void setGlobalIlluminationAmbient(Vertex3D a) const;
    void setGlobalIlluminationDiffuse(Vertex3D d) const;
    void setGlobalIlluminationSpecular(Vertex3D s) const;
    [[nodiscard]] Vertex3D getGlobalIlluminationDirection() const;
    [[nodiscard]] Vertex3D getGlobalIlluminationAmbient() const;
    [[nodiscard]] Vertex3D getGlobalIlluminationDiffuse() const;
    [[nodiscard]] Vertex3D getGlobalIlluminationSpecular() const;
    [[nodiscard]] Object3D* getSelectedObject() const;
    [[nodiscard]] const std::vector<Object3D*>& getSelectedObjects() const;
    [[nodiscard]] bool isObjectInSelection(const Object3D *o) const;
    [[nodiscard]] bool hasMultipleSelected() const;
    [[nodiscard]] Object3D* getLastRightClickedObject() const;
    [[nodiscard]] std::string getLastRightClickedSubmeshName() const;
    [[nodiscard]] Object3D* getLastLeftClickedObject() const;
    [[nodiscard]] std::string getLastLeftClickedSubmeshName() const;
    [[nodiscard]] std::pair<Mesh3D*, std::string> getSubmeshEntry(unsigned int id) const;
    [[nodiscard]] ShaderBaseCustom *getSceneShaderByLabel(const std::string& name) const;
    void DrawLine(const Vertex3D &from, const Vertex3D &to, const Color &c) const;
    void DrawLine2D(int x1, int y1, int x2, int y2, const Color &c, float weight) const;
    void DrawFilledRect(int x, int y, int w, int h, const Color &c) const;
    void DrawFilledRectToFB(int x, int y, int w, int h, const Color &c, const std::string &fb) const;
    // Vacía el lote de UI pendiente (ShaderOGLUIBatch). Lo llama cualquier dibujo inmediato de la UI
    // antes de pintar, para que el orden de pintado no cambie.
    void flushUIBatch() const;
    // Interruptor del dibujado por lotes de la UI (diagnóstico/A-B: Tests/HudPerfProbe.lua). false =
    // los textos de los widgets se dibujan al momento, como antes.
    void setUIBatching(bool enabled)                                      { uiBatchingEnabled = enabled; if (!enabled) flushUIBatch(); }
    [[nodiscard]] bool isUIBatching() const                               { return uiBatchingEnabled; }
    // Imágenes, marcos 9-slice y rectángulos de los widgets también al lote (2026-10-10). Solo mientras
    // UIManager pinta un widget (UIDeferScope): fuera de un widget (p.ej. dibujos sueltos desde Lua)
    // siguen siendo inmediatos, y al cerrar el widget más externo el lote se vacía -- el orden de
    // pintado respecto al resto del frame no cambia. false = dibujo inmediato como antes (A/B).
    void setUIQuadBatching(bool enabled)                                  { uiQuadBatchingEnabled = enabled; if (!enabled) flushUIBatch(); }
    [[nodiscard]] bool isUIQuadBatching() const                           { return uiQuadBatchingEnabled; }
    void setShadowMergeEnabled(bool enabled)                              { shadowMergeEnabled = enabled; }   // A/B (sonda)
    [[nodiscard]] bool isShadowMergeEnabled() const                       { return shadowMergeEnabled; }
    struct UIDeferScope {
        ComponentRender* r;
        explicit UIDeferScope(ComponentRender* render) : r(render) { if (r) r->uiDeferDepth++; }
        ~UIDeferScope() { if (r && --r->uiDeferDepth == 0) r->flushUIBatch(); }
        UIDeferScope(const UIDeferScope&) = delete;
        UIDeferScope& operator=(const UIDeferScope&) = delete;
    };
    // Mientras está activo, los rects translúcidos de los widgets van al lote con la mezcla de las
    // imágenes (mismo color; alfa de la capa con el operador "over") en vez de partir la tanda. Solo
    // para UIManager::drawWidgetInstances, donde se alternan imagen y barra en cada copia.
    void setUIRectOverBlend(bool on)                                      { uiRectOverBlend = on; }
    [[nodiscard]] bool isUIRectOverBlend() const                          { return uiRectOverBlend; }
    void DrawWidgetCacheToFB(GLuint tex, int rW, int rH, const std::string& fb, float alpha = 1.0f) const;
    // Región de una textura de FBO (UIManager: celda del atlas de variantes) en px del DESTINO, UV
    // (u0,v0) arriba-izquierda. Al lote de UI si está activo; si no, dibujo inmediato.
    void DrawUITextureRegionToFB(GLuint tex, int x, int y, int w, int h,
                                 float u0, float v0, float u1, float v1, const std::string& fb, float alpha) const;
    // w/h: size of the override FBO (a widget cache), so the 2D draw helpers map onto it; 0 = the
    // size of the layer that was asked for
    static void setFBOOverride(GLuint fbo, int w = 0, int h = 0);
    static void clearFBOOverride();
    // Real pixel size of a 2D draw target: "ui" is WINDOW sized (ImGui draws there too), the other
    // layers are RENDER sized; an active FBO override reports its own size. The 2D helpers map
    // window-px coordinates onto it (before, they always assumed render size: with a render
    // resolution different from the window, the RTS UI ended squeezed in a corner).
    static void getTargetSize(const std::string& fb, int& w, int& h);
    // Sets glViewport to (w, h) for a draw into a target whose size differs from the render
    // resolution and puts the render-size viewport back on destruction (the rest of the frame
    // assumes it). No-op when the target is render sized -- the usual case.
    struct ScopedTargetViewport {
        bool changed{false};
        int rw{0}, rh{0};
        ScopedTargetViewport(int w, int h);
        ~ScopedTargetViewport();
        ScopedTargetViewport(const ScopedTargetViewport&) = delete;
        ScopedTargetViewport& operator=(const ScopedTargetViewport&) = delete;
    };
    static GLuint resolveEffectiveFBO(const std::string& fb);
    void DrawImage2D(const std::string &path, int x, int y, int w, int h);
    void DrawImage2DToFB(const std::string &path, int x, int y, int w, int h, const std::string &fb, float alpha = 1.0f);
    // flipX: espeja la imagen en horizontal; tintR/G/B: multiplican la textura (1 = sin tinte). Solo en el camino por lotes (batchUIQuads).
    void DrawImage2DFromImageToFB(Image *img, int x, int y, int w, int h, const std::string &fb, float alpha = 1.0f,
                                  bool flipX = false, float tintR = 1.0f, float tintG = 1.0f, float tintB = 1.0f);
    // Image rotated angleDeg degrees (clockwise on screen) around (x + w*pivotX, y + h*pivotY). (x,y,w,h) in window px.
    // Goes through the UI batch (flushed right away when not batching), e.g. gauge needles in a widget.
    void DrawImage2DRotatedToFB(Image *img, float x, float y, float w, float h, float angleDeg, float pivotX, float pivotY,
                                const std::string &fb, float alpha = 1.0f, bool flipX = false,
                                float tintR = 1.0f, float tintG = 1.0f, float tintB = 1.0f);
    // 9-slice: corners keep their size, edges stretch along one axis, center stretches both.
    // (x,y,w,h) in window px; slice L/T/R/B in IMAGE px; sliceScale = screen (window) px per image px.
    void DrawImage2DNineSliceToFB(Image *img, float x, float y, float w, float h,
                                  const float slice[4], float sliceScale, const std::string &fb, float alpha = 1.0f);
    void DrawImage2DFromImage(Image *img, int x, int y, int w, int h) const;
    Image* getOrLoadImage(const std::string &path);
    [[nodiscard]] GLuint getImageGLTexture(const std::string& path);
    void drawGroundCircle(Object3D* obj, float r, float g, float b, float a, float radius) const;
    void drawGroundCircle(Object3D* obj, float r, float g, float b, float a, float radius, float thickness) const;
    void drawGroundCircleToFB(Object3D* obj, float r, float g, float b, float a, float radius, const std::string& fb) const;
    // Tanda de círculos de suelo (o discos blob si filled) en una sola llamada de dibujo, en el framebuffer fb ("scene", "ui"...).
    // data = count * 9 floats consecutivos: x, y, z, radio, r, g, b, a, grosor (mismo resultado que drawGroundCircle/Blob uno a uno)
    void drawGroundCircles(const float* data, size_t count, const std::string& fb, bool filled) const;
    void drawGroundBlob(Object3D* obj, float r, float g, float b, float a, float radius) const;
    void drawGroundBlobToFB(Object3D* obj, float r, float g, float b, float a, float radius, const std::string& fb) const;
    void drawOutlineSubmesh(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a, float thickness) const;
    // Tinte de color translúcido (a = opacidad del tinte) sobre un submesh, en la capa foreground.
    void drawFillSubmesh(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a) const;
    // Tinte translucido del cuerpo entero (Mesh3DAnimation con la pose horneada, o Mesh3D) en foreground, sin test de profundidad: se ve a traves de lo que lo tape
    void drawFillObject(Object3D* obj, float r, float g, float b, float a) const;
    // Contorno del cuerpo entero (Mesh3DAnimation o Mesh3D) en foreground, sin test de profundidad: se ve a traves de lo que lo tape
    void drawOutlineObject(Object3D* obj, float r, float g, float b, float a, float thickness) const;
    void clearOutlineBatch() const;
    void drawOutlineSubmeshBatch(Object3D* obj, const std::string& submeshName, float r, float g, float b, float a, float thickness) const;
    void flushOutlines() const;
    [[nodiscard]] Vertex3D getSubmeshCenter(Object3D* obj, const std::string& submeshName) const;
    // Size (x, y, z = width, height, depth) of a submesh's world AABB; zero if the submesh is unknown.
    [[nodiscard]] Vertex3D getSubmeshSize(Object3D* obj, const std::string& submeshName) const;
    // Highest point of a submesh, in world space, lying over its upper surface.
    // Y = top of the submesh's world AABB. XZ = the AABB centre when it is over the surface, otherwise (concave
    // footprints: L, U, T...) the centroid of the nearest surface triangle.
    // Surface = triangles facing up (|normal.y| >= minUpFacing) with their centroid in the upper part of the
    // submesh (centroid Y >= minY + minHeightFraction * height).
    // Falls back to the AABB top when no triangle qualifies (e.g. minHeightFraction > 1); returns the object
    // position if the submesh is unknown.
    [[nodiscard]] Vertex3D getSubmeshTop(Object3D* obj, const std::string& submeshName,
                                         float minHeightFraction = 0.5f, float minUpFacing = 0.5f) const;
    // Path over the flat roof of a submesh from (fromX, fromZ) to the reachable roof point closest (XZ) to (targetX, targetZ). Roof =
    // up-facing triangles within heightTol of the submesh's maximum height, rasterised and eroded by `inset` from the edge; concave roofs
    // are walked around, never crossed. Waypoints exclude the start, are simplified (straight and walkable between consecutive ones) and
    // carry the roof height in y. Empty when already at the best point or the roof can't be rasterised.
    [[nodiscard]] std::vector<Vertex3D> getSubmeshRoofPath(Object3D* obj, const std::string& submeshName, float fromX, float fromZ,
                                                           float targetX, float targetZ, float inset = 0.8f, float heightTol = 1.0f,
                                                           float minUpFacing = 0.7f) const;
    void drawGroundDecal(Object3D* obj, const std::string& texturePath, float r, float g, float b, float a, float radius) const;
    void drawGroundDecalToFB(Object3D* obj, const std::string& texturePath, float r, float g, float b, float a, float radius, const std::string& fb) const;
    void drawAxisQuad(Object3D* obj, float r, float g, float b, float a, float halfSize, ShaderOGLAxisQuad::Axis axis = ShaderOGLAxisQuad::AXIS_Y) const;
    void drawAxisQuadAt(const Vertex3D& pos, float r, float g, float b, float a, float halfSize, ShaderOGLAxisQuad::Axis axis = ShaderOGLAxisQuad::AXIS_Y) const;
    void DrawCircle3D(Vertex3D center, float radius, float r, float g, float b, float a) const;
    void DrawCircle2D(int x, int y, int size, float r, float g, float b, float a, float numWaves, float speed, float thickness, bool additive = false) const;
    void DrawCircle2DToFB(int x, int y, int size, float r, float g, float b, float a, float numWaves, float speed, float thickness, bool additive, const std::string &fb) const;
    void setLastFrameBufferUsed(GLuint value);
    void setLastProgramUsed(GLuint value);
    void ChangeOpenGLFramebuffer(GLuint);
    void ChangeOpenGLProgram(GLuint);
    void ApplyDepthTest(bool value);
    void ApplyDepthFunc(GLenum value);
    void ApplyDepthMask(bool value);
    void ApplyBlend(bool value);
    void ApplyBlendFunc(GLenum src, GLenum dst);
    void ApplyCulling(bool value);
    void InvalidateRenderStateCache();
    void RestoreDefaultRenderState();
    void EnqueueOpaque(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo);
    void FlushOpaqueQueue();
    void BeginEmission();   // antes de FlushObjectShaderQueue: limpia gEmission si algo va a escribirla (cola emisiva o shaders de objeto)
    void FlushEmissiveQueue();
    void DrawRenderQueue(std::vector<RenderQueueEntry> &queue);
    void EnqueuePicking(Mesh3D *o, bool useFeedbackBuffer, GLuint fbo);
    void UpdatePickingPassNeeded();   // al principio del frame, tras capturar la entrada
    [[nodiscard]] bool isPickingPassThisFrame() const { return pickingPassThisFrame; }
    void requestPickingPass() { pickingPassForced = true; }   // contenido del FBO de picking invalido (p. ej. recreado)
    void FlushPickingQueue();
    void EnqueueObjectShaders(Mesh3D *o);
    void FlushObjectShaderQueue();
    void EnqueueSurfaceMask(Mesh3D *o);
    void FlushSurfaceMaskQueue();   // tras FlushEmissiveQueue: el G-Buffer ya esta completo y su profundidad es la definitiva
    void CreateCameraUBO();
    void UpdateCameraUBO() const;
    void resizeShadersFramebuffers() const;
    void ClearShadowMaps() const;
    void LightPass() const;
    void RunShadowPass() const;
    void FlipBuffersToGlobal() const;
    void MoveSceneShaderUp(ShaderBaseCustom* shader);
    void MoveSceneShaderDown(ShaderBaseCustom* shader);

    void RenderAvatars();
    static bool isAvatarTypeEnabled(ObjectType type);
    [[nodiscard]] Object3D* hitTestAvatar(int screenX, int screenY) const;

    [[nodiscard]] SceneLoader& getSceneLoader()                                                   { return sceneLoader; }
    [[nodiscard]] ProjectLoader& getProjectLoader()                                               { return projectLoader; }
    [[nodiscard]] std::vector<ShaderBaseCustom*>& getSceneShaders()                               { return sceneShaders; }
    [[nodiscard]] Shaders* getShaders()                                                           { return &shaders; }
    [[nodiscard]] ShaderBaseCustom* getSceneShaderByIndex(int i) const                            { return sceneShaders[i]; }
    [[nodiscard]] int getFps() const                                                              { return fps; }
    [[nodiscard]] ShaderOGLDepthMap* getShaderOGLDepthMap() const                                 { return shaders.shaderOGLDepthMap; }
    [[nodiscard]] ShaderOGLRenderDeferred* getShaderOGLRenderDeferred() const                     { return shaders.shaderOGLGBuffer; }
    [[nodiscard]] ShaderOGLLightPass* getShaderOGLLightPass() const                               { return shaders.shaderOGLLightPass; }
    [[nodiscard]] GLuint getLastFrameBufferUsed() const                                           { return lastFrameBufferUsed; }
    [[nodiscard]] GLuint getLastProgramUsed() const                                               { return lastProgramUsed; }
    [[nodiscard]] const std::map<std::string, ShaderCustomType>& getShaderTypesMapping() const    { return ShaderTypesMapping; }
    [[nodiscard]] SelectionManager& getSelectionManager()                                         { return selection; }
    [[nodiscard]] TextWriter* getTextWriter() const                                               { return textWriter; }
    [[nodiscard]] UIManager* getUIManager() const                                                 { return uiManager; }
    [[nodiscard]] GlyphAtlas* getGlyphAtlas() const                                               { return glyphAtlas; }
    static int getLastFrameVisible()                                                              { return lastFrameVisible; }
    static int getLastFrameCulled()                                                               { return lastFrameCulled; }
    static int getLastFrameLightsVisible()                                                        { return lastFrameLightsVisible; }
    static int getLastFrameLightsCulled()                                                         { return lastFrameLightsCulled; }
    static void setLastFrameLightsVisible(int v)                                                  { lastFrameLightsVisible = v; }
    static void setLastFrameLightsCulled(int v)                                                   { lastFrameLightsCulled = v; }

    static bool compareDistances(const Object3D *obj1, const Object3D *obj2);
    static void PostProcessingShadersChain();
    static void FillOGLBuffers(std::vector<Mesh3DData> &meshes, bool withFeedbackBuffers = false);
    static void BuildDedupedStaticGeometry(
        const std::vector<glm::vec4> &vertices,
        const std::vector<glm::vec3> &normals,
        const std::vector<glm::vec2> &uvs,
        GLuint &outVertexBuffer,
        GLuint &outUvBuffer,
        GLuint &outNormalBuffer,
        GLuint &outIndexBuffer,
        GLsizei &outIndexCount
    );
    static void DeleteRemovedObjects();
    static void onUpdateSceneObjects(std::vector<Object3D*> &sceneObjects);
    static void updateFrustum();
    static bool isInFrustum(const Object3D *o, float radiusOverride = -1.0f);
    static void MakeScreenShot(std::string filename = "");
    static ShaderBaseCustom* CreateCustomShaderFromDisk(const ShaderBaseCustomMetaInfo &info, Mesh3D* o);

    inline static FrustumPlane frustumPlanes[6] = {};
    // Proyección de este frame para estimar el tamaño en pantalla de un objeto (LOD de animación): píxeles = radio * lodProjScale / profundidad
    // (perspectiva) o radio * lodProjScale (ortográfica). lodProjScale = P[1][1] * alto de render.
    inline static float lodProjScale = 0.0f;
    inline static bool  lodProjOrtho = false;
    inline static int lastFrameVisible = 0;
    inline static int lastFrameCulled  = 0;
    inline static int lastFrameLightsVisible = 0;
    inline static int lastFrameLightsCulled  = 0;

    // Objetos marcados removed=true en un frame anterior: sacados ya de sceneObjects/index,
    // pero con el delete real diferido un frame (ver DeleteRemovedObjects). Deja una ventana
    // completa de onUpdate() para que cualquier otro objeto con un puntero crudo hacia este
    // (p.ej. ParticleEmitter::followTarget) pueda ver isRemoved()==true en memoria todavía
    // válida y soltar su referencia antes del delete.
    inline static std::vector<Object3D*> pendingDeleteObjects;

    void clearEngineCache();
};

#endif //BRAKEDA3D_COMPONENTRENDER_H