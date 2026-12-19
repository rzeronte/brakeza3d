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
#include <cmath>
#include <cstdio>
#include "../../include/Net/ServerAuthModel.h"
#include "../../include/Net/NetSession.h"
#include "../../include/Net/NetClock.h"
#include "../../include/Misc/Logging.h"

namespace Net {

namespace {
    constexpr size_t kKeptSentSnapshots = 64;  // servidor: snapshots enviados por cliente esperando confirmación
    constexpr size_t kKeptSamples = 32;        // cliente: muestras por entidad remota (interpolación y baselines)
    constexpr size_t kKeptAcks = 8;            // cliente: snapshots recientes que se confirman en cada paquete de inputs
    constexpr size_t kKeptInputs = 128;        // inputs del cliente sin confirmar
    constexpr uint32_t kMaxListed = 65536;     // límite de cordura al leer listas de un paquete
    constexpr uint16_t kMaxSendsSinceAck = 20; // envíos sin confirmar tras los que se manda el estado completo
    constexpr double kRelevanceHysteresis = 1.15;   // una entidad visible sale de la vista un 15 % más lejos de lo que entra
    constexpr int kWantFullRepeats = 6;        // paquetes de inputs que repiten la petición de un estado completo
    constexpr size_t kMaxInboundEvents = 4096;

