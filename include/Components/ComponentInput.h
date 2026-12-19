/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEDA3D_COMPONENTINPUT_H
#define BRAKEDA3D_COMPONENTINPUT_H

#include <tuple>
#include <SDL2/SDL.h>
#include <vector>
#include "Component.h"
#include "imgui.h"

class ComponentInput : public Component
{
    bool keyboardEnabled = true;
    bool mouseEnabled = true;
    bool padEnabled = true;

    bool mouseMotion = false;
    float mouseMotionXRel = 0.f;
    float mouseMotionYRel = 0.f;
    bool mouseLeftButton = false;
    bool mouseRightButton = false;
    bool mouseRightButtonUp = false;
    bool mouseMiddleButton = false;
    bool mouseButtonDown = false;
    bool mouseButtonUp = false;
    bool drag = false;
    bool rightDrag = false;
    int mouseWheelY = 0;
    // Tras perder el foco de la ventana con un botón pulsado, SDL puede quedarse creyendo que sigue
    // pulsado (la suelta ocurre fuera y nunca llega). Mientras esto esté activo se ignora el estado
    // de botones que da SDL, hasta una pulsación nueva real o hasta que SDL ya no marque ninguno.
    bool mouseButtonsSuspended = false;
    // El cursor está sobre la ventana del juego Y la ventana tiene el foco (se recalcula cada frame
    // en ResetMouseMapping). Fuera de ella, SDL_GetMouseState sigue dando la última posición conocida
    // dentro -pegada al borde-, así que cualquier lógica por posición (scroll por bordes) debe
    // mirar esto primero.
    bool mouseInWindow = true;

    Uint8 *keyboard = nullptr;

    // Entrada VIRTUAL (jugador automatico): con el modo activo se ignoran el ratón y el teclado reales y todo el estado
    // (posición, botones, teclas) y los eventos salen de aquí, por el mismo camino que los de SDL (UpdateMouseStates,
    // UpdateKeyboardStates, scripts...). Nada de cursor real: el PC del usuario queda libre.
    bool virtualMode = false;
    int virtualMouseX = 0;
    int virtualMouseY = 0;
    Uint32 virtualButtons = 0;
    Uint8 virtualKeys[SDL_NUM_SCANCODES] = {};
    bool  mergeRealCamera = false;                       // modo "mirar": las teclas/rueda de camara REALES pasan aunque la entrada sea virtual
    Uint32 lastRealCameraMs = 0;
    bool  realCameraApplied[SDL_NUM_SCANCODES] = {};
    std::vector<SDL_Event> virtualEvents;
    std::unordered_map<SDL_Keycode, bool> keyboardEvents;

    Uint8 controllerButtonA = 0;
    Uint8 controllerButtonB = 0;
    Uint8 controllerButtonX = 0;
    Uint8 controllerButtonY = 0;

    float controllerAxisLeftX = 0.f;
    float controllerAxisLeftY = 0.f;

    float controllerAxisRightX = 0.f;
    float controllerAxisRightY = 0.f;

    float controllerAxisTriggerLeft = 0.f;
    float controllerAxisTriggerRight = 0.f;

    Uint8 controllerPadUp = 0;
    Uint8 controllerPadDown = 0;
    Uint8 controllerPadLeft = 0;
    Uint8 controllerPadRight = 0;

    Uint8 controllerShoulderLeft = 0;
    Uint8 controllerShoulderRight = 0;

    Uint8 controllerButtonBack = 0;
    Uint8 controllerButtonGuide = 0;
    Uint8 controllerButtonStart = 0;

    Uint32 mouseButtons = 0;;

    int mouseX = 0;
    int mouseY = 0;
    int relativeRendererMouseX = 0;
    int relativeRendererMouseY = 0;
    int rawMouseX = 0;
    int rawMouseY = 0;

    _SDL_GameController *gameController = nullptr;

    bool keyUpEvent = false;
    bool keyDownEvent = false;
    bool leftClickConsumedByUI = false;
    bool wantCaptureKeyboard = false;
    // Escritura de texto desde el juego (chat, IP...): mientras está activa, las teclas no llegan al resto del juego
    bool textCapture = false;
    std::string typedText;
    int textBackspaces = 0;
    bool textEnter = false;
    bool textEscape = false;
    bool wantCaptureMouse = false;

    // Per-frame smoothing state for middle-button camera drag (deltas accumulated across SDL events,
    // then low-pass filtered once per frame in onUpdate for consistent feel regardless of event rate).
    float pendingMouseLookDx = 0.0f;
    float pendingMouseLookDy = 0.0f;
    float smoothedMouseLookDx = 0.0f;
    float smoothedMouseLookDy = 0.0f;

