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
#include "../../include/Net/EnetTransport.h"
#include "../../include/Net/LoopbackTransport.h"
#include "../../include/Components/ComponentNetwork.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Render/EngineObserver.h"
#include "../../include/Config.h"
#include "../../include/Net/RollbackModel.h"

namespace {
    // INetSimulation sobre los hooks que pone el puente Lua
    class HookSimulation : public Net::INetSimulation {
        const ComponentNetwork::SimulationHooks &hooks;
    public:
        explicit HookSimulation(const ComponentNetwork::SimulationHooks &h) : hooks(h) {}
        void simulate(Net::NetTick tick, const Net::NetCommandSet &set) override { if (hooks.simulate) hooks.simulate(tick, set); }
        [[nodiscard]] uint32_t capabilities() const override { return hooks.checksum ? Net::CAP_CHECKSUM : Net::CAP_NONE; }
        bool checksum(Net::NetTick tick, uint64_t &out) override { return hooks.checksum && hooks.checksum(tick, out); }
        std::string dumpState(Net::NetTick tick) override { return hooks.dump ? hooks.dump(tick) : std::string(); }
        void onSyncStart(Net::NetTick tick, const std::vector<Net::PeerId> &peers) override { if (hooks.onSyncStart) hooks.onSyncStart(tick, peers); }
        void onDesync(Net::NetTick tick, Net::PeerId peer) override { if (hooks.onDesync) hooks.onDesync(tick, peer); }
        bool saveState(Net::NetTick tick) override { return hooks.saveState && hooks.saveState(tick); }
        bool loadState(Net::NetTick tick) override { return hooks.loadState && hooks.loadState(tick); }
        void forgetStatesBefore(Net::NetTick tick) override { if (hooks.forgetStates) hooks.forgetStates(tick); }
    };

    constexpr uint32_t kLocalChecksumInterval = 30;   // replays sin lockstep: cada cuántos ticks se guarda un checksum

    bool IsEmptyBundle(const std::vector<uint8_t> &b) { return b.size() <= 1; }   // VarU32(0) = 1 byte
}

ComponentNetwork::ComponentNetwork()
:
    simulation(std::make_unique<HookSimulation>(hooks))
{
}

ComponentNetwork::~ComponentNetwork() = default;

void ComponentNetwork::onStart()
{
    Component::onStart();
    setEnabled(true);
}

void ComponentNetwork::initConditionerFromCli()
{
    if (conditionerInitialized) return;
    conditionerInitialized = true;
    const auto &cli = Brakeza::get()->getCliOptions();
    if (cli.netLagMs > 0.f)    conditioner.lagMs = cli.netLagMs;
    if (cli.netJitterMs > 0.f) conditioner.jitterMs = cli.netJitterMs;
    if (cli.netLossPct > 0.f)  conditioner.lossPct = cli.netLossPct;
    if (conditioner.active()) {
        LOG_MESSAGE("[Net] Conditioner from CLI: lag %.0f ms, jitter %.0f ms, loss %.1f %%", conditioner.lagMs, conditioner.jitterMs, conditioner.lossPct);
    }
}

void ComponentNetwork::preUpdate()
{
    Component::preUpdate();
    retired.clear();
    retiredModels.clear();

    // Parar los scripts (F1, error de Lua) cierra la partida en red: sus callbacks y su simulación ya no corren
    const bool executing = Components::get()->Scripting()->isExecuting();
    if (wasExecuting && !executing) reset();
    wasExecuting = executing;

    if (session) session->poll();
}

