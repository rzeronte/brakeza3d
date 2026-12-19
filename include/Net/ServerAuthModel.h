/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_SERVERAUTHMODEL_H
#define BRAKEZA3D_SERVERAUTHMODEL_H

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "ISyncModel.h"
#include "NetSchema.h"

namespace Net {

class NetSession;

struct ServerAuthConfig {
    uint16_t snapshotInterval = 2;    // ticks entre snapshots (2 a 30 Hz = 15 snapshots/s)
    uint16_t inputRedundancy = 32;    // cada paquete repite hasta N inputs que el servidor aún no ha confirmado
    uint16_t maxInputQueue = 6;       // inputs por cliente esperando en el servidor; si se pasa, se aplican varios por tick
    float interpolationMs = 100.f;    // el cliente pinta a las entidades remotas este tiempo por detrás del servidor
    float relevanceRadius = 0.f;      // 0 = todo es relevante; si no, solo lo que está a esta distancia de la vista del cliente
                                      // (setView) o, si no la da, de su primera entidad
};

// Servidor autoritativo:
// - El servidor (host) simula todo. Cada tick consume un bundle de inputs por cliente (en orden de secuencia) y los da
//   al juego como comandos del tick: {peer, ...}.
// - Los clientes mandan sus inputs por un canal no fiable, repitiendo en cada paquete los que el servidor aún no confirmó, y
//   predicen su propia entidad. Al llegar un snapshot, el juego recibe el estado autoritativo de sus entidades y los
//   inputs que el servidor aún no había procesado (onReconcile) para volver a aplicarlos.
// - Snapshots en partes: cada snapshot se reparte en paquetes de menos de 1 MTU que se decodifican por separado. Cada
//   entidad va como delta contra su último estado que el cliente confirmó (baseline por entidad, no por snapshot), así
//   perder una parte solo retrasa a las entidades que iban en ella. Las que no cambiaron no viajan.
// - Relevancia por cliente: el cliente puede decir dónde mira (setView: un punto y un radio, la cámara de un RTS); si
//   no, cuenta la distancia a su primera entidad. Las altas llegan con el estado completo y las bajas por el canal fiable.
// - Eventos del servidor a los clientes (queueEvent): sucesos puntuales (disparos, impactos, sonidos, avisos), fiables o
//   no, a todos, a uno o solo a quien mire cerca de una posición. El cliente los entrega al juego en el tick de pintado,
//   a la vez que las entidades interpoladas.
// - Las entidades remotas se interpolan entre snapshots, interpolationMs por detrás.
class ServerAuthModel : public ISyncModel {
public:
    enum MessageKind : uint8_t { MsgStart = 32, MsgInputs = 33, MsgSnapshot = 34, MsgLeave = 35, MsgEvents = 36 };

    using Values = std::vector<uint32_t>;   // valores de cable de los campos de una entidad

    static constexpr size_t kPartBudgetBytes = 1000;   // carga máxima de una parte (cabe en 1 MTU con las cabeceras)
    static constexpr int kMaxParts = 32;               // partes por snapshot; lo que no cabe espera al siguiente

    struct Listener {
        std::function<void()> gatherStates;                                            // servidor: antes de cada snapshot
        std::function<void(NetId, uint16_t type, PeerId owner)> onEntityEnter;          // cliente
        std::function<void(NetId)> onEntityLeave;                                       // cliente
        // cliente: estado autoritativo de una entidad suya y los bundles de inputs aún sin procesar en el servidor
        std::function<void(NetId, const Values &, const std::vector<std::pair<uint32_t, std::vector<uint8_t>>> &)> onReconcile;
        std::function<void(NetTick, const std::vector<uint8_t> &)> onEvent;             // cliente: un evento del servidor
    };

