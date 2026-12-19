/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <fstream>
#include "../../include/Net/NetReplay.h"

namespace Net {

namespace {
    constexpr uint32_t kReplayMagic = 0x50525A42;   // "BZRP"
    constexpr uint32_t kReplayVersion = 1;
}

// Formato (NetWriter): magic, versión, juego, versión del juego, semilla, ritmo, tick inicial, peers,
// nº de ticks y por cada uno: tick, nº de bundles, (peer, bundle); luego nº de checksums y (tick, valor)
bool NetReplay::save(const std::string &path) const
{
    NetWriter w;
    w.writeU32(kReplayMagic);
    w.writeU32(kReplayVersion);
    w.writeString(gameId);
    w.writeString(gameVersion);
    w.writeU64(seed);
    w.writeU16(tickRate);
    w.writeU32(startTick);
    w.writeVarU32(static_cast<uint32_t>(peers.size()));
    for (PeerId p : peers) w.writeU16(p);
    w.writeVarU32(static_cast<uint32_t>(ticks.size()));
    for (const auto &[tick, set] : ticks) {
        w.writeU32(tick);
        w.writeVarU32(static_cast<uint32_t>(set.size()));
        for (const auto &c : set) {
            w.writeU16(c.peer);
            w.writeBlob(c.bundle);
        }
    }
    w.writeVarU32(static_cast<uint32_t>(checksums.size()));
    for (const auto &[tick, value] : checksums) {
        w.writeU32(tick);
        w.writeU64(value);
    }
    const auto &bytes = w.finish();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;
    f.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return f.good();
}

bool NetReplay::load(const std::string &path, std::string &error)
{
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) { error = "cannot open " + path; return false; }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    NetReader r(bytes.data(), bytes.size());
    NetReplay out;
    if (r.readU32() != kReplayMagic) { error = "not a replay file"; return false; }
    if (r.readU32() != kReplayVersion) { error = "unsupported replay version"; return false; }
    out.gameId = r.readString(256);
    out.gameVersion = r.readString(256);
    out.seed = r.readU64();
    out.tickRate = r.readU16();
    out.startTick = r.readU32();
    const uint32_t nPeers = r.readVarU32();
    if (nPeers > 4096) { error = "corrupt replay"; return false; }
    for (uint32_t i = 0; i < nPeers && !r.hasOverflow(); i++) out.peers.push_back(r.readU16());
    const uint32_t nTicks = r.readVarU32();
    for (uint32_t i = 0; i < nTicks && !r.hasOverflow(); i++) {
        const NetTick tick = r.readU32();
        const uint32_t n = r.readVarU32();
        if (n > 4096) { error = "corrupt replay"; return false; }
        NetCommandSet set;
        for (uint32_t j = 0; j < n && !r.hasOverflow(); j++) {
            NetCommand c;
            c.peer = r.readU16();
            c.bundle = r.readBlob();
            set.push_back(std::move(c));
        }
        out.ticks[tick] = std::move(set);
    }
    const uint32_t nChecks = r.readVarU32();
    for (uint32_t i = 0; i < nChecks && !r.hasOverflow(); i++) {
        const NetTick tick = r.readU32();
        out.checksums[tick] = r.readU64();
    }
    if (r.hasOverflow()) { error = "truncated replay"; return false; }
    *this = std::move(out);
    return true;
}

bool ReplayModel::tryAdvance(NetTick tick)
{
    if (!running) return false;
    auto it = replay.ticks.find(tick);
    if (it == replay.ticks.end()) {
        // Sin comandos grabados para este tick: si ya pasamos el último, se acabó; si no, el tick no tuvo nada
        if (tick > replay.lastTick()) { running = false; return false; }
        simulation->simulate(tick, NetCommandSet());
    } else {
        simulation->simulate(tick, it->second);
    }
    auto cit = replay.checksums.find(tick);
    if (cit != replay.checksums.end()) {
        uint64_t value = 0;
        if (simulation->checksum(tick, value)) {
            checked++;
            if (value != cit->second) {
                if (mismatches == 0) firstMismatch = tick;
                mismatches++;
            }
        }
    }
    return true;
}

std::string ReplayModel::status() const
{
    return std::string(running ? "playing" : "finished") + ", " + std::to_string(checked) + " checksums, " +
           std::to_string(mismatches) + " mismatches";
}

} // namespace Net
