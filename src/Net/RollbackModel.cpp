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
#include "../../include/Net/RollbackModel.h"
#include "../../include/Net/NetSession.h"
#include "../../include/Net/NetClock.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    constexpr uint32_t kMaxRun = 32;            // ticks por peer como mucho en un paquete
    constexpr int64_t kResendUs = 30000;
    constexpr size_t kKeptChecksums = 64;

    template <class Map>
    void TrimOldest(Map &m, size_t keep)
    {
        while (m.size() > keep) m.erase(m.begin());
    }
}

RollbackModel::RollbackModel(NetSession *s, INetSimulation *sim, RollbackConfig cfg)
:
    session(s),
    simulation(sim),
    config(std::move(cfg))
{
    if (config.maxRollback == 0) config.maxRollback = 1;
}

bool RollbackModel::startAsHost(NetTick start)
{
    if (session == nullptr || !session->isHost()) return false;
    std::vector<PeerId> peers;
    for (const auto &[id, p] : session->getPeers()) peers.push_back(id);

    NetWriter w;
    w.writeU8(MsgStart);
    w.writeU32(start);
    w.writeU16(config.inputDelay);
    w.writeU16(config.maxRollback);
    w.writeU16(config.checksumInterval);
    w.writeVarU32(static_cast<uint32_t>(peers.size()));
    for (PeerId p : peers) w.writeU16(p);
    session->sendPayload(Channel::Commands, start, w.finish());
    session->setAcceptingPeers(false, "game in progress");

    isHostSide = true;
    startAsClient(start, peers);
    return true;
}

void RollbackModel::startAsClient(NetTick start, const std::vector<PeerId> &peers)
{
    participants = peers;
    std::sort(participants.begin(), participants.end());
    localPeer = session ? session->getLocalPeer() : kHostPeer;
    startTick = start;
    nextSimTick = start;
    nextInputTick = start + config.inputDelay;
    lastFinalized = start;
    running = true;
    // Los primeros inputDelay ticks no llevan input de nadie: vacíos y reales en todas las máquinas
    for (PeerId p : participants) {
        for (NetTick t = start; t < nextInputTick; t++) inputs[p][t] = EncodeBundle({});
        contiguous[p] = nextInputTick - 1;
    }
    hostHasMine = nextInputTick - 1;
    LOG_MESSAGE("[Net] Rollback start at tick %u, %zu peers, input delay %u, max rollback %u", start, participants.size(),
                config.inputDelay, config.maxRollback);
    simulation->onSyncStart(start, participants);
}

bool RollbackModel::ParseStart(const std::vector<uint8_t> &data, NetTick &start, RollbackConfig &cfg, std::vector<PeerId> &peers)
{
    NetReader r(data.data(), data.size());
    if (r.readU8() != MsgStart) return false;
    start = r.readU32();
    cfg.inputDelay = r.readU16();
    cfg.maxRollback = r.readU16();
    cfg.checksumInterval = r.readU16();
    const uint32_t n = r.readVarU32();
    if (n == 0 || n > 64) return false;
    peers.clear();
    for (uint32_t i = 0; i < n; i++) peers.push_back(r.readU16());
    return !r.hasOverflow();
}

NetTick RollbackModel::minContiguous() const
{
    NetTick m = nextSimTick + 100000;
    for (PeerId p : participants) {
        auto it = contiguous.find(p);
        if (it != contiguous.end()) m = std::min(m, it->second);
    }
    return m;
}

void RollbackModel::submitLocalCommand(std::vector<uint8_t> command)
{
    if (running && !desynced) pendingLocal.push_back(std::move(command));
}

void RollbackModel::receiveInput(PeerId peer, NetTick tick, std::vector<uint8_t> bundle)
{
    if (std::find(participants.begin(), participants.end(), peer) == participants.end()) return;
    auto &known = inputs[peer];
    if (tick <= contiguous[peer] || known.count(tick) != 0) return;   // repetido
    // Si este tick ya se simuló con una predicción distinta, hay que volver atrás
    auto pit = predicted.find(tick);
    if (pit != predicted.end()) {
        auto used = pit->second.find(peer);
        if (used != pit->second.end()) {
            if (used->second != bundle) {
                stats.mispredictions++;
                if (rollbackFrom == 0 || tick < rollbackFrom) rollbackFrom = tick;
            }
            pit->second.erase(used);
            if (pit->second.empty()) predicted.erase(pit);
        }
    }
    known[tick] = std::move(bundle);
    NetTick &c = contiguous[peer];
    while (known.count(c + 1) != 0) c++;
    dirty = true;
}

