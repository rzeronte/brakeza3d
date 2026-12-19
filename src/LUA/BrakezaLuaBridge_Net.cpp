/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <cmath>
#include "../../include/LUA/BrakezaLuaBridge.h"
#include <cstring>
#include <filesystem>
#include <set>
#include "../../include/Components/ComponentNetwork.h"
#include "../../include/Config.h"
#include "../../include/Net/NetSchema.h"
#include "../../include/3D/Mesh3DAnimation.h"

// Tabla global Net: red del motor desde Lua, agnóstica al género y al modelo de sincronización.
// Referencia completa con ejemplos: website/docs/6-multiplayer. Resumen:
//
// Sesión
//   Net.configure{gameId, gameVersion, name, tickRate=30, maxPeers=8, seed, fixedStep, maxTicksPerFrame=5,
//                 pingInterval=500, transport="enet"|"loopback", lag, jitter, loss}
//   Net.host(port) / Net.join(address, port) / Net.leave()  -> true si arranca
//   Net.state(), Net.isHost(), Net.isConnected(), Net.localPeer(), Net.peers(), Net.ping(peer), Net.stats(), Net.chat(text)
//   Net.onConnected / onDisconnected / onPeerJoined / onPeerLeft / onChat (fn)
// Tick fijo
//   Net.setFixedStep(bool), Net.tick(), Net.tickRate(), Net.alpha(), Net.time()
//   global onNetTick(tick, commands)
// Modelo de sincronización (misma forma de uso para los tres)
//   Net.start("lockstep" | "server" | "rollback", opciones)   -- solo el host; los clientes lo siguen solos
//   Net.onSyncStart(fn(tick, peers, model))   -- en todas las máquinas (y al reproducir un replay): reinicia la partida aquí
//   Net.model(), Net.participants(), Net.isAuthority([id]), Net.isMine(id), Net.isResimulating()
//   Net.onDesync(fn(tick, peer))
// Comandos (lo que manda cada jugador)
//   Net.defineCommand(name, {"campo:tipo", ...}), Net.send(name, {campo=valor})
// Entidades replicadas (servidor autoritativo)
//   Net.defineEntity(name, {"campo:tipo", ...}, {x=, y=, z=}), Net.spawn(name, owner, tabla) -> id, Net.despawn(id)
//   Net.entities(), Net.entityState(id), Net.bind(id, objeto [, {pose = false}]), Net.unbind(id)
//   Net.onEntityEnter(fn(id, type, owner)), Net.onEntityLeave(fn(id)), Net.onReconcile(fn(id, state, inputs))
//   Net.setView(x, y, z [, radio]) / Net.clearView()   -- cliente: centro de su relevancia (la cámara de un RTS)
//   Net.setHidden(peer, {ids})   -- servidor: entidades que ese cliente no ve (niebla de guerra) y no se le mandan
//   Net.mirror(objeto, tipo [, owner, extra]) -> id, Net.mirrorOf(objeto)   -- servidor: replica el objeto tal cual
//   Campos estándar de objeto (por nombre): x y z, fx fy fz (eje Z) ux uy uz (eje Y), scale, vis, anim aspeed aloop;
//   Net.bind los aplica en los clientes
// Eventos del servidor a los clientes (servidor autoritativo)
//   Net.defineEvent(name, {"campo:tipo", ...}), Net.event(name, {campo=valor} [, {reliable, peer, x, y, z}])
//   Net.onEvent(name, fn(datos, tick))   -- cliente: llega en el tick de pintado, junto a las entidades interpoladas
// Estado del juego (globales): onNetChecksum(tick), onNetDump(tick), onNetSave(tick), onNetLoad(tick, estado)
// Replays: Net.record(), Net.stopRecord(name), Net.playReplay(name [, speed]), Net.onReplayEnd(fn(checked, mismatches))
// Utilidades: Net.random(...), Net.seed(), Net.setConditioner{lag, jitter, loss},
//             Net.register(obj [, id]), Net.unregister(id), Net.object(id), Net.idOf(obj)
// Tipos de campo: u8 u16 u32 i32 f32 bool str q:min:max:bits (str solo en comandos)
// Parar los scripts cierra la sesión y olvida callbacks, comandos, entidades y estados guardados.

namespace {
    // En el heap y sin destruir nunca: al salir del programa el estado de Lua ya no existe y destruir estas
    // funciones haría luaL_unref sobre él
    struct LuaNetCallbacks {
        sol::protected_function onConnected, onDisconnected, onPeerJoined, onPeerLeft, onChat;
        sol::protected_function onSyncStart, onDesync, onReplayEnd;
        sol::protected_function onEntityEnter, onEntityLeave, onReconcile;
    };

    // Comandos definidos por el juego: el índice en la lista es su id en la red
    struct CommandDef {
        std::string name;
        std::vector<Net::FieldDef> fields;
    };
    std::vector<CommandDef> &Commands()
    {
        static auto *defs = new std::vector<CommandDef>();
        return *defs;
    }
    int FindCommand(const std::string &name)
    {
        const auto &defs = Commands();
        for (size_t i = 0; i < defs.size(); i++) if (defs[i].name == name) return static_cast<int>(i);
        return -1;
    }

    // Eventos del servidor: el índice en la lista es su id en la red; los manejadores van por nombre
    std::vector<CommandDef> &EventDefs()
    {
        static auto *defs = new std::vector<CommandDef>();
        return *defs;
    }
    int FindEvent(const std::string &name)
    {
        const auto &defs = EventDefs();
        for (size_t i = 0; i < defs.size(); i++) if (defs[i].name == name) return static_cast<int>(i);
        return -1;
    }
    std::map<std::string, sol::protected_function> &EventHandlers()
    {
        static auto *handlers = new std::map<std::string, sol::protected_function>();
        return *handlers;
    }

    // Rollback: estado guardado por tick y por script (lo que devolvió su onNetSave)
    std::map<Net::NetTick, std::map<ScriptLUA *, sol::object>> &SavedStates()
    {
        static auto *states = new std::map<Net::NetTick, std::map<ScriptLUA *, sol::object>>();
        return *states;
    }

    // Objetos 3D enlazados a entidades replicadas: el motor los coloca cada frame
    Net::NetEntityRegistry &Bindings()
    {
        static auto *bindings = new Net::NetEntityRegistry();
        return *bindings;
    }

    // Enlaces sin posición ni giro (Net.bind con pose = false): el juego los mueve (predicción local); el resto sí se aplica
    std::set<Net::NetId> &PoseOff()
    {
        static auto *ids = new std::set<Net::NetId>();
        return *ids;
    }

    // Tablas Lua de las entidades del servidor: el motor lee sus campos antes de cada snapshot
    std::map<Net::NetId, sol::table> &EntityTables()
    {
        static auto *tables = new std::map<Net::NetId, sol::table>();
        return *tables;
    }

    // Servidor: objetos 3D replicados tal cual (Net.mirror). El motor lee de cada objeto los campos estándar de su tipo
    // antes de cada snapshot; los demás campos salen de la tabla opcional. Se guarda el id del objeto para no confundir
    // un objeto borrado con otro que reutilice su dirección.
    struct Mirror {
        Object3D *obj = nullptr;
        unsigned int objectId = 0;
        sol::table extra;
    };
    std::map<Net::NetId, Mirror> &Mirrors()
    {
        static auto *mirrors = new std::map<Net::NetId, Mirror>();
        return *mirrors;
    }

    bool MirrorAlive(const Mirror &m)
    {
        return m.obj != nullptr && Brakeza::get()->isValidObjectPointer(m.obj) && !m.obj->isRemoved() &&
               m.obj->getId() == m.objectId;
    }

