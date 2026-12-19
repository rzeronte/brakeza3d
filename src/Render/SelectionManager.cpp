/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <algorithm>
#include "imgui.h"
#include <SDL2/SDL.h>
#include "../../include/Render/SelectionManager.h"
#include "../../include/3D/Object3D.h"
#include "../../include/3D/Mesh3D.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/Misc/Logging.h"

namespace {
// Clic sobre un submesh de una malla con redireccion (Mesh3D::setPickRedirect): se devuelve el objeto destino y el nombre sin sufijo.
void applyPickRedirect(Object3D *&obj, std::string &submesh)
{
    auto *mesh = dynamic_cast<Mesh3D *>(obj);
    if (mesh == nullptr || mesh->getPickRedirectObject().empty()) return;
    Object3D *target = Brakeza::get()->getObjectByName(mesh->getPickRedirectObject());
    if (target == nullptr) return;
    const std::string &suffix = mesh->getPickRedirectSuffix();
    if (!suffix.empty() && submesh.size() > suffix.size() && submesh.compare(submesh.size() - suffix.size(), suffix.size(), suffix) == 0) {
        submesh.erase(submesh.size() - suffix.size());
    }
    obj = target;
}
}

bool SelectionManager::isObjectAlive(Object3D* o) const
{
    if (o == nullptr) return false;
    for (auto* obj : Brakeza::get()->getSceneObjects()) {
        if (obj == o) return true;
    }
    return false;
}

Object3D* SelectionManager::getLastRightClickedObject() const
{
    return isObjectAlive(lastRightClickedObject) ? lastRightClickedObject : nullptr;
}

Object3D* SelectionManager::getLastLeftClickedObject() const
{
    return isObjectAlive(lastLeftClickedObject) ? lastLeftClickedObject : nullptr;
}

void SelectionManager::setSelectedObject(Object3D *o)
{
    selectedObjects.clear();
    if (o != nullptr) selectedObjects.push_back(o);
    selVersion++;
}

void SelectionManager::addToSelection(Object3D *o)
{
    if (o == nullptr) return;
    if (isObjectInSelection(o)) {
        removeFromSelection(o);
        return;
    }
    selectedObjects.push_back(o);
    selVersion++;
}

void SelectionManager::removeFromSelection(const Object3D *o)
{
    selectedObjects.erase(
        std::remove_if(selectedObjects.begin(), selectedObjects.end(),
            [o](const Object3D* obj) { return obj == o; }),
        selectedObjects.end()
    );
    selVersion++;
}

void SelectionManager::clearSelection()
{
    selectedObjects.clear();
    selVersion++;
}

bool SelectionManager::isObjectInSelection(const Object3D *o) const
{
    if (selectedObjects.size() <= 16) {
        for (const auto* obj : selectedObjects) {
            if (obj == o) return true;
        }
        return false;
    }
    if (selSetVersion != selVersion) {
        selSet.clear();
        selSet.insert(selectedObjects.begin(), selectedObjects.end());
        selSetVersion = selVersion;
    }
    return selSet.count(o) != 0;
}

void SelectionManager::DrawSelectionRectFill() const
{
    if (!isRectSelecting) return;
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const float x1 = (float)std::min(rectSelectStartX, rectSelectCurrentX);
    const float y1 = (float)std::min(rectSelectStartY, rectSelectCurrentY);
    const float x2 = (float)std::max(rectSelectStartX, rectSelectCurrentX);
    const float y2 = (float)std::max(rectSelectStartY, rectSelectCurrentY);
    dl->AddRectFilled(ImVec2(x1, y1), ImVec2(x2, y2), IM_COL32(100, 200, 255, 70));
    dl->AddRect(ImVec2(x1, y1), ImVec2(x2, y2), IM_COL32(150, 220, 255, 230), 0.0f, 0, 2.0f);
}

