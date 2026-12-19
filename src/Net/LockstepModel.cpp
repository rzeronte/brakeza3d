/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <algorithm>
#include <filesystem>
#include <fstream>
#include "../../include/Net/LockstepModel.h"
#include "../../include/Net/NetSession.h"
#include "../../include/Net/NetClock.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    constexpr size_t kKeptDumps = 8;
    constexpr size_t kKeptChecksums = 64;
    constexpr uint32_t kMaxRedundant = 32;     // ticks repetidos como mucho en un paquete de inputs o de conjuntos
    constexpr int64_t kResendUs = 30000;       // cada cuánto se repite lo pendiente sin novedades

    template <class Map>
    void TrimOldest(Map &m, size_t keep)
    {
        while (m.size() > keep) m.erase(m.begin());
    }
}

LockstepModel::LockstepModel(NetSession *s, INetSimulation *sim, LockstepConfig cfg)
:
    session(s),
    simulation(sim),
    config(std::move(cfg))
{
}

bool LockstepModel::startAsHost(NetTick start)
{
    if (session == nullptr || !session->isHost()) return false;
    participants.clear();
    for (const auto &[id, p] : session->getPeers()) participants.push_back(id);
    isHostSide = true;

    NetWriter w;
    w.writeU8(MsgStart);
    w.writeU32(start);
    w.writeU16(config.inputDelay);
    w.writeU16(config.checksumInterval);
    w.writeVarU32(static_cast<uint32_t>(participants.size()));
    for (PeerId p : participants) w.writeU16(p);
    sendToAll(Channel::Commands, w.finish());

    session->setAcceptingPeers(false, "game in progress");
    startAsClient(start, participants);
    isHostSide = true;
    return true;
}

void LockstepModel::startAsClient(NetTick start, const std::vector<PeerId> &peers)
{
    participants = peers;
    std::sort(participants.begin(), participants.end());
    startTick = start;
    lastSimulated = start;
    waitingTick = start;
    nextInputTick = start + config.inputDelay;
    confirmed.clear();
    collecting.clear();
    pendingLocal.clear();
    unconfirmedOwn.clear();
    history.clear();
    clientAck.clear();
    confirmedUpTo = start + config.inputDelay - 1;
    tickSetsDirty = false;
    desynced = false;
    running = true;

    // Los primeros inputDelay ticks no pueden llevar órdenes de nadie: vacíos por definición en todas las máquinas
    const std::vector<uint8_t> empty = EncodeBundle({});
    for (NetTick t = start; t < nextInputTick; t++) {
        NetCommandSet set;
        for (PeerId p : participants) set.push_back({ p, empty });
        confirmed[t] = std::move(set);
    }
    LOG_MESSAGE("[Net] Lockstep start at tick %u, %zu peers, input delay %u, checksum every %u ticks", start,
                participants.size(), config.inputDelay, config.checksumInterval);
    simulation->onSyncStart(start, participants);
}

bool LockstepModel::ParseStart(const std::vector<uint8_t> &data, NetTick &start, LockstepConfig &cfg, std::vector<PeerId> &peers)
{
    NetReader r(data.data(), data.size());
    if (r.readU8() != MsgStart) return false;
    start = r.readU32();
    cfg.inputDelay = r.readU16();
    cfg.checksumInterval = r.readU16();
    const uint32_t n = r.readVarU32();
    if (n == 0 || n > 4096) return false;
    peers.clear();
    for (uint32_t i = 0; i < n; i++) peers.push_back(r.readU16());
    return !r.hasOverflow() && cfg.inputDelay > 0;
}

void LockstepModel::sendToHost(Channel channel, const std::vector<uint8_t> &data)
{
    if (session) session->sendPayload(channel, lastSimulated, data, kHostPeer);
}

void LockstepModel::sendToAll(Channel channel, const std::vector<uint8_t> &data)
{
    if (session) session->sendPayload(channel, lastSimulated, data);
}

void LockstepModel::submitLocalCommand(std::vector<uint8_t> command)
{
    if (running && !desynced) pendingLocal.push_back(std::move(command));
}