    template <class Map>
    void TrimOldest(Map &m, size_t keep)
    {
        while (m.size() > keep) m.erase(m.begin());
    }
}

ServerAuthModel::ServerAuthModel(NetSession *s, INetSimulation *sim, const std::vector<EntityTypeDef> &t, ServerAuthConfig cfg)
:
    session(s),
    simulation(sim),
    config(cfg),
    types(t)
{
    if (config.snapshotInterval == 0) config.snapshotInterval = 1;
    if (config.inputRedundancy == 0) config.inputRedundancy = 1;
    if (config.maxInputQueue < 2) config.maxInputQueue = 2;
}

bool ServerAuthModel::startAsServer(uint16_t rate)
{
    if (session == nullptr || !session->isHost()) return false;
    isServer = true;
    running = true;
    tickRate = rate > 0 ? rate : 30;
    for (const auto &[id, p] : session->getPeers()) if (!p.local) onPeerJoined(id);
    LOG_MESSAGE("[Net] Server-authoritative start: snapshot every %u ticks, %u redundant inputs, relevance %.0f",
                config.snapshotInterval, config.inputRedundancy, config.relevanceRadius);
    return true;
}

void ServerAuthModel::startAsClient(uint16_t rate)
{
    isServer = false;
    running = true;
    tickRate = rate > 0 ? rate : 30;
    LOG_MESSAGE("[Net] Server-authoritative client: snapshot every %u ticks, interpolation %.0f ms",
                config.snapshotInterval, config.interpolationMs);
}

bool ServerAuthModel::ParseStart(const std::vector<uint8_t> &data, ServerAuthConfig &cfg, uint16_t &rate)
{
    NetReader r(data.data(), data.size());
    if (r.readU8() != MsgStart) return false;
    rate = r.readU16();
    cfg.snapshotInterval = r.readU16();
    cfg.inputRedundancy = r.readU16();
    cfg.maxInputQueue = r.readU16();
    cfg.interpolationMs = r.readFloat();
    cfg.relevanceRadius = r.readFloat();
    return !r.hasOverflow() && rate > 0;
}

void ServerAuthModel::onPeerJoined(PeerId peer)
{
    if (!isServer || !running || clients.count(peer) != 0) return;
    clients[peer] = ClientState();
    NetWriter w;
    w.writeU8(MsgStart);
    w.writeU16(tickRate);
    w.writeU16(config.snapshotInterval);
    w.writeU16(config.inputRedundancy);
    w.writeU16(config.maxInputQueue);
    w.writeFloat(config.interpolationMs);
    w.writeFloat(config.relevanceRadius);
    session->sendPayload(Channel::Commands, 0, w.finish(), peer);
}

void ServerAuthModel::onPeerLeft(PeerId peer)
{
    clients.erase(peer);
}

NetId ServerAuthModel::spawn(uint16_t type, PeerId owner)
{
    if (!isServer || type >= types.size()) return kInvalidNetId;
    const NetId id = nextId++;
    Entity e;
    e.type = type;
    e.owner = owner;
    for (const auto &f : types[type].fields) e.values.push_back(f.toWire(0.0));
    entities[id] = std::move(e);
    return id;
}

void ServerAuthModel::despawn(NetId id)
{
    entities.erase(id);
}

bool ServerAuthModel::setValues(NetId id, const Values &values)
{
    auto it = entities.find(id);
    if (it == entities.end() || values.size() != it->second.values.size()) return false;
    it->second.values = values;
    return true;
}

void ServerAuthModel::submitLocalCommand(std::vector<uint8_t> command)
{
    if (running) pendingLocal.push_back(std::move(command));
}

bool ServerAuthModel::tryAdvance(NetTick tick)
{
    if (!running) return false;
    currentTick = tick;
    if (!isServer) {
        // El cliente simula su propia predicción en onNetTick (sin comandos ajenos) y manda lo que ordenó en este tick
        simulation->simulate(tick, NetCommandSet());
        sendInputs(tick);
        return true;
    }

    NetCommandSet set;
    set.push_back({ kHostPeer, EncodeBundle(pendingLocal) });
    pendingLocal.clear();
    stats.inputQueue = 0;
    for (auto &[peer, c] : clients) {
        stats.inputQueue = std::max<uint32_t>(stats.inputQueue, static_cast<uint32_t>(c.inputs.size()));
        if (c.inputs.empty()) { stats.inputsLost++; continue; }
        // Cola demasiado larga (el cliente va adelantado o llegó una ráfaga): se juntan varios inputs en este tick en
        // vez de descartarlos, así el servidor aplica todo lo que el cliente ya predijo
        if (c.lastConsumed != 0 && c.inputs.begin()->first != c.lastConsumed + 1) stats.inputGaps++;   // se perdieron del todo
        size_t take = 1;
        if (c.inputs.size() > config.maxInputQueue) take = c.inputs.size() - config.maxInputQueue + 1;
        if (take == 1) {
            auto it = c.inputs.begin();
            c.lastConsumed = it->first;
            set.push_back({ peer, std::move(it->second) });
            c.inputs.erase(it);
        } else {
            std::vector<std::vector<uint8_t>> merged, part;
            for (size_t i = 0; i < take; i++) {
                auto it = c.inputs.begin();
                if (DecodeBundle(it->second, part)) for (auto &cmd : part) merged.push_back(std::move(cmd));
                c.lastConsumed = it->first;
                c.inputs.erase(it);
            }
            set.push_back({ peer, EncodeBundle(merged) });
            stats.inputsMerged += take - 1;
        }
    }
    simulation->simulate(tick, set);
    flushEvents(tick);

    if (tick % config.snapshotInterval == 0 && !clients.empty()) {
        if (listener.gatherStates) listener.gatherStates();
        for (auto &[peer, c] : clients) sendSnapshot(peer, c, tick);
    }
    return true;
}

bool ServerAuthModel::positionOf(const Entity &e, double &x, double &y, double &z) const
{
    const EntityTypeDef &t = types[e.type];
    if (t.posX < 0 && t.posY < 0 && t.posZ < 0) return false;
    x = t.posX >= 0 ? t.fields[t.posX].fromWire(e.values[t.posX]) : 0.0;
    y = t.posY >= 0 ? t.fields[t.posY].fromWire(e.values[t.posY]) : 0.0;
    z = t.posZ >= 0 ? t.fields[t.posZ].fromWire(e.values[t.posZ]) : 0.0;
    return true;
}

ServerAuthModel::View ServerAuthModel::viewFor(PeerId client, const ClientState &c) const
{
    View v;
    if (c.view.set) {
        v = c.view;
        if (v.radius <= 0.f) v.radius = config.relevanceRadius;
        if (v.radius <= 0.f) v.set = false;
        return v;
    }
    if (config.relevanceRadius <= 0.f) return v;
    for (const auto &[id, e] : entities) {
        if (e.owner != client || !positionOf(e, v.x, v.y, v.z)) continue;
        v.set = true;
        v.radius = config.relevanceRadius;
        break;
    }
    return v;
}

bool ServerAuthModel::isRelevant(const Entity &e, PeerId client, const View &view, bool wasKnown) const
{
    if (!view.set || e.owner == client) return true;
    double x, y, z;
    if (!positionOf(e, x, y, z)) return true;
    const EntityTypeDef &t = types[e.type];
    const double dx = x - view.x;
    const double dy = t.posY >= 0 ? y - view.y : 0.0;
    const double dz = z - view.z;
    const double r = view.radius * (wasKnown ? kRelevanceHysteresis : 1.0);
    return dx * dx + dy * dy + dz * dz <= r * r;
}

void ServerAuthModel::encodeEntity(NetWriter &w, NetId id, const Entity &e, const Known &k, bool full, NetTick tick) const
{
    const auto &fields = types[e.type].fields;
    w.writeVarU32(id);
    w.writeBool(full);
    if (full) {
        w.writeU16(e.type);
        w.writeU16(e.owner);
        for (size_t f = 0; f < fields.size(); f++) WriteWire(w, fields[f], e.values[f]);
        return;
    }
    // Baseline: el último estado de esta entidad que el cliente confirmó, en snapshots hacia atrás (4 bits casi siempre)
    const uint32_t back = (tick - k.ackTick) / config.snapshotInterval;
    w.writeBits(std::min<uint32_t>(back, 15), 4);
    if (back >= 15) w.writeVarU32(back);
    for (size_t f = 0; f < fields.size(); f++) {
        const bool diff = e.values[f] != k.acked[f];
        w.writeBool(diff);
        if (diff) WriteWire(w, fields[f], e.values[f]);
    }
}

void ServerAuthModel::sendSnapshot(PeerId client, ClientState &c, NetTick tick)
{
    const View view = viewFor(client, c);

    // Bajas: destruidas o fuera de la vista (con histéresis). Van por el canal fiable con su tick.
    std::vector<NetId> leaves;
    for (auto it = c.known.begin(); it != c.known.end(); ) {
        auto eit = entities.find(it->first);
        if (eit == entities.end() || !isRelevant(eit->second, client, view, true)
            || (eit->second.owner != client && c.hidden.count(it->first) != 0)) {
            leaves.push_back(it->first);
            it = c.known.erase(it);
        } else {
            ++it;
        }
    }
    if (!leaves.empty()) {
        NetWriter w;
        w.writeU8(MsgLeave);
        w.writeU32(tick);
        w.writeVarU32(static_cast<uint32_t>(leaves.size()));
        for (NetId id : leaves) w.writeVarU32(id);
        session->sendPayload(Channel::Events, tick, w.finish(), client);
        stats.leaves += leaves.size();
    }
    // Altas
    for (const auto &[id, e] : entities) {
        if (c.known.count(id) != 0 || !isRelevant(e, client, view, false)) continue;
        if (e.owner != client && c.hidden.count(id) != 0) continue;
        Known k;
        k.enterTick = tick;
        c.known[id] = k;
    }

    // Qué viaja: las suyas siempre (su reconciliación), las nuevas o sin baseline completas, y las que cambiaron o
    // cuyo último envío aún no se confirmó (puede haberse perdido)
    struct Candidate {
        NetId id;
        const Entity *e;
        Known *k;
        bool full;
        bool owned;
    };
    std::vector<Candidate> candidates;
    for (auto &[id, k] : c.known) {
        const Entity &e = entities.at(id);
        const bool owned = e.owner == client;
        const bool full = !k.everAcked || k.sendsSinceAck >= kMaxSendsSinceAck;
        if (!full && !owned && k.lastSentTick == k.ackTick && k.acked == e.values) continue;
        if (k.everAcked && k.sendsSinceAck >= kMaxSendsSinceAck) stats.fullResends++;
        candidates.push_back({ id, &e, &k, full, owned });
    }
    // Primero las suyas; después las que llevan más tiempo sin viajar (si no caben todas, ninguna se queda atrás siempre)
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        if (a.owned != b.owned) return a.owned;
        return a.k->lastSentTick < b.k->lastSentTick;
    });

    // Reparto en partes: cada entidad se mide codificándola aparte
    constexpr size_t kHeaderBits = 8 + 32 + 8 + 8 + 32 + 32;
    std::vector<std::vector<size_t>> parts(1);
    size_t partBits = kHeaderBits;
    size_t deferredFrom = candidates.size();
    for (size_t i = 0; i < candidates.size(); i++) {
        NetWriter probe;
        encodeEntity(probe, candidates[i].id, *candidates[i].e, *candidates[i].k, candidates[i].full, tick);
        const size_t bits = probe.bitsWritten();
        if (!parts.back().empty() && partBits + bits > kPartBudgetBytes * 8) {
            if (static_cast<int>(parts.size()) >= kMaxParts) { deferredFrom = i; break; }
            parts.emplace_back();
            partBits = kHeaderBits;
        }
        parts.back().push_back(i);
        partBits += bits;
    }
    if (deferredFrom < candidates.size()) stats.entitiesDeferred += candidates.size() - deferredFrom;

    SentSnapshot record;
    record.parts.resize(parts.size());
    uint32_t totalBytes = 0;
    for (size_t p = 0; p < parts.size(); p++) {
        NetWriter w;
        w.writeU8(MsgSnapshot);
        w.writeU32(tick);
        w.writeU8(static_cast<uint8_t>(p));
        w.writeU8(static_cast<uint8_t>(parts.size()));
        w.writeU32(c.lastConsumed);
        w.writeU32(static_cast<uint32_t>(parts[p].size()));
        for (size_t idx : parts[p]) {
            Candidate &cand = candidates[idx];
            encodeEntity(w, cand.id, *cand.e, *cand.k, cand.full, tick);
            record.parts[p].states.emplace_back(cand.id, cand.e->values);
            cand.k->lastSentTick = tick;
            if (cand.full) cand.k->everAcked = false;   // hasta que confirme este, no hay baseline válida
            if (cand.k->sendsSinceAck < 0xFFFF) cand.k->sendsSinceAck++;
        }
        const std::vector<uint8_t> &bytes = w.finish();
        session->sendPayload(Channel::Snapshots, tick, bytes, client);
        totalBytes += static_cast<uint32_t>(bytes.size());
        stats.partsSent++;
    }
    stats.snapshotsSent++;
    stats.snapshotBytes += totalBytes;
    stats.lastSnapshotBytes = totalBytes;
    stats.lastSnapshotParts = static_cast<uint32_t>(parts.size());
    stats.lastSnapshotEntities = static_cast<uint32_t>(c.known.size());

    c.sent[tick] = std::move(record);
    TrimOldest(c.sent, kKeptSentSnapshots);
}

