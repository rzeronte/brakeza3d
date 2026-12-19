/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_ROLLBACKMODEL_H
#define BRAKEZA3D_ROLLBACKMODEL_H

#include <map>
#include <set>
#include <string>
#include <vector>
#include "ISyncModel.h"

namespace Net {

class NetSession;

struct RollbackConfig {
    uint16_t inputDelay = 2;          // ticks de retraso local (menos rollbacks a cambio de algo de latencia)
    uint16_t maxRollback = 8;         // como mucho se predice esta cantidad de ticks por delante de lo confirmado
    uint16_t checksumInterval = 30;   // ticks entre checksums de estados confirmados (0 = nunca)
    std::string dumpFolder;
};

// Rollback (estilo GGPO) en estrella con el host de relé:
// - Nadie espera a los demás: el input remoto que falta se predice repitiendo el último conocido de ese peer.
// - Antes de simular cada tick se guarda el estado (onNetSave). Si luego llega un input real distinto del predicho
//   para un tick ya simulado, se carga el estado de ese tick (onNetLoad) y se vuelve a simular hasta el presente.
// - Un tick está confirmado cuando todos los inputs hasta él son reales; los checksums se comparan sobre esos.
// - Los inputs deben describir estado ("qué botones están pulsados"), no órdenes sueltas: es lo que se repite.
class RollbackModel : public ISyncModel {
public:
    enum MessageKind : uint8_t { MsgStart = 48, MsgInputs = 49, MsgChecksum = 50, MsgDesync = 51 };

    struct Stats {
        uint64_t rollbacks = 0;
        uint64_t resimulatedTicks = 0;
        uint32_t maxDepth = 0;
        uint64_t mispredictions = 0;
        uint64_t stalls = 0;
        uint64_t verified = 0;
    };

private:
    NetSession *session;
    INetSimulation *simulation;
    RollbackConfig config;
    bool running = false;
    bool desynced = false;
    bool isHostSide = false;
    bool resimulating = false;
    PeerId localPeer = kHostPeer;
    NetTick startTick = 0;
    NetTick nextSimTick = 0;          // siguiente tick sin simular
    NetTick nextInputTick = 0;
    NetTick rollbackFrom = 0;         // 0 = no hay rollback pendiente
    std::vector<PeerId> participants;
    std::vector<std::vector<uint8_t>> pendingLocal;

    std::map<PeerId, std::map<NetTick, std::vector<uint8_t>>> inputs;    // reales, por peer
    std::map<PeerId, NetTick> contiguous;                                 // reales sin huecos hasta aquí
    std::map<NetTick, std::map<PeerId, std::vector<uint8_t>>> predicted;  // lo que se usó al predecir
    std::map<PeerId, std::map<PeerId, NetTick>> acks;                     // host: hasta dónde tiene cada cliente de cada peer
    NetTick hostHasMine = 0;                                              // cliente: hasta dónde tiene el host lo mío
    std::map<NetTick, uint64_t> pendingChecksums;                         // tick -> checksum del estado tras él
    std::map<NetTick, std::string> pendingDumps;
    std::map<NetTick, uint64_t> localChecksums;                           // host: ya confirmados
    std::map<NetTick, std::map<PeerId, uint64_t>> remoteChecksums;        // host
    NetTick lastFinalized = 0;
    int64_t lastSendUs = 0;
    bool dirty = false;
    Stats stats;

    [[nodiscard]] NetTick minContiguous() const;
    void receiveInput(PeerId peer, NetTick tick, std::vector<uint8_t> bundle);
    void simulateTick(NetTick tick);
    void produceLocalInputs();
    void sendInputs();
    void finalizeConfirmed();
    void compareChecksums(NetTick tick);
    void triggerDesync(NetTick tick, PeerId peer);
    void writeDump(NetTick tick, PeerId peer, const std::string &text) const;

public:
    RollbackModel(NetSession *session, INetSimulation *simulation, RollbackConfig config);

    bool startAsHost(NetTick start);
    void startAsClient(NetTick start, const std::vector<PeerId> &peers);
    static bool ParseStart(const std::vector<uint8_t> &data, NetTick &start, RollbackConfig &cfg, std::vector<PeerId> &peers);

    [[nodiscard]] SyncModelKind kind() const override          { return SyncModelKind::Rollback; }
    [[nodiscard]] const char *name() const override            { return "rollback"; }
    [[nodiscard]] uint32_t requiredCapabilities() const override { return CAP_SAVE_STATE; }
    [[nodiscard]] bool isRunning() const override              { return running; }
    void stop() override                                       { running = false; }
    void submitLocalCommand(std::vector<uint8_t> command) override;
    void onPayload(PeerId from, Channel channel, const std::vector<uint8_t> &data) override;
    void onPeerLeft(PeerId peer) override;
    void onFrame(double realDt) override;
    bool tryAdvance(NetTick tick) override;
    [[nodiscard]] std::string status() const override;

    [[nodiscard]] bool isResimulating() const                  { return resimulating; }
    [[nodiscard]] bool isDesynced() const                      { return desynced; }
    [[nodiscard]] const Stats &getStats() const                { return stats; }
    [[nodiscard]] const RollbackConfig &getConfig() const      { return config; }
    [[nodiscard]] const std::vector<PeerId> &getParticipants() const { return participants; }
    [[nodiscard]] NetTick getConfirmedTick() const             { return minContiguous(); }
};

} // namespace Net

#endif //BRAKEZA3D_ROLLBACKMODEL_H