    // Distancia de enfoque de la cámara del editor cuando no hay objeto seleccionado (pan y zoom)
    float cameraFocusDistance = 10.0f;
    [[nodiscard]] float GetCameraFocusDistance() const;

public:
    ComponentInput() = default;
    void onStart() override;
    void ResetKeyboardMapping();
    void preUpdate() override;
    void onUpdate() override;
    void postUpdate() override;
    void onEnd() override;
    void InitJoystick();
    void onSDLPollEvent(SDL_Event *event, bool &finish) override;
    void UpdateMouseStates(SDL_Event *e);
    void HandleKeyboardMovingCamera() const;
    void HandleMouseLook(SDL_Event *);
    void ApplySmoothedMouseLook();
    // La cámara del editor con el ratón (rotar, pan, rueda) solo responde con el editor: mientras se
    // ejecutan scripts el juego controla su propia cámara. Ctrl derecho la devuelve temporalmente.
    [[nodiscard]] bool IsEditorMouseCameraAllowed() const;
    void ResetMouseMapping();
    void UpdateGamePadStates();
    void HandleCheckPadConnection(SDL_Event *pEvent);
    void HandleDeleteSelectedObject(SDL_Event *e) const;

    void setKeyboardEnabled(bool value);

    void setMouseEnabled(bool value);
    // Ratón capturado (SDL relative mouse mode): el cursor se oculta y queda en la ventana, y el movimiento relativo
    // no se acaba nunca al llegar al borde. Para mirar libremente en primera persona.
    void setRelativeMouseMode(bool enabled);
    [[nodiscard]] bool isRelativeMouseMode() const;

    void setPadEnabled(bool value);

    void UpdateKeyboardStates(SDL_Event *event);
    void HandleGUIShortCuts(SDL_Event *event) const;
    float getMouseMotionXRel() const { return wantCaptureMouse ? 0 : mouseMotionXRel; }
    float getMouseMotionYRel() const { return wantCaptureMouse ? 0 : mouseMotionYRel; }
    Uint8 getControllerPadUp() const                                { return controllerPadUp; }
    Uint8 getControllerPadDown() const                              { return controllerPadDown; }
    Uint8 getControllerPadLeft() const                              { return controllerPadLeft; }
    Uint8 getControllerPadRight() const                             { return controllerPadRight; }
    Uint8 getControllerShoulderLeft() const                         { return controllerShoulderLeft; }
    Uint8 getControllerShoulderRight() const                        { return controllerShoulderRight; }
    Uint8 getControllerButtonBack() const                           { return controllerButtonBack; }
    Uint8 getControllerButtonGuide() const                          { return controllerButtonGuide; }
    Uint8 getControllerButtonStart() const                          { return controllerButtonStart; }
    int getMouseX() const                                           { return mouseX; }
    int getMouseY() const                                           { return mouseY; }
    [[nodiscard]] Uint8 *getKeyboard() const                        { return keyboard; };
    [[nodiscard]] Uint8 getControllerButtonA() const                { return controllerButtonA; }
    [[nodiscard]] Uint8 getControllerButtonB() const                { return controllerButtonB; }
    [[nodiscard]] Uint8 getControllerButtonX() const                { return controllerButtonX; }
    [[nodiscard]] Uint8 getControllerButtonY() const                { return controllerButtonY; }
    [[nodiscard]] int getRelativeRendererMouseY() const             { return relativeRendererMouseY; }
    [[nodiscard]] float getControllerAxisTriggerLeft() const        { return controllerAxisTriggerLeft; }
    [[nodiscard]] float getControllerAxisTriggerRight() const       { return controllerAxisTriggerRight; }
    [[nodiscard]] float getControllerAxisLeftX() const              { return controllerAxisLeftX; }
    [[nodiscard]] float getControllerAxisLeftY() const              { return controllerAxisLeftY; }
    [[nodiscard]] float getControllerAxisRightX() const             { return controllerAxisRightX; }
    [[nodiscard]] float getControllerAxisRightY() const             { return controllerAxisRightY; }
    [[nodiscard]] _SDL_GameController *getGameController() const    { return gameController; }
    [[nodiscard]] int getRelativeRendererMouseX() const             { return relativeRendererMouseX; }
    [[nodiscard]] int getRawMouseX() const                          { return rawMouseX; }
    [[nodiscard]] int getRawMouseY() const                          { return rawMouseY; }
    [[nodiscard]] bool isMouseMotion() const                        { return mouseMotion && !wantCaptureMouse; }
    [[nodiscard]] bool isKeyEventDown() const                       { return keyDownEvent && !wantCaptureKeyboard; }
    [[nodiscard]] bool isKeyEventUp() const                         { return keyUpEvent && !wantCaptureKeyboard; }
    [[nodiscard]] bool isLeftMouseButtonPressed() const             { return mouseLeftButton; }
    [[nodiscard]] bool isRightMouseButtonPressed() const            { return mouseRightButton; }
    [[nodiscard]] bool isMiddleMouseButtonPressed() const           { return mouseMiddleButton; }
    [[nodiscard]] bool isMouseInWindow() const                      { return mouseInWindow; }
    [[nodiscard]] bool isClickLeft() const                          { return mouseLeftButton; }
    [[nodiscard]] bool isClickRight() const                         { return mouseRightButton; }
    [[nodiscard]] bool isClickRightUp() const                       { return mouseRightButtonUp; }
    [[nodiscard]] int getMouseWheelY() const                        { return wantCaptureMouse ? 0 : mouseWheelY; }
    [[nodiscard]] bool isKeyboardEnabled() const                    { return keyboardEnabled; }
    [[nodiscard]] bool isMouseEnabled() const                       { return mouseEnabled; }
    [[nodiscard]] bool isPadEnabled() const                         { return padEnabled; }
    bool isMouseButtonUp() const                                    { return mouseButtonUp && !wantCaptureMouse; }
    bool isMouseButtonDown() const                                  { return mouseButtonDown && !wantCaptureMouse; }
    bool isDrag() const                                             { return drag && !wantCaptureMouse; }
    bool isRightDrag() const                                        { return rightDrag && !wantCaptureMouse; }
    bool isGameControllerAvailable() const                          { return gameController != nullptr; }