void ServerAuthModel::queueEvent(std::vector<uint8_t> payload, bool reliable, PeerId to, const double *pos)
{
    if (!isServer || !running) return;
    PendingEvent e;
    e.to = to;
    e.reliable = reliable;
    if (pos != nullptr) {
        e.hasPos = true;
        e.x = pos[0];
        e.y = pos[1];
        e.z = pos[2];
    }
    e.payload = std::move(payload);
    pendingEvents.push_back(std::move(e));
}

double ServerAuthModel::msSinceLastPart() const
{
    if (isServer) return 0.0;
    if (lastPartUs == 0) return -1.0;
    return static_cast<double>(NetClock::localUs() - lastPartUs) / 1000.0;
}

void ServerAuthModel::flushEvents(NetTick tick)
{
    if (pendingEvents.empty()) return;
    for (auto &[peer, c] : clients) {
        const View view = viewFor(peer, c);
        std::vector<const PendingEvent *> reliable, unreliable;
        for (const auto &e : pendingEvents) {
            if (e.to != kInvalidPeer && e.to != peer) continue;
            if (e.hasPos && view.set) {
                const double dx = e.x - view.x, dz = e.z - view.z;
                const double r = view.radius * kRelevanceHysteresis;
                if (dx * dx + dz * dz > r * r) continue;
            }
            (e.reliable ? reliable : unreliable).push_back(&e);
        }
        // Fiables: un mensaje por tick (si pasa de 1 MTU lo trocea el transporte, que los reenvía)
        // No fiables: paquetes de menos de 1 MTU independientes
        auto sendBatch = [&](const std::vector<const PendingEvent *> &list, bool isReliable) {
            size_t i = 0;
            while (i < list.size()) {
                NetWriter w;
                w.writeU8(MsgEvents);
                w.writeU32(tick);
                std::vector<const PendingEvent *> batch;
                size_t bytes = 16;
                while (i < list.size()) {
                    const size_t need = list[i]->payload.size() + 3;
                    if (!isReliable && !batch.empty() && bytes + need > kPartBudgetBytes) break;
                    batch.push_back(list[i]);
                    bytes += need;
                    i++;
                }
                w.writeVarU32(static_cast<uint32_t>(batch.size()));
                for (const auto *e : batch) w.writeBlob(e->payload);
                session->sendPayload(isReliable ? Channel::Events : Channel::Snapshots, tick, w.finish(), peer);
                stats.eventsSent += batch.size();
            }
        };
        sendBatch(reliable, true);
        sendBatch(unreliable, false);
    }
    pendingEvents.clear();
}

