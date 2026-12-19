/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_ITRANSPORT_H
#define BRAKEZA3D_ITRANSPORT_H

#include <string>
#include <vector>
#include "NetTypes.h"

namespace Net {

enum class TransportEventType : uint8_t { Connected, Disconnected, Received };

struct TransportEvent {
    TransportEventType type = TransportEventType::Received;
    ConnectionId conn = kInvalidConnection;
    Channel channel = Channel::Control;
    std::vector<uint8_t> data;
};

// L0: mueve bytes por canales entre conexiones. No sabe de peers, ticks ni mensajes.
// Todo se llama desde el hilo principal: poll() al principio del frame y flush() al final.
class ITransport {
public:
    virtual ~ITransport() = default;

    virtual bool listen(uint16_t port, size_t maxConnections) = 0;     // modo host
    virtual bool connect(const std::string &host, uint16_t port) = 0;  // modo cliente; el Connected llega por poll()
    virtual void disconnect(ConnectionId conn) = 0;
    virtual void shutdown() = 0;                                       // cierra todo (con aviso a los remotos si puede)

    virtual void send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size) = 0;
    virtual void poll(std::vector<TransportEvent> &out) = 0;
    virtual void flush() = 0;

    // Estimaciones del transporte (0 si no las tiene). La sesión mide además su propio ping.
    [[nodiscard]] virtual uint32_t roundTripMs(ConnectionId) const { return 0; }
    [[nodiscard]] virtual float packetLoss(ConnectionId) const     { return 0.f; }   // 0..1
    [[nodiscard]] virtual const char *name() const = 0;
};

} // namespace Net

#endif //BRAKEZA3D_ITRANSPORT_H
