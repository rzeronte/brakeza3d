/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <random>
#include "../../include/Net/NetSession.h"
#include "../../include/Net/generated/net_protocol_generated.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    constexpr size_t   kMaxChatLength   = 512;
    constexpr size_t   kMaxNameLength   = 64;
    constexpr uint32_t kMaxInvalidCount = 20;   // paquetes inválidos tolerados antes de echar a un remoto

    template <class T>
    void FinishEnvelope(flatbuffers::FlatBufferBuilder &fbb, NetProto::Message type, flatbuffers::Offset<T> msg)
    {
        NetProto::FinishEnvelopeBuffer(fbb, NetProto::CreateEnvelope(fbb, type, msg.Union()));
    }

    std::string Truncated(const flatbuffers::String *s, size_t max)
    {
        if (s == nullptr) return {};
        std::string out = s->str();
        if (out.size() > max) out.resize(max);
        return out;
    }

    uint64_t RandomSeed()
    {
        std::random_device rd;
        uint64_t s = (static_cast<uint64_t>(rd()) << 32) ^ rd() ^ static_cast<uint64_t>(NetClock::localUs());
        return s != 0 ? s : 0x9E3779B97F4A7C15ull;
    }
}

const char *SessionStateName(SessionState s)
{
    switch (s) {
        case SessionState::Idle:         return "idle";
        case SessionState::Hosting:      return "hosting";
        case SessionState::Connecting:   return "connecting";
        case SessionState::Connected:    return "connected";
        case SessionState::Disconnected: return "disconnected";
    }
    return "?";
}

NetSession::NetSession(std::unique_ptr<ITransport> t, SessionConfig c, Callbacks cb)
:
    transport(std::move(t)),
    config(std::move(c)),
    callbacks(std::move(cb))
{
    if (config.playerName.size() > kMaxNameLength) config.playerName.resize(kMaxNameLength);
    windowStartUs = NetClock::localUs();
}

NetSession::~NetSession()
{
    if (transport) transport->shutdown();
}

bool NetSession::host(uint16_t port)
{
    if (state != SessionState::Idle) return false;
    if (!transport->listen(port, config.maxPeers)) return false;

    state = SessionState::Hosting;
    localPeer = kHostPeer;
    hostName = config.playerName;
    seed = config.seed != 0 ? config.seed : RandomSeed();
    startTick = currentTick;
    clock.reset();
    peers[kHostPeer] = { kHostPeer, config.playerName, 0.f, true };
    LOG_MESSAGE("[Net] Hosting '%s' v%s on port %u (%s)", config.gameId.c_str(), config.gameVersion.c_str(), port, transport->name());
    if (callbacks.onConnected) callbacks.onConnected(localPeer);
    return true;
}

bool NetSession::join(const std::string &address, uint16_t port)
{
    if (state != SessionState::Idle) return false;
    if (!transport->connect(address, port)) return false;
    state = SessionState::Connecting;
    earlyEvents.clear();
    clock.reset();
    LOG_MESSAGE("[Net] Joining %s:%u (%s)", address.c_str(), port, transport->name());
    return true;
}

void NetSession::leave(const std::string &reason)
{
    if (state == SessionState::Idle || state == SessionState::Disconnected) return;
    finish(reason);
}

void NetSession::finish(const std::string &reason)
{
    state = SessionState::Disconnected;
    transport->shutdown();
    remotes.clear();
    peers.clear();
    localPeer = kInvalidPeer;
    LOG_MESSAGE("[Net] Session closed: %s", reason.c_str());
    if (callbacks.onDisconnected) callbacks.onDisconnected(reason);
}

void NetSession::poll()
{
    if (state == SessionState::Idle || state == SessionState::Disconnected) return;

    events.clear();
    transport->poll(events);
    for (const auto &e : events) {
        if (state == SessionState::Disconnected) break;   // un callback cerró la sesión: el resto sobra
        switch (e.type) {
            case TransportEventType::Connected:    handleConnected(e.conn); break;
            case TransportEventType::Disconnected: handleDisconnected(e.conn); break;
            case TransportEventType::Received:     handleReceived(e); break;
        }
    }
    if (state == SessionState::Disconnected) return;

    const int64_t now = NetClock::localUs();
    const int64_t handshakeUs = static_cast<int64_t>(config.handshakeTimeoutMs) * 1000;
    std::vector<ConnectionId> stale;
    for (auto &[conn, r] : remotes) {
        if (r.peer == kInvalidPeer) {
            if (now - r.connectedAtUs > handshakeUs) stale.push_back(conn);
            continue;
        }
        if (now - r.lastPingUs >= static_cast<int64_t>(config.pingIntervalMs) * 1000) sendPing(r, now);
    }
    for (ConnectionId conn : stale) {
        if (isHost()) rejectAndDrop(conn, "handshake timeout");
        else { finish("handshake timeout"); return; }
    }
    updateRates(now);
}