void ServerAuthModel::setHidden(PeerId client, const std::vector<NetId> &ids)
{
    auto it = clients.find(client);
    if (it == clients.end()) return;
    it->second.hidden = std::set<NetId>(ids.begin(), ids.end());
}

void ServerAuthModel::setView(double x, double y, double z, float radius)
{
    localView.set = true;
    localView.x = x;
    localView.y = y;
    localView.z = z;
    localView.radius = radius;
}

void ServerAuthModel::sendInputs(NetTick tick)
{
    sentInputs[tick] = EncodeBundle(pendingLocal);
    pendingLocal.clear();
    TrimOldest(sentInputs, kKeptInputs);

    NetWriter w;
    w.writeU8(MsgInputs);
    // Confirmación de las partes de snapshot recibidas (las últimas, repetidas en cada paquete por si se pierde)
    w.writeVarU32(static_cast<uint32_t>(receivedParts.size()));
    for (const auto &[t, info] : receivedParts) {
        w.writeU32(t);
        w.writeU64(info.second);
    }
    // Entidades cuya baseline no se encontró: el servidor manda su estado completo
    w.writeVarU32(static_cast<uint32_t>(wantFull.size()));
    for (auto it = wantFull.begin(); it != wantFull.end(); ) {
        w.writeVarU32(it->first);
        if (--it->second <= 0) it = wantFull.erase(it);
        else ++it;
    }
    // Vista del cliente (relevancia)
    w.writeBool(localView.set);
    if (localView.set) {
        w.writeFloat(static_cast<float>(localView.x));
        w.writeFloat(static_cast<float>(localView.y));
        w.writeFloat(static_cast<float>(localView.z));
        w.writeFloat(localView.radius);
    }
    const uint32_t n = std::min<uint32_t>(config.inputRedundancy, static_cast<uint32_t>(sentInputs.size()));
    w.writeVarU32(n);
    auto it = sentInputs.rbegin();
    for (uint32_t i = 0; i < n; i++, ++it) {
        w.writeU32(it->first);
        w.writeBlob(it->second);
    }
    session->sendPayload(Channel::Inputs, tick, w.finish(), kHostPeer);
}

