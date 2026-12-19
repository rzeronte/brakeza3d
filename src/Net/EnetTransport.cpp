/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
// ENet primero: en Windows trae winsock2.h, que tiene que ir antes que cualquier windows.h
#include <enet/enet.h>
#include "../../include/Net/EnetTransport.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    // enet_initialize/enet_deinitialize son globales: se cuentan las instancias vivas
    int g_enetUsers = 0;

    bool AcquireEnet()
    {
        if (g_enetUsers == 0 && enet_initialize() != 0) {
            LOG_ERROR("[Net] enet_initialize failed");
            return false;
        }
        g_enetUsers++;
        return true;
    }

    void ReleaseEnet()
    {
        if (g_enetUsers <= 0) return;
        if (--g_enetUsers == 0) enet_deinitialize();
    }

    ConnectionId ConnOf(const ENetPeer *peer)
    {
        return static_cast<ConnectionId>(reinterpret_cast<uintptr_t>(peer->data));
    }
}

EnetTransport::EnetTransport()
{
    AcquireEnet();
}

EnetTransport::~EnetTransport()
{
    shutdown();
    ReleaseEnet();
}

ConnectionId EnetTransport::registerPeer(ENetPeer *peer)
{
    ConnectionId id = nextConnection++;
    if (nextConnection == kInvalidConnection) nextConnection = 1;
    peer->data = reinterpret_cast<void *>(static_cast<uintptr_t>(id));
    peers[id] = peer;
    return id;
}

ENetPeer *EnetTransport::findPeer(ConnectionId conn) const
{
    auto it = peers.find(conn);
    return it == peers.end() ? nullptr : it->second;
}

bool EnetTransport::listen(uint16_t port, size_t maxConnections)
{
    if (host != nullptr) return false;
    ENetAddress address;
    address.host = ENET_HOST_ANY;
    address.port = port;
    host = enet_host_create(&address, maxConnections, kChannelCount, 0, 0);
    if (host == nullptr) {
        LOG_ERROR("[Net] Could not listen on port %u (in use?)", port);
        return false;
    }
    LOG_MESSAGE("[Net] ENet listening on port %u", port);
    return true;
}

bool EnetTransport::connect(const std::string &hostName, uint16_t port)
{
    if (host != nullptr) return false;
    host = enet_host_create(nullptr, 1, kChannelCount, 0, 0);
    if (host == nullptr) {
        LOG_ERROR("[Net] Could not create ENet client host");
        return false;
    }
    ENetAddress address;
    if (enet_address_set_host(&address, hostName.c_str()) != 0) {
        LOG_ERROR("[Net] Could not resolve '%s'", hostName.c_str());
        enet_host_destroy(host);
        host = nullptr;
        return false;
    }
    address.port = port;
    ENetPeer *peer = enet_host_connect(host, &address, kChannelCount, kProtocolVersion);
    if (peer == nullptr) {
        LOG_ERROR("[Net] enet_host_connect failed");
        enet_host_destroy(host);
        host = nullptr;
        return false;
    }
    registerPeer(peer);
    LOG_MESSAGE("[Net] ENet connecting to %s:%u", hostName.c_str(), port);
    return true;
}

void EnetTransport::disconnect(ConnectionId conn)
{
    if (ENetPeer *peer = findPeer(conn)) enet_peer_disconnect_later(peer, 0);
}

