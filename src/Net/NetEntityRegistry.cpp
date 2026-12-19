/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Net/NetEntityRegistry.h"
#include "../../include/Brakeza.h"

namespace Net {

NetId NetEntityRegistry::add(Object3D *obj, NetId wanted)
{
    if (obj == nullptr || !Brakeza::get()->isValidObjectPointer(obj)) return kInvalidNetId;

    auto existing = byObject.find(obj);
    if (existing != byObject.end()) {
        if (wanted == kInvalidNetId || wanted == existing->second) return existing->second;
        remove(existing->second);   // re-registro con otro id: el acordado manda
    }

    NetId id = wanted;
    if (id == kInvalidNetId) {
        while (byNetId.count(nextNetId) != 0 || nextNetId == kInvalidNetId) nextNetId++;
        id = nextNetId++;
    } else {
        auto taken = byNetId.find(id);
        if (taken != byNetId.end()) byObject.erase(taken->second);   // el id pasa al objeto nuevo
        if (id >= nextNetId) nextNetId = id + 1;
    }
    byNetId[id] = obj;
    byObject[obj] = id;
    return id;
}

void NetEntityRegistry::remove(NetId id)
{
    auto it = byNetId.find(id);
    if (it == byNetId.end()) return;
    byObject.erase(it->second);
    byNetId.erase(it);
}

void NetEntityRegistry::clear()
{
    byNetId.clear();
    byObject.clear();
    nextNetId = 1;
}

Object3D *NetEntityRegistry::get(NetId id)
{
    auto it = byNetId.find(id);
    if (it == byNetId.end()) return nullptr;
    if (!Brakeza::get()->isValidObjectPointer(it->second) || it->second->isRemoved()) {
        // Puntero colgante (objeto borrado): fuera del registro. byObject se limpia por id, sin desreferenciar
        byObject.erase(it->second);
        byNetId.erase(it);
        return nullptr;
    }
    return it->second;
}

NetId NetEntityRegistry::idOf(Object3D *obj) const
{
    auto it = byObject.find(obj);
    return it == byObject.end() ? kInvalidNetId : it->second;
}

} // namespace Net
