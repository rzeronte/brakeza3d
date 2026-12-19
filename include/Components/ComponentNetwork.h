/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_COMPONENTNETWORK_H
#define BRAKEZA3D_COMPONENTNETWORK_H

#include <functional>
#include <memory>
#include <vector>
#include "Component.h"
#include "../Net/NetSession.h"
#include "../Net/NetConditioner.h"
#include "../Net/NetEntityRegistry.h"
#include "../Net/NetRandom.h"
#include "../Net/NetReplay.h"
#include "../Net/LockstepModel.h"
#include "../Net/ServerAuthModel.h"
#include "../Net/RollbackModel.h"

// Red del motor y paso fijo de simulación. Sin sesión ni paso fijo activados no hace nada (coste cero): los proyectos
// que no usan red se comportan igual que antes.
//   preUpdate:  recibe (transport->poll) y despacha eventos de sesión
//   onUpdate:   ejecuta los ticks pendientes del paso fijo (onNetTick en los scripts globales)
//   postUpdate: envía lo pendiente (transport->flush)
// Aquí no hay tipos de sol: los callbacks Lua viven en BrakezaLuaBridge_Net.cpp (ver ScriptCallbackSlot: los tipos de
// sol dentro de clases cambian de tamaño entre unidades de compilación).
class ComponentNetwork : public Component
{
public:
    // Lo que el juego hace en cada tick y lo que ofrece a los modelos de sincronización. Lo rellena el puente Lua
    // (onNetTick, onNetChecksum, onNetDump...); sobrevive a reset().
    struct SimulationHooks {
        std::function<void(Net::NetTick, const Net::NetCommandSet &)> simulate;
        std::function<bool(Net::NetTick, uint64_t &)> checksum;
        std::function<std::string(Net::NetTick)> dump;
        std::function<void(Net::NetTick, const std::vector<Net::PeerId> &)> onSyncStart;
        std::function<void(Net::NetTick, Net::PeerId)> onDesync;
        std::function<void(uint32_t checked, uint32_t mismatches)> onReplayEnd;
        // Rollback: guardar / cargar / olvidar el estado de antes de un tick
        std::function<bool(Net::NetTick)> saveState;
        std::function<bool(Net::NetTick)> loadState;
        std::function<void(Net::NetTick)> forgetStates;
        // Una vez por frame, tras los ticks (mover los objetos enlazados a entidades, por ejemplo)
        std::function<void()> afterTicks;
        // Servidor autoritativo (ver Net::ServerAuthModel::Listener)
        Net::ServerAuthModel::Listener serverAuth;
    };

    struct Settings {
        Net::SessionConfig session;
        bool fixedStep = false;          // paso fijo y onNetTick activos (también sin sesión: simulación local a ritmo fijo)
        int maxTicksPerFrame = 5;        // contra la espiral de la muerte: lo que sobre se descarta
        bool loopback = false;           // transporte en memoria (pruebas en un solo proceso) en vez de ENet
    };

private:
    Settings settings;
    Net::ConditionerSettings conditioner;
    bool conditionerInitialized = false;

    std::unique_ptr<Net::NetSession> session;
    std::vector<std::unique_ptr<Net::NetSession>> retired;   // sesiones cerradas desde un callback: se liberan en el siguiente preUpdate
    Net::NetConditioner *conditionerLayer = nullptr;         // propiedad de la sesión actual
    Net::NetSession::Callbacks userCallbacks;
    std::function<void()> onResetHook;

    SimulationHooks hooks;
    std::unique_ptr<Net::INetSimulation> simulation;          // adaptador sobre hooks
    std::unique_ptr<Net::ISyncModel> model;                   // lockstep, replay... (nullptr: simulación local)
    std::vector<std::unique_ptr<Net::ISyncModel>> retiredModels;
    std::vector<std::vector<uint8_t>> localCommands;          // sin modelo: se entregan en el siguiente tick
    Net::LockstepConfig lockstepConfig;
    std::vector<Net::EntityTypeDef> entityTypes;             // tipos de entidad replicada (mismo orden en todas las máquinas)

    bool recording = false;
    Net::NetReplay record;
    Net::NetTick lastRecordedTick = 0;
    bool replayEndNotified = false;
    double replaySpeed = 1.0;

    Net::NetEntityRegistry registry;
    Net::NetRandom random;

    Net::NetTick tick = 0;
    double accumulator = 0.0;
    float alpha = 0.f;
    int ticksLastFrame = 0;
    uint64_t droppedTicks = 0;
    bool inTick = false;
    bool wasExecuting = false;

