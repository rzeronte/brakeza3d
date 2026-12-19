/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_INETSIMULATION_H
#define BRAKEZA3D_INETSIMULATION_H

#include <string>
#include <vector>
#include "NetTypes.h"
#include "NetWriter.h"

namespace Net {

// Comandos de UN peer para un tick ("bundle"): VarU32 con el número de comandos y cada comando como blob (VarU32 + bytes).
// El contenido de cada comando solo lo entiende el juego. Un bundle vacío (0 comandos) es un comando vacío explícito:
// "este peer no hace nada en este tick".
struct NetCommand {
    PeerId peer = kInvalidPeer;
    std::vector<uint8_t> bundle;
};

// Todos los bundles de un tick, ordenados por peer: el mismo orden en todas las máquinas
using NetCommandSet = std::vector<NetCommand>;

inline std::vector<uint8_t> EncodeBundle(const std::vector<std::vector<uint8_t>> &commands)
{
    NetWriter w;
    w.writeVarU32(static_cast<uint32_t>(commands.size()));
    for (const auto &c : commands) w.writeBlob(c);
    return w.finish();
}

inline bool DecodeBundle(const std::vector<uint8_t> &bundle, std::vector<std::vector<uint8_t>> &out, size_t maxCommands = 1024)
{
    out.clear();
    if (bundle.empty()) return true;
    NetReader r(bundle.data(), bundle.size());
    const uint32_t n = r.readVarU32();
    if (r.hasOverflow() || n > maxCommands) return false;
    for (uint32_t i = 0; i < n; i++) {
        out.push_back(r.readBlob());
        if (r.hasOverflow()) { out.clear(); return false; }
    }
    return true;
}

// Capacidades opcionales que un modelo de sincronización puede exigir al juego
enum SimulationCapability : uint32_t {
    CAP_NONE       = 0,
    CAP_SAVE_STATE = 1u << 0,   // saveState/loadState por tick: rollback
    CAP_CHECKSUM   = 1u << 1,   // checksum: detección de desincronización en lockstep
    CAP_ENTITIES   = 1u << 2,   // entidades replicadas (defineEntity): servidor autoritativo
};

// L4: lo que el juego ofrece a la red. El motor no sabe qué juego es: solo simula ticks con comandos.
// ComponentNetwork lo implementa sobre los callbacks Lua (onNetTick, onNetChecksum, onNetDump...).
class INetSimulation {
public:
    virtual ~INetSimulation() = default;

    virtual void simulate(NetTick tick, const NetCommandSet &commands) = 0;
    [[nodiscard]] virtual uint32_t capabilities() const { return CAP_NONE; }

    virtual bool checksum(NetTick, uint64_t &)          { return false; }   // false = el juego no da checksum
    virtual std::string dumpState(NetTick)              { return {}; }      // texto legible para comparar en un desync
    // Estados por tick (rollback): el juego guarda el estado de antes de simular `tick` y lo recupera; el estado
    // vive en el juego, el modelo solo dice qué tick guardar, cargar u olvidar
    virtual bool saveState(NetTick)                     { return false; }
    virtual bool loadState(NetTick)                     { return false; }
    virtual void forgetStatesBefore(NetTick)            {}

    // Avisos del modelo
    virtual void onSyncStart(NetTick, const std::vector<PeerId> &)   {}
    virtual void onDesync(NetTick, PeerId)                            {}
};

} // namespace Net

#endif //BRAKEZA3D_INETSIMULATION_H