void ComponentNetwork::onUpdate()
{
    Component::onUpdate();
    ticksLastFrame = 0;
    if (!settings.fixedStep || !Components::get()->Scripting()->isExecuting()) {
        alpha = 0.f;
        return;
    }

    // Tiempo REAL del frame: la cámara lenta (timeScale) no debe cambiar el ritmo de la simulación en red
    const double dt = getTickDt();
    if (model) model->onFrame(static_cast<double>(Brakeza::get()->getRealDeltaTime()));
    const bool replaying = getReplayModel() != nullptr;
    const double speed = replaying ? replaySpeed : 1.0;   // un replay puede ir más rápido que la partida
    accumulator += static_cast<double>(Brakeza::get()->getRealDeltaTime()) * speed;
    const int maxTicks = std::max(1, settings.maxTicksPerFrame) * static_cast<int>(std::ceil(speed));
    bool stalled = false;
    while (accumulator >= dt && ticksLastFrame < maxTicks) {
        if (!runTick()) { stalled = true; break; }
        accumulator -= dt;
        ticksLastFrame++;
        if (!settings.fixedStep || !Components::get()->Scripting()->isExecuting()) break;   // un tick paró los scripts
    }
    if (stalled) {
        // Esperando a la red: el tiempo se guarda (hasta maxTicks) para ponerse al día en cuanto lleguen los comandos
        accumulator = std::min(accumulator, dt * maxTicks);
    } else if (accumulator >= dt) {
        // Frame demasiado largo (carga, breakpoint...): se descarta el resto en vez de intentar recuperarlo
        droppedTicks += static_cast<uint64_t>(accumulator / dt);
        accumulator = std::fmod(accumulator, dt);
    }
    alpha = static_cast<float>(accumulator / dt);
    if (hooks.afterTicks) hooks.afterTicks();
}

void ComponentNetwork::postUpdate()
{
    Component::postUpdate();
    if (session) session->flush();
}

void ComponentNetwork::onEnd()
{
    model.reset();
    if (session) session->leave("quit");
    session.reset();
    retired.clear();
    conditionerLayer = nullptr;
}

void ComponentNetwork::onSDLPollEvent(SDL_Event *, bool &)
{
}

bool ComponentNetwork::runTick()
{
    if (model && !model->isRunning()) {
        if (auto *rm = getReplayModel(); rm != nullptr && !replayEndNotified) {
            replayEndNotified = true;
            LOG_MESSAGE("[Net] Replay finished: %s", rm->status().c_str());
            if (hooks.onReplayEnd) hooks.onReplayEnd(rm->getChecked(), rm->getMismatches());
        }
        return false;
    }
    if (session) session->setCurrentTick(tick);
    inTick = true;
    auto *brakeza = Brakeza::get();
    const float prevOverride = brakeza->getScriptDeltaOverride();
    brakeza->setScriptDeltaOverride(static_cast<float>(getTickDt()));   // durante el tick, getDeltaTime() = dt exacto
    bool advanced = true;
    if (model) advanced = model->tryAdvance(tick);
    else       simulateLocal();
    brakeza->setScriptDeltaOverride(prevOverride);
    inTick = false;
    if (!advanced) return false;
    tick++;
    if (session) session->setCurrentTick(tick);
    return true;
}

void ComponentNetwork::simulateLocal()
{
    // Sin modelo de sincronización: las órdenes locales se ejecutan en el tick siguiente a darlas
    Net::NetCommandSet set;
    const Net::PeerId local = session && session->getLocalPeer() != Net::kInvalidPeer ? session->getLocalPeer() : Net::kHostPeer;
    set.push_back({ local, Net::EncodeBundle(localCommands) });
    localCommands.clear();
    simulation->simulate(tick, set);
    recordTick(tick, set);
    if (recording && (tick - record.startTick) % kLocalChecksumInterval == 0) {
        uint64_t value = 0;
        if (simulation->checksum(tick, value)) record.checksums[tick] = value;
    }
}

void ComponentNetwork::submitCommand(std::vector<uint8_t> command)
{
    if (model) { model->submitLocalCommand(std::move(command)); return; }
    localCommands.push_back(std::move(command));
}

Net::LockstepModel *ComponentNetwork::getLockstep() const
{
    return model && model->kind() == Net::SyncModelKind::Lockstep ? static_cast<Net::LockstepModel *>(model.get()) : nullptr;
}

Net::ReplayModel *ComponentNetwork::getReplayModel() const
{
    return dynamic_cast<Net::ReplayModel *>(model.get());
}