void EnetTransport::shutdown()
{
    if (host == nullptr) return;
    // Aviso de desconexión a todos y unos milisegundos para que salga; el resto lo detecta el remoto por timeout
    for (auto &[conn, peer] : peers) enet_peer_disconnect(peer, 0);
    enet_host_flush(host);
    ENetEvent event;
    int budget = 50;
    while (budget-- > 0 && enet_host_service(host, &event, 2) > 0) {
        if (event.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(event.packet);
    }
    for (auto &[conn, peer] : peers) enet_peer_reset(peer);
    peers.clear();
    enet_host_destroy(host);
    host = nullptr;
}

void EnetTransport::send(ConnectionId conn, Channel channel, const uint8_t *data, size_t size)
{
    ENetPeer *peer = findPeer(conn);
    if (peer == nullptr || peer->state != ENET_PEER_STATE_CONNECTED) return;
    // ENet: sin flag = no fiable y secuenciado (descarta los viejos); UNSEQUENCED = no fiable y sin orden;
    // RELIABLE = ordenado y garantizado. Un no fiable de más de 1 MTU ENet lo trocea y lo manda fiable.
    enet_uint32 flags = 0;
    switch (DeliveryFor(channel)) {
        case Delivery::Reliable:            flags = ENET_PACKET_FLAG_RELIABLE; break;
        case Delivery::Unreliable:          flags = ENET_PACKET_FLAG_UNSEQUENCED; break;
        case Delivery::UnreliableSequenced: flags = 0; break;
    }
    ENetPacket *packet = enet_packet_create(data, size, flags);
    if (packet == nullptr) return;
    if (enet_peer_send(peer, static_cast<enet_uint8>(channel), packet) != 0) enet_packet_destroy(packet);
}

void EnetTransport::poll(std::vector<TransportEvent> &out)
{
    if (host == nullptr) return;
    ENetEvent event;
    while (enet_host_service(host, &event, 0) > 0) {
        switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                // En el host la conexión es nueva; en el cliente ya estaba registrada al llamar a connect()
                ConnectionId conn = ConnOf(event.peer);
                if (conn == kInvalidConnection || findPeer(conn) != event.peer) conn = registerPeer(event.peer);
                // Sin el estrangulador de ENet para lo no fiable: cuando el ping sube un momento (un frame largo, un equipo que
                // tira de swap) ENet descarta al azar paquetes no fiables, y se perdían partes de snapshots y eventos (un tercio
                // de los disparos en una batalla de 100 contra 100). El ancho de banda lo limita ya el juego (relevancia, deltas).
                enet_peer_throttle_configure(event.peer, ENET_PEER_PACKET_THROTTLE_INTERVAL, ENET_PEER_PACKET_THROTTLE_SCALE, 0);
                // Margen antes de dar la conexión por perdida: un equipo cargando una escena grande puede pasar muchos segundos
                // sin atender la red. Las salidas a propósito avisan al otro lado y no esperan a este plazo.
                enet_peer_timeout(event.peer, 0, 15000, 60000);
                TransportEvent e;
                e.type = TransportEventType::Connected;
                e.conn = conn;
                out.push_back(std::move(e));
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT: {
                ConnectionId conn = ConnOf(event.peer);
                peers.erase(conn);
                event.peer->data = nullptr;
                TransportEvent e;
                e.type = TransportEventType::Disconnected;
                e.conn = conn;
                out.push_back(std::move(e));
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE: {
                if (event.channelID < kChannelCount && event.packet->dataLength <= kMaxPacketSize) {
                    TransportEvent e;
                    e.type = TransportEventType::Received;
                    e.conn = ConnOf(event.peer);
                    e.channel = static_cast<Channel>(event.channelID);
                    e.data.assign(event.packet->data, event.packet->data + event.packet->dataLength);
                    out.push_back(std::move(e));
                }
                enet_packet_destroy(event.packet);
                break;
            }
            default:
                break;
        }
    }
}

void EnetTransport::flush()
{
    if (host != nullptr) enet_host_flush(host);
}

uint32_t EnetTransport::roundTripMs(ConnectionId conn) const
{
    const ENetPeer *peer = findPeer(conn);
    return peer != nullptr ? peer->roundTripTime : 0;
}

float EnetTransport::packetLoss(ConnectionId conn) const
{
    const ENetPeer *peer = findPeer(conn);
    return peer != nullptr ? static_cast<float>(peer->packetLoss) / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE) : 0.f;
}

} // namespace Net