    // Campos estándar de un objeto 3D, por nombre: posición (x y z), giro (fx fy fz = eje Z, ux uy uz = eje Y),
    // escala (scale), visible (vis) y animación (anim = índice del clip, aspeed, aloop)
    struct ObjectLayout {
        int fx = -1, fy = -1, fz = -1, ux = -1, uy = -1, uz = -1;
        int hx = -1, hz = -1;
        int scale = -1, vis = -1, anim = -1, aspeed = -1, aloop = -1;
        [[nodiscard]] bool hasRotation() const { return fx >= 0 && fy >= 0 && fz >= 0 && ux >= 0 && uy >= 0 && uz >= 0; }
        [[nodiscard]] bool hasHeading() const { return hx >= 0 && hz >= 0 && !hasRotation(); }
    };
    ObjectLayout LayoutOf(const Net::EntityTypeDef &def)
    {
        ObjectLayout l;
        for (size_t i = 0; i < def.fields.size(); i++) {
            const std::string &n = def.fields[i].name;
            const int idx = static_cast<int>(i);
            if (n == "fx") l.fx = idx; else if (n == "fy") l.fy = idx; else if (n == "fz") l.fz = idx;
            else if (n == "ux") l.ux = idx; else if (n == "uy") l.uy = idx; else if (n == "uz") l.uz = idx;
            else if (n == "hx") l.hx = idx; else if (n == "hz") l.hz = idx;
            else if (n == "scale") l.scale = idx; else if (n == "vis") l.vis = idx;
            else if (n == "anim") l.anim = idx; else if (n == "aspeed") l.aspeed = idx; else if (n == "aloop") l.aloop = idx;
        }
        return l;
    }
    const ObjectLayout &CachedLayout(uint16_t type)
    {
        static auto *layouts = new std::vector<ObjectLayout>();
        static auto *names = new std::vector<std::string>();
        const auto &types = Components::get()->Network()->getEntityTypes();
        if (layouts->size() != types.size()) { layouts->clear(); names->clear(); }
        if (layouts->empty()) {
            for (const auto &t : types) { layouts->push_back(LayoutOf(t)); names->push_back(t.name); }
        }
        return (*layouts)[type];
    }

    // Lee los campos estándar del objeto (los que su tipo tenga) en `values` (valores de red sin cuantizar)
    void ReadObjectFields(Object3D *obj, const Net::EntityTypeDef &def, const ObjectLayout &l, std::vector<double> &values)
    {
        const Vertex3D p = obj->getPosition();
        if (def.posX >= 0) values[def.posX] = p.x;
        if (def.posY >= 0) values[def.posY] = p.y;
        if (def.posZ >= 0) values[def.posZ] = p.z;
        if (l.hasRotation()) {
            const M3 r = obj->getRotation();
            const Vertex3D z = r.Z(), y = r.Y();
            values[l.fx] = z.x; values[l.fy] = z.y; values[l.fz] = z.z;
            values[l.ux] = y.x; values[l.uy] = y.y; values[l.uz] = y.z;
        } else if (l.hasHeading()) {
            // Rumbo: el eje Z del objeto en el plano del suelo (objetos que solo giran sobre la vertical)
            const Vertex3D z = obj->getRotation().Z();
            const double len = std::sqrt(static_cast<double>(z.x) * z.x + static_cast<double>(z.z) * z.z);
            values[l.hx] = len > 1e-6 ? z.x / len : 0.0;
            values[l.hz] = len > 1e-6 ? z.z / len : 1.0;
        }
        if (l.scale >= 0) values[l.scale] = obj->getScale();
        if (l.vis >= 0) values[l.vis] = obj->isEnabled() ? 1.0 : 0.0;
        if (auto *anim = dynamic_cast<Mesh3DAnimation *>(obj)) {
            if (l.anim >= 0) values[l.anim] = anim->getIndexCurrentAnimation();
            if (l.aspeed >= 0) values[l.aspeed] = anim->getAnimationSpeed();
            if (l.aloop >= 0) values[l.aloop] = anim->isLoop() ? 1.0 : 0.0;
        }
    }

    // Cliente: aplica al objeto los campos estándar de su tipo (además de la posición, que ya pone Net.bind)
    void ApplyObjectFields(Object3D *obj, const ObjectLayout &l, const std::vector<double> &values, bool pose = true)
    {
        if (!pose) {
            // sin giro: lo pone el juego
        } else if (l.hasRotation()) {
            Vertex3D z(static_cast<float>(values[l.fx]), static_cast<float>(values[l.fy]), static_cast<float>(values[l.fz]));
            Vertex3D y(static_cast<float>(values[l.ux]), static_cast<float>(values[l.uy]), static_cast<float>(values[l.uz]));
            if (z.getModule() > 1e-4f && y.getModule() > 1e-4f) {
                z = z.getNormalize();
                y = (y - z.getScaled(y * z)).getNormalize();   // ortogonal al eje Z (la interpolación lineal lo tuerce)
                const Vertex3D x = y % z;               // base a derechas: X = Y x Z
                M3 r;
                r.setX(x.x, x.y, x.z);
                r.setY(y.x, y.y, y.z);
                r.setZ(z.x, z.y, z.z);
                obj->setRotation(r);
            }
        } else if (l.hasHeading()) {
            const double hx = values[l.hx], hz = values[l.hz];
            const double len = std::sqrt(hx * hx + hz * hz);
            if (len > 1e-4) {
                const Vertex3D z(static_cast<float>(hx / len), 0.0f, static_cast<float>(hz / len));
                const Vertex3D y(0.0f, 1.0f, 0.0f);
                const Vertex3D x = y % z;
                M3 r;
                r.setX(x.x, x.y, x.z);
                r.setY(y.x, y.y, y.z);
                r.setZ(z.x, z.y, z.z);
                obj->setRotation(r);
            }
        }
        if (l.scale >= 0 && values[l.scale] > 0.0) obj->setScale(static_cast<float>(values[l.scale]));
        if (l.vis >= 0) {
            const bool on = values[l.vis] >= 0.5;
            if (obj->isEnabled() != on) obj->setEnabled(on);
        }
        if (auto *anim = dynamic_cast<Mesh3DAnimation *>(obj)) {
            if (l.anim >= 0) {
                const int clip = static_cast<int>(values[l.anim] + 0.5);
                if (clip >= 0 && clip < anim->getNumAnimations() && clip != anim->getIndexCurrentAnimation()) anim->setIndexCurrentAnimation(clip);
            }
            if (l.aspeed >= 0) anim->setAnimationSpeed(static_cast<float>(values[l.aspeed]));
            if (l.aloop >= 0) anim->setLoop(values[l.aloop] >= 0.5);
        }
    }

    double NumberOf(const sol::object &v)
    {
        if (v.get_type() == sol::type::number) return v.as<double>();
        if (v.get_type() == sol::type::boolean) return v.as<bool>() ? 1.0 : 0.0;
        return 0.0;
    }

    void EncodeField(Net::NetWriter &w, const Net::FieldDef &f, const sol::object &v)
    {
        if (f.type == Net::FieldType::Str) {
            w.writeString(v.get_type() == sol::type::string ? v.as<std::string>() : std::string());
            return;
        }
        Net::WriteWire(w, f, f.toWire(NumberOf(v)));
    }

    void SetLuaField(sol::table &out, const Net::FieldDef &f, double value)
    {
        if (f.type == Net::FieldType::Bool) out[f.name] = value != 0.0;
        else out[f.name] = value;
    }

    void DecodeField(Net::NetReader &r, const Net::FieldDef &f, sol::table &out)
    {
        if (f.type == Net::FieldType::Str) { out[f.name] = r.readString(); return; }
        SetLuaField(out, f, f.fromWire(Net::ReadWire(r, f)));
    }

    // Añade a `out` (desde out[n]) los comandos de un bundle como {peer, name, campos...}
    void AppendBundle(sol::state_view lua, Net::PeerId peer, const std::vector<uint8_t> &bundle, sol::table &out, int &n)
    {
        std::vector<std::vector<uint8_t>> cmds;
        if (!Net::DecodeBundle(bundle, cmds)) return;
        for (const auto &bytes : cmds) {
            Net::NetReader r(bytes.data(), bytes.size());
            const uint32_t id = r.readVarU32();
            if (r.hasOverflow() || id >= Commands().size()) continue;
            const CommandDef &def = Commands()[id];
            sol::table row = lua.create_table();
            row["peer"] = static_cast<int>(peer);
            row["name"] = def.name;
            for (const auto &f : def.fields) DecodeField(r, f, row);
            if (r.hasOverflow()) continue;
            out[n++] = row;
        }
    }