    void initConditionerFromCli();
    bool startSession(bool asHost, const std::string &address, uint16_t port);
    void retireSession();
    void retireModel();
    bool runTick();                                            // false: el modelo no pudo avanzar (esperando a la red)
    void simulateLocal();
    void onModelPayload(Net::PeerId from, Net::Channel ch, const std::vector<uint8_t> &data);
    void attachLockstep(Net::LockstepModel *ls);
    void beginRecord(Net::NetTick start, const std::vector<Net::PeerId> &peers);
    void recordTick(Net::NetTick t, const Net::NetCommandSet &set);
    Net::NetSession::Callbacks wrapCallbacks();

public:
    ComponentNetwork();
    ~ComponentNetwork() override;

    void onStart() override;
    void preUpdate() override;
    void onUpdate() override;
    void postUpdate() override;
    void onEnd() override;
    void onSDLPollEvent(SDL_Event *event, bool &finish) override;

    // Vuelve al estado inicial: cierra la sesión, vacía el registro y apaga el paso fijo. Se llama sola al parar los scripts.
    void reset();

    void configure(const Settings &s);
    bool host(uint16_t port);
    bool join(const std::string &address, uint16_t port);
    void leave();

    void setCallbacks(const Net::NetSession::Callbacks &cb)     { userCallbacks = cb; }
    void setOnReset(std::function<void()> fn)                   { onResetHook = std::move(fn); }

    void setConditioner(const Net::ConditionerSettings &c);
    [[nodiscard]] const Net::ConditionerSettings &getConditioner() const { return conditioner; }
    [[nodiscard]] const Net::NetConditioner *getConditionerLayer() const { return conditionerLayer; }

    [[nodiscard]] Net::NetSession *getSession() const           { return session.get(); }
    [[nodiscard]] const Settings &getSettings() const           { return settings; }
    [[nodiscard]] Net::NetEntityRegistry &getRegistry()         { return registry; }
    [[nodiscard]] Net::NetRandom &getRandom()                   { return random; }

    void setSimulationHooks(const SimulationHooks &h)           { hooks = h; }

    // Órdenes del jugador local (bytes del juego). Con lockstep van a la red; sin modelo, al siguiente tick local.
    void submitCommand(std::vector<uint8_t> command);

    // Lockstep: solo el host lo arranca, con los peers conectados en ese momento; los clientes lo siguen solos
    bool startLockstep(const Net::LockstepConfig &cfg);
    [[nodiscard]] Net::ISyncModel *getModel() const             { return model.get(); }
    [[nodiscard]] Net::LockstepModel *getLockstep() const;
    [[nodiscard]] Net::ReplayModel *getReplayModel() const;

    // Servidor autoritativo: el host lo arranca; los clientes que ya estén o lleguen después lo siguen solos
    int defineEntityType(const Net::EntityTypeDef &def);       // índice del tipo (redefinir mantiene el índice)
    [[nodiscard]] const std::vector<Net::EntityTypeDef> &getEntityTypes() const { return entityTypes; }
    bool startServerAuth(const Net::ServerAuthConfig &cfg);
    [[nodiscard]] Net::ServerAuthModel *getServerAuth() const;

    // Rollback: el host lo arranca con los peers conectados; los clientes lo siguen solos
    bool startRollback(const Net::RollbackConfig &cfg);
    [[nodiscard]] Net::RollbackModel *getRollback() const;
    [[nodiscard]] bool isResimulating() const;                 // true mientras el rollback vuelve a simular ticks pasados

    // Replays: graban los conjuntos de comandos de cada tick (y los checksums); se reproducen con la misma simulación
    void startRecording();
    bool stopRecording(const std::string &path);
    [[nodiscard]] bool isRecording() const                      { return recording; }
    bool playReplay(const std::string &path, std::string &error, double speed = 1.0);

    void setFixedStep(bool enabled);
    [[nodiscard]] bool isFixedStep() const                      { return settings.fixedStep; }
    [[nodiscard]] uint16_t getTickRate() const;
    [[nodiscard]] double getTickDt() const                      { return 1.0 / static_cast<double>(getTickRate()); }
    [[nodiscard]] Net::NetTick getTick() const                  { return tick; }
    [[nodiscard]] float getAlpha() const                        { return alpha; }
    [[nodiscard]] int getTicksLastFrame() const                 { return ticksLastFrame; }
    [[nodiscard]] uint64_t getDroppedTicks() const              { return droppedTicks; }
    [[nodiscard]] bool isInTick() const                         { return inTick; }
};

#endif //BRAKEZA3D_COMPONENTNETWORK_H
