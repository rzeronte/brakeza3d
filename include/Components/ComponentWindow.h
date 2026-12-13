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

#ifndef BRAKEDA3D_COMPONENTWINDOW_H
#define BRAKEDA3D_COMPONENTWINDOW_H

#include <set>
#include <SDL2/SDL_video.h>
#include <SDL2/SDL_render.h>
#include <SDL2/SDL_ttf.h>
#include "Component.h"
#include "ImGuizmo.h"
#include "../OpenGL/Base/SharedOpenGLStructs.h"
#include "../Render/PostProcessingManager.h"


struct Resolution {
    int width;
    int height;
    const char* label;
};

static const Resolution RENDER_RESOLUTIONS[] = {
    {320, 240, "320x240 (Very Low)"},
    {640, 480, "640x480 (Low)"},
    {800, 600, "800x600"},
    {960, 540, "960x540"},
    {1024, 768, "1024x768"},
    {1280, 720, "1280x720 (HD)"},
    {1366, 768, "1366x768"},
    {1600, 900, "1600x900"},
    {1920, 1080, "1920x1080 (Full HD)"},
};

class ComponentWindow : public Component
{
    int widthWindow = Config::get()->screenWidth;
    int heightWindow = Config::get()->screenHeight;
    int widthRender = Config::get()->renderWidth;
    int heightRender = Config::get()->renderHeight;
    bool customRenderResolution = false;

    SDL_Window *window = nullptr;
    // Renderer SOFTWARE fuera de pantalla (ver InitWindow): solo para las APIs que piden un
    // SDL_Renderer (SDL_CreateTextureFromSurface...). NO presenta nada en la ventana.
    SDL_Renderer *renderer = nullptr;
    SDL_Surface *rendererSurface = nullptr;

    TTF_Font *fontDefault = nullptr;

    OpenGLGBuffer gBuffer;
    OpenGLPickingBuffer pickingColorBuffer;
    OpenGLGlobalFramebuffers openGLBuffers;

    PostProcessingManager *postProcessingManager = nullptr;

    ImGuizmo::OPERATION ImGuiOperationGuizmo = ImGuizmo::TRANSLATE;

    Config::ImGUIConfigs ImGuiConfig = Config::ImGUIConfigs::DEFAULT;
    Config::ImGUIConfigs ImGuiConfigChanged = Config::ImGUIConfigs::DEFAULT;

    SDL_GLContext context = nullptr;
    SDL_Surface *applicationIcon = nullptr;
    GLuint renderFBOOverride = 0;

    // PBO para lectura async del picking rect (evita stall de glReadPixels)
    mutable GLuint rectPickingPBO = 0;
    mutable int pendingPBOX1 = 0, pendingPBOY1 = 0;
    mutable int pendingPBOX2 = 0, pendingPBOY2 = 0;
    mutable bool pendingPBOValid = false;

    bool customCursor = false;
    SDL_Cursor* cursor = nullptr;

    int hoverPickRequestX = -1;
    int hoverPickRequestY = -1;
    unsigned int hoverPickResultID = 0;
    GLuint hoverPBO = 0;
    bool hoverPBOPending = false;

    float clearColorR = 0.0f;
    float clearColorG = 0.0f;
    float clearColorB = 0.0f;
    float clearColorA = 0.0f;

public:
    ComponentWindow();
    void onStart() override;
    void preUpdate() override;
    void onUpdate() override;
    void postUpdate() override;
    void onEnd() override;
    void onSDLPollEvent(SDL_Event *event, bool &finish) override;
    void InitFontsTTF();
    void InitWindow();
    void ResetFramebuffer();
    void ClearOGLFrameBuffers() const;
    void CheckForResizeOpenGLWindow(const SDL_Event &e);
    void CreateGBuffer();
    void ResizeGBuffer();
    void UpdateWindowSize();
    void CreateFramebuffers();
    void FlipGlobalToWindow();
    void SaveImGuiCurrentLayout() const;
    void ImGuiOnUpdate();
    void ToggleFullScreen() const;
    void ApplyVSync(bool enabled) const;
    void CreatePickingColorBuffer();
    void ImGuiInitialize(const std::string &configFile);
    void UpdateMouseCursor() const;
    void LoadCursorImage(const std::string &path);
    void scheduleHoverPick(int nx, int ny) { hoverPickRequestX = nx; hoverPickRequestY = ny; }
    [[nodiscard]] unsigned int getHoverPickID() const { return hoverPickResultID; }