bool ComponentNetwork::startLockstep(const Net::LockstepConfig &cfg)
{
    if (!session || !session->isHost()) {
        LOG_WARNING("[Net] Lockstep: only the host can start it (call Net.host first)");
        return false;
    }
    if (model) {
        LOG_WARNING("[Net] Lockstep: a sync model is already running");
        return false;
    }
    lockstepConfig = cfg;
    if (lockstepConfig.inputDelay == 0) lockstepConfig.inputDelay = 1;
    if (lockstepConfig.dumpFolder.empty()) lockstepConfig.dumpFolder = Config::get()->NET_LOGS_FOLDER;
    settings.fixedStep = true;
    accumulator = 0.0;
    random.seed(session->getSeed() ^ tick);   // misma semilla en todas las máquinas desde el tick inicial

    auto ls = std::make_unique<Net::LockstepModel>(session.get(), simulation.get(), lockstepConfig);
    auto *raw = ls.get();
    model = std::move(ls);
    attachLockstep(raw);
    if (!raw->startAsHost(tick)) { model.reset(); return false; }
    if (recording) beginRecord(raw->getStartTick(), raw->getParticipants());
    EngineObserver::appendEvent("net", "lockstep started at tick " + std::to_string(tick));
    return true;
}

int ComponentNetwork::defineEntityType(const Net::EntityTypeDef &def)
{
    for (size_t i = 0; i < entityTypes.size(); i++) {
        if (entityTypes[i].name == def.name) { entityTypes[i] = def; return static_cast<int>(i); }
    }
    entityTypes.push_back(def);
    return static_cast<int>(entityTypes.size()) - 1;
}

Net::ServerAuthModel *ComponentNetwork::getServerAuth() const
{
    return model && model->kind() == Net::SyncModelKind::ServerAuth ? static_cast<Net::ServerAuthModel *>(model.get()) : nullptr;
}

bool ComponentNetwork::startServerAuth(const Net::ServerAuthConfig &cfg)
{
    if (!session || !session->isHost()) {
        LOG_WARNING("[Net] Server-authoritative: only the host can start it (call Net.host first)");
        return false;
    }
    if (model) {
        LOG_WARNING("[Net] Server-authoritative: a sync model is already running");
        return false;
    }
    settings.fixedStep = true;
    accumulator = 0.0;
    auto sa = std::make_unique<Net::ServerAuthModel>(session.get(), simulation.get(), entityTypes, cfg);
    sa->setListener(hooks.serverAuth);
    auto *raw = sa.get();
    model = std::move(sa);
    if (!raw->startAsServer(getTickRate())) { model.reset(); return false; }
    std::vector<Net::PeerId> peers;
    for (const auto &[id, p] : session->getPeers()) peers.push_back(id);
    simulation->onSyncStart(tick, peers);
    EngineObserver::appendEvent("net", "server-authoritative started");
    return true;
}

Net::RollbackModel *ComponentNetwork::getRollback() const
{
    return model && model->kind() == Net::SyncModelKind::Rollback ? static_cast<Net::RollbackModel *>(model.get()) : nullptr;
}

bool ComponentNetwork::isResimulating() const
{
    const auto *rb = getRollback();
    return rb != nullptr && rb->isResimulating();
}

bool ComponentNetwork::startRollback(const Net::RollbackConfig &cfg)
{
    if (!session || !session->isHost()) {
        LOG_WARNING("[Net] Rollback: only the host can start it (call Net.host first)");
        return false;
    }
    if (model) {
        LOG_WARNING("[Net] Rollback: a sync model is already running");
        return false;
    }
    Net::RollbackConfig c = cfg;
    if (c.inputDelay == 0) c.inputDelay = 1;
    if (c.dumpFolder.empty()) c.dumpFolder = Config::get()->NET_LOGS_FOLDER;
    settings.fixedStep = true;
    accumulator = 0.0;
    random.seed(session->getSeed() ^ tick);
    auto rb = std::make_unique<Net::RollbackModel>(session.get(), simulation.get(), c);
    auto *raw = rb.get();
    model = std::move(rb);
    if (!raw->startAsHost(tick)) { model.reset(); return false; }
    EngineObserver::appendEvent("net", "rollback started at tick " + std::to_string(tick));
    return true;
}