void NetSession::flush()
{
    if (state == SessionState::Idle || state == SessionState::Disconnected) return;
    transport->flush();
}

void NetSession::handleConnected(ConnectionId conn)
{
    Remote r;
    r.conn = conn;
    r.connectedAtUs = NetClock::localUs();
    r.lastPingUs = r.connectedAtUs;
    remotes[conn] = r;

    if (state == SessionState::Connecting) {
        flatbuffers::FlatBufferBuilder fbb(256);
        auto hello = NetProto::CreateHelloDirect(fbb, kProtocolVersion, config.gameId.c_str(), config.gameVersion.c_str(), config.playerName.c_str());
        FinishEnvelope(fbb, NetProto::Message::Hello, hello);
        sendRaw(conn, Channel::Control, fbb.GetBufferPointer(), fbb.GetSize());
    }
}

void NetSession::handleDisconnected(ConnectionId conn)
{
    auto it = remotes.find(conn);
    if (state == SessionState::Connecting || state == SessionState::Connected) {
        finish(state == SessionState::Connecting ? "could not connect" : "connection lost");
        return;
    }
    if (it == remotes.end()) return;
    const PeerId peer = it->second.peer;
    remotes.erase(it);
    if (peer != kInvalidPeer) removePeer(peer, "disconnected");
}

void NetSession::removePeer(PeerId id, const std::string &reason)
{
    auto it = peers.find(id);
    if (it == peers.end()) return;
    peers.erase(it);
    LOG_MESSAGE("[Net] Peer %u left (%s)", id, reason.c_str());

    if (isHost()) {
        flatbuffers::FlatBufferBuilder fbb(128);
        auto left = NetProto::CreatePeerLeftDirect(fbb, id, reason.c_str());
        FinishEnvelope(fbb, NetProto::Message::PeerLeft, left);
        broadcastRaw(Channel::Control, fbb.GetBufferPointer(), fbb.GetSize());
    }
    if (callbacks.onPeerLeft) callbacks.onPeerLeft(id, reason);
}

void NetSession::rejectAndDrop(ConnectionId conn, const std::string &reason)
{
    flatbuffers::FlatBufferBuilder fbb(128);
    auto reject = NetProto::CreateRejectDirect(fbb, reason.c_str());
    FinishEnvelope(fbb, NetProto::Message::Reject, reject);
    sendRaw(conn, Channel::Control, fbb.GetBufferPointer(), fbb.GetSize());
    LOG_WARNING("[Net] Rejecting connection %u: %s", conn, reason.c_str());

    auto it = remotes.find(conn);
    PeerId peer = it != remotes.end() ? it->second.peer : kInvalidPeer;
    remotes.erase(conn);
    transport->disconnect(conn);
    if (peer != kInvalidPeer) removePeer(peer, reason);
}

void NetSession::markInvalid(Remote *r, ConnectionId conn)
{
    stats.invalidPackets++;
    if (r == nullptr) return;
    if (++r->invalidCount >= kMaxInvalidCount) {
        if (isHost()) rejectAndDrop(conn, "too many invalid packets");
        else finish("too many invalid packets from host");
    }
}

NetSession::Remote *NetSession::findRemoteByPeer(PeerId peer)
{
    for (auto &[conn, r] : remotes) if (r.peer == peer) return &r;
    return nullptr;
}