    [[nodiscard]] bool isAnyControllerButtonPressed() const;
    [[maybe_unused]] bool isCharFirstEventDown(const char *character);
    [[maybe_unused]] bool isCharPressed(const char *character) const;
    void consumeLeftClick()                   { leftClickConsumedByUI = true; }
    [[nodiscard]] bool isLeftClickConsumed() const { return leftClickConsumedByUI; }

    // --- Entrada virtual (ver arriba). Coordenadas en píxeles de la ventana. button: 1 izq, 2 central, 3 der.
    void setVirtualMode(bool enabled);
    [[nodiscard]] bool isVirtualMode() const                        { return virtualMode; }
    void virtualMouseMove(int x, int y);
    void virtualMouseButton(int button, bool down);
    void virtualMouseWheel(int dy);
    void virtualKey(int scancode, bool down);
    void virtualText(const std::string &text);
    // Escritura de texto (ver textCapture). takeTextInput devuelve lo escrito desde la última llamada, cuántas veces se pulsó
    // Retroceso y si se pulsó Intro o Escape, y lo vacía.
    void setTextCapture(bool enabled);
    [[nodiscard]] bool isTextCapture() const                        { return textCapture; }
    std::tuple<std::string, int, bool, bool> takeTextInput();
    // Modo "mirar" del jugador automatico: la camara (WASD, Q/E, Z/C, flechas, rueda) responde tambien al teclado y la rueda reales
    void setVirtualMergeReal(bool enabled)          { mergeRealCamera = enabled; }
    [[nodiscard]] bool isMergeRealCamera() const    { return virtualMode && mergeRealCamera; }
    void noteRealCameraInput()                      { lastRealCameraMs = SDL_GetTicks(); }
    [[nodiscard]] float realCameraIdleSecs() const  { return lastRealCameraMs == 0 ? 9999.0f : (float) (SDL_GetTicks() - lastRealCameraMs) / 1000.0f; }
    void mergeRealCameraKeys();
    // Eventos pendientes (los toma Brakeza al empezar el fotograma y los reparte a los componentes como los de SDL)
    std::vector<SDL_Event> takeVirtualEvents();

    void HandleWindowEvents(SDL_Event *event, bool &);
    // Cancela cualquier interacción de ratón en curso (arrastres, botones) y suspende el estado de
    // botones de SDL hasta una pulsación nueva. Se llama al perder el foco la ventana.
    void CancelMouseInteraction();
    [[nodiscard]] bool isMouseButtonsSuspended() const              { return mouseButtonsSuspended; }
};


#endif //BRAKEDA3D_COMPONENTINPUT_H
