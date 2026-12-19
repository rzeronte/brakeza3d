/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_SELECTIONMANAGER_H
#define BRAKEZA3D_SELECTIONMANAGER_H

#include <cstdint>
#include <unordered_set>
#include <vector>
#include <string>
#include <SDL2/SDL_events.h>

class Object3D;

class SelectionManager {
    std::vector<Object3D*> selectedObjects;
    // Consulta rápida de pertenencia con selecciones grandes (cientos de unidades: cada una pregunta varias veces por frame si está
    // seleccionada). Se rehace al cambiar la selección (selVersion), solo cuando se consulta.
    uint32_t selVersion = 0;
    mutable uint32_t selSetVersion = UINT32_MAX;
    mutable std::unordered_set<const Object3D*> selSet;
    Object3D* lastRightClickedObject = nullptr;
    std::string lastRightClickedSubmeshName;
    Object3D* lastLeftClickedObject = nullptr;
    std::string lastLeftClickedSubmeshName;

    bool isRectSelecting     = false;
    bool rectSelectEnabled   = true;
    int rectSelectStartX     = 0;
    int rectSelectStartY     = 0;
    int rectSelectCurrentX   = 0;
    int rectSelectCurrentY   = 0;


    bool pendingLeftClick        = false;
    bool pendingClickCtrl        = false;
    Object3D* pendingClickObject = nullptr;  // copia interna, no afectada por clearLeftClickedObject
    bool keepNextClick           = false;    // el juego pide que el clic simple pendiente NO cambie la seleccion (lo consume update())
    bool rectSelectionDone       = false;    // se acaba de resolver una seleccion por recuadro (la consume el juego para filtrarla)
    uint32_t rectMultiMask       = 0;        // mascara espacial de los objetos que se pueden elegir en grupo con el recuadro (0 = sin filtro)
    uint32_t rectSingleMask      = 0;        // mascara de los objetos que solo se pueden elegir de uno en uno (ver update())

public:
    // true una sola vez tras cada seleccion por recuadro
    bool consumeRectSelectionDone()     { const bool v = rectSelectionDone; rectSelectionDone = false; return v; }
    // Filtro del recuadro aplicado AQUI, el mismo fotograma en que se selecciona (filtrarlo despues desde un script dejaba un fotograma con la
    // seleccion sin filtrar). Con varios objetos dentro del recuadro: si hay alguno de rectMultiMask se quedan solo esos; si no hay ninguno
    // y hay exactamente uno de rectSingleMask, se queda ese; en otro caso, ninguno. Con un solo objeto dentro no se filtra nada.
    // Que significa cada mascara lo decide el proyecto (el motor solo compara bits de la mascara espacial de cada objeto).
    void setRectMultiMask(uint32_t m)   { rectMultiMask = m; }
    // Un script (que corre ANTES de update() en el fotograma del clic) pide que el clic izquierdo simple de ese fotograma conserve la seleccion
    // actual en vez de sustituirla (p. ej. un clic en el suelo con unidades seleccionadas). Se consume solo; con Ctrl o con recuadro no aplica.
    // Que es "suelo" lo decide el proyecto: el motor no lo sabe.
    void keepSelectionOnThisClick()     { keepNextClick = true; }
    void setRectSingleMask(uint32_t m)  { rectSingleMask = m; }
    void setSelectedObject(Object3D *o);
    void addToSelection(Object3D *o);
    void removeFromSelection(const Object3D *o);
    void clearSelection();

    [[nodiscard]] bool isObjectInSelection(const Object3D *o) const;
    [[nodiscard]] bool hasMultipleSelected() const                      { return selectedObjects.size() > 1; }
    [[nodiscard]] Object3D* getSelectedObject() const                   { return selectedObjects.size() == 1 ? selectedObjects[0] : nullptr; }
    [[nodiscard]] const std::vector<Object3D*>& getSelectedObjects() const { return selectedObjects; }
    [[nodiscard]] Object3D* getLastRightClickedObject() const;
    [[nodiscard]] std::string getLastRightClickedSubmeshName() const    { return lastRightClickedSubmeshName; }
    [[nodiscard]] Object3D* getLastLeftClickedObject() const;
    [[nodiscard]] std::string getLastLeftClickedSubmeshName() const     { return lastLeftClickedSubmeshName; }
    [[nodiscard]] bool isObjectAlive(Object3D* o) const;
    void clearRightClickedObject()                                      { lastRightClickedObject = nullptr; }
    void clearRightClickedSubmeshName()                                 { lastRightClickedSubmeshName.clear(); }
    void clearLeftClickedObject()                                       { lastLeftClickedObject = nullptr; lastLeftClickedSubmeshName.clear(); }

    void setRectSelectEnabled(bool v)   { rectSelectEnabled = v; if (!v) isRectSelecting = false; }
    [[nodiscard]] bool isRectSelectEnabled() const { return rectSelectEnabled; }

    void processSDLEvent(SDL_Event *event);
    void update();
    // Cancela la selección por recuadro / el clic izquierdo pendiente sin seleccionar nada (la
    // ventana perdió el foco a mitad de arrastre, ver ComponentInput::CancelMouseInteraction).
    void cancelRectSelection();
    void DrawSelectionBox() const;
    void DrawSelectionRectFill() const;
};

#endif //BRAKEZA3D_SELECTIONMANAGER_H