void RollbackModel::simulateTick(NetTick tick)
{
    simulation->saveState(tick);   // estado de ANTES de este tick: el punto al que volver
    NetCommandSet set;
    for (PeerId p : participants) {
        auto &known = inputs[p];
        auto it = known.find(tick);
        if (it != known.end()) {
            set.push_back({ p, it->second });
            continue;
        }
        // Predicción: el último input real sin huecos de ese peer
        auto last = known.find(contiguous[p]);
        std::vector<uint8_t> guess = last != known.end() ? last->second : EncodeBundle({});
        predicted[tick][p] = guess;
        set.push_back({ p, std::move(guess) });
    }
    simulation->simulate(tick, set);

    if (config.checksumInterval > 0 && (tick - startTick) % config.checksumInterval == 0) {
        uint64_t value = 0;
        if (simulation->checksum(tick, value)) {
            pendingChecksums[tick] = value;   // se da por bueno cuando todos los inputs hasta aquí sean reales
            pendingDumps[tick] = simulation->dumpState(tick);
        }
    }
}

bool RollbackModel::tryAdvance(NetTick tick)
{
    if (!running || desynced) return false;
    if (tick != nextSimTick) return false;

    // Demasiado por delante de lo confirmado: se espera en vez de predecir más
    const NetTick confirmed = minContiguous();
    if (tick > confirmed + config.maxRollback) {
        stats.stalls++;
        return false;
    }

    if (rollbackFrom != 0 && rollbackFrom < tick) {
        const uint32_t depth = tick - rollbackFrom;
        if (simulation->loadState(rollbackFrom)) {
            resimulating = true;
            for (NetTick t = rollbackFrom; t < tick; t++) simulateTick(t);
            resimulating = false;
            stats.rollbacks++;
            stats.resimulatedTicks += depth;
            stats.maxDepth = std::max(stats.maxDepth, depth);
        } else {
            LOG_ERROR("[Net] Rollback: no saved state for tick %u", rollbackFrom);
        }
    }
    rollbackFrom = 0;

    simulateTick(tick);
    nextSimTick = tick + 1;
    produceLocalInputs();
    finalizeConfirmed();

    // Lo que ya es real para todos no se volverá a simular: sus estados sobran
    const NetTick m = minContiguous();
    simulation->forgetStatesBefore(std::min(m, nextSimTick));
    while (!predicted.empty() && predicted.begin()->first <= m) predicted.erase(predicted.begin());
    // Los inputs reales se guardan mientras alguien pueda necesitarlos: el host, hasta que cada cliente tenga los de
    // cada peer; un cliente, hasta que el host tenga los suyos
    NetTick keepFrom = std::min(m, nextSimTick);   // y los que faltan por simular, claro
    if (isHostSide) {
        for (PeerId c : participants) {
            if (c == localPeer) continue;
            for (PeerId p : participants) {
                if (p == c) continue;
                auto ci = acks.find(c);
                NetTick has = startTick;
                if (ci != acks.end()) {
                    auto pi = ci->second.find(p);
                    if (pi != ci->second.end()) has = pi->second;
                }
                keepFrom = std::min(keepFrom, has + 1);
            }
        }
    } else {
        keepFrom = std::min(keepFrom, hostHasMine + 1);
    }
    for (auto &[p, known] : inputs) {
        while (known.size() > 1 && known.begin()->first < keepFrom) known.erase(known.begin());
    }
    return true;
}

void RollbackModel::produceLocalInputs()
{
    while (nextInputTick <= nextSimTick - 1 + config.inputDelay) {
        std::vector<uint8_t> bundle = EncodeBundle(pendingLocal);
        pendingLocal.clear();
        receiveInput(localPeer, nextInputTick, std::move(bundle));
        nextInputTick++;
    }
    sendInputs();
}

