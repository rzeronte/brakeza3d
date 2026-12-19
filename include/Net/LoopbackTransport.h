/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_LOOPBACKTRANSPORT_H
#define BRAKEZA3D_LOOPBACKTRANSPORT_H

#include <unordered_map>
#include "ITransport.h"

namespace Net {

// Transporte en memoria dentro del mismo proceso: un host escucha en un "puerto" virtual y los clientes se conectan
// a él sin sockets. Para pruebas automáticas (con NetConditioner encima) y para jugar contra uno mismo.
// Solo hilo principal.
class LoopbackTransport : public ITransport {
    struct Remote {
        LoopbackTransport *transport = nullptr;
        ConnectionId connOnRemote = kInvalidConnection;
    };

    uint16_t listeningPort = 0;
    bool listening = false;
    ConnectionId nextConnection = 1;
    std::unordered_map<ConnectionId, Remote> connections;
    std::vector<TransportEvent> inbox;   // lo que llega de los remotos, se entrega en poll()
    std::vector<std::pair<ConnectionId, TransportEvent>> outbox;   // lo enviado, se entrega en flush()

    ConnectionId accept(LoopbackTransport *remote, ConnectionId connOnRemote);
    void remoteClosed(ConnectionId conn);
public:
    LoopbackTransport() = default;
    ~LoopbackTransport() override;

    bool listen(uint16_t port, size_t maxConnections) override;
    bool connect(const std::string &host, uint16_t port) override;
    void disconnect(ConnectionId conn) override;
    void shutdown() override;

    void send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size) override;
    void poll(std::vector<TransportEvent> &out) override;
    void flush() override;

    [[nodiscard]] const char *name() const override { return "loopback"; }
};

} // namespace Net

#endif //BRAKEZA3D_LOOPBACKTRANSPORT_H