    [[nodiscard]] bool isWindowMaximized() const;
    OpenGLGBuffer& getGBuffer()                                             { return gBuffer; }
    OpenGLGlobalFramebuffers &getGlobalBuffers()                            { return openGLBuffers; }
    OpenGLPickingBuffer &getPickingColorFramebuffer()                       { return pickingColorBuffer; }
    [[nodiscard]] int getWidth() const                                      { return widthWindow; }
    [[nodiscard]] int getHeight() const                                     { return heightWindow; }
    [[nodiscard]] int getWidthRender() const                                { return widthRender; }
    [[nodiscard]] int getHeightRender() const                               { return heightRender; }
    // true = resolución de render fija (menú "Render size" o "resolution.locked" del proyecto): al
    // redimensionar la ventana solo cambian la ventana y la UI, el render se queda.
    [[nodiscard]] bool isRenderResolutionLocked() const                     { return customRenderResolution; }
    // Quita el bloqueo (el render vuelve a seguir a la ventana); para bloquear usar setRendererSize()
    void unlockRenderResolution()                                           { customRenderResolution = false; UpdateWindowSize(); }
    [[nodiscard]] GLuint getSceneFramebuffer() const                        { return openGLBuffers.sceneFBO; }
    [[nodiscard]] GLuint getBackgroundFramebuffer() const                   { return openGLBuffers.backgroundFBO; }
    [[nodiscard]] GLuint getUIFramebuffer() const                           { return renderFBOOverride ? renderFBOOverride : openGLBuffers.uiFBO; }
    [[nodiscard]] GLuint getForegroundFramebuffer() const                   { return renderFBOOverride ? renderFBOOverride : openGLBuffers.foregroundFBO; }
    void setRenderFBOOverride(GLuint fbo)                                   { renderFBOOverride = fbo; }
    [[nodiscard]] GLuint getGlobalFramebuffer() const                       { return openGLBuffers.globalFBO; }
    [[nodiscard]] GLuint getSceneTexture() const                            { return openGLBuffers.sceneTexture; }
    [[nodiscard]] GLuint getGlobalTexture() const                           { return openGLBuffers.globalTexture; }
    [[nodiscard]] SDL_Window *getWindow() const                             { return window; }
    [[nodiscard]] SDL_GLContext getGLContext() const                        { return context; }
    [[nodiscard]] SDL_Renderer *getRenderer() const                         { return renderer; }
    [[nodiscard]] TTF_Font *getFontDefault() const                          { return fontDefault; }
    [[nodiscard]] ImGuizmo::OPERATION getGuiZmoOperation() const            { return ImGuiOperationGuizmo; }
    [[nodiscard]] Config::ImGUIConfigs getImGuiConfig() const               { return ImGuiConfig; }
    [[nodiscard]] PostProcessingManager *getPostProcessingManager() const   { return postProcessingManager; }
    [[nodiscard]] unsigned int getObjectIDByPickingColorFramebuffer(int x, int y) const;
    [[nodiscard]] std::set<unsigned int> getObjectIDsInPickingRect(int x1, int y1, int x2, int y2) const;
    void beginAsyncPickingRect(int x1, int y1, int x2, int y2) const;
    [[nodiscard]] std::set<unsigned int> readAsyncPickingRect() const;

    void setWindowTitle(const char *title) const;
    void setGuiZmoOperation(ImGuizmo::OPERATION operation);
    void setImGuiConfig(Config::ImGUIConfigs c);
    void forceReloadLayout();
    void setImGuiMouse();
    void setWindowSize(int w, int h);
    void setRendererSize(int w, int h);
    void setInitialRendererSize(int w, int h);
    void setClearColor(float r, float g, float b, float a) { clearColorR = r; clearColorG = g; clearColorB = b; clearColorA = a; }
    [[nodiscard]] float getClearColorR() const { return clearColorR; }
    [[nodiscard]] float getClearColorG() const { return clearColorG; }
    [[nodiscard]] float getClearColorB() const { return clearColorB; }
    [[nodiscard]] float getClearColorA() const { return clearColorA; }

    static void ResetOpenGLSettings();
};


#endif //BRAKEDA3D_COMPONENTWINDOW_H

