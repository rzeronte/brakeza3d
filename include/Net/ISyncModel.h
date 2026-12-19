/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_ISYNCMODEL_H
#define BRAKEZA3D_ISYNCMODEL_H

#include <string>
#include "NetTypes.h"
#include "INetSimulation.h"

namespace Net {

// L3: modelo de sincronización intercambiable (Lockstep, ServerAuth, Rollback, reproducción de replays). Decide qué
// ticks se simulan y con qué comandos; la sesión solo transporta. Sus mensajes van como Payload escrito con NetWriter.
class ISyncModel {
public:
    virtual ~ISyncModel() = default;

    [[nodiscard]] virtual SyncModelKind kind() const = 0;
    [[nodiscard]] virtual const char *name() const = 0;
    // Capacidades que necesita del juego (SimulationCapability)
    [[nodiscard]] virtual uint32_t requiredCapabilities() const { return CAP_NONE; }
    [[nodiscard]] virtual bool isRunning() const = 0;
    virtual void stop() = 0;

    virtual void submitLocalCommand(std::vector<uint8_t> command) = 0;   // un comando ya codificado por el juego
    virtual void onPayload(PeerId from, Channel channel, const std::vector<uint8_t> &data) = 0;
    virtual void onPeerJoined(PeerId) {}
    virtual void onPeerLeft(PeerId) {}
    virtual void onFrame(double /*realDt*/) {}   // una vez por frame mientras corren los scripts (relojes, interpolación)
    // Intenta simular `tick`: true si lo hizo (había lo necesario), false si hay que esperar
    virtual bool tryAdvance(NetTick tick) = 0;
    // Texto para el panel Network
    [[nodiscard]] virtual std::string status() const { return {}; }
};

} // namespace Net

#endif //BRAKEZA3D_ISYNCMODEL_H