void ServerAuthModel::handleInputs(PeerId from, NetReader &r)
{
    auto cit = clients.find(from);
    if (cit == clients.end()) return;
    ClientState &c = cit->second;

    const uint32_t nAcks = r.readVarU32();
    if (r.hasOverflow() || nAcks > 64) return;
    for (uint32_t i = 0; i < nAcks; i++) {
        const NetTick t = r.readU32();
        const uint64_t mask = r.readU64();
        if (r.hasOverflow()) return;
        auto sit = c.sent.find(t);
        if (sit == c.sent.end()) continue;
        SentSnapshot &snap = sit->second;
        const uint64_t fresh = mask & ~snap.processedMask;
        if (fresh == 0) continue;
        snap.processedMask |= fresh;
        for (size_t p = 0; p < snap.parts.size() && p < 64; p++) {
            if ((fresh & (1ull << p)) == 0) continue;
            for (const auto &[id, values] : snap.parts[p].states) {
                auto kit = c.known.find(id);
                if (kit == c.known.end()) continue;
                Known &k = kit->second;
                if (t < k.enterTick || t <= k.ackTick) continue;
                k.ackTick = t;
                k.acked = values;
                k.everAcked = true;
                k.sendsSinceAck = 0;
            }
        }
    }
    const uint32_t nFull = r.readVarU32();
    if (r.hasOverflow() || nFull > kMaxListed) return;
    for (uint32_t i = 0; i < nFull; i++) {
        auto kit = c.known.find(r.readVarU32());
        if (kit != c.known.end()) {
            kit->second.everAcked = false;
            kit->second.enterTick = currentTick + 1;   // las confirmaciones de lo ya enviado no la rehabilitan
        }
    }
    if (r.readBool()) {
        c.view.set = true;
        c.view.x = r.readFloat();
        c.view.y = r.readFloat();
        c.view.z = r.readFloat();
        c.view.radius = r.readFloat();
    } else {
        c.view.set = false;
    }

    const uint32_t n = r.readVarU32();
    if (r.hasOverflow() || n > 64) return;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t seq = r.readU32();
        std::vector<uint8_t> bundle = r.readBlob();
        if (r.hasOverflow()) return;
        if (seq > c.lastConsumed && c.inputs.count(seq) == 0) c.inputs[seq] = std::move(bundle);
    }
}