    struct Stats {
        uint64_t snapshotsSent = 0, snapshotsReceived = 0;   // snapshots (ticks) con al menos una parte
        uint64_t snapshotsComplete = 0;                      // cliente: snapshots de los que llegaron todas las partes
        uint64_t partsSent = 0, partsReceived = 0;
        uint64_t snapshotsDropped = 0;                       // cliente: partes que no se pudieron decodificar
        uint64_t snapshotBytes = 0;                          // suma de bytes de todas las partes
        uint32_t lastSnapshotBytes = 0;                      // bytes del último snapshot (todas sus partes)
        uint32_t lastSnapshotParts = 0;
        uint32_t lastSnapshotEntities = 0;                   // servidor: relevantes para el último cliente; cliente: conocidas
        uint64_t entitiesDeferred = 0;                       // servidor: entidades que no cupieron en kMaxParts
        uint64_t fullResends = 0;                            // servidor: estados completos reenviados (baseline perdida)
        uint64_t leaves = 0;                                 // bajas por despawn o por salir de la relevancia
        uint64_t eventsSent = 0, eventsReceived = 0;
        double maxGapMs = 0.0;                               // cliente: mayor tiempo sin recibir ninguna parte
        uint64_t reconciles = 0;
        uint64_t inputsLost = 0;             // servidor: ticks de un cliente sin input disponible
        uint64_t inputGaps = 0;              // servidor: inputs que no llegaron nunca (ni con la redundancia)
        uint64_t inputsMerged = 0;           // servidor: inputs aplicados juntos con otros para vaciar la cola
        uint32_t inputQueue = 0;             // servidor: mayor cola de inputs en el último tick
    };

    struct View {                            // dónde mira un cliente (relevancia)
        bool set = false;
        double x = 0, y = 0, z = 0;
        float radius = 0.f;                  // 0 = el radio del modelo (relevance)
    };

private:
    struct Entity {
        uint16_t type = 0;
        PeerId owner = kInvalidPeer;
        Values values;
    };
    using EntityMap = std::map<NetId, Entity>;

    // Servidor: lo que sabe de cada entidad que un cliente tiene ahora en su vista
    struct Known {
        NetTick enterTick = 0;               // las confirmaciones de antes de entrar no cuentan
        NetTick ackTick = 0;                 // tick del último estado confirmado (baseline)
        Values acked;
        bool everAcked = false;
        NetTick lastSentTick = 0;
        uint16_t sendsSinceAck = 0;
    };

    struct SentPart {
        std::vector<std::pair<NetId, Values>> states;
    };
    struct SentSnapshot {
        std::vector<SentPart> parts;
        uint64_t processedMask = 0;          // partes cuya confirmación ya se aplicó
    };

    struct ClientState {                                // servidor, por cliente
        std::map<uint32_t, std::vector<uint8_t>> inputs; // secuencia -> bundle
        uint32_t lastConsumed = 0;
        std::map<NetId, Known> known;                   // entidades en la vista del cliente
        std::map<NetTick, SentSnapshot> sent;           // partes enviadas pendientes de confirmar
        View view;
        std::set<NetId> hidden;                         // el juego dice que no las ve (niebla de guerra): no se le mandan
    };

    struct History {                                    // cliente, por entidad remota
        uint16_t type = 0;
        PeerId owner = kInvalidPeer;
        std::vector<std::pair<NetTick, Values>> samples; // por tick, ordenadas; también sirven de baseline
        NetTick reconciledTick = 0;
    };

    struct PendingEvent {                               // servidor
        PeerId to = kInvalidPeer;                       // kInvalidPeer = todos
        bool reliable = true;
        bool hasPos = false;
        double x = 0, y = 0, z = 0;
        std::vector<uint8_t> payload;
    };

    NetSession *session;
    INetSimulation *simulation;
    ServerAuthConfig config;
    const std::vector<EntityTypeDef> &types;
    Listener listener;
    bool running = false;
    bool isServer = false;
    uint16_t tickRate = 30;
    Stats stats;
    NetTick currentTick = 0;

    // servidor
    EntityMap entities;
    std::map<PeerId, ClientState> clients;
    std::vector<std::vector<uint8_t>> pendingLocal;
    std::vector<PendingEvent> pendingEvents;
    NetId nextId = 1;

    // cliente
    std::map<NetId, History> remote;
    std::map<NetId, std::pair<NetTick, uint16_t>> leftAt;   // bajas recientes: tick y tipo (para descartar partes viejas)
    std::map<NetTick, std::pair<uint8_t, uint64_t>> receivedParts;   // tick -> (partes del snapshot, máscara recibida)
    std::map<NetId, int> wantFull;                      // entidades cuya baseline falta: se pide el estado completo
    std::multimap<NetTick, std::vector<uint8_t>> inboundEvents;
    View localView;
    NetTick latestSnapshot = 0;
    int64_t latestSnapshotUs = 0;
    int64_t lastPartUs = 0;
    double serverTickEstimate = 0.0;
    bool clockStarted = false;
    uint32_t ackedInput = 0;
    std::map<uint32_t, std::vector<uint8_t>> sentInputs; // secuencia -> bundle (para reenviar y reconciliar)

