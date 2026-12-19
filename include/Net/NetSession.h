/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETSESSION_H
#define BRAKEZA3D_NETSESSION_H

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "ITransport.h"
#include "NetClock.h"

namespace Net {

struct SessionConfig {
    std::string gameId = "brakeza";       // host y clientes deben coincidir
    std::string gameVersion = "1";        // idem: versiones distintas se rechazan en el handshake
    std::string playerName = "player";
    uint16_t tickRate = 30;
    uint16_t maxPeers = 8;                // clientes, sin contar el host
    SyncModelKind model = SyncModelKind::None;
    uint64_t seed = 0;                    // 0 = el host elige una al azar
    uint32_t pingIntervalMs = 500;
    uint32_t handshakeTimeoutMs = 5000;
};

enum class SessionState : uint8_t { Idle, Hosting, Connecting, Connected, Disconnected };
const char *SessionStateName(SessionState s);

struct PeerInfo {
    PeerId id = kInvalidPeer;
    std::string name;
    float rttMs = -1.f;                   // medido por la sesión (ping/pong); -1 = aún sin medir
    bool local = false;
};

struct ChannelStats {
    uint64_t bytesOut = 0, bytesIn = 0;
    uint64_t packetsOut = 0, packetsIn = 0;
    float kbpsOut = 0.f, kbpsIn = 0.f;    // kilobits por segundo, ventana de 1 s
};

struct SessionStats {
    std::array<ChannelStats, kChannelCount> channels{};
    uint64_t invalidPackets = 0;          // descartados por no pasar el Verifier o por venir de quien no debe
    float transportLoss = 0.f;            // 0..1, la que estima el transporte (ENet: paquetes fiables)
};

// L1: sesión en estrella (el host es el peer 0 y reenvía lo que haga falta a los demás). Handshake con versión de
// protocolo y de juego, lista de peers, ping, reloj de red y chat. Todo paquete entrante se valida con el Verifier de
// FlatBuffers antes de leerlo. Solo hilo principal.
class NetSession {
public:
    struct Callbacks {
        std::function<void(PeerId local)> onConnected;            // cliente: aceptado por el host; host: al empezar a escuchar
        std::function<void(const std::string &reason)> onDisconnected;
        std::function<void(PeerId, const std::string &name)> onPeerJoined;
        std::function<void(PeerId, const std::string &reason)> onPeerLeft;
        std::function<void(PeerId from, const std::string &text)> onChat;
        std::function<void(PeerId from, Channel, NetTick, const std::vector<uint8_t> &)> onPayload;   // fases siguientes
    };

private:
    struct Remote {
        ConnectionId conn = kInvalidConnection;
        PeerId peer = kInvalidPeer;       // kInvalidPeer hasta completar el handshake
        std::string name;
        float rttMs = -1.f;
        int64_t connectedAtUs = 0;
        int64_t lastPingUs = 0;
        uint32_t pingSeq = 0;
        uint32_t invalidCount = 0;
    };

    std::unique_ptr<ITransport> transport;
    SessionConfig config;
    Callbacks callbacks;
    SessionState state = SessionState::Idle;
    PeerId localPeer = kInvalidPeer;
    std::string hostName;
    NetTick currentTick = 0;
    NetTick startTick = 0;
    uint16_t remoteTickRate = 0;
    uint64_t seed = 0;
    NetClock clock;

    std::unordered_map<ConnectionId, Remote> remotes;
    std::map<PeerId, PeerInfo> peers;     // todos los de la sesión, incluido el local
    PeerId nextPeerId = 1;
    bool acceptingPeers = true;
    std::string closedReason;

    SessionStats stats;
    std::array<uint64_t, kChannelCount> windowOut{}, windowIn{};
    int64_t windowStartUs = 0;
    std::vector<TransportEvent> events;   // reutilizado en cada poll
    std::vector<TransportEvent> earlyEvents;   // cliente: lo que llegó del host antes del Welcome

    void handleConnected(ConnectionId conn);
    void handleDisconnected(ConnectionId conn);
    void handleReceived(const TransportEvent &e);
    void rejectAndDrop(ConnectionId conn, const std::string &reason);
    void sendRaw(ConnectionId conn, Channel channel, const uint8_t *data, size_t size);
    void broadcastRaw(Channel channel, const uint8_t *data, size_t size, ConnectionId except = kInvalidConnection);
    void sendPing(Remote &r, int64_t nowUs);
    void removePeer(PeerId id, const std::string &reason);
    void updateRates(int64_t nowUs);
    void markInvalid(Remote *r, ConnectionId conn);
    Remote *findRemoteByPeer(PeerId peer);
    void finish(const std::string &reason);

public:
    NetSession(std::unique_ptr<ITransport> transport, SessionConfig config, Callbacks callbacks);
    ~NetSession();

    bool host(uint16_t port);
    bool join(const std::string &address, uint16_t port);
    void leave(const std::string &reason = "leave");

    void poll();              // inicio del frame: recibe, despacha, pings
    void flush();             // final del frame: envía lo pendiente

    void sendChat(const std::string &text);
    // Carga del juego: el host la envía a todos (o a uno), el cliente al host. Base de las fases siguientes.
    void sendPayload(Channel channel, NetTick tick, const std::vector<uint8_t> &data, PeerId to = kInvalidPeer);

    // Host: deja de aceptar uniones (partida en marcha); a los que lleguen se les rechaza con `reason`
    void setAcceptingPeers(bool accept, const std::string &reason = "") { acceptingPeers = accept; closedReason = reason; }
    void setCurrentTick(NetTick t)                          { currentTick = t; }

    [[nodiscard]] SessionState getState() const             { return state; }
    [[nodiscard]] bool isHost() const                       { return state == SessionState::Hosting; }
    [[nodiscard]] bool isActive() const                     { return state == SessionState::Hosting || state == SessionState::Connected; }
    [[nodiscard]] PeerId getLocalPeer() const               { return localPeer; }
    [[nodiscard]] const std::map<PeerId, PeerInfo> &getPeers() const { return peers; }
    [[nodiscard]] float getPingMs(PeerId peer) const;       // -1 si no se conoce
    [[nodiscard]] const SessionStats &getStats() const      { return stats; }
    [[nodiscard]] const SessionConfig &getConfig() const    { return config; }
    [[nodiscard]] uint64_t getSeed() const                  { return seed; }
    [[nodiscard]] NetTick getStartTick() const              { return startTick; }
    [[nodiscard]] uint16_t getTickRate() const              { return remoteTickRate != 0 ? remoteTickRate : config.tickRate; }
    [[nodiscard]] const NetClock &getClock() const          { return clock; }
    [[nodiscard]] ITransport *getTransport() const          { return transport.get(); }
};

} // namespace Net

#endif //BRAKEZA3D_NETSESSION_H