void ServerAuthModel::InsertSample(History &h, NetTick tick, const Values &values)
{
    auto it = std::lower_bound(h.samples.begin(), h.samples.end(), tick,
                               [](const std::pair<NetTick, Values> &s, NetTick t) { return s.first < t; });
    if (it != h.samples.end() && it->first == tick) return;
    h.samples.insert(it, { tick, values });
    if (h.samples.size() > kKeptSamples) h.samples.erase(h.samples.begin());
}

void ServerAuthModel::handleSnapshotPart(NetReader &r)
{
    const NetTick tick = r.readU32();
    const uint8_t part = r.readU8();
    const uint8_t partCount = r.readU8();
    const uint32_t ackInput = r.readU32();
    const uint32_t count = r.readU32();
    if (r.hasOverflow() || part >= partCount || partCount > kMaxParts || count > kMaxListed) return;

    struct Decoded {
        NetId id;
        uint16_t type;
        PeerId owner;
        Values values;
        bool isNew;
    };
    std::vector<Decoded> decoded;
    bool complete = true;
    for (uint32_t i = 0; i < count; i++) {
        const NetId id = r.readVarU32();
        const bool full = r.readBool();
        auto hit = remote.find(id);
        auto lit = leftAt.find(id);
        const bool stale = lit != leftAt.end() && tick <= lit->second.first;
        if (full) {
            Decoded d;
            d.id = id;
            d.type = r.readU16();
            d.owner = r.readU16();
            if (r.hasOverflow() || d.type >= types.size()) { stats.snapshotsDropped++; return; }
            for (const auto &f : types[d.type].fields) d.values.push_back(ReadWire(r, f));
            if (stale) continue;
            d.isNew = hit == remote.end();
            decoded.push_back(std::move(d));
            continue;
        }
        uint32_t back = r.readBits(4);
        if (back == 15) back = r.readVarU32();
        uint16_t type;
        if (hit != remote.end()) type = hit->second.type;
        else if (lit != leftAt.end()) type = lit->second.second;
        else { stats.snapshotsDropped++; wantFull[id] = kWantFullRepeats; return; }   // no se puede ni leer: sin confirmar
        const auto &fields = types[type].fields;
        std::vector<std::pair<bool, uint32_t>> diffs(fields.size());
        for (size_t f = 0; f < fields.size(); f++) {
            diffs[f].first = r.readBool();
            if (diffs[f].first) diffs[f].second = ReadWire(r, fields[f]);
        }
        if (r.hasOverflow()) { stats.snapshotsDropped++; return; }
        if (stale || hit == remote.end()) continue;
        const NetTick baseTick = tick - back * config.snapshotInterval;
        const auto &samples = hit->second.samples;
        auto sit = std::find_if(samples.begin(), samples.end(), [baseTick](const auto &s) { return s.first == baseTick; });
        if (sit == samples.end()) {
            complete = false;          // baseline perdida: no se confirma la parte y se pide el estado completo
            wantFull[id] = kWantFullRepeats;
            continue;
        }
        Decoded d;
        d.id = id;
        d.type = type;
        d.owner = hit->second.owner;
        d.values = sit->second;
        for (size_t f = 0; f < fields.size(); f++) if (diffs[f].first) d.values[f] = diffs[f].second;
        d.isNew = false;
        decoded.push_back(std::move(d));
    }
    if (r.hasOverflow()) { stats.snapshotsDropped++; return; }

    // Llegada de la parte: confirmación, reloj y estadísticas
    const int64_t now = NetClock::localUs();
    if (lastPartUs != 0) stats.maxGapMs = std::max(stats.maxGapMs, static_cast<double>(now - lastPartUs) / 1000.0);
    lastPartUs = now;
    stats.partsReceived++;
    stats.snapshotBytes += r.byteSize();
    auto &rp = receivedParts[tick];
    if (rp.second == 0) {
        stats.snapshotsReceived++;
        stats.lastSnapshotBytes = 0;
    }
    stats.lastSnapshotBytes += static_cast<uint32_t>(r.byteSize());
    rp.first = partCount;
    if (complete) {
        const uint64_t before = rp.second;
        rp.second |= 1ull << part;
        const uint64_t all = partCount >= 64 ? ~0ull : ((1ull << partCount) - 1);
        if (before != all && rp.second == all) stats.snapshotsComplete++;
    }
    TrimOldest(receivedParts, kKeptAcks);
    stats.lastSnapshotParts = partCount;
    if (tick > latestSnapshot) {
        latestSnapshot = tick;
        latestSnapshotUs = now;
    }
    if (!clockStarted) {
        clockStarted = true;
        serverTickEstimate = tick;
    }

    // Aplicar
    std::vector<NetId> entered;
    for (auto &d : decoded) {
        auto hit = remote.find(d.id);
        if (hit == remote.end()) {
            History h;
            h.type = d.type;
            h.owner = d.owner;
            hit = remote.emplace(d.id, std::move(h)).first;
            entered.push_back(d.id);
            leftAt.erase(d.id);
        } else if (hit->second.type != d.type || hit->second.owner != d.owner) {
            hit->second.type = d.type;
            hit->second.owner = d.owner;
            hit->second.samples.clear();
        }
        InsertSample(hit->second, tick, d.values);
    }
    stats.lastSnapshotEntities = static_cast<uint32_t>(remote.size());
    for (NetId id : entered) {
        const auto &h = remote.at(id);
        if (listener.onEntityEnter) listener.onEntityEnter(id, h.type, h.owner);
    }

    // Reconciliación: estado autoritativo de lo mío + los inputs que el servidor aún no había procesado
    if (ackInput > ackedInput) ackedInput = ackInput;
    while (!sentInputs.empty() && sentInputs.begin()->first <= ackedInput) sentInputs.erase(sentInputs.begin());
    const PeerId local = session ? session->getLocalPeer() : kInvalidPeer;
    if (listener.onReconcile) {
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> pending;
        bool pendingBuilt = false;
        for (const auto &d : decoded) {
            if (d.owner != local) continue;
            auto hit = remote.find(d.id);
            if (hit == remote.end() || tick <= hit->second.reconciledTick) continue;   // una parte vieja no corrige
            hit->second.reconciledTick = tick;
            if (!pendingBuilt) {
                pending.assign(sentInputs.begin(), sentInputs.end());
                pendingBuilt = true;
            }
            stats.reconciles++;
            listener.onReconcile(d.id, d.values, pending);
        }
    }
}