bool LockstepModel::tryAdvance(NetTick tick)
{
    if (!running || desynced) return false;
    auto it = confirmed.find(tick);
    if (it == confirmed.end()) {
        waitingTick = tick;
        stalls++;   // falta el conjunto confirmado de este tick: se espera (la red va por detrás del input delay)
        return false;
    }
    NetCommandSet set = std::move(it->second);
    confirmed.erase(it);
    simulation->simulate(tick, set);
    if (tickObserver) tickObserver(tick, set);
    lastSimulated = tick;
    waitingTick = tick + 1;

    if (config.checksumInterval > 0 && (tick - startTick) % config.checksumInterval == 0) {
        uint64_t value = 0;
        if (simulation->checksum(tick, value)) {
            localChecksums[tick] = value;
            TrimOldest(localChecksums, kKeptChecksums);
            if (checksumObserver) checksumObserver(tick, value);
            std::string dump = simulation->dumpState(tick);
            if (!dump.empty()) {
                dumps[tick] = std::move(dump);
                TrimOldest(dumps, kKeptDumps);
            }
            if (isHostSide) {
                compareChecksums(tick);
            } else {
                NetWriter w;
                w.writeU8(MsgChecksum);
                w.writeU32(tick);
                w.writeU64(value);
                sendToHost(Channel::Events, w.finish());
            }
        }
    }
    if (!desynced) sendOwnInputs(tick);
    return true;
}

void LockstepModel::sendOwnInputs(NetTick simulatedTick)
{
    // Un bundle por tick, también vacío: el host no confirma un tick hasta tener el de cada participante
    bool added = false;
    while (nextInputTick <= simulatedTick + config.inputDelay) {
        std::vector<uint8_t> bundle = EncodeBundle(pendingLocal);
        pendingLocal.clear();
        if (isHostSide) submitBundle(nextInputTick, kHostPeer, std::move(bundle));
        else { unconfirmedOwn[nextInputTick] = std::move(bundle); added = true; }
        nextInputTick++;
    }
    if (added) sendInputPacket();
    if (isHostSide && tickSetsDirty) sendTickSets();
}

NetTick LockstepModel::contiguousConfirmed() const
{
    // Último tick T tal que este peer ya tiene (o ya simuló) todos los conjuntos hasta T
    NetTick t = waitingTick - 1;
    while (confirmed.count(t + 1) != 0) t++;
    return t;
}

void LockstepModel::sendInputPacket()
{
    // Canal no fiable: cada paquete repite todos los bundles propios que el host aún no ha confirmado (hasta 32),
    // así una pérdida se cubre con el siguiente paquete en vez de retener a los de detrás como un reenvío fiable
    NetWriter w;
    w.writeU8(MsgInput);
    w.writeU32(contiguousConfirmed());
    const size_t n = std::min<size_t>(unconfirmedOwn.size(), kMaxRedundant);
    w.writeVarU32(static_cast<uint32_t>(n));
    auto it = unconfirmedOwn.begin();
    std::advance(it, unconfirmedOwn.size() - n);
    for (; it != unconfirmedOwn.end(); ++it) {
        w.writeU32(it->first);
        w.writeBlob(it->second);
    }
    sendToHost(Channel::Inputs, w.finish());
    lastResendUs = NetClock::localUs();
}

void LockstepModel::sendTickSets()
{
    // A cada cliente, los conjuntos confirmados que aún no ha confirmado tener (hasta 32, los más viejos primero)
    tickSetsDirty = false;
    lastResendUs = NetClock::localUs();
    for (PeerId p : participants) {
        if (p == kHostPeer) continue;
        auto ack = clientAck.find(p);
        const NetTick from = ack != clientAck.end() ? ack->second + 1 : startTick;
        auto it = history.lower_bound(from);
        if (it == history.end()) continue;
        NetWriter w;
        w.writeU8(MsgTickSet);
        uint32_t count = 0;
        for (auto c = it; c != history.end() && count < kMaxRedundant; ++c) count++;
        w.writeVarU32(count);
        for (uint32_t i = 0; i < count; i++, ++it) {
            w.writeU32(it->first);
            w.writeVarU32(static_cast<uint32_t>(it->second.size()));
            for (const auto &c : it->second) {
                w.writeU16(c.peer);
                w.writeBlob(c.bundle);
            }
        }
        session->sendPayload(Channel::Inputs, lastSimulated, w.finish(), p);
    }
}