void ComponentNetwork::attachLockstep(Net::LockstepModel *ls)
{
    ls->setTickObserver([this](Net::NetTick t, const Net::NetCommandSet &set) { recordTick(t, set); });
    ls->setChecksumObserver([this](Net::NetTick t, uint64_t v) { if (recording) record.checksums[t] = v; });
}

void ComponentNetwork::onModelPayload(Net::PeerId from, Net::Channel ch, const std::vector<uint8_t> &data)
{
    if (data.empty()) return;
    if (!model && data[0] == Net::LockstepModel::MsgStart && session && !session->isHost() && from == Net::kHostPeer) {
        Net::NetTick start = 0;
        Net::LockstepConfig cfg;
        std::vector<Net::PeerId> peers;
        if (!Net::LockstepModel::ParseStart(data, start, cfg, peers)) {
            LOG_WARNING("[Net] Invalid lockstep start message");
            return;
        }
        cfg.dumpFolder = lockstepConfig.dumpFolder.empty() ? Config::get()->NET_LOGS_FOLDER : lockstepConfig.dumpFolder;
        lockstepConfig = cfg;
        settings.fixedStep = true;
        tick = start;
        accumulator = 0.0;
        random.seed(session->getSeed() ^ start);
        auto ls = std::make_unique<Net::LockstepModel>(session.get(), simulation.get(), cfg);
        auto *raw = ls.get();
        model = std::move(ls);
        attachLockstep(raw);
        raw->startAsClient(start, peers);
        if (recording) beginRecord(start, raw->getParticipants());
        EngineObserver::appendEvent("net", "lockstep started at tick " + std::to_string(start));
        return;
    }
    if (!model && data[0] == Net::ServerAuthModel::MsgStart && session && !session->isHost() && from == Net::kHostPeer) {
        Net::ServerAuthConfig cfg;
        uint16_t rate = 30;
        if (!Net::ServerAuthModel::ParseStart(data, cfg, rate)) {
            LOG_WARNING("[Net] Invalid server-authoritative start message");
            return;
        }
        settings.fixedStep = true;
        accumulator = 0.0;
        auto sa = std::make_unique<Net::ServerAuthModel>(session.get(), simulation.get(), entityTypes, cfg);
        sa->setListener(hooks.serverAuth);
        auto *raw = sa.get();
        model = std::move(sa);
        raw->startAsClient(rate);
        std::vector<Net::PeerId> peers;
        for (const auto &[id, p] : session->getPeers()) peers.push_back(id);
        simulation->onSyncStart(tick, peers);
        EngineObserver::appendEvent("net", "server-authoritative client started");
        return;
    }
    if (!model && data[0] == Net::RollbackModel::MsgStart && session && !session->isHost() && from == Net::kHostPeer) {
        Net::NetTick start = 0;
        Net::RollbackConfig cfg;
        std::vector<Net::PeerId> peers;
        if (!Net::RollbackModel::ParseStart(data, start, cfg, peers)) {
            LOG_WARNING("[Net] Invalid rollback start message");
            return;
        }
        cfg.dumpFolder = Config::get()->NET_LOGS_FOLDER;
        settings.fixedStep = true;
        tick = start;
        accumulator = 0.0;
        random.seed(session->getSeed() ^ start);
        auto rb = std::make_unique<Net::RollbackModel>(session.get(), simulation.get(), cfg);
        auto *raw = rb.get();
        model = std::move(rb);
        raw->startAsClient(start, peers);
        EngineObserver::appendEvent("net", "rollback started at tick " + std::to_string(start));
        return;
    }
    if (model) model->onPayload(from, ch, data);
}

void ComponentNetwork::beginRecord(Net::NetTick start, const std::vector<Net::PeerId> &peers)
{
    record.clear();
    record.gameId = session ? session->getConfig().gameId : settings.session.gameId;
    record.gameVersion = session ? session->getConfig().gameVersion : settings.session.gameVersion;
    record.seed = random.getSeed();
    record.tickRate = getTickRate();
    record.startTick = start;
    record.peers = peers;
    lastRecordedTick = start;
}