void ServerAuthModel::handleLeave(NetReader &r)
{
    const NetTick tick = r.readU32();
    const uint32_t n = r.readVarU32();
    if (r.hasOverflow() || n > kMaxListed) return;
    std::vector<NetId> left;
    for (uint32_t i = 0; i < n; i++) {
        const NetId id = r.readVarU32();
        if (r.hasOverflow()) return;
        auto hit = remote.find(id);
        if (hit == remote.end()) continue;
        // Si ya llegó un estado posterior a la baja (volvió a entrar antes de que llegara este aviso), sigue
        if (!hit->second.samples.empty() && hit->second.samples.back().first >= tick) continue;
        leftAt[id] = { tick, hit->second.type };
        remote.erase(hit);
        left.push_back(id);
    }
    // Las bajas viejas ya no sirven para descartar nada (las partes llegan con unos pocos ticks de desorden)
    for (auto it = leftAt.begin(); it != leftAt.end(); ) {
        if (it->second.first + 600 < tick) it = leftAt.erase(it);
        else ++it;
    }
    stats.leaves += left.size();
    for (NetId id : left) if (listener.onEntityLeave) listener.onEntityLeave(id);
}

void ServerAuthModel::handleEvents(NetReader &r)
{
    const NetTick tick = r.readU32();
    const uint32_t n = r.readVarU32();
    if (r.hasOverflow() || n > kMaxListed) return;
    for (uint32_t i = 0; i < n; i++) {
        std::vector<uint8_t> payload = r.readBlob();
        if (r.hasOverflow()) return;
        inboundEvents.emplace(tick, std::move(payload));
        stats.eventsReceived++;
    }
}

void ServerAuthModel::onPayload(PeerId from, Channel, const std::vector<uint8_t> &data)
{
    if (!running || data.empty()) return;
    NetReader r(data.data(), data.size());
    const uint8_t kind = r.readU8();
    if (kind == MsgInputs && isServer) { handleInputs(from, r); return; }
    if (isServer || from != kHostPeer) return;
    if (kind == MsgSnapshot) handleSnapshotPart(r);
    else if (kind == MsgLeave) handleLeave(r);
    else if (kind == MsgEvents) handleEvents(r);
}

