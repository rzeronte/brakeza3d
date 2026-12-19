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
// Created by Eduardo on 21/12/2025.
//

#ifndef BRAKEZA3D_THREADJOBMAKERIGIDBODY_H
#define BRAKEZA3D_THREADJOBMAKERIGIDBODY_H

#include <chrono>
#include <thread>
#include "ThreadJobBase.h"
#include "../3D/Mesh3D.h"
#include "../Components/Components.h"
#include "../Misc/Logging.h"

class ThreadJobMakeRigidBody : public ThreadJobBase
{
    Mesh3D* mesh;
    CollisionShape shape;
    btRigidBody* builtBody = nullptr;
public:
    ThreadJobMakeRigidBody(Mesh3D* mesh, CollisionShape modeShape)
    :
        mesh(mesh),
        shape(modeShape)
    {
        function = [this](){ fnProcess(); };
        callback = [this](){ fnCallback(); };
    }

    void fnProcess()
    {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
        // Sin hilos (web) la malla se carga en este mismo hilo: esperar aquí bloquearía para siempre.
        // Se aplaza el trabajo y el pool lo vuelve a intentar en otro frame.
        if (!mesh->isLoaded() && !mesh->isLoadFailed()) {
            deferred = true;
            return;
        }
#else
        while (!mesh->isLoaded() && !mesh->isLoadFailed()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
#endif
        if (mesh->isLoadFailed()) {
            LOG_ERROR("[ThreadJobMakeRigidBody] mesh load failed, skipping rigid body for '%s'", mesh->getName().c_str());
            return;
        }

        LOG_MESSAGE("[ThreadJobMakeRigidBody] Building body for '%s' - CollisionShape: %d", mesh->getName().c_str(), shape);

        float mass = mesh->getMass();

        if (shape == SIMPLE_SHAPE || shape == CAPSULE_SHAPE) {
            mesh->setCollisionShape(shape);
            builtBody = mesh->BuildSimpleRigidBodyOnly(mass);
        }

        if (shape == TRIANGLE_MESH_SHAPE) {
            mesh->setCollisionShape(shape);
            if (mesh->isColliderStatic()) {
                builtBody = mesh->BuildRigidBodyFromTriangleMeshOnly(mass);
            } else {
                builtBody = mesh->BuildRigidBodyFromConvexHullOnly(mass);
            }
        }

        LOG_MESSAGE("[ThreadJobMakeRigidBody] Build done");
    }

    void fnCallback()
    {
        if (builtBody == nullptr) {
            LOG_ERROR("[ThreadJobMakeRigidBody] builtBody is null, skipping addRigidBody");
            return;
        }

        auto* world = Components::get()->Collisions()->getDynamicsWorld();

        mesh->RemoveCollisionObject();
        mesh->setCollisionMode(BODY);
        mesh->setBody(builtBody);

        // Respeta el grupo/máscara configurado vía setCollisionGroupMask() ANTES de llamar a
        // SetupRigidBodyCollider() (p.ej. edificios: StaticWorld vs solo grupos de proyectil).
        // Antes esto ignoraba esa configuración y siempre registraba con AllFilter/DefaultFilter,
        // es decir "colisiona con todo" -- imposible acotar un cuerpo rígido a un subconjunto de
        // grupos. Si el llamador nunca configuró nada, los valores por defecto del Collider
        // (DefaultFilter/AllFilter, ver Collider::Collider()) se comportan igual que antes.
        world->addRigidBody(builtBody, mesh->getCollisionGroup(), mesh->getCollisionMask());

        LOG_MESSAGE("[ThreadJobMakeRigidBody] Registered in dynamics world");
    }
};
#endif //BRAKEZA3D_THREADJOBMAKERIGIDBODY_H
