/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_ENETTRANSPORT_H
#define BRAKEZA3D_ENETTRANSPORT_H

#include <unordered_map>
#include "ITransport.h"

// Las cabeceras de ENet (winsock2.h en Windows) solo se incluyen en EnetTransport.cpp: aquí van declaradas sin definir
struct _ENetHost;
struct _ENetPeer;

namespace Net {

class EnetTransport : public ITransport {
    _ENetHost *host = nullptr;
    ConnectionId nextConnection = 1;
    std::unordered_map<ConnectionId, _ENetPeer *> peers;

    ConnectionId registerPeer(_ENetPeer *peer);
    [[nodiscard]] _ENetPeer *findPeer(ConnectionId conn) const;
public:
    EnetTransport();
    ~EnetTransport() override;

    bool listen(uint16_t port, size_t maxConnections) override;
    bool connect(const std::string &hostName, uint16_t port) override;
    void disconnect(ConnectionId conn) override;
    void shutdown() override;

    void send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size) override;
    void poll(std::vector<TransportEvent> &out) override;
    void flush() override;

    [[nodiscard]] uint32_t roundTripMs(ConnectionId conn) const override;
    [[nodiscard]] float packetLoss(ConnectionId conn) const override;
    [[nodiscard]] const char *name() const override { return "enet"; }
};

} // namespace Net

#endif //BRAKEZA3D_ENETTRANSPORT_H