    sol::table ValuesToTable(sol::state_view lua, uint16_t type, const std::vector<uint32_t> &values)
    {
        sol::table t = lua.create_table();
        const auto &types = Components::get()->Network()->getEntityTypes();
        if (type >= types.size()) return t;
        const auto &fields = types[type].fields;
        for (size_t f = 0; f < fields.size() && f < values.size(); f++) SetLuaField(t, fields[f], fields[f].fromWire(values[f]));
        t["type"] = types[type].name;
        return t;
    }

    // Recorre los scripts globales (proyecto y escena) que definen `fnName`; para en cuanto uno falla
    template <class Fn>
    void ForEachGlobalFunction(const char *fnName, Fn &&fn)
    {
        auto *scripting = Components::get()->Scripting();
        auto runAll = [&](std::vector<ScriptLUA *> &scripts) -> bool {
            for (auto *script : scripts) {
                if (!scripting->isExecuting()) return false;
                if (script == nullptr || script->isPaused()) continue;
                sol::environment &env = script->getGlobalEnvironment();
                if (!env.valid()) continue;
                sol::object f = env[fnName];
                if (f.get_type() != sol::type::function) continue;
                if (!fn(f.as<sol::protected_function>(), script)) return false;
            }
            return true;
        };
        if (!runAll(scripting->getProjectScripts())) return;
        runAll(scripting->getSceneScripts());
    }

    bool CheckResult(const sol::protected_function_result &result, const char *fnName, ScriptLUA *script)
    {
        if (result.valid()) return true;
        sol::error err = result;
        LOG_ERROR("[Net] %s in '%s': %s", fnName, script->getName().c_str(), err.what());
        Components::get()->Scripting()->StopLUAScripts();
        return false;
    }