void RollbackModel::sendInputs()
{
    dirty = false;
    lastSendUs = NetClock::localUs();
    auto writeRun = [this](NetWriter &w, PeerId p, NetTick from) {
        const auto &known = inputs[p];
        // Desde lo primero que le falta al otro lado y en orden: si se mandara lo último, un hueco no se cerraría nunca
        const NetTick first = from;
        const NetTick last = std::min(contiguous[p], from + kMaxRun - 1);
        w.writeU16(p);
        w.writeU32(first);
        const uint32_t count = last >= first ? last - first + 1 : 0;
        w.writeVarU32(count);
        for (NetTick t = first; t <= last && count > 0; t++) {
            auto it = known.find(t);
            w.writeBlob(it != known.end() ? it->second : EncodeBundle({}));
        }
    };

    if (!isHostSide) {
        // Al host: lo mío que aún no tiene, y hasta dónde tengo yo a los demás
        NetWriter w;
        w.writeU8(MsgInputs);
        w.writeVarU32(static_cast<uint32_t>(participants.size()));
        for (PeerId p : participants) {
            w.writeU16(p);
            w.writeU32(contiguous[p]);
        }
        const bool mine = contiguous[localPeer] > hostHasMine;
        w.writeVarU32(mine ? 1 : 0);
        if (mine) writeRun(w, localPeer, hostHasMine + 1);
        session->sendPayload(Channel::Inputs, nextSimTick, w.finish(), kHostPeer);
        return;
    }
    // Host: a cada cliente, lo de los demás que aún no tiene (los inputs del host incluidos)
    for (PeerId c : participants) {
        if (c == localPeer) continue;
        auto &has = acks[c];
        NetWriter w;
        w.writeU8(MsgInputs);
        w.writeVarU32(1);
        w.writeU16(c);
        w.writeU32(contiguous[c]);
        std::vector<PeerId> runs;
        for (PeerId p : participants) {
            if (p == c) continue;
            auto it = has.find(p);
            const NetTick from = (it != has.end() ? it->second : startTick) + 1;
            if (contiguous[p] >= from) runs.push_back(p);
        }
        w.writeVarU32(static_cast<uint32_t>(runs.size()));
        for (PeerId p : runs) {
            auto it = has.find(p);
            writeRun(w, p, (it != has.end() ? it->second : startTick) + 1);
        }
        session->sendPayload(Channel::Inputs, nextSimTick, w.finish(), c);
    }
}

void RollbackModel::onFrame(double)
{
    if (!running || desynced) return;
    if (dirty || NetClock::localUs() - lastSendUs >= kResendUs) sendInputs();
}

void RollbackModel::finalizeConfirmed()
{
    const NetTick m = minContiguous();
    while (!pendingChecksums.empty() && pendingChecksums.begin()->first <= m && pendingChecksums.begin()->first < nextSimTick) {
        const NetTick t = pendingChecksums.begin()->first;
        const uint64_t value = pendingChecksums.begin()->second;
        pendingChecksums.erase(pendingChecksums.begin());
        if (isHostSide) {
            localChecksums[t] = value;
            TrimOldest(localChecksums, kKeptChecksums);
            compareChecksums(t);
        } else {
            NetWriter w;
            w.writeU8(MsgChecksum);
            w.writeU32(t);
            w.writeU64(value);
            session->sendPayload(Channel::Events, t, w.finish(), kHostPeer);
        }
    }
    while (pendingDumps.size() > 8) pendingDumps.erase(pendingDumps.begin());
}

void RollbackModel::compareChecksums(NetTick tick)
{
    auto local = localChecksums.find(tick);
    auto remote = remoteChecksums.find(tick);
    if (local == localChecksums.end() || remote == remoteChecksums.end() || desynced) return;
    for (const auto &[peer, value] : remote->second) {
        if (value != local->second) { triggerDesync(tick, peer); return; }
    }
    stats.verified += remote->second.size();
    remoteChecksums.erase(remote);
}