void LockstepModel::onFrame(double)
{
    if (!running || desynced) return;
    // Sin novedades, se repite lo pendiente cada ~30 ms: cubre pérdidas aunque nadie esté simulando (todos esperando)
    const bool due = NetClock::localUs() - lastResendUs >= kResendUs;
    if (isHostSide) {
        if (tickSetsDirty || due) sendTickSets();
    } else if (!unconfirmedOwn.empty() && due) {
        sendInputPacket();
    }
}

void LockstepModel::submitBundle(NetTick tick, PeerId peer, std::vector<uint8_t> bundle)
{
    if (tick < startTick + config.inputDelay || tick <= confirmedUpTo || history.count(tick) != 0) return;
    if (std::find(participants.begin(), participants.end(), peer) == participants.end()) return;
    auto &slot = collecting[tick];
    if (slot.count(peer) != 0) return;   // repetido (redundancia)
    std::vector<std::vector<uint8_t>> check;
    if (!DecodeBundle(bundle, check)) bundle = EncodeBundle({});   // bundle corrupto: cuenta como vacío
    slot[peer] = std::move(bundle);
    tryConfirm(tick);
}

void LockstepModel::tryConfirm(NetTick tick)
{
    auto it = collecting.find(tick);
    if (it == collecting.end()) return;
    for (PeerId p : participants) if (it->second.count(p) == 0) return;

    NetCommandSet set;
    for (PeerId p : participants) set.push_back({ p, std::move(it->second[p]) });
    collecting.erase(it);
    history[tick] = set;
    confirmed[tick] = std::move(set);
    while (history.count(confirmedUpTo + 1) != 0) confirmedUpTo++;
    tickSetsDirty = true;
}

void LockstepModel::trimHistory()
{
    // Lo que todos los clientes ya tienen no hace falta reenviarlo
    NetTick minAck = confirmedUpTo;
    for (PeerId p : participants) {
        if (p == kHostPeer) continue;
        auto it = clientAck.find(p);
        minAck = std::min(minAck, it != clientAck.end() ? it->second : startTick);
    }
    while (!history.empty() && history.begin()->first <= minAck) history.erase(history.begin());
}

void LockstepModel::onPeerLeft(PeerId peer)
{
    participants.erase(std::remove(participants.begin(), participants.end(), peer), participants.end());
    clientAck.erase(peer);
    if (!isHostSide) return;
    std::vector<NetTick> pending;
    for (const auto &[tick, bundles] : collecting) pending.push_back(tick);
    for (NetTick t : pending) tryConfirm(t);
}

void LockstepModel::onPayload(PeerId from, Channel, const std::vector<uint8_t> &data)
{
    if (!running || data.empty()) return;
    NetReader r(data.data(), data.size());
    const uint8_t kind = r.readU8();
    switch (kind) {
        case MsgInput: {
            if (!isHostSide) return;
            const NetTick ack = r.readU32();
            const uint32_t n = r.readVarU32();
            if (r.hasOverflow() || n > kMaxRedundant) return;
            auto &known = clientAck[from];
            if (ack > known) known = ack;
            for (uint32_t i = 0; i < n; i++) {
                const NetTick tick = r.readU32();
                std::vector<uint8_t> bundle = r.readBlob();
                if (r.hasOverflow()) return;
                submitBundle(tick, from, std::move(bundle));
            }
            trimHistory();
            return;
        }
        case MsgTickSet: {
            if (isHostSide || from != kHostPeer) return;
            const uint32_t count = r.readVarU32();
            if (r.hasOverflow() || count > kMaxRedundant) return;
            for (uint32_t k = 0; k < count; k++) {
                const NetTick tick = r.readU32();
                const uint32_t n = r.readVarU32();
                if (r.hasOverflow() || n > 4096) return;
                NetCommandSet set;
                for (uint32_t i = 0; i < n; i++) {
                    NetCommand c;
                    c.peer = r.readU16();
                    c.bundle = r.readBlob();
                    set.push_back(std::move(c));
                }
                if (r.hasOverflow()) return;
                if (tick >= waitingTick && confirmed.count(tick) == 0) confirmed[tick] = std::move(set);
            }
            // Lo propio que el host ya confirmó no hace falta repetirlo
            const NetTick upTo = contiguousConfirmed();
            while (!unconfirmedOwn.empty() && unconfirmedOwn.begin()->first <= upTo) unconfirmedOwn.erase(unconfirmedOwn.begin());
            return;
        }
        case MsgChecksum: {
            if (!isHostSide) return;
            const NetTick tick = r.readU32();
            const uint64_t value = r.readU64();
            if (!r.hasOverflow()) handleChecksum(tick, from, value);
            return;
        }
        case MsgDesync: {
            if (isHostSide || from != kHostPeer || desynced) return;
            const NetTick tick = r.readU32();
            const PeerId peer = r.readU16();
            const uint64_t expected = r.readU64();
            const uint64_t got = r.readU64();
            if (r.hasOverflow()) return;
            (void)expected; (void)got;   // solo para el log
            desynced = true;
            LOG_ERROR("[Net] Lockstep DESYNC at tick %u (peer %u: %s, host: %s)", tick, peer,
                      std::to_string(got).c_str(), std::to_string(expected).c_str());
            auto dit = dumps.find(tick);
            const std::string text = dit != dumps.end() ? dit->second : std::string("(no dump for this tick)");
            writeDump(tick, session ? session->getLocalPeer() : kInvalidPeer, text);
            NetWriter w;
            w.writeU8(MsgDesyncDump);
            w.writeU32(tick);
            w.writeString(text);
            sendToHost(Channel::Events, w.finish());
            simulation->onDesync(tick, peer);
            return;
        }
        case MsgDesyncDump: {
            if (!isHostSide) return;
            const NetTick tick = r.readU32();
            const std::string text = r.readString(kMaxPacketSize);
            if (!r.hasOverflow()) writeDump(tick, from, text);
            return;
        }
        default:
            return;
    }
}