    void FnvMix(uint64_t &h, const void *data, size_t size)
    {
        const auto *p = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i < size; i++) { h ^= p[i]; h *= 1099511628211ull; }
    }

    std::string ResolveNetPath(const std::string &name)
    {
        const bool bare = name.find('/') == std::string::npos && name.find('\\') == std::string::npos;
        std::string path = bare ? Config::get()->NET_LOGS_FOLDER + name : Config::get()->ROOT_FOLDER + name;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        return path;
    }

    LuaNetCallbacks &Callbacks()
    {
        static auto *cbs = new LuaNetCallbacks();
        return *cbs;
    }

    template <class... Args>
    void CallLua(sol::protected_function &fn, const char *name, Args &&... args)
    {
        if (!fn.valid()) return;
        auto result = fn(std::forward<Args>(args)...);
        if (!result.valid()) {
            sol::error err = result;
            LOG_ERROR("[Net] Lua %s: %s", name, err.what());
            Components::get()->Scripting()->StopLUAScripts();
        }
    }

    ComponentNetwork *NetComponent() { return Components::get()->Network(); }

    const char *ModelName(Net::SyncModelKind k)
    {
        switch (k) {
            case Net::SyncModelKind::Lockstep:   return "lockstep";
            case Net::SyncModelKind::ServerAuth: return "server";
            case Net::SyncModelKind::Rollback:   return "rollback";
            default:                             return "none";
        }
    }

    // Sin mirar si los scripts ya corren: Net.start se puede llamar desde onStart, antes de que lo hagan
    bool HasGlobalFunction(const char *name)
    {
        auto *scripting = Components::get()->Scripting();
        for (auto *list : { &scripting->getProjectScripts(), &scripting->getSceneScripts() }) {
            for (auto *script : *list) {
                if (script == nullptr) continue;
                sol::environment &env = script->getGlobalEnvironment();
                if (env.valid() && env[name].get_type() == sol::type::function) return true;
            }
        }
        return false;
    }

    sol::protected_function AsFunction(const sol::object &o)
    {
        return o.get_type() == sol::type::function ? o.as<sol::protected_function>() : sol::protected_function();
    }

    void InstallCallbacks()
    {
        Net::NetSession::Callbacks cb;
        cb.onConnected    = [](Net::PeerId p)                          { CallLua(Callbacks().onConnected, "onConnected", static_cast<int>(p)); };
        cb.onDisconnected = [](const std::string &reason)              { CallLua(Callbacks().onDisconnected, "onDisconnected", reason); };
        cb.onPeerJoined   = [](Net::PeerId p, const std::string &name) { CallLua(Callbacks().onPeerJoined, "onPeerJoined", static_cast<int>(p), name); };
        cb.onPeerLeft     = [](Net::PeerId p, const std::string &why)  { CallLua(Callbacks().onPeerLeft, "onPeerLeft", static_cast<int>(p), why); };
        cb.onChat         = [](Net::PeerId p, const std::string &text) { CallLua(Callbacks().onChat, "onChat", static_cast<int>(p), text); };
        NetComponent()->setCallbacks(cb);
    }

    void InstallSimulationHooks()
    {
        ComponentNetwork::SimulationHooks h;
        h.simulate = [](Net::NetTick tick, const Net::NetCommandSet &set) {
            auto &lua = Components::get()->Scripting()->getLua();
            sol::table commands = lua.create_table();
            int n = 1;
            for (const auto &c : set) AppendBundle(lua, c.peer, c.bundle, commands, n);
            ForEachGlobalFunction("onNetTick", [&](const sol::protected_function &f, ScriptLUA *script) {
                return CheckResult(f(tick, commands), "onNetTick", script);
            });
        };
        h.checksum = [](Net::NetTick tick, uint64_t &out) -> bool {
            uint64_t hash = 1469598103934665603ull;
            bool any = false;
            ForEachGlobalFunction("onNetChecksum", [&](const sol::protected_function &f, ScriptLUA *script) {
                auto result = f(tick);
                if (!CheckResult(result, "onNetChecksum", script)) return false;
                any = true;
                sol::object v = result.get<sol::object>();
                if (v.get_type() == sol::type::number) {
                    const double d = v.as<double>();
                    FnvMix(hash, &d, sizeof(d));
                } else if (v.get_type() == sol::type::string) {
                    const std::string str = v.as<std::string>();
                    FnvMix(hash, str.data(), str.size());
                }
                return true;
            });
            out = hash;
            return any;
        };
        h.dump = [](Net::NetTick tick) -> std::string {
            std::string text;
            ForEachGlobalFunction("onNetDump", [&](const sol::protected_function &f, ScriptLUA *script) {
                auto result = f(tick);
                if (!CheckResult(result, "onNetDump", script)) return false;
                sol::object v = result.get<sol::object>();
                if (v.get_type() == sol::type::string) text += v.as<std::string>();
                return true;
            });
            return text;
        };
        h.onSyncStart = [](Net::NetTick tick, const std::vector<Net::PeerId> &peers) {
            auto &lua = Components::get()->Scripting()->getLua();
            sol::table list = lua.create_table();
            for (size_t i = 0; i < peers.size(); i++) list[i + 1] = static_cast<int>(peers[i]);
            auto *m = NetComponent()->getModel();
            const std::string model = m == nullptr ? "none" : NetComponent()->getReplayModel() ? "replay" : ModelName(m->kind());
            CallLua(Callbacks().onSyncStart, "onSyncStart", tick, list, model);
        };
        h.saveState = [](Net::NetTick tick) -> bool {
            auto &slot = SavedStates()[tick];
            slot.clear();
            bool any = false;
            ForEachGlobalFunction("onNetSave", [&](const sol::protected_function &f, ScriptLUA *script) {
                auto result = f(tick);
                if (!CheckResult(result, "onNetSave", script)) return false;
                slot[script] = result.get<sol::object>();
                any = true;
                return true;
            });
            return any;
        };
        h.loadState = [](Net::NetTick tick) -> bool {
            auto it = SavedStates().find(tick);
            if (it == SavedStates().end()) return false;
            ForEachGlobalFunction("onNetLoad", [&](const sol::protected_function &f, ScriptLUA *script) {
                auto st = it->second.find(script);
                return CheckResult(f(tick, st != it->second.end() ? st->second : sol::object()), "onNetLoad", script);
            });
            return true;
        };
        h.forgetStates = [](Net::NetTick before) {
            auto &states = SavedStates();
            while (!states.empty() && states.begin()->first < before) states.erase(states.begin());
        };
        h.afterTicks = [] {
            auto &bindings = Bindings();
            if (bindings.size() == 0) return;
            auto *sa = NetComponent()->getServerAuth();
            if (sa == nullptr) return;
            const auto &types = NetComponent()->getEntityTypes();
            std::vector<double> values;
            for (Net::NetId id : bindings.ids()) {
                Object3D *obj = bindings.get(id);
                if (obj == nullptr) continue;
                uint16_t type = 0;
                if (sa->isServerSide()) {
                    auto it = sa->getEntities().find(id);
                    if (it == sa->getEntities().end()) continue;
                    type = it->second.type;
                    const auto &fields = types[type].fields;
                    values.resize(fields.size());
                    // El servidor pinta el estado actual de la tabla (aún sin cuantizar)
                    auto tit = EntityTables().find(id);
                    for (size_t f = 0; f < fields.size(); f++) {
                        values[f] = tit != EntityTables().end() ? NumberOf(tit->second[fields[f].name].get<sol::object>())
                                                                : fields[f].fromWire(it->second.values[f]);
                    }
                } else {
                    Net::PeerId owner = Net::kInvalidPeer;
                    if (!sa->sample(id, values, type, owner)) continue;
                }
                const auto &def = types[type];
                const bool pose = PoseOff().count(id) == 0;
                if (pose && (def.posX >= 0 || def.posY >= 0 || def.posZ >= 0)) {
                    const Vertex3D cur = obj->getPosition();
                    obj->setPosition(Vertex3D(def.posX >= 0 ? static_cast<float>(values[def.posX]) : cur.x,
                                              def.posY >= 0 ? static_cast<float>(values[def.posY]) : cur.y,
                                              def.posZ >= 0 ? static_cast<float>(values[def.posZ]) : cur.z));
                }
                // Giro, escala, visibilidad y animación (si el tipo tiene esos campos estándar). En el servidor, un
                // objeto enlazado que además es el replicado (Net.mirror) ya los tiene: no se tocan.
                if (!sa->isServerSide()) ApplyObjectFields(obj, CachedLayout(type), values, pose);
            }
        };
        h.onDesync = [](Net::NetTick tick, Net::PeerId peer) {
            CallLua(Callbacks().onDesync, "onDesync", tick, static_cast<int>(peer));
        };
        h.onReplayEnd = [](uint32_t checked, uint32_t mismatches) {
            CallLua(Callbacks().onReplayEnd, "onReplayEnd", checked, mismatches);
        };
        h.serverAuth.gatherStates = [] {
            auto *sa = NetComponent()->getServerAuth();
            if (sa == nullptr) return;
            const auto &types = NetComponent()->getEntityTypes();
            std::vector<uint32_t> values;
            for (auto &[id, table] : EntityTables()) {
                auto eit = sa->getEntities().find(id);
                if (eit == sa->getEntities().end() || !table.valid()) continue;
                const auto &fields = types[eit->second.type].fields;
                values.resize(fields.size());
                for (size_t f = 0; f < fields.size(); f++) values[f] = fields[f].toWire(NumberOf(table[fields[f].name].get<sol::object>()));
                sa->setValues(id, values);
            }
            // Objetos replicados: los campos estándar salen del objeto; el resto, de su tabla (si tiene). Un objeto
            // borrado da de baja su entidad.
            std::vector<double> raw;
            auto &mirrors = Mirrors();
            for (auto it = mirrors.begin(); it != mirrors.end(); ) {
                const Net::NetId id = it->first;
                auto eit = sa->getEntities().find(id);
                if (eit == sa->getEntities().end()) { it = mirrors.erase(it); continue; }
                if (!MirrorAlive(it->second)) {
                    sa->despawn(id);
                    it = mirrors.erase(it);
                    continue;
                }
                const auto &def = types[eit->second.type];
                const auto &fields = def.fields;
                raw.resize(fields.size());
                for (size_t f = 0; f < fields.size(); f++) raw[f] = fields[f].fromWire(eit->second.values[f]);
                const sol::table &extra = it->second.extra;
                if (extra.valid()) {
                    for (size_t f = 0; f < fields.size(); f++) {
                        sol::object v = extra[fields[f].name];
                        if (v.valid() && v.get_type() != sol::type::lua_nil) raw[f] = NumberOf(v);
                    }
                }
                ReadObjectFields(it->second.obj, def, CachedLayout(eit->second.type), raw);
                values.resize(fields.size());
                for (size_t f = 0; f < fields.size(); f++) values[f] = fields[f].toWire(raw[f]);
                sa->setValues(id, values);
                ++it;
            }
        };
        h.serverAuth.onEntityEnter = [](Net::NetId id, uint16_t type, Net::PeerId owner) {
            const auto &types = NetComponent()->getEntityTypes();
            const std::string name = type < types.size() ? types[type].name : std::string("?");
            CallLua(Callbacks().onEntityEnter, "onEntityEnter", static_cast<double>(id), name,
                    owner == Net::kInvalidPeer ? -1 : static_cast<int>(owner));
        };
        h.serverAuth.onEntityLeave = [](Net::NetId id) {
            CallLua(Callbacks().onEntityLeave, "onEntityLeave", static_cast<double>(id));
        };
        h.serverAuth.onReconcile = [](Net::NetId id, const std::vector<uint32_t> &values,
                                      const std::vector<std::pair<uint32_t, std::vector<uint8_t>>> &pending) {
            if (!Callbacks().onReconcile.valid()) return;
            auto *sa = NetComponent()->getServerAuth();
            if (sa == nullptr) return;
            sol::state_view lua = Components::get()->Scripting()->getLua();
            std::vector<double> unused;
            uint16_t type = 0;
            Net::PeerId owner = 0;
            if (!sa->sample(id, unused, type, owner)) return;
            sol::table state = ValuesToTable(lua, type, values);
            sol::table inputs = lua.create_table();
            const Net::PeerId local = NetComponent()->getSession() ? NetComponent()->getSession()->getLocalPeer() : 0;
            int i = 1;
            for (const auto &[seq, bundle] : pending) {
                sol::table row = lua.create_table();
                row["seq"] = static_cast<double>(seq);
                sol::table cmds = lua.create_table();
                int n = 1;
                AppendBundle(lua, local, bundle, cmds, n);
                row["commands"] = cmds;
                inputs[i++] = row;
            }
            CallLua(Callbacks().onReconcile, "onReconcile", static_cast<double>(id), state, inputs);
        };
        h.serverAuth.onEvent = [](Net::NetTick tick, const std::vector<uint8_t> &payload) {
            Net::NetReader r(payload.data(), payload.size());
            const uint32_t id = r.readVarU32();
            if (r.hasOverflow() || id >= EventDefs().size()) return;
            const CommandDef &def = EventDefs()[id];
            auto hit = EventHandlers().find(def.name);
            if (hit == EventHandlers().end() || !hit->second.valid()) return;
            sol::state_view lua = Components::get()->Scripting()->getLua();
            sol::table data = lua.create_table();
            for (const auto &f : def.fields) DecodeField(r, f, data);
            if (r.hasOverflow()) return;
            data["name"] = def.name;
            CallLua(hit->second, "onEvent", data, tick);
        };
        NetComponent()->setSimulationHooks(h);
    }

    template <class T>
    T Field(const sol::table &t, const char *key, T def)
    {
        sol::optional<T> v = t[key];
        return v ? *v : def;
    }
}

