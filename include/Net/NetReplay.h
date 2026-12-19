/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_NETREPLAY_H
#define BRAKEZA3D_NETREPLAY_H

#include <map>
#include <string>
#include <vector>
#include "ISyncModel.h"

namespace Net {

// Partida grabada: semilla, peers, tick inicial y los comandos de cada tick (más los checksums de control). Con una
// simulación determinista basta para reproducirla entera.
struct NetReplay {
    std::string gameId;
    std::string gameVersion;
    uint64_t seed = 0;
    uint16_t tickRate = 30;
    NetTick startTick = 0;
    std::vector<PeerId> peers;
    std::map<NetTick, NetCommandSet> ticks;
    std::map<NetTick, uint64_t> checksums;

    void clear() { *this = NetReplay(); }
    [[nodiscard]] NetTick lastTick() const { return ticks.empty() ? startTick : ticks.rbegin()->first; }

    bool save(const std::string &path) const;
    bool load(const std::string &path, std::string &error);
};

// Modelo que reproduce un replay: simula cada tick con sus comandos grabados y compara los checksums
class ReplayModel : public ISyncModel {
    NetReplay replay;
    INetSimulation *simulation;
    bool running = true;
    uint32_t checked = 0;
    uint32_t mismatches = 0;
    NetTick firstMismatch = 0;
public:
    ReplayModel(NetReplay r, INetSimulation *sim) : replay(std::move(r)), simulation(sim) {}

    [[nodiscard]] SyncModelKind kind() const override         { return SyncModelKind::None; }
    [[nodiscard]] const char *name() const override           { return "replay"; }
    [[nodiscard]] bool isRunning() const override             { return running; }
    void stop() override                                      { running = false; }
    void submitLocalCommand(std::vector<uint8_t>) override    {}   // en un replay no manda nadie
    void onPayload(PeerId, Channel, const std::vector<uint8_t> &) override {}
    bool tryAdvance(NetTick tick) override;
    [[nodiscard]] std::string status() const override;

    [[nodiscard]] const NetReplay &getReplay() const          { return replay; }
    [[nodiscard]] uint32_t getChecked() const                 { return checked; }
    [[nodiscard]] uint32_t getMismatches() const              { return mismatches; }
    [[nodiscard]] NetTick getFirstMismatch() const            { return firstMismatch; }
};

} // namespace Net

#endif //BRAKEZA3D_NETREPLAY_H