void ComponentNetwork::recordTick(Net::NetTick t, const Net::NetCommandSet &set)
{
    if (!recording) return;
    lastRecordedTick = t;
    bool empty = true;
    for (const auto &c : set) if (!IsEmptyBundle(c.bundle)) { empty = false; break; }
    if (!empty) record.ticks[t] = set;   // los ticks sin órdenes no se guardan: el replay los simula vacíos
}

void ComponentNetwork::startRecording()
{
    recording = true;
    if (auto *ls = getLockstep()) {
        LOG_WARNING("[Net] Recording a lockstep game already in progress: the replay starts at tick %u", tick);
        beginRecord(tick, ls->getParticipants());
        return;
    }
    const Net::PeerId local = session && session->getLocalPeer() != Net::kInvalidPeer ? session->getLocalPeer() : Net::kHostPeer;
    beginRecord(tick, { local });
}

bool ComponentNetwork::stopRecording(const std::string &path)
{
    if (!recording) return false;
    recording = false;
    // El último tick simulado marca el final aunque no tuviera órdenes
    if (record.ticks.count(lastRecordedTick) == 0 && lastRecordedTick > record.startTick) {
        Net::NetCommandSet last;
        for (Net::PeerId p : record.peers) last.push_back({ p, Net::EncodeBundle({}) });
        record.ticks[lastRecordedTick] = last;
    }
    const bool ok = record.save(path);
    if (ok) LOG_MESSAGE("[Net] Replay saved: %s (ticks %u..%u, %zu with commands, %zu checksums)", path.c_str(),
                        record.startTick, record.lastTick(), record.ticks.size(), record.checksums.size());
    else    LOG_ERROR("[Net] Could not save replay %s", path.c_str());
    return ok;
}

bool ComponentNetwork::playReplay(const std::string &path, std::string &error, double speed)
{
    replaySpeed = std::clamp(speed, 0.1, 64.0);
    Net::NetReplay r;
    if (!r.load(path, error)) return false;
    retireSession();   // un replay es local: no hay red
    localCommands.clear();
    recording = false;
    replayEndNotified = false;
    settings.session.tickRate = r.tickRate;
    settings.session.gameId = r.gameId;
    settings.session.gameVersion = r.gameVersion;
    settings.fixedStep = true;
    tick = r.startTick;
    accumulator = 0.0;
    random.seed(r.seed);
    const Net::NetTick start = r.startTick;
    const std::vector<Net::PeerId> peers = r.peers;
    LOG_MESSAGE("[Net] Playing replay %s: ticks %u..%u, %zu peers", path.c_str(), start, r.lastTick(), peers.size());
    model = std::make_unique<Net::ReplayModel>(std::move(r), simulation.get());
    simulation->onSyncStart(start, peers);
    return true;
}

uint16_t ComponentNetwork::getTickRate() const
{
    uint16_t rate = session ? session->getTickRate() : settings.session.tickRate;
    return rate > 0 ? rate : 30;
}

void ComponentNetwork::setFixedStep(bool enabled)
{
    if (settings.fixedStep == enabled) return;
    settings.fixedStep = enabled;
    accumulator = 0.0;
    alpha = 0.f;
}

void ComponentNetwork::configure(const Settings &s)
{
    const bool stepChanged = s.fixedStep != settings.fixedStep;
    settings = s;
    if (settings.session.tickRate == 0) settings.session.tickRate = 30;
    if (stepChanged) { accumulator = 0.0; alpha = 0.f; }
    if (!session) random.seed(settings.session.seed);
}

void ComponentNetwork::setConditioner(const Net::ConditionerSettings &c)
{
    conditionerInitialized = true;   // lo que se fije a mano manda sobre la línea de comandos
    conditioner = c;
    if (conditionerLayer != nullptr) conditionerLayer->setSettings(c);
}

