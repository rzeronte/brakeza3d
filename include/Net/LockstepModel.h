/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_LOCKSTEPMODEL_H
#define BRAKEZA3D_LOCKSTEPMODEL_H

#include <functional>
#include <map>
#include <string>
#include <vector>
#include "ISyncModel.h"

namespace Net {

class NetSession;

struct LockstepConfig {
    uint16_t inputDelay = 4;          // ticks entre que se da una orden y se ejecuta (tapa la latencia)
    uint16_t checksumInterval = 30;   // cada cuántos ticks se comparan checksums (0 = nunca)
    std::string dumpFolder;           // dónde se vuelca el estado al detectar un desync
};

// Lockstep determinista en estrella con el host de relé:
// - Cada peer manda al host UN bundle por tick (aunque esté vacío: comando vacío explícito) para el tick T + inputDelay.
// - El host junta los de todos los participantes y reparte el conjunto confirmado del tick. Todos simulan exactamente
//   esos conjuntos, en el mismo orden. Los primeros inputDelay ticks son vacíos por definición.
// - Bundles y conjuntos van por el canal Inputs (no fiable) repitiendo todo lo que el otro lado aún no ha confirmado:
//   una pérdida se cubre con el paquete siguiente sin retener a los de detrás.
// - Cada checksumInterval ticks los clientes mandan su checksum al host; si no coincide con el suyo, el host avisa a
//   todos, cada uno se para y vuelca su estado (el host vuelca también el de los clientes, que se lo envían).
// - Un peer que se va deja de contar para los ticks que el host aún no ha confirmado.
class LockstepModel : public ISyncModel {
public:
    // Primer byte de cada mensaje del modelo (dentro de un Payload)
    enum MessageKind : uint8_t { MsgStart = 1, MsgInput = 2, MsgTickSet = 3, MsgChecksum = 4, MsgDesync = 5, MsgDesyncDump = 6 };

    using TickObserver = std::function<void(NetTick, const NetCommandSet &)>;
    using ChecksumObserver = std::function<void(NetTick, uint64_t)>;

private:
    NetSession *session;
    INetSimulation *simulation;
    LockstepConfig config;
    bool running = false;
    bool desynced = false;
    bool isHostSide = false;
    NetTick startTick = 0;
    NetTick nextInputTick = 0;
    NetTick lastSimulated = 0;
    NetTick waitingTick = 0;
    uint64_t stalls = 0;
    uint64_t verified = 0;   // host: checksums de clientes que coincidieron con el suyo
    std::vector<PeerId> participants;
    std::vector<std::vector<uint8_t>> pendingLocal;
    std::map<NetTick, std::map<PeerId, std::vector<uint8_t>>> collecting;   // host: bundles recibidos por tick
    std::map<NetTick, NetCommandSet> confirmed;
    std::map<NetTick, uint64_t> localChecksums;
    std::map<NetTick, std::map<PeerId, uint64_t>> remoteChecksums;          // host
    std::map<NetTick, std::string> dumps;                                   // últimos volcados (ticks de control)
    std::map<NetTick, std::vector<uint8_t>> unconfirmedOwn;                 // cliente: bundles propios sin confirmar
    std::map<NetTick, NetCommandSet> history;                               // host: conjuntos que algún cliente aún no tiene
    std::map<PeerId, NetTick> clientAck;                                    // host: hasta dónde tiene cada cliente
    NetTick confirmedUpTo = 0;                                              // host: confirmados sin huecos hasta aquí
    bool tickSetsDirty = false;
    int64_t lastResendUs = 0;
    TickObserver tickObserver;
    ChecksumObserver checksumObserver;

    void sendToHost(Channel channel, const std::vector<uint8_t> &data);
    void sendToAll(Channel channel, const std::vector<uint8_t> &data);
    void submitBundle(NetTick tick, PeerId peer, std::vector<uint8_t> bundle);
    void tryConfirm(NetTick tick);
    void sendOwnInputs(NetTick simulatedTick);
    void sendInputPacket();
    void sendTickSets();
    void trimHistory();
    [[nodiscard]] NetTick contiguousConfirmed() const;
    void handleChecksum(NetTick tick, PeerId peer, uint64_t value);
    void compareChecksums(NetTick tick);
    void triggerDesync(NetTick tick, PeerId peer, uint64_t expected, uint64_t got);
    void writeDump(NetTick tick, PeerId peer, const std::string &text) const;

public:
    LockstepModel(NetSession *session, INetSimulation *simulation, LockstepConfig config);

    // Host: empieza en `start` con los peers conectados ahora mismo y avisa a los clientes
    bool startAsHost(NetTick start);
    // Cliente: arranca con el mensaje Start que mandó el host (ParseStart)
    void startAsClient(NetTick start, const std::vector<PeerId> &peers);
    static bool ParseStart(const std::vector<uint8_t> &data, NetTick &start, LockstepConfig &cfg, std::vector<PeerId> &peers);

    void setTickObserver(TickObserver fn)                     { tickObserver = std::move(fn); }
    void setChecksumObserver(ChecksumObserver fn)             { checksumObserver = std::move(fn); }

    [[nodiscard]] SyncModelKind kind() const override         { return SyncModelKind::Lockstep; }
    [[nodiscard]] const char *name() const override           { return "lockstep"; }
    [[nodiscard]] uint32_t requiredCapabilities() const override { return CAP_CHECKSUM; }
    [[nodiscard]] bool isRunning() const override             { return running; }
    void stop() override                                      { running = false; }

    void submitLocalCommand(std::vector<uint8_t> command) override;
    void onPayload(PeerId from, Channel channel, const std::vector<uint8_t> &data) override;
    void onPeerLeft(PeerId peer) override;
    void onFrame(double realDt) override;
    bool tryAdvance(NetTick tick) override;
    [[nodiscard]] std::string status() const override;

    [[nodiscard]] bool isDesynced() const                     { return desynced; }
    [[nodiscard]] NetTick getStartTick() const                { return startTick; }
    [[nodiscard]] const std::vector<PeerId> &getParticipants() const { return participants; }
    [[nodiscard]] const LockstepConfig &getConfig() const     { return config; }
    [[nodiscard]] uint64_t getStalls() const                  { return stalls; }
    [[nodiscard]] uint64_t getVerified() const                { return verified; }
};

} // namespace Net

#endif //BRAKEZA3D_LOCKSTEPMODEL_H
