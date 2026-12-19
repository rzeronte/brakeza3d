/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEDA3D_COMPONENTSMANAGER_H
#define BRAKEDA3D_COMPONENTSMANAGER_H

#include "Component.h"
#include "ComponentCamera.h"
#include "ComponentCollisions.h"
#include "ComponentRender.h"
#include "ComponentInput.h"
#include "ComponentSound.h"
#include "ComponentWindow.h"
#include "ComponentScripting.h"
#include "ComponentNetwork.h"

enum ComponentID {
    COMPONENT_WINDOW = 0,
    COMPONENT_SCRIPTING = 1,
    COMPONENT_CAMERA = 2,
    COMPONENT_COLLISIONS = 3,
    COMPONENT_INPUT = 4,
    COMPONENT_SOUND = 5,
    COMPONENT_NETWORK = 6,   // antes que Render: sus ticks (onNetTick) corren antes de dibujar el frame
    COMPONENT_RENDER = 7     // era 6: los plugins C++ compilados contra las cabeceras antiguas hay que recompilarlos
};

class Components
{
    std::vector<Component *> components;
    static Components *instance;
public:

    static Components *get();
    virtual ~Components();

    void RegisterComponent(Component *component, const std::string& label);

    [[nodiscard]] ComponentCamera       *Camera() const             { return (ComponentCamera *)     components[COMPONENT_CAMERA]; }
    [[nodiscard]] ComponentCollisions   *Collisions() const         { return (ComponentCollisions *) components[COMPONENT_COLLISIONS]; }
    [[nodiscard]] ComponentWindow       *Window() const             { return (ComponentWindow *)     components[COMPONENT_WINDOW]; }
    [[nodiscard]] ComponentRender       *Render() const             { return (ComponentRender *)     components[COMPONENT_RENDER]; }
    [[nodiscard]] ComponentInput        *Input() const              { return (ComponentInput *)      components[COMPONENT_INPUT]; }
    [[nodiscard]] ComponentSound        *Sound() const              { return (ComponentSound *)      components[COMPONENT_SOUND]; }
    [[nodiscard]] ComponentScripting    *Scripting() const          { return (ComponentScripting *)  components[COMPONENT_SCRIPTING]; }
    [[nodiscard]] ComponentNetwork      *Network() const            { return (ComponentNetwork *)    components[COMPONENT_NETWORK]; }
    [[nodiscard]] std::vector<Component *> getComponents() const    { return components; }
};

#endif //BRAKEDA3D_COMPONENTSMANAGER_H
