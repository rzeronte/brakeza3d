/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETENTITYREGISTRY_H
#define BRAKEZA3D_NETENTITYREGISTRY_H

#include <unordered_map>
#include <vector>
#include "NetTypes.h"

class Object3D;

namespace Net {

// L2: NetId -> Object3D*. No posee los objetos: antes de devolver uno comprueba que siga vivo
// (Brakeza::isValidObjectPointer) y, si no, borra la entrada. Los NetId que asigna el propio registro empiezan en 1;
// quien quiera ids acordados entre máquinas (por ejemplo, asignados por el servidor) los pasa explícitamente.
class NetEntityRegistry {
    std::unordered_map<NetId, Object3D *> byNetId;
    std::unordered_map<Object3D *, NetId> byObject;
    NetId nextNetId = 1;
public:
    NetId add(Object3D *obj, NetId wanted = kInvalidNetId);   // kInvalidNetId = asignar el siguiente libre
    void remove(NetId id);
    void clear();

    Object3D *get(NetId id);                       // nullptr si no existe o el objeto ya no es válido
    [[nodiscard]] NetId idOf(Object3D *obj) const; // kInvalidNetId si no está registrado
    [[nodiscard]] size_t size() const              { return byNetId.size(); }
    [[nodiscard]] std::vector<NetId> ids() const
    {
        std::vector<NetId> out;
        out.reserve(byNetId.size());
        for (const auto &[id, obj] : byNetId) out.push_back(id);
        return out;
    }
};

} // namespace Net

#endif //BRAKEZA3D_NETENTITYREGISTRY_H