Net::NetSession::Callbacks ComponentNetwork::wrapCallbacks()
{
    // Los callbacks del usuario se llaman a través de estos: el componente se entera primero (semilla, tick inicial)
    Net::NetSession::Callbacks cb;
    cb.onConnected = [this](Net::PeerId local) {
        if (session) {
            random.seed(session->getSeed());
            if (!session->isHost()) {
                tick = session->getStartTick();   // el cliente empieza en el tick del host al aceptarlo
                accumulator = 0.0;
            }
        }
        EngineObserver::appendEvent("net", "connected as peer " + std::to_string(local));
        if (userCallbacks.onConnected) userCallbacks.onConnected(local);
    };
    cb.onDisconnected = [this](const std::string &reason) {
        if (getLockstep() != nullptr) model->stop();
        EngineObserver::appendEvent("net", "disconnected: " + reason);
        if (userCallbacks.onDisconnected) userCallbacks.onDisconnected(reason);
    };
    cb.onPeerJoined = [this](Net::PeerId p, const std::string &name) {
        if (model) model->onPeerJoined(p);
        EngineObserver::appendEvent("net", "peer " + std::to_string(p) + " joined: " + name);
        if (userCallbacks.onPeerJoined) userCallbacks.onPeerJoined(p, name);
    };
    cb.onPeerLeft = [this](Net::PeerId p, const std::string &reason) {
        if (model) model->onPeerLeft(p);
        EngineObserver::appendEvent("net", "peer " + std::to_string(p) + " left: " + reason);
        if (userCallbacks.onPeerLeft) userCallbacks.onPeerLeft(p, reason);
    };
    cb.onChat = [this](Net::PeerId from, const std::string &text) {
        if (userCallbacks.onChat) userCallbacks.onChat(from, text);
    };
    cb.onPayload = [this](Net::PeerId from, Net::Channel ch, Net::NetTick t, const std::vector<uint8_t> &data) {
        if (ch != Net::Channel::Chat && ch != Net::Channel::Control) onModelPayload(from, ch, data);
        if (userCallbacks.onPayload) userCallbacks.onPayload(from, ch, t, data);
    };
    return cb;
}

bool ComponentNetwork::startSession(bool asHost, const std::string &address, uint16_t port)
{
    if (session && session->getState() != Net::SessionState::Disconnected && session->getState() != Net::SessionState::Idle) {
        LOG_WARNING("[Net] A session is already running: call Net.leave() first");
        return false;
    }
    retireSession();
    initConditionerFromCli();

    std::unique_ptr<Net::ITransport> base;
    if (settings.loopback) base = std::make_unique<Net::LoopbackTransport>();
    else                   base = std::make_unique<Net::EnetTransport>();
    // El acondicionador va siempre: inactivo deja pasar todo tal cual, y así el panel puede activarlo en caliente
    auto layer = std::make_unique<Net::NetConditioner>(std::move(base), conditioner);
    conditionerLayer = layer.get();

    session = std::make_unique<Net::NetSession>(std::move(layer), settings.session, wrapCallbacks());
    session->setCurrentTick(tick);
    const bool ok = asHost ? session->host(port) : session->join(address, port);
    if (!ok) {
        LOG_ERROR("[Net] Could not %s", asHost ? "start hosting" : "join");
        retireSession();
    }
    return ok;
}

void ComponentNetwork::retireModel()
{
    if (model) retiredModels.push_back(std::move(model));   // puede estar en mitad de un tick: se libera en el siguiente preUpdate
}

void ComponentNetwork::retireSession()
{
    retireModel();   // el modelo apunta a la sesión
    if (!session) return;
    session->leave("closed");
    retired.push_back(std::move(session));   // puede estar en mitad de su poll(): se libera en el siguiente preUpdate
    conditionerLayer = nullptr;
}

bool ComponentNetwork::host(uint16_t port)
{
    return startSession(true, "", port);
}

bool ComponentNetwork::join(const std::string &address, uint16_t port)
{
    return startSession(false, address, port);
}

void ComponentNetwork::leave()
{
    retireSession();
}

void ComponentNetwork::reset()
{
    localCommands.clear();
    recording = false;
    record.clear();
    lockstepConfig = Net::LockstepConfig();
    entityTypes.clear();
    retireSession();
    registry.clear();
    settings = Settings();
    tick = 0;
    accumulator = 0.0;
    alpha = 0.f;
    droppedTicks = 0;
    random.seed(0);
    userCallbacks = Net::NetSession::Callbacks();
    if (onResetHook) onResetHook();
}
