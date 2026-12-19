/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Net/LoopbackTransport.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    // "Puertos" virtuales en uso dentro del proceso
    std::unordered_map<uint16_t, LoopbackTransport *> &Listeners()
    {
        static std::unordered_map<uint16_t, LoopbackTransport *> listeners;
        return listeners;
    }
}

LoopbackTransport::~LoopbackTransport()
{
    shutdown();
}

bool LoopbackTransport::listen(uint16_t port, size_t)
{
    if (listening || !connections.empty()) return false;
    auto &listeners = Listeners();
    if (listeners.count(port) != 0) {
        LOG_ERROR("[Net] Loopback port %u already in use", port);
        return false;
    }
    listeners[port] = this;
    listeningPort = port;
    listening = true;
    return true;
}

bool LoopbackTransport::connect(const std::string &, uint16_t port)
{
    if (listening || !connections.empty()) return false;
    auto &listeners = Listeners();
    auto it = listeners.find(port);
    if (it == listeners.end()) {
        // Igual que un socket: el fallo llega como desconexión en el siguiente poll()
        TransportEvent e;
        e.type = TransportEventType::Disconnected;
        e.conn = nextConnection++;
        inbox.push_back(std::move(e));
        return true;
    }
    ConnectionId mine = nextConnection++;
    ConnectionId theirs = it->second->accept(this, mine);
    connections[mine] = { it->second, theirs };
    TransportEvent e;
    e.type = TransportEventType::Connected;
    e.conn = mine;
    inbox.push_back(std::move(e));
    return true;
}

ConnectionId LoopbackTransport::accept(LoopbackTransport *remote, ConnectionId connOnRemote)
{
    ConnectionId mine = nextConnection++;
    connections[mine] = { remote, connOnRemote };
    TransportEvent e;
    e.type = TransportEventType::Connected;
    e.conn = mine;
    inbox.push_back(std::move(e));
    return mine;
}

void LoopbackTransport::remoteClosed(ConnectionId conn)
{
    if (connections.erase(conn) == 0) return;
    TransportEvent e;
    e.type = TransportEventType::Disconnected;
    e.conn = conn;
    inbox.push_back(std::move(e));
}

void LoopbackTransport::disconnect(ConnectionId conn)
{
    auto it = connections.find(conn);
    if (it == connections.end()) return;
    flush();
    it->second.transport->remoteClosed(it->second.connOnRemote);
    connections.erase(it);
    TransportEvent e;
    e.type = TransportEventType::Disconnected;
    e.conn = conn;
    inbox.push_back(std::move(e));
}

void LoopbackTransport::shutdown()
{
    flush();
    for (auto &[conn, remote] : connections) remote.transport->remoteClosed(remote.connOnRemote);
    connections.clear();
    if (listening) {
        Listeners().erase(listeningPort);
        listening = false;
    }
    inbox.clear();
    outbox.clear();
}

void LoopbackTransport::send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size)
{
    if (connections.find(conn) == connections.end()) return;
    TransportEvent e;
    e.type = TransportEventType::Received;
    e.channel = channel;
    e.data.assign(data, data + size);
    outbox.emplace_back(conn, std::move(e));
}

void LoopbackTransport::poll(std::vector<TransportEvent> &out)
{
    for (auto &e : inbox) out.push_back(std::move(e));
    inbox.clear();
}

void LoopbackTransport::flush()
{
    for (auto &[conn, e] : outbox) {
        auto it = connections.find(conn);
        if (it == connections.end()) continue;
        e.conn = it->second.connOnRemote;
        it->second.transport->inbox.push_back(std::move(e));
    }
    outbox.clear();
}

} // namespace Net