void SelectionManager::DrawSelectionBox() const
{
    if (!isRectSelecting) return;

    auto *render = Components::get()->Render();

    const int x1 = std::min(rectSelectStartX,   rectSelectCurrentX);
    const int y1 = std::min(rectSelectStartY,   rectSelectCurrentY);
    const int x2 = std::max(rectSelectStartX,   rectSelectCurrentX);
    const int y2 = std::max(rectSelectStartY,   rectSelectCurrentY);
    const int w  = x2 - x1;
    const int h  = y2 - y1;

    const Color fill(0.39f, 0.78f, 1.0f, 0.27f);
    const Color border(0.59f, 0.86f, 1.0f, 0.90f);
    const int   t = 2;

    render->DrawFilledRect(x1, y1, w, h, fill);
    render->DrawFilledRect(x1,     y1,     w, t, border);
    render->DrawFilledRect(x1,     y2 - t, w, t, border);
    render->DrawFilledRect(x1,     y1,     t, h, border);
    render->DrawFilledRect(x2 - t, y1,     t, h, border);
}

void SelectionManager::processSDLEvent(SDL_Event *event)
{
    auto input = Components::get()->Input();
    if (Config::get()->ENABLE_IMGUI && ImGui::GetIO().WantCaptureMouse) return;

    auto window = Components::get()->Window();
    const bool ctrlHeld = input->getKeyboard()[SDL_SCANCODE_LCTRL] || input->getKeyboard()[SDL_SCANCODE_RCTRL];

    auto toNormalized = [&](int mx, int my, int &nx, int &ny) {
        nx = (int)((float)mx / window->getWidth()  * window->getWidthRender());
        ny = (int)((float)my / window->getHeight() * window->getHeightRender());
    };

    if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button == SDL_BUTTON_LEFT) {
        rectSelectStartX = event->button.x;
        rectSelectStartY = event->button.y;
        isRectSelecting = false;
    }

    // motion.state viene de SDL y tras perder el foco puede seguir marcando el botón como pulsado
    // (la suelta ocurrió fuera): no estirar el recuadro mientras los botones estén suspendidos.
    if (rectSelectEnabled && event->type == SDL_MOUSEMOTION && (event->motion.state & SDL_BUTTON_LMASK)
        && !input->isMouseButtonsSuspended()) {
        rectSelectCurrentX = event->motion.x;
        rectSelectCurrentY = event->motion.y;

        const int dx = event->motion.x - rectSelectStartX;
        const int dy = event->motion.y - rectSelectStartY;

        if (std::abs(dx) > 5 || std::abs(dy) > 5) {
            isRectSelecting = true;
        }

        if (isRectSelecting) {
            int nx1, ny1, nx2, ny2;
            toNormalized(rectSelectStartX, rectSelectStartY, nx1, ny1);
            toNormalized(event->motion.x, event->motion.y, nx2, ny2);
            window->beginAsyncPickingRect(nx1, ny1, nx2, ny2);
        }
    }

    if (event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_RIGHT) {
        if (!input->isRightDrag()) {
            int nx, ny;
            toNormalized(event->button.x, event->button.y, nx, ny);
            const unsigned int pickedId = window->getObjectIDByPickingColorFramebuffer(nx, ny);
            lastRightClickedObject = Brakeza::get()->getObjectById(pickedId);
            lastRightClickedSubmeshName.clear();
            if (lastRightClickedObject == nullptr) {
                auto entry = Components::get()->Render()->getSubmeshEntry(pickedId);
                if (entry.first != nullptr) {
                    lastRightClickedObject = entry.first;
                    lastRightClickedSubmeshName = entry.second;
                    applyPickRedirect(lastRightClickedObject, lastRightClickedSubmeshName);
                    LOG_MESSAGE("[Selection] RClick submesh: '%s' (parent: %s)", entry.second.c_str(), entry.first->getName().c_str());
                }
            }
            if (lastRightClickedObject == nullptr) {
                lastRightClickedObject = Components::get()->Render()->hitTestAvatar(event->button.x, event->button.y);
            }
        }
    }

    if (event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_LEFT) {
        if (!isRectSelecting) {
            // Calcular objeto bajo cursor y exponerlo a Lua (que corre antes que Render)
            int nx, ny;
            toNormalized(rectSelectStartX, rectSelectStartY, nx, ny);
            const auto id = window->getObjectIDByPickingColorFramebuffer(nx, ny);
            Object3D *clicked = Brakeza::get()->getObjectById(id);
            std::string clickedSubmesh;
            if (clicked == nullptr) {
                auto entry = Components::get()->Render()->getSubmeshEntry(id);
                if (entry.first != nullptr) {
                    clicked        = entry.first;
                    clickedSubmesh = entry.second;
                    applyPickRedirect(clicked, clickedSubmesh);
                }
            }
            if (clicked == nullptr) {
                clicked = Components::get()->Render()->hitTestAvatar(event->button.x, event->button.y);
            }
            lastLeftClickedObject      = clicked;
            lastLeftClickedSubmeshName = clickedSubmesh;
            pendingClickObject         = clicked;
        }
        pendingLeftClick = true;
        pendingClickCtrl = ctrlHeld;
    }
}