void RollbackModel::triggerDesync(NetTick tick, PeerId peer)
{
    desynced = true;
    LOG_ERROR("[Net] Rollback DESYNC at tick %u (peer %u)", tick, peer);
    if (isHostSide) {
        NetWriter w;
        w.writeU8(MsgDesync);
        w.writeU32(tick);
        w.writeU16(peer);
        session->sendPayload(Channel::Events, tick, w.finish());
    }
    auto it = pendingDumps.find(tick);
    writeDump(tick, localPeer, it != pendingDumps.end() ? it->second : std::string("(no dump for this tick)"));
    simulation->onDesync(tick, peer);
}

void RollbackModel::writeDump(NetTick tick, PeerId peer, const std::string &text) const
{
    if (config.dumpFolder.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(config.dumpFolder, ec);
    const std::string path = config.dumpFolder + "net_rollback_desync_t" + std::to_string(tick) + "_peer" + std::to_string(peer) + ".txt";
    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open()) return;
    f << "# Brakeza3D rollback desync dump\n# tick " << tick << ", peer " << peer << "\n" << text << "\n";
    LOG_MESSAGE("[Net] Desync dump written: %s", path.c_str());
}

void RollbackModel::onPeerLeft(PeerId peer)
{
    participants.erase(std::remove(participants.begin(), participants.end(), peer), participants.end());
    contiguous.erase(peer);
    inputs.erase(peer);
    acks.erase(peer);
    for (auto &[t, m] : predicted) m.erase(peer);
}

void RollbackModel::onPayload(PeerId from, Channel, const std::vector<uint8_t> &data)
{
    if (!running || data.empty()) return;
    NetReader r(data.data(), data.size());
    const uint8_t kind = r.readU8();
    if (kind == MsgInputs) {
        const uint32_t nAcks = r.readVarU32();
        if (r.hasOverflow() || nAcks > 64) return;
        for (uint32_t i = 0; i < nAcks; i++) {
            const PeerId p = r.readU16();
            const NetTick t = r.readU32();
            if (r.hasOverflow()) return;
            if (isHostSide) {
                NetTick &has = acks[from][p];
                has = std::max(has, t);
            } else if (p == localPeer) {
                hostHasMine = std::max(hostHasMine, t);
            }
        }
        const uint32_t nRuns = r.readVarU32();
        if (r.hasOverflow() || nRuns > 64) return;
        for (uint32_t i = 0; i < nRuns; i++) {
            const PeerId p = r.readU16();
            const NetTick first = r.readU32();
            const uint32_t count = r.readVarU32();
            if (r.hasOverflow() || count > kMaxRun) return;
            // Un cliente solo puede mandar lo suyo; el host reparte lo de todos
            const bool allowed = isHostSide ? p == from : from == kHostPeer && p != localPeer;
            for (uint32_t k = 0; k < count; k++) {
                std::vector<uint8_t> bundle = r.readBlob();
                if (r.hasOverflow()) return;
                if (allowed) receiveInput(p, first + k, std::move(bundle));
            }
        }
        return;
    }
    if (kind == MsgChecksum && isHostSide) {
        const NetTick t = r.readU32();
        const uint64_t v = r.readU64();
        if (r.hasOverflow()) return;
        remoteChecksums[t][from] = v;
        TrimOldest(remoteChecksums, kKeptChecksums);
        compareChecksums(t);
        return;
    }
    if (kind == MsgDesync && !isHostSide && from == kHostPeer && !desynced) {
        const NetTick t = r.readU32();
        const PeerId p = r.readU16();
        if (!r.hasOverflow()) triggerDesync(t, p);
    }
}

std::string RollbackModel::status() const
{
    if (desynced) return "DESYNC";
    if (!running) return "stopped";
    return "tick " + std::to_string(nextSimTick) + ", confirmed " + std::to_string(minContiguous()) + ", rollbacks " +
           std::to_string(stats.rollbacks) + " (max " + std::to_string(stats.maxDepth) + " ticks), resimulated " +
           std::to_string(stats.resimulatedTicks) + ", stalls " + std::to_string(stats.stalls);
}

} // namespace Net
