/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_THREADJOBPATHFINDING_H
#define BRAKEZA3D_THREADJOBPATHFINDING_H

#include "ThreadJobBase.h"
#include "../Render/Grid3D.h"
#include "../Brakeza.h"
#include <string>

class ThreadJobPathfinding : public ThreadJobBase
{
    Grid3D*     grid;
    std::string unitName;
    int gx1, gz1, gx2, gz2;
    int requestGen;
    bool ignoreCosts;

    std::string encodedPath;

public:
    ThreadJobPathfinding(Grid3D* grid, const std::string& unitName, int gx1, int gz1, int gx2, int gz2, int requestGen, bool ignoreCosts = false)
    :
        grid(grid),
        unitName(unitName),
        gx1(gx1), gz1(gz1), gx2(gx2), gz2(gz2),
        requestGen(requestGen),
        ignoreCosts(ignoreCosts)
    {
        function = [this](){ fnProcess(); };
        callback = [this](){ fnCallback(); };
    }

    void fnProcess()
    {
        auto cubes = grid->computePath(gx1, gz1, gx2, gz2, ignoreCosts);

        if (cubes.empty()) {
            encodedPath = "";
            return;
        }

        const auto& b     = grid->getBounds();
        const float minX  = b.min.x;
        const float minZ  = b.min.z;
        const float sizeX = b.max.x - b.min.x;
        const float sizeZ = b.max.z - b.min.z;
        const int   gridX = grid->getNumberCubesX();
        const int   gridZ = grid->getNumberCubesZ();

        std::string parts;
        for (const auto& cube : cubes) {
            float wx = (cube.posX + 0.5f) / gridX * sizeX + minX;
            float wz = (cube.posZ + 0.5f) / gridZ * sizeZ + minZ;
            char buf[64];
            snprintf(buf, sizeof(buf), "%.3f,%.3f", wx, wz);
            if (!parts.empty()) parts += ';';
            parts += buf;
        }
        encodedPath = parts;
    }

    void fnCallback()
    {
        auto obj = Brakeza::get()->getObjectByName(unitName);
        if (obj == nullptr) return;

        // Descartar si una petición MÁS RECIENTE para esta misma unidad ya se emitió (p.ej.
        // pursueTarget() vuelve a pedir camino cada PURSUE_REPATH_INTERVAL mientras esta
        // sigue en cola). Sin esto, si dos jobs quedan en vuelo para el mismo nombre y el más
        // antiguo termina DESPUÉS del más nuevo, su ruta obsoleta (calculada desde una posición
        // vieja de la unidad) sobrescribe pathWaypoints y la unidad "vuelve" a repetir el
        // camino desde donde estaba hace varios segundos.
        // pathReqGen se escribe desde Lua (Lua 5.2: todo número es double, nunca int),
        // así que is<int>() es casi siempre false aquí — hay que aceptar también double.
        sol::object currentGenObj = obj->getLocalScriptVar("pathReqGen");
        if (currentGenObj.get_type() == sol::type::number) {
            int currentGen = static_cast<int>(currentGenObj.as<double>());
            if (currentGen != requestGen) {
                return;
            }
        }

        auto& lua = Components::get()->Scripting()->getLua();
        if (encodedPath.empty()) {
            obj->setLocalScriptVar("pathWaypoints", sol::make_object(lua, std::string("NONE")));
            LOG_MESSAGE("[ThreadJobPathfinding] %s -> no path found", unitName.c_str());
        } else {
            obj->setLocalScriptVar("pathWaypoints", sol::make_object(lua, encodedPath));
            LOG_MESSAGE("[ThreadJobPathfinding] %s -> path ready", unitName.c_str());
        }
        // Despertar opcional: un script que espera la ruta a ritmo bajo deja su nombre en "pathWakeScript" y corre en el siguiente
        // frame en vez de en su proximo tick. De un solo uso: se borra al despertar
        sol::object wake = obj->getLocalScriptVar("pathWakeScript");
        if (wake.is<std::string>()) {
            const auto scriptName = wake.as<std::string>();
            if (!scriptName.empty()) {
                obj->setLocalScriptVar("pathWakeScript", sol::make_object(lua, std::string()));
                obj->setScriptTickRate(0, scriptName);
            }
        }
    }
};

#endif //BRAKEZA3D_THREADJOBPATHFINDING_H