void LockstepModel::handleChecksum(NetTick tick, PeerId peer, uint64_t value)
{
    remoteChecksums[tick][peer] = value;
    TrimOldest(remoteChecksums, kKeptChecksums);
    compareChecksums(tick);
}

void LockstepModel::compareChecksums(NetTick tick)
{
    auto local = localChecksums.find(tick);
    auto remote = remoteChecksums.find(tick);
    if (local == localChecksums.end() || remote == remoteChecksums.end() || desynced) return;
    for (const auto &[peer, value] : remote->second) {
        if (value != local->second) {
            triggerDesync(tick, peer, local->second, value);
            return;
        }
    }
    verified += remote->second.size();
    remoteChecksums.erase(remote);
}

void LockstepModel::triggerDesync(NetTick tick, PeerId peer, uint64_t expected, uint64_t got)
{
    desynced = true;
    LOG_ERROR("[Net] Lockstep DESYNC at tick %u: peer %u checksum %s, host %s", tick, peer,
              std::to_string(got).c_str(), std::to_string(expected).c_str());
    NetWriter w;
    w.writeU8(MsgDesync);
    w.writeU32(tick);
    w.writeU16(peer);
    w.writeU64(expected);
    w.writeU64(got);
    sendToAll(Channel::Events, w.finish());
    auto dit = dumps.find(tick);
    writeDump(tick, kHostPeer, dit != dumps.end() ? dit->second : std::string("(no dump for this tick)"));
    simulation->onDesync(tick, peer);
}

void LockstepModel::writeDump(NetTick tick, PeerId peer, const std::string &text) const
{
    if (config.dumpFolder.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(config.dumpFolder, ec);
    const std::string path = config.dumpFolder + "net_desync_t" + std::to_string(tick) + "_peer" + std::to_string(peer) + ".txt";
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open()) {
        LOG_ERROR("[Net] Could not write desync dump %s", path.c_str());
        return;
    }
    f << "# Brakeza3D lockstep desync dump\n# tick " << tick << ", peer " << peer << "\n" << text << "\n";
    LOG_MESSAGE("[Net] Desync dump written: %s", path.c_str());
}

std::string LockstepModel::status() const
{
    if (desynced) return "DESYNC";
    if (!running) return "stopped";
    std::string s = "tick " + std::to_string(lastSimulated) + ", delay " + std::to_string(config.inputDelay) +
                    ", peers " + std::to_string(participants.size()) + ", stalls " + std::to_string(stalls);
    if (!confirmed.count(waitingTick)) s += ", waiting " + std::to_string(waitingTick);
    return s;
}

} // namespace Net