    [[nodiscard]] View viewFor(PeerId client, const ClientState &c) const;
    [[nodiscard]] bool isRelevant(const Entity &e, PeerId client, const View &view, bool wasKnown) const;
    [[nodiscard]] bool positionOf(const Entity &e, double &x, double &y, double &z) const;
    void sendSnapshot(PeerId client, ClientState &c, NetTick tick);
    void encodeEntity(NetWriter &w, NetId id, const Entity &e, const Known &k, bool full, NetTick tick) const;
    void flushEvents(NetTick tick);
    void handleInputs(PeerId from, NetReader &r);
    void handleSnapshotPart(NetReader &r);
    void handleLeave(NetReader &r);
    void handleEvents(NetReader &r);
    void sendInputs(NetTick tick);
    static void InsertSample(History &h, NetTick tick, const Values &values);

public:
    ServerAuthModel(NetSession *session, INetSimulation *simulation, const std::vector<EntityTypeDef> &types, ServerAuthConfig config);

    void setListener(Listener l)                               { listener = std::move(l); }

    // Servidor: arranca y avisa a los clientes conectados (y a los que lleguen después)
    bool startAsServer(uint16_t tickRate);
    void startAsClient(uint16_t tickRate);
    static bool ParseStart(const std::vector<uint8_t> &data, ServerAuthConfig &cfg, uint16_t &tickRate);

    // Servidor: entidades replicadas
    NetId spawn(uint16_t type, PeerId owner);
    void despawn(NetId id);
    bool setValues(NetId id, const Values &values);
    [[nodiscard]] const EntityMap &getEntities() const         { return entities; }

    // Servidor: evento para los clientes (to = kInvalidPeer: todos). Con posición, solo a los que la tengan en su vista.
    void queueEvent(std::vector<uint8_t> payload, bool reliable, PeerId to, const double *pos = nullptr);

    // Servidor: entidades que ese cliente no debe recibir (lo que su niebla de guerra tapa). Reemplaza la lista anterior;
    // las suyas (owner) se mandan siempre. Las que deja de ver salen de su vista como si se alejaran.
    void setHidden(PeerId client, const std::vector<NetId> &ids);

    // Cliente: dónde mira (se manda con los inputs); clearView vuelve a la relevancia por su entidad
    void setView(double x, double y, double z, float radius);
    void clearView()                                           { localView = View(); }

    // Cliente: estado interpolado de una entidad remota en el tiempo de pintado (false si no se conoce)
    bool sample(NetId id, std::vector<double> &out, uint16_t &type, PeerId &owner) const;
    [[nodiscard]] std::vector<NetId> knownEntities() const;
    [[nodiscard]] double renderTick() const;

    [[nodiscard]] SyncModelKind kind() const override          { return SyncModelKind::ServerAuth; }
    [[nodiscard]] const char *name() const override            { return "server-auth"; }
    [[nodiscard]] bool isRunning() const override              { return running; }
    void stop() override                                       { running = false; }
    void submitLocalCommand(std::vector<uint8_t> command) override;
    void onPayload(PeerId from, Channel channel, const std::vector<uint8_t> &data) override;
    void onPeerJoined(PeerId peer) override;
    void onPeerLeft(PeerId peer) override;
    void onFrame(double realDt) override;
    bool tryAdvance(NetTick tick) override;
    [[nodiscard]] std::string status() const override;

    [[nodiscard]] bool isServerSide() const                    { return isServer; }
    [[nodiscard]] const Stats &getStats() const                { return stats; }
    // Cliente: ms desde la última parte de snapshot recibida (-1 si aún ninguna); 0 en el servidor
    [[nodiscard]] double msSinceLastPart() const;
    [[nodiscard]] const ServerAuthConfig &getConfig() const    { return config; }
};

} // namespace Net

#endif //BRAKEZA3D_SERVERAUTHMODEL_H