void SelectionManager::cancelRectSelection()
{
    isRectSelecting    = false;
    pendingLeftClick   = false;
    pendingClickObject = nullptr;
    rectSelectCurrentX = rectSelectStartX;
    rectSelectCurrentY = rectSelectStartY;
}

void SelectionManager::update()
{
    if (!pendingLeftClick) { keepNextClick = false; return; }
    pendingLeftClick = false;

    auto *input = Components::get()->Input();

    if (isRectSelecting) {
        keepNextClick = false;
        isRectSelecting = false;
        auto window = Components::get()->Window();
        const auto ids = window->readAsyncPickingRect();
        if (!pendingClickCtrl) { selectedObjects.clear(); selVersion++; }
        std::vector<Object3D*> candidates;
        for (unsigned int id : ids) {
            Object3D *o = Brakeza::get()->getObjectById(id);
            if (o == nullptr) {
                auto entry = Components::get()->Render()->getSubmeshEntry(id);
                o = entry.first;
            }
            if (o == nullptr) continue;
            if (o->isEnabled() && o->isSelectable() && !isObjectInSelection(o)
                && std::find(candidates.begin(), candidates.end(), o) == candidates.end()) {
                candidates.push_back(o);
            }
        }
        // Varios objetos en el recuadro (contando los ya seleccionados si Ctrl): solo los de rectMultiMask; si no hay ninguno y hay
        // EXACTAMENTE uno de rectSingleMask, ese (un clic cuenta como recuadro diminuto y puede recoger tambien otros objetos
        // seleccionables); con varios de rectSingleMask o ninguno, nada.
        if (rectMultiMask != 0 && selectedObjects.size() + candidates.size() > 1) {
            std::vector<Object3D*> multi, single;
            for (Object3D *o : candidates) {
                if ((o->getSpatialMask() & rectMultiMask) != 0)         multi.push_back(o);
                else if ((o->getSpatialMask() & rectSingleMask) != 0)   single.push_back(o);
            }
            if (!multi.empty())                                         candidates = multi;
            else if (selectedObjects.empty() && single.size() == 1)     candidates = single;
            else                                                        candidates.clear();
        }
        for (Object3D *o : candidates) selectedObjects.push_back(o);
        selVersion++;
        rectSelectionDone = true;
        LOG_MESSAGE("[Selection] Rect selection: %zu objects", selectedObjects.size());
        return;
    }

    // Click simple — respetar consumo de UI (Lua puede haberlo consumido en su onUpdate)
    if (input->isLeftClickConsumed()) {
        keepNextClick = false;
        clearLeftClickedObject();
        return;
    }

    Object3D *clicked = pendingClickObject;
    pendingClickObject = nullptr;
    const bool keep = keepNextClick;
    keepNextClick = false;
    if (keep && !pendingClickCtrl) return;   // el juego decidio que este clic (suelo) no cambia la seleccion
    if (pendingClickCtrl) {
        if (clicked != nullptr) addToSelection(clicked);
    } else {
        selectedObjects.clear();
        if (clicked != nullptr && clicked->isEnabled() && clicked->isSelectable())
            selectedObjects.push_back(clicked);
        selVersion++;
    }
}