void LUAIntegrationNet(sol::state &lua)
{
    sol::table net = lua.create_named_table("Net");

    InstallSimulationHooks();
    NetComponent()->setOnReset([] {
        Commands().clear();
        EventDefs().clear();
        EventHandlers().clear();
        EntityTables().clear();
        Mirrors().clear();
        SavedStates().clear();
        Bindings().clear();
        PoseOff().clear();
        auto &c = Callbacks();
        c.onSyncStart = sol::protected_function();
        c.onDesync = sol::protected_function();
        c.onReplayEnd = sol::protected_function();
        c.onEntityEnter = sol::protected_function();
        c.onEntityLeave = sol::protected_function();
        c.onReconcile = sol::protected_function();
        c.onConnected = sol::protected_function();
        c.onDisconnected = sol::protected_function();
        c.onPeerJoined = sol::protected_function();
        c.onPeerLeft = sol::protected_function();
        c.onChat = sol::protected_function();
    });

    net.set_function("configure", [](const sol::table &t) {
        auto *nc = NetComponent();
        ComponentNetwork::Settings s = nc->getSettings();
        s.session.gameId         = Field<std::string>(t, "gameId", s.session.gameId);
        s.session.gameVersion    = Field<std::string>(t, "gameVersion", s.session.gameVersion);
        s.session.playerName     = Field<std::string>(t, "name", s.session.playerName);
        s.session.tickRate       = static_cast<uint16_t>(std::clamp(Field<int>(t, "tickRate", s.session.tickRate), 1, 1000));
        s.session.maxPeers       = static_cast<uint16_t>(std::clamp(Field<int>(t, "maxPeers", s.session.maxPeers), 1, 4000));
        s.session.seed           = static_cast<uint64_t>(Field<double>(t, "seed", static_cast<double>(s.session.seed)));
        s.session.pingIntervalMs = static_cast<uint32_t>(std::clamp(Field<int>(t, "pingInterval", static_cast<int>(s.session.pingIntervalMs)), 50, 60000));
        s.fixedStep              = Field<bool>(t, "fixedStep", s.fixedStep);
        s.maxTicksPerFrame       = std::clamp(Field<int>(t, "maxTicksPerFrame", s.maxTicksPerFrame), 1, 100);
        const std::string transport = Field<std::string>(t, "transport", s.loopback ? "loopback" : "enet");
        s.loopback = transport == "loopback";
        nc->configure(s);

        if (t["lag"].valid() || t["jitter"].valid() || t["loss"].valid()) {
            Net::ConditionerSettings c = nc->getConditioner();
            c.lagMs    = std::max(0.f, Field<float>(t, "lag", c.lagMs));
            c.jitterMs = std::max(0.f, Field<float>(t, "jitter", c.jitterMs));
            c.lossPct  = std::clamp(Field<float>(t, "loss", c.lossPct), 0.f, 100.f);
            nc->setConditioner(c);
        }
    });

    net.set_function("host", [](int port) -> bool {
        if (port <= 0 || port > 65535) return false;
        InstallCallbacks();
        return NetComponent()->host(static_cast<uint16_t>(port));
    });
    net.set_function("join", [](const std::string &address, int port) -> bool {
        if (port <= 0 || port > 65535) return false;
        InstallCallbacks();
        return NetComponent()->join(address, static_cast<uint16_t>(port));
    });
    net.set_function("leave", [] { NetComponent()->leave(); });

    net.set_function("onConnected",    [](const sol::object &f) { Callbacks().onConnected = AsFunction(f); });
    net.set_function("onDisconnected", [](const sol::object &f) { Callbacks().onDisconnected = AsFunction(f); });
    net.set_function("onPeerJoined",   [](const sol::object &f) { Callbacks().onPeerJoined = AsFunction(f); });
    net.set_function("onPeerLeft",     [](const sol::object &f) { Callbacks().onPeerLeft = AsFunction(f); });
    net.set_function("onChat",         [](const sol::object &f) { Callbacks().onChat = AsFunction(f); });

    net.set_function("state", []() -> std::string {
        auto *s = NetComponent()->getSession();
        return s ? Net::SessionStateName(s->getState()) : "idle";
    });
    net.set_function("isHost", []() -> bool {
        auto *s = NetComponent()->getSession();
        return s != nullptr && s->isHost();
    });
    net.set_function("isConnected", []() -> bool {
        auto *s = NetComponent()->getSession();
        return s != nullptr && s->isActive();
    });
    net.set_function("localPeer", []() -> int {
        auto *s = NetComponent()->getSession();
        return s != nullptr && s->getLocalPeer() != Net::kInvalidPeer ? s->getLocalPeer() : -1;
    });
    net.set_function("peers", [](sol::this_state st) -> sol::table {
        sol::state_view lua(st);
        sol::table out = lua.create_table();
        auto *s = NetComponent()->getSession();
        if (s == nullptr) return out;
        int i = 1;
        for (const auto &[id, p] : s->getPeers()) {
            sol::table row = lua.create_table();
            row["id"] = static_cast<int>(id);
            row["name"] = p.name;
            row["ping"] = s->getPingMs(id);
            row["isLocal"] = p.local;
            out[i++] = row;
        }
        return out;
    });
    net.set_function("ping", [](int peer) -> float {
        auto *s = NetComponent()->getSession();
        return s != nullptr && peer >= 0 && peer < Net::kInvalidPeer ? s->getPingMs(static_cast<Net::PeerId>(peer)) : -1.f;
    });
    net.set_function("stats", [](sol::this_state st) -> sol::table {
        sol::state_view lua(st);
        auto *nc = NetComponent();
        auto *s = nc->getSession();
        sol::table out = lua.create_table();
        out["state"] = s ? Net::SessionStateName(s->getState()) : "idle";
        out["tick"] = nc->getTick();
        out["tickRate"] = nc->getTickRate();
        out["alpha"] = nc->getAlpha();
        out["dropped"] = static_cast<double>(nc->getDroppedTicks());
        out["peers"] = s ? static_cast<int>(s->getPeers().size()) : 0;
        // ping: al host si es cliente; el mayor de los clientes si es host
        float ping = -1.f;
        if (s != nullptr) {
            for (const auto &[id, p] : s->getPeers()) if (!p.local) ping = std::max(ping, s->getPingMs(id));
        }
        out["ping"] = ping;
        out["loss"] = s ? s->getStats().transportLoss : 0.f;
        out["invalid"] = s ? static_cast<double>(s->getStats().invalidPackets) : 0.0;
        sol::table cond = lua.create_table();
        cond["lag"] = nc->getConditioner().lagMs;
        cond["jitter"] = nc->getConditioner().jitterMs;
        cond["loss"] = nc->getConditioner().lossPct;
        if (const auto *layer = nc->getConditionerLayer()) {
            cond["dropped"] = static_cast<double>(layer->getStats().dropped);
            cond["retransmitted"] = static_cast<double>(layer->getStats().retransmitted);
        }
        out["conditioner"] = cond;
        sol::table channels = lua.create_table();
        for (int c = 0; c < Net::kChannelCount; c++) {
            sol::table row = lua.create_table();
            row["name"] = Net::ChannelName(c);
            if (s != nullptr) {
                const auto &cs = s->getStats().channels[c];
                row["kbpsIn"] = cs.kbpsIn;
                row["kbpsOut"] = cs.kbpsOut;
                row["bytesIn"] = static_cast<double>(cs.bytesIn);
                row["bytesOut"] = static_cast<double>(cs.bytesOut);
                row["packetsIn"] = static_cast<double>(cs.packetsIn);
                row["packetsOut"] = static_cast<double>(cs.packetsOut);
            }
            channels[c + 1] = row;
        }
        out["channels"] = channels;

        // Modelo de sincronización: campos comunes y los propios de cada uno
        sol::table sync = lua.create_table();
        auto *m = nc->getModel();
        sync["model"] = nc->getReplayModel() ? "replay" : (m ? ModelName(m->kind()) : "none");
        sync["status"] = m ? m->status() : std::string();
        sync["running"] = m != nullptr && m->isRunning();
        sync["recording"] = nc->isRecording();
        if (auto *ls = nc->getLockstep()) {
            sync["desynced"] = ls->isDesynced();
            sync["stalls"] = static_cast<double>(ls->getStalls());
            sync["verified"] = static_cast<double>(ls->getVerified());
            sync["inputDelay"] = ls->getConfig().inputDelay;
        }
        if (auto *rb = nc->getRollback()) {
            const auto &rs = rb->getStats();
            sync["desynced"] = rb->isDesynced();
            sync["stalls"] = static_cast<double>(rs.stalls);
            sync["verified"] = static_cast<double>(rs.verified);
            sync["inputDelay"] = rb->getConfig().inputDelay;
            sync["rollbacks"] = static_cast<double>(rs.rollbacks);
            sync["resimulated"] = static_cast<double>(rs.resimulatedTicks);
            sync["maxDepth"] = rs.maxDepth;
            sync["mispredictions"] = static_cast<double>(rs.mispredictions);
            sync["confirmedTick"] = rb->getConfirmedTick();
        }
        if (auto *sa = nc->getServerAuth()) {
            const auto &st = sa->getStats();
            const uint64_t n = sa->isServerSide() ? st.snapshotsSent : st.snapshotsReceived;
            sync["isServer"] = sa->isServerSide();
            sync["snapshots"] = static_cast<double>(n);
            sync["avgSnapshotBytes"] = static_cast<double>(n > 0 ? st.snapshotBytes / n : 0);
            sync["lastSnapshotBytes"] = st.lastSnapshotBytes;
            sync["lastSnapshotParts"] = st.lastSnapshotParts;
            sync["parts"] = static_cast<double>(sa->isServerSide() ? st.partsSent : st.partsReceived);
            sync["completeSnapshots"] = static_cast<double>(st.snapshotsComplete);
            sync["maxGapMs"] = st.maxGapMs;
            sync["sinceSnapshotMs"] = sa->msSinceLastPart();
            sync["deferred"] = static_cast<double>(st.entitiesDeferred);
            sync["fullResends"] = static_cast<double>(st.fullResends);
            sync["leaves"] = static_cast<double>(st.leaves);
            sync["events"] = static_cast<double>(sa->isServerSide() ? st.eventsSent : st.eventsReceived);
            sync["relevantEntities"] = st.lastSnapshotEntities;
            sync["reconciles"] = static_cast<double>(st.reconciles);
            sync["inputsLost"] = static_cast<double>(st.inputsLost);
            sync["inputsMerged"] = static_cast<double>(st.inputsMerged);
            sync["inputQueue"] = static_cast<double>(st.inputQueue);
            sync["inputGaps"] = static_cast<double>(st.inputGaps);
            sync["droppedSnapshots"] = static_cast<double>(st.snapshotsDropped);
        }
        if (auto *rm = nc->getReplayModel()) {
            sync["checked"] = rm->getChecked();
            sync["mismatches"] = rm->getMismatches();
        }
        out["sync"] = sync;
        return out;
    });

    net.set_function("tick", []() -> double { return NetComponent()->getTick(); });
    net.set_function("alpha", []() -> float { return NetComponent()->getAlpha(); });
    net.set_function("tickRate", []() -> int { return NetComponent()->getTickRate(); });
    net.set_function("setFixedStep", [](bool enabled) { NetComponent()->setFixedStep(enabled); });
    net.set_function("time", []() -> double {
        auto *s = NetComponent()->getSession();
        const int64_t us = s != nullptr ? s->getClock().nowUs() : Net::NetClock::localUs();
        return static_cast<double>(us) / 1000000.0;
    });
    net.set_function("chat", [](const std::string &text) {
        if (auto *s = NetComponent()->getSession()) s->sendChat(text);
    });

    // Misma forma que math.random
    net.set_function("random", [](sol::variadic_args va) -> double {
        auto &rng = NetComponent()->getRandom();
        if (va.size() == 0) return rng.nextDouble();
        if (va.size() == 1) return static_cast<double>(rng.range(1, static_cast<int64_t>(va[0].as<double>())));
        return static_cast<double>(rng.range(static_cast<int64_t>(va[0].as<double>()), static_cast<int64_t>(va[1].as<double>())));
    });
    net.set_function("seed", []() -> double { return static_cast<double>(NetComponent()->getRandom().getSeed()); });

    net.set_function("setConditioner", [](const sol::table &t) {
        auto *nc = NetComponent();
        Net::ConditionerSettings c = nc->getConditioner();
        c.lagMs    = std::max(0.f, Field<float>(t, "lag", c.lagMs));
        c.jitterMs = std::max(0.f, Field<float>(t, "jitter", c.jitterMs));
        c.lossPct  = std::clamp(Field<float>(t, "loss", c.lossPct), 0.f, 100.f);
        nc->setConditioner(c);
    });

    net.set_function("register", [](Object3D *obj, sol::optional<double> wanted) -> double {
        const Net::NetId want = wanted ? static_cast<Net::NetId>(*wanted) : Net::kInvalidNetId;
        return NetComponent()->getRegistry().add(obj, want);
    });
    net.set_function("unregister", [](double id) { NetComponent()->getRegistry().remove(static_cast<Net::NetId>(id)); });
    net.set_function("object", [](double id) -> Object3D * { return NetComponent()->getRegistry().get(static_cast<Net::NetId>(id)); });
    net.set_function("idOf", [](Object3D *obj) -> double { return NetComponent()->getRegistry().idOf(obj); });

    net.set_function("defineCommand", [](const std::string &name, const sol::table &fields) -> bool {
        if (name.empty()) return false;
        CommandDef def;
        def.name = name;
        for (size_t i = 1; i <= fields.size(); i++) {
            sol::optional<std::string> spec = fields[i];
            Net::FieldDef f;
            if (!spec || !Net::ParseFieldSpec(*spec, f)) {
                LOG_ERROR("[Net] defineCommand '%s': invalid field #%zu (use \"name:type\", types u8 u16 u32 i32 f32 bool str q:min:max:bits)", name.c_str(), i);
                return false;
            }
            if (f.name == "name" || f.name == "peer") {   // onNetTick los pone en cada comando y pisarían el campo
                LOG_ERROR("[Net] defineCommand '%s': field name '%s' is reserved (name, peer)", name.c_str(), f.name.c_str());
                return false;
            }
            def.fields.push_back(f);
        }
        const int existing = FindCommand(name);
        if (existing >= 0) Commands()[existing] = def;   // redefinir mantiene el id
        else Commands().push_back(def);
        return true;
    });
    net.set_function("send", [](const std::string &name, sol::optional<sol::table> args) -> bool {
        const int id = FindCommand(name);
        if (id < 0) {
            LOG_ERROR("[Net] send: unknown command '%s' (Net.defineCommand first)", name.c_str());
            return false;
        }
        Net::NetWriter w;
        w.writeVarU32(static_cast<uint32_t>(id));
        for (const auto &f : Commands()[id].fields) EncodeField(w, f, args ? (*args)[f.name].get<sol::object>() : sol::object());
        NetComponent()->submitCommand(w.finish());
        return true;
    });

    // ---- Modelo de sincronización: una sola entrada para los tres
    net.set_function("start", [](const std::string &model, sol::optional<sol::table> opts) -> bool {
        auto *nc = NetComponent();
        if (nc->getSession() == nullptr || !nc->getSession()->isHost()) {
            LOG_ERROR("[Net] Net.start('%s'): only the host starts the sync model (Net.host first; clients follow it)", model.c_str());
            return false;
        }
        const sol::table t = opts ? *opts : Components::get()->Scripting()->getLua().create_table();
        if (!HasGlobalFunction("onNetTick")) {
            LOG_ERROR("[Net] Net.start('%s'): the game has no global onNetTick(tick, commands): nothing would be simulated", model.c_str());
            return false;
        }
        if (model == "lockstep") {
            Net::LockstepConfig cfg;
            cfg.inputDelay = static_cast<uint16_t>(std::clamp(Field<int>(t, "inputDelay", cfg.inputDelay), 1, 120));
            cfg.checksumInterval = static_cast<uint16_t>(std::clamp(Field<int>(t, "checksumInterval", cfg.checksumInterval), 0, 6000));
            if (cfg.checksumInterval > 0 && !HasGlobalFunction("onNetChecksum")) {
                LOG_WARNING("[Net] Net.start('lockstep'): no global onNetChecksum(tick): desyncs will not be detected");
            }
            return nc->startLockstep(cfg);
        }
        if (model == "server") {
            if (nc->getEntityTypes().empty()) {
                LOG_ERROR("[Net] Net.start('server'): define the replicated entities first (Net.defineEntity)");
                return false;
            }
            Net::ServerAuthConfig cfg;
            cfg.snapshotInterval = static_cast<uint16_t>(std::clamp(Field<int>(t, "snapshotInterval", cfg.snapshotInterval), 1, 60));
            cfg.inputRedundancy = static_cast<uint16_t>(std::clamp(Field<int>(t, "redundancy", cfg.inputRedundancy), 1, 64));
            cfg.maxInputQueue = static_cast<uint16_t>(std::clamp(Field<int>(t, "maxInputQueue", cfg.maxInputQueue), 2, 64));
            cfg.interpolationMs = std::clamp(Field<float>(t, "interpolation", cfg.interpolationMs), 0.f, 1000.f);
            cfg.relevanceRadius = std::max(0.f, Field<float>(t, "relevance", cfg.relevanceRadius));
            return nc->startServerAuth(cfg);
        }
        if (model == "rollback") {
            if (!HasGlobalFunction("onNetSave") || !HasGlobalFunction("onNetLoad")) {
                LOG_ERROR("[Net] Net.start('rollback'): the game must define global onNetSave(tick) and onNetLoad(tick, state)");
                return false;
            }
            Net::RollbackConfig cfg;
            cfg.inputDelay = static_cast<uint16_t>(std::clamp(Field<int>(t, "inputDelay", cfg.inputDelay), 1, 30));
            cfg.maxRollback = static_cast<uint16_t>(std::clamp(Field<int>(t, "maxRollback", cfg.maxRollback), 1, 60));
            cfg.checksumInterval = static_cast<uint16_t>(std::clamp(Field<int>(t, "checksumInterval", cfg.checksumInterval), 0, 6000));
            return nc->startRollback(cfg);
        }
        LOG_ERROR("[Net] Net.start: unknown model '%s' (use \"lockstep\", \"server\" or \"rollback\")", model.c_str());
        return false;
    });
    net.set_function("onSyncStart", [](const sol::object &f) { Callbacks().onSyncStart = AsFunction(f); });
    net.set_function("onDesync",    [](const sol::object &f) { Callbacks().onDesync = AsFunction(f); });
    net.set_function("onReplayEnd", [](const sol::object &f) { Callbacks().onReplayEnd = AsFunction(f); });
    net.set_function("model", []() -> std::string {
        auto *nc = NetComponent();
        if (nc->getReplayModel() != nullptr) return "replay";
        return nc->getModel() ? ModelName(nc->getModel()->kind()) : "none";
    });
    net.set_function("participants", [](sol::this_state st) -> sol::table {
        sol::state_view lua(st);
        sol::table out = lua.create_table();
        auto *nc = NetComponent();
        std::vector<Net::PeerId> peers;
        if (auto *ls = nc->getLockstep()) peers = ls->getParticipants();
        else if (auto *rb = nc->getRollback()) peers = rb->getParticipants();
        else if (auto *rm = nc->getReplayModel()) peers = rm->getReplay().peers;
        else if (auto *s = nc->getSession()) for (const auto &[id, p] : s->getPeers()) peers.push_back(id);
        int i = 1;
        for (Net::PeerId p : peers) out[i++] = static_cast<int>(p);
        return out;
    });
    // ¿Decide esta máquina el estado? Sin modelo, lockstep, rollback y replay: todas (simulan lo mismo).
    // Servidor autoritativo: solo el servidor (con o sin id de entidad).
    net.set_function("isAuthority", [](sol::optional<double>) -> bool {
        auto *sa = NetComponent()->getServerAuth();
        return sa == nullptr || sa->isServerSide();
    });
    net.set_function("isMine", [](double id) -> bool {
        auto *nc = NetComponent();
        auto *sa = nc->getServerAuth();
        if (sa == nullptr) return false;
        const Net::PeerId local = nc->getSession() ? nc->getSession()->getLocalPeer() : Net::kHostPeer;
        const auto netId = static_cast<Net::NetId>(id);
        if (sa->isServerSide()) {
            auto it = sa->getEntities().find(netId);
            return it != sa->getEntities().end() && it->second.owner == local;
        }
        std::vector<double> unused;
        uint16_t type = 0;
        Net::PeerId owner = Net::kInvalidPeer;
        return sa->sample(netId, unused, type, owner) && owner == local;
    });
    net.set_function("isResimulating", []() -> bool { return NetComponent()->isResimulating(); });

    // ---- Servidor autoritativo
    net.set_function("defineEntity", [](const std::string &name, const sol::table &fields, sol::optional<sol::table> pos) -> int {
        Net::EntityTypeDef def;
        def.name = name;
        for (size_t i = 1; i <= fields.size(); i++) {
            sol::optional<std::string> spec = fields[i];
            Net::FieldDef f;
            if (!spec || !Net::ParseFieldSpec(*spec, f) || f.type == Net::FieldType::Str) {
                LOG_ERROR("[Net] defineEntity '%s': invalid field #%zu (numeric types only: u8 u16 u32 i32 f32 bool q:min:max:bits)", name.c_str(), i);
                return -1;
            }
            def.fields.push_back(f);
        }
        auto indexOf = [&def](const sol::optional<std::string> &fieldName) {
            if (!fieldName) return -1;
            for (size_t i = 0; i < def.fields.size(); i++) if (def.fields[i].name == *fieldName) return static_cast<int>(i);
            return -1;
        };
        if (pos) {
            def.posX = indexOf((*pos)["x"]);
            def.posY = indexOf((*pos)["y"]);
            def.posZ = indexOf((*pos)["z"]);
        }
        return NetComponent()->defineEntityType(def);
    });
    net.set_function("spawn", [](const std::string &typeName, int owner, sol::table state) -> double {
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr || !sa->isServerSide()) {
            LOG_ERROR("[Net] spawn: only the server can spawn (Net.start(\"server\") first)");
            return 0;
        }
        const auto &types = NetComponent()->getEntityTypes();
        int type = -1;
        for (size_t i = 0; i < types.size(); i++) if (types[i].name == typeName) type = static_cast<int>(i);
        if (type < 0) {
            LOG_ERROR("[Net] spawn: unknown entity type '%s' (Net.defineEntity first)", typeName.c_str());
            return 0;
        }
        const Net::PeerId peer = owner < 0 || owner >= Net::kInvalidPeer ? Net::kInvalidPeer : static_cast<Net::PeerId>(owner);
        const Net::NetId id = sa->spawn(static_cast<uint16_t>(type), peer);
        if (id != Net::kInvalidNetId) EntityTables()[id] = state;
        return id;
    });
    // Servidor: replica un objeto 3D tal cual. El motor lee de él, antes de cada snapshot, los campos estándar que tenga el
    // tipo (x y z, fx fy fz ux uy uz, scale, vis, anim aspeed aloop); los demás campos salen de `extra` (tabla que el
    // juego puede seguir cambiando). Si el objeto se borra, la entidad se da de baja sola. Devuelve el id (0 si falla).
    net.set_function("mirror", [](Object3D *obj, const std::string &typeName, sol::optional<int> owner, sol::optional<sol::table> extra) -> double {
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr || !sa->isServerSide() || obj == nullptr || !Brakeza::get()->isValidObjectPointer(obj)) return 0;
        const auto &types = NetComponent()->getEntityTypes();
        int type = -1;
        for (size_t i = 0; i < types.size(); i++) if (types[i].name == typeName) type = static_cast<int>(i);
        if (type < 0) {
            LOG_ERROR("[Net] mirror: unknown entity type '%s' (Net.defineEntity first)", typeName.c_str());
            return 0;
        }
        const int o = owner.value_or(-1);
        const Net::PeerId peer = o < 0 || o >= Net::kInvalidPeer ? Net::kInvalidPeer : static_cast<Net::PeerId>(o);
        const Net::NetId id = sa->spawn(static_cast<uint16_t>(type), peer);
        if (id == Net::kInvalidNetId) return 0;
        Mirror m;
        m.obj = obj;
        m.objectId = obj->getId();
        if (extra) m.extra = *extra;
        Mirrors()[id] = m;
        return id;
    });
    // Servidor: id de la entidad que replica este objeto (0 si no lo replica ninguna)
    net.set_function("mirrorOf", [](Object3D *obj) -> double {
        if (obj == nullptr) return 0;
        for (auto &[id, m] : Mirrors()) {
            if (m.obj == obj && MirrorAlive(m)) return id;
        }
        return 0;
    });
    net.set_function("despawn", [](double id) {
        const auto netId = static_cast<Net::NetId>(id);
        if (auto *sa = NetComponent()->getServerAuth()) sa->despawn(netId);
        EntityTables().erase(netId);
        Mirrors().erase(netId);
    });
    net.set_function("entities", [](sol::this_state st) -> sol::table {
        sol::state_view lua(st);
        sol::table out = lua.create_table();
        if (auto *sa = NetComponent()->getServerAuth()) {
            int i = 1;
            for (Net::NetId id : sa->knownEntities()) out[i++] = static_cast<double>(id);
        }
        return out;
    });
    // Cliente: estado interpolado (lo que hay que pintar ahora). Servidor: el estado actual.
    net.set_function("entityState", [](double id, sol::this_state st) -> sol::object {
        sol::state_view lua(st);
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr) return sol::lua_nil;
        const auto netId = static_cast<Net::NetId>(id);
        const auto &types = NetComponent()->getEntityTypes();
        if (sa->isServerSide()) {
            auto it = sa->getEntities().find(netId);
            if (it == sa->getEntities().end()) return sol::lua_nil;
            sol::table t = ValuesToTable(lua, it->second.type, it->second.values);
            t["owner"] = it->second.owner == Net::kInvalidPeer ? -1 : static_cast<int>(it->second.owner);
            return t;
        }
        std::vector<double> values;
        uint16_t type = 0;
        Net::PeerId owner = Net::kInvalidPeer;
        if (!sa->sample(netId, values, type, owner) || type >= types.size()) return sol::lua_nil;
        sol::table t = lua.create_table();
        const auto &fields = types[type].fields;
        for (size_t f = 0; f < fields.size(); f++) SetLuaField(t, fields[f], values[f]);
        t["type"] = types[type].name;
        t["owner"] = owner == Net::kInvalidPeer ? -1 : static_cast<int>(owner);
        return t;
    });
    net.set_function("onEntityEnter", [](const sol::object &f) { Callbacks().onEntityEnter = AsFunction(f); });
    net.set_function("onEntityLeave", [](const sol::object &f) { Callbacks().onEntityLeave = AsFunction(f); });
    net.set_function("onReconcile",   [](const sol::object &f) { Callbacks().onReconcile = AsFunction(f); });
    // El motor coloca el objeto en la posición de la entidad cada frame (interpolada en los clientes)
    // options.pose = false: el motor no toca su posición ni su giro (los pone el juego, p. ej. con su predicción);
    // animación, escala y visibilidad siguen llegando. Llamarla otra vez cambia la opción.
    net.set_function("bind", [](double id, Object3D *obj, sol::optional<sol::table> options) -> bool {
        const auto nid = static_cast<Net::NetId>(id);
        bool pose = true;
        if (options) pose = options->get_or("pose", true);
        if (pose) PoseOff().erase(nid); else PoseOff().insert(nid);
        return Bindings().add(obj, nid) != Net::kInvalidNetId;
    });
    net.set_function("unbind", [](double id) {
        Bindings().remove(static_cast<Net::NetId>(id));
        PoseOff().erase(static_cast<Net::NetId>(id));
    });

    // Servidor: lo que ese cliente no ve (su niebla de guerra): no se le manda. Reemplaza la lista anterior; {} = lo ve todo.
    net.set_function("setHidden", [](int peer, sol::table ids) {
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr || !sa->isServerSide()) return;
        std::vector<Net::NetId> list;
        for (size_t i = 1; i <= ids.size(); i++) list.push_back(static_cast<Net::NetId>(ids.get_or(i, 0.0)));
        sa->setHidden(static_cast<Net::PeerId>(peer), list);
    });

    // Cliente: centro de la relevancia (dónde mira). Sin llamarla, cuenta la distancia a su primera entidad.
    net.set_function("setView", [](double x, double y, double z, sol::optional<double> radius) {
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr || sa->isServerSide()) return;
        sa->setView(x, y, z, static_cast<float>(std::max(0.0, radius.value_or(0.0))));
    });
    net.set_function("clearView", [] {
        auto *sa = NetComponent()->getServerAuth();
        if (sa != nullptr && !sa->isServerSide()) sa->clearView();
    });

    // ---- Eventos del servidor a los clientes
    net.set_function("defineEvent", [](const std::string &name, sol::optional<sol::table> fields) -> bool {
        if (name.empty()) return false;
        CommandDef def;
        def.name = name;
        if (fields) {
            for (size_t i = 1; i <= fields->size(); i++) {
                sol::optional<std::string> spec = (*fields)[i];
                Net::FieldDef f;
                if (!spec || !Net::ParseFieldSpec(*spec, f)) {
                    LOG_ERROR("[Net] defineEvent '%s': invalid field #%zu (use \"name:type\", types u8 u16 u32 i32 f32 bool str q:min:max:bits)", name.c_str(), i);
                    return false;
                }
                if (f.name == "name") {   // Net.onEvent recibe el nombre del evento en ese campo y lo pisaría
                    LOG_ERROR("[Net] defineEvent '%s': field name 'name' is reserved", name.c_str());
                    return false;
                }
                def.fields.push_back(f);
            }
        }
        const int existing = FindEvent(name);
        if (existing >= 0) EventDefs()[existing] = def;   // redefinir mantiene el id
        else EventDefs().push_back(def);
        return true;
    });
    // Servidor: opciones {reliable = true, peer = n (solo a ese cliente), x, y, z (solo a quien lo tenga en su vista)}
    net.set_function("event", [](const std::string &name, sol::optional<sol::table> args, sol::optional<sol::table> opts) -> bool {
        auto *sa = NetComponent()->getServerAuth();
        if (sa == nullptr || !sa->isServerSide()) return false;
        const int id = FindEvent(name);
        if (id < 0) {
            LOG_ERROR("[Net] event: unknown event '%s' (Net.defineEvent first)", name.c_str());
            return false;
        }
        Net::NetWriter w;
        w.writeVarU32(static_cast<uint32_t>(id));
        for (const auto &f : EventDefs()[id].fields) EncodeField(w, f, args ? (*args)[f.name].get<sol::object>() : sol::object());
        bool reliable = true;
        Net::PeerId to = Net::kInvalidPeer;
        double pos[3] = { 0, 0, 0 };
        bool hasPos = false;
        if (opts) {
            reliable = Field<bool>(*opts, "reliable", true);
            const int peer = Field<int>(*opts, "peer", -1);
            if (peer >= 0 && peer < Net::kInvalidPeer) to = static_cast<Net::PeerId>(peer);
            sol::optional<double> x = (*opts)["x"], y = (*opts)["y"], z = (*opts)["z"];
            if (x && z) {
                hasPos = true;
                pos[0] = *x;
                pos[1] = y.value_or(0.0);
                pos[2] = *z;
            }
        }
        sa->queueEvent(w.finish(), reliable, to, hasPos ? pos : nullptr);
        return true;
    });
    net.set_function("onEvent", [](const std::string &name, const sol::object &f) {
        if (f.get_type() == sol::type::function) EventHandlers()[name] = f.as<sol::protected_function>();
        else EventHandlers().erase(name);
    });

    net.set_function("record", [] { NetComponent()->startRecording(); });
    net.set_function("stopRecord", [](const std::string &name) -> bool {
        return !name.empty() && NetComponent()->stopRecording(ResolveNetPath(name));
    });
    net.set_function("playReplay", [](const std::string &name, sol::optional<double> speed) -> bool {
        std::string error;
        const std::string path = ResolveNetPath(name);
        if (!NetComponent()->playReplay(path, error, speed.value_or(1.0))) {
            LOG_ERROR("[Net] Could not play replay %s: %s", path.c_str(), error.c_str());
            return false;
        }
        return true;
    });
}