void ServerAuthModel::onFrame(double realDt)
{
    if (isServer || !clockStarted) return;
    // Estimación del tick del servidor: avanza con el reloj local y se corrige suave hacia lo que dicen los snapshots
    serverTickEstimate += realDt * tickRate;
    const double sinceLast = static_cast<double>(NetClock::localUs() - latestSnapshotUs) / 1000000.0;
    const double target = latestSnapshot + sinceLast * tickRate;
    const double err = target - serverTickEstimate;
    if (std::fabs(err) > tickRate * 0.5) serverTickEstimate = target;
    else serverTickEstimate += err * std::min(1.0, realDt * 2.0);

    // Eventos: se entregan cuando el tiempo de pintado llega a su tick, a la vez que las entidades interpoladas
    const double rt = renderTick();
    while (!inboundEvents.empty() && (inboundEvents.begin()->first <= rt || inboundEvents.size() > kMaxInboundEvents)) {
        auto node = inboundEvents.extract(inboundEvents.begin());
        if (listener.onEvent) listener.onEvent(node.key(), node.mapped());
    }
}

double ServerAuthModel::renderTick() const
{
    return serverTickEstimate - config.interpolationMs / 1000.0 * tickRate;
}

bool ServerAuthModel::sample(NetId id, std::vector<double> &out, uint16_t &type, PeerId &owner) const
{
    auto it = remote.find(id);
    if (it == remote.end() || it->second.samples.empty()) return false;
    const History &h = it->second;
    type = h.type;
    owner = h.owner;
    const auto &fields = types[h.type].fields;
    const double rt = renderTick();

    // Las dos muestras que rodean el tiempo de pintado (sin extrapolar: fuera del rango, la más cercana)
    size_t a = 0, b = 0;
    if (rt >= h.samples.back().first) {
        a = b = h.samples.size() - 1;
    } else if (rt > h.samples.front().first) {
        for (size_t i = 0; i + 1 < h.samples.size(); i++) {
            if (h.samples[i + 1].first > rt) { a = i; b = i + 1; break; }
        }
    }
    const auto &sa = h.samples[a];
    const auto &sb = h.samples[b];
    const double span = static_cast<double>(sb.first) - static_cast<double>(sa.first);
    const double t = span > 0.0 ? std::clamp((rt - sa.first) / span, 0.0, 1.0) : 0.0;
    out.resize(fields.size());
    for (size_t f = 0; f < fields.size(); f++) {
        const double va = fields[f].fromWire(sa.second[f]);
        const double vb = fields[f].fromWire(sb.second[f]);
        out[f] = fields[f].interpolates() ? va + (vb - va) * t : (t < 1.0 ? va : vb);
    }
    return true;
}

std::vector<NetId> ServerAuthModel::knownEntities() const
{
    std::vector<NetId> ids;
    if (isServer) for (const auto &[id, e] : entities) ids.push_back(id);
    else          for (const auto &[id, h] : remote) ids.push_back(id);
    return ids;
}

std::string ServerAuthModel::status() const
{
    const uint64_t n = isServer ? stats.snapshotsSent : stats.snapshotsReceived;
    const uint64_t avg = n > 0 ? stats.snapshotBytes / n : 0;
    if (isServer) {
        return "server, " + std::to_string(entities.size()) + " entities, " + std::to_string(clients.size()) +
               " clients, snapshot " + std::to_string(avg) + " B avg in " + std::to_string(stats.lastSnapshotParts) +
               " parts (" + std::to_string(stats.lastSnapshotEntities) + " in view), deferred " +
               std::to_string(stats.entitiesDeferred) + ", full resends " + std::to_string(stats.fullResends) +
               ", events " + std::to_string(stats.eventsSent) + ", inputs lost " + std::to_string(stats.inputsLost) +
               ", merged " + std::to_string(stats.inputsMerged) + ", gaps " + std::to_string(stats.inputGaps) +
               ", queue " + std::to_string(stats.inputQueue);
    }
    char gap[32];
    snprintf(gap, sizeof(gap), "%.0f", stats.maxGapMs);
    return "client, " + std::to_string(remote.size()) + " entities, snapshot " + std::to_string(latestSnapshot) + ", " +
           std::to_string(avg) + " B avg, complete " + std::to_string(stats.snapshotsComplete) + "/" +
           std::to_string(stats.snapshotsReceived) + ", max gap " + gap + " ms, undecodable " +
           std::to_string(stats.snapshotsDropped) + ", events " + std::to_string(stats.eventsReceived) +
           ", reconciles " + std::to_string(stats.reconciles) + ", unacked inputs " + std::to_string(sentInputs.size());
}

} // namespace Net