void NetSession::handleReceived(const TransportEvent &e)
{
    auto rit = remotes.find(e.conn);
    Remote *remote = rit != remotes.end() ? &rit->second : nullptr;
    const int ch = static_cast<int>(e.channel);
    stats.channels[ch].bytesIn += e.data.size();
    stats.channels[ch].packetsIn++;
    windowIn[ch] += e.data.size();

    if (remote == nullptr || e.data.empty() || e.data.size() > kMaxPacketSize) { markInvalid(remote, e.conn); return; }

    flatbuffers::Verifier verifier(e.data.data(), e.data.size());
    if (!NetProto::VerifyEnvelopeBuffer(verifier)) { markInvalid(remote, e.conn); return; }
    const NetProto::Envelope *env = NetProto::GetEnvelope(e.data.data());
    const bool handshaken = remote->peer != kInvalidPeer;
    const int64_t now = NetClock::localUs();

    // Cliente aún sin Welcome: ENet ordena por canal, no entre canales, así que con pérdidas un mensaje del host en
    // otro canal (el arranque de un modelo, por ejemplo) puede llegar antes que el Welcome. Se guarda y se procesa
    // después, en vez de tirarlo
    if (!isHost() && !handshaken && state == SessionState::Connecting &&
        env->msg_type() != NetProto::Message::Welcome && env->msg_type() != NetProto::Message::Reject) {
        if (earlyEvents.size() < 256) earlyEvents.push_back(e);
        return;
    }

    switch (env->msg_type()) {
        case NetProto::Message::Hello: {
            const auto *m = env->msg_as_Hello();
            if (!isHost() || handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            const std::string gameId = Truncated(m->game_id(), 128);
            const std::string gameVersion = Truncated(m->game_version(), 64);
            std::string name = Truncated(m->name(), kMaxNameLength);
            if (m->protocol() != kProtocolVersion) { rejectAndDrop(e.conn, "protocol version mismatch"); return; }
            if (gameId != config.gameId)            { rejectAndDrop(e.conn, "different game"); return; }
            if (gameVersion != config.gameVersion)  { rejectAndDrop(e.conn, "game version mismatch (host " + config.gameVersion + ")"); return; }
            if (!acceptingPeers) { rejectAndDrop(e.conn, closedReason.empty() ? "session closed" : closedReason); return; }
            if (peers.size() - 1 >= config.maxPeers) { rejectAndDrop(e.conn, "session full"); return; }
            if (name.empty()) name = "player";

            PeerId id = nextPeerId++;
            if (nextPeerId == kInvalidPeer) nextPeerId = 1;
            remote->peer = id;
            remote->name = name;
            remote->lastPingUs = 0;   // primer ping en el siguiente poll

            flatbuffers::FlatBufferBuilder welcome(256);
            auto w = NetProto::CreateWelcomeDirect(welcome, id, config.tickRate, static_cast<NetProto::SyncModel>(config.model), seed, currentTick, hostName.c_str());
            FinishEnvelope(welcome, NetProto::Message::Welcome, w);
            sendRaw(e.conn, Channel::Control, welcome.GetBufferPointer(), welcome.GetSize());

            peers[id] = { id, name, -1.f, false };

            flatbuffers::FlatBufferBuilder list(512);
            std::vector<flatbuffers::Offset<NetProto::PeerInfo>> infos;
            for (const auto &[pid, p] : peers) infos.push_back(NetProto::CreatePeerInfoDirect(list, pid, p.name.c_str()));
            auto pl = NetProto::CreatePeerListDirect(list, &infos);
            FinishEnvelope(list, NetProto::Message::PeerList, pl);
            sendRaw(e.conn, Channel::Control, list.GetBufferPointer(), list.GetSize());

            flatbuffers::FlatBufferBuilder joined(128);
            auto pj = NetProto::CreatePeerJoinedDirect(joined, id, name.c_str());
            FinishEnvelope(joined, NetProto::Message::PeerJoined, pj);
            broadcastRaw(Channel::Control, joined.GetBufferPointer(), joined.GetSize(), e.conn);

            LOG_MESSAGE("[Net] Peer %u '%s' joined", id, name.c_str());
            if (callbacks.onPeerJoined) callbacks.onPeerJoined(id, name);
            return;
        }
        case NetProto::Message::Welcome: {
            const auto *m = env->msg_as_Welcome();
            if (isHost() || state != SessionState::Connecting || m == nullptr || m->peer() == kHostPeer || m->peer() == kInvalidPeer) {
                markInvalid(remote, e.conn);
                return;
            }
            localPeer = m->peer();
            remoteTickRate = m->tick_rate();
            seed = m->seed();
            startTick = m->start_tick();
            hostName = Truncated(m->host_name(), kMaxNameLength);
            remote->peer = kHostPeer;
            remote->name = hostName;
            remote->lastPingUs = 0;
            state = SessionState::Connected;
            peers[localPeer] = { localPeer, config.playerName, 0.f, true };
            LOG_MESSAGE("[Net] Joined as peer %u (host '%s', %u Hz, model %s)", localPeer, hostName.c_str(), remoteTickRate,
                        SyncModelName(static_cast<SyncModelKind>(m->model())));
            if (callbacks.onConnected) callbacks.onConnected(localPeer);
            if (!earlyEvents.empty()) {
                std::vector<TransportEvent> early;
                early.swap(earlyEvents);
                for (const auto &ev : early) handleReceived(ev);
            }
            return;
        }
        case NetProto::Message::Reject: {
            const auto *m = env->msg_as_Reject();
            if (isHost() || m == nullptr) { markInvalid(remote, e.conn); return; }
            finish("rejected: " + Truncated(m->reason(), 256));
            return;
        }
        case NetProto::Message::PeerList: {
            const auto *m = env->msg_as_PeerList();
            if (isHost() || !handshaken || m == nullptr || m->peers() == nullptr) { markInvalid(remote, e.conn); return; }
            for (const auto *p : *m->peers()) {
                if (p == nullptr || p->peer() == localPeer || p->peer() == kInvalidPeer || peers.count(p->peer()) != 0) continue;
                const std::string name = Truncated(p->name(), kMaxNameLength);
                peers[p->peer()] = { p->peer(), name, -1.f, false };
                if (callbacks.onPeerJoined) callbacks.onPeerJoined(p->peer(), name);
                if (state == SessionState::Disconnected) return;
            }
            return;
        }
        case NetProto::Message::PeerJoined: {
            const auto *m = env->msg_as_PeerJoined();
            if (isHost() || !handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            if (m->peer() == localPeer || m->peer() == kInvalidPeer || peers.count(m->peer()) != 0) return;
            const std::string name = Truncated(m->name(), kMaxNameLength);
            peers[m->peer()] = { m->peer(), name, -1.f, false };
            if (callbacks.onPeerJoined) callbacks.onPeerJoined(m->peer(), name);
            return;
        }
        case NetProto::Message::PeerLeft: {
            const auto *m = env->msg_as_PeerLeft();
            if (isHost() || !handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            removePeer(m->peer(), Truncated(m->reason(), 256));
            return;
        }
        case NetProto::Message::Ping: {
            const auto *m = env->msg_as_Ping();
            if (!handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            flatbuffers::FlatBufferBuilder fbb(64);
            auto pong = NetProto::CreatePong(fbb, m->seq(), m->sent_us(), clock.nowUs(), currentTick);
            FinishEnvelope(fbb, NetProto::Message::Pong, pong);
            sendRaw(e.conn, Channel::Control, fbb.GetBufferPointer(), fbb.GetSize());
            return;
        }
        case NetProto::Message::Pong: {
            const auto *m = env->msg_as_Pong();
            if (!handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            if (m->sent_us() > now || m->sent_us() <= 0) { markInvalid(remote, e.conn); return; }
            const float rtt = static_cast<float>(now - m->sent_us()) / 1000.f;
            // Media móvil: el valor del panel no salta con cada muestra
            remote->rttMs = remote->rttMs < 0.f ? rtt : remote->rttMs * 0.8f + rtt * 0.2f;
            auto pit = peers.find(remote->peer);
            if (pit != peers.end()) pit->second.rttMs = remote->rttMs;
            if (!isHost()) clock.addSample(m->sent_us(), m->remote_us(), now);
            return;
        }
        case NetProto::Message::Chat: {
            const auto *m = env->msg_as_Chat();
            if (!handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            const std::string text = Truncated(m->text(), kMaxChatLength);
            if (isHost()) {
                // El remitente es el de la conexión, no el que diga el mensaje
                const PeerId from = remote->peer;
                flatbuffers::FlatBufferBuilder fbb(128 + text.size());
                auto chat = NetProto::CreateChatDirect(fbb, from, text.c_str());
                FinishEnvelope(fbb, NetProto::Message::Chat, chat);
                broadcastRaw(Channel::Chat, fbb.GetBufferPointer(), fbb.GetSize(), e.conn);
                if (callbacks.onChat) callbacks.onChat(from, text);
            } else {
                if (callbacks.onChat) callbacks.onChat(m->from(), text);
            }
            return;
        }
        case NetProto::Message::Payload: {
            const auto *m = env->msg_as_Payload();
            if (!handshaken || m == nullptr) { markInvalid(remote, e.conn); return; }
            const PeerId from = isHost() ? remote->peer : m->from();
            std::vector<uint8_t> data;
            if (m->data() != nullptr) data.assign(m->data()->begin(), m->data()->end());
            if (callbacks.onPayload) callbacks.onPayload(from, e.channel, m->tick(), data);
            return;
        }
        default:
            markInvalid(remote, e.conn);
            return;
    }
}

void NetSession::sendPing(Remote &r, int64_t nowUs)
{
    r.lastPingUs = nowUs;
    flatbuffers::FlatBufferBuilder fbb(64);
    auto ping = NetProto::CreatePing(fbb, ++r.pingSeq, nowUs);
    FinishEnvelope(fbb, NetProto::Message::Ping, ping);
    sendRaw(r.conn, Channel::Control, fbb.GetBufferPointer(), fbb.GetSize());
}

void NetSession::sendChat(const std::string &rawText)
{
    if (!isActive()) return;
    std::string text = rawText.size() > kMaxChatLength ? rawText.substr(0, kMaxChatLength) : rawText;
    flatbuffers::FlatBufferBuilder fbb(128 + text.size());
    auto chat = NetProto::CreateChatDirect(fbb, localPeer, text.c_str());
    FinishEnvelope(fbb, NetProto::Message::Chat, chat);
    broadcastRaw(Channel::Chat, fbb.GetBufferPointer(), fbb.GetSize());
    // El propio mensaje también llega al callback local: la interfaz de chat no tiene que distinguir
    if (callbacks.onChat) callbacks.onChat(localPeer, text);
}

void NetSession::sendPayload(Channel channel, NetTick tick, const std::vector<uint8_t> &data, PeerId to)
{
    if (!isActive()) return;
    flatbuffers::FlatBufferBuilder fbb(64 + data.size());
    auto payload = NetProto::CreatePayloadDirect(fbb, tick, localPeer, &data);
    FinishEnvelope(fbb, NetProto::Message::Payload, payload);
    if (to == kInvalidPeer) {
        broadcastRaw(channel, fbb.GetBufferPointer(), fbb.GetSize());
    } else if (Remote *r = findRemoteByPeer(to)) {
        sendRaw(r->conn, channel, fbb.GetBufferPointer(), fbb.GetSize());
    }
}

void NetSession::sendRaw(ConnectionId conn, Channel channel, const uint8_t *data, size_t size)
{
    transport->send(conn, channel, data, size);
    const int ch = static_cast<int>(channel);
    stats.channels[ch].bytesOut += size;
    stats.channels[ch].packetsOut++;
    windowOut[ch] += size;
}

void NetSession::broadcastRaw(Channel channel, const uint8_t *data, size_t size, ConnectionId except)
{
    for (auto &[conn, r] : remotes) {
        if (conn == except || r.peer == kInvalidPeer) continue;
        sendRaw(conn, channel, data, size);
    }
}

void NetSession::updateRates(int64_t nowUs)
{
    const int64_t elapsed = nowUs - windowStartUs;
    if (elapsed < 1000000) return;
    const float seconds = static_cast<float>(elapsed) / 1000000.f;
    for (int c = 0; c < kChannelCount; c++) {
        stats.channels[c].kbpsOut = static_cast<float>(windowOut[c]) * 8.f / 1000.f / seconds;
        stats.channels[c].kbpsIn  = static_cast<float>(windowIn[c]) * 8.f / 1000.f / seconds;
        windowOut[c] = 0;
        windowIn[c] = 0;
    }
    windowStartUs = nowUs;

    float loss = 0.f;
    int n = 0;
    for (const auto &[conn, r] : remotes) {
        if (r.peer == kInvalidPeer) continue;
        loss += transport->packetLoss(conn);
        n++;
    }
    stats.transportLoss = n > 0 ? loss / static_cast<float>(n) : 0.f;
}

float NetSession::getPingMs(PeerId peer) const
{
    if (peer == localPeer && localPeer != kInvalidPeer) return 0.f;
    for (const auto &[conn, r] : remotes) if (r.peer == peer) return r.rttMs;
    return -1.f;
}

} // namespace Net
