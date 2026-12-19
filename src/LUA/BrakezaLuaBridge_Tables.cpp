/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/LUA/BrakezaLuaBridge.h"
#include "../../include/Render/Grid3D.h"

// Obj.*: acceso a objetos POR ID NUMERICO, como lua_CFunction crudas (sin sol, sin crear userdata).
// Para los bucles calientes de las IAs (cientos de unidades por frame): el id se resuelve en el motor, asi que no
// existe puntero colgante (si el objeto ya no esta, la funcion lo dice) y no hace falta isValidObjectPointer().
// Un id que no esta en el indice puede ser un objeto ELIMINADO o uno recien creado cuyo AddObject3D aun no se ha
// ejecutado (ver feedback_async_object_cache_wipe): quien llama debe tratar "nil" como "ignorar este frame" y no
// como "borrar mi estado"; para saber si esta eliminado de verdad, Obj.removed(id) solo devuelve true si el
// objeto sigue indexado y marcado como eliminado.
//   local x, y, z = Obj.pos(id)          -- nil si el id no esta
//   Obj.setPos(id, x, y, z)              -- devuelve true si lo movio
//   Obj.alive(id)                        -- true si esta indexado y no eliminado
//   Obj.removed(id)                      -- true si esta indexado y marcado como eliminado
//   Obj.enabled(id)                      -- true si esta indexado, no eliminado y habilitado
static inline Object3D *objById(lua_State *L, int idx)
{
    return Brakeza::get()->getObjectById((unsigned int) lua_tonumber(L, idx));
}
static int luaObjPos(lua_State *L)
{
    Object3D *o = objById(L, 1);
    if (o == nullptr) { lua_pushnil(L); return 1; }
    const Vertex3D &p = o->getPosition();
    lua_pushnumber(L, p.x); lua_pushnumber(L, p.y); lua_pushnumber(L, p.z);
    return 3;
}
static int luaObjSetPos(lua_State *L)
{
    Object3D *o = objById(L, 1);
    if (o == nullptr || o->isRemoved()) { lua_pushboolean(L, 0); return 1; }
    o->setPosition(Vertex3D((float) lua_tonumber(L, 2), (float) lua_tonumber(L, 3), (float) lua_tonumber(L, 4)));
    lua_pushboolean(L, 1);
    return 1;
}
static int luaObjAlive(lua_State *L)
{
    Object3D *o = objById(L, 1);
    lua_pushboolean(L, o != nullptr && !o->isRemoved());
    return 1;
}
static int luaObjRemoved(lua_State *L)
{
    Object3D *o = objById(L, 1);
    lua_pushboolean(L, o != nullptr && o->isRemoved());
    return 1;
}
static int luaObjEnabled(lua_State *L)
{
    Object3D *o = objById(L, 1);
    lua_pushboolean(L, o != nullptr && !o->isRemoved() && o->isEnabled());
    return 1;
}

void LUAIntegrationTables(sol::state &lua)
{
    // Lectura del profiler desde Lua (diagnóstico: Tests/RenderPerfProbe.lua). snapshot() devuelve
    // { cpu = {medida = ms del último frame}, gpu = {pasada = ms} } con las medidas por componente
    // (<Componente>_pre/_update/_post y pasadas de render) y las de GPU (con setGpuTiming(true)).
    lua["ProfilerLua"] = lua.create_table();
    // Diagnostico: ProfilerLua.setJumpTrace(umbral, filtro) escribe quien mueve de golpe (> umbral u en XZ) a objetos cuyo nombre
    // contiene filtro (ver Object3D::reportPositionJump). umbral 0 = apagado.
    lua["ProfilerLua"]["setJumpTrace"] = [](float threshold, const std::string &filter) {
        Object3D::debugJumpFilter = filter;
        Object3D::debugJumpThreshold = threshold;
    };
    // Interruptor general del profiler (el mismo que el de la ventana Profiler): apagado no mide nada
    lua["ProfilerLua"]["setEnabled"] = [](bool v) { Profiler::get()->setEnabled(v); };
    lua["ProfilerLua"]["setGpuTiming"] = [](bool v) { Profiler::get()->setGpuTimingEnabled(v); };
    lua["ProfilerLua"]["setScriptDetail"] = [](bool v) { Profiler::get()->setScriptDetailEnabled(v); };
    lua["ProfilerLua"]["setTrackLuaAlloc"] = [](bool v) { Profiler::setTrackLuaAlloc(v); };   // snapshot().scriptsKB = KB de Lua por script
    // Cuenta las llamadas glDraw* del frame (snapshot().drawCalls = las del frame anterior)
    lua["ProfilerLua"]["setCountDrawCalls"] = [](bool v) { Profiler::get()->setCountDrawCalls(v); };
    // Draw calls del último frame por "etapa | sitio" (requiere setCountDrawCalls(true))
    lua["ProfilerLua"]["drawCallsBySource"] = [](sol::this_state st) -> sol::table {
        sol::state_view lv(st);
        sol::table out = lv.create_table();
        for (const auto& [k, v] : Profiler::get()->getLastDrawCallsBySource()) out[k] = v;
        return out;
    };
    // Lo mismo por objeto: "etapa | sitio | objeto" (requiere setCountDrawCalls(true) y setCountDrawCallsByObject(true))
    lua["ProfilerLua"]["setCountDrawCallsByObject"] = [](bool v) { Profiler::countDrawCallsByObject = v; };
    lua["ProfilerLua"]["drawCallsByObject"] = [](sol::this_state st) -> sol::table {
        sol::state_view lv(st);
        sol::table out = lv.create_table();
        for (const auto& [k, v] : Profiler::lastDrawCallsByObject) out[k] = v;
        return out;
    };
    // Reloj de alta resolución (segundos, steady_clock) para cronometrar secciones de un script:
    //   local t0 = ProfilerLua.now() ... local ms = (ProfilerLua.now() - t0) * 1000
    // Lua aquí no tiene la librería os (ni os.clock), y getExecutionTime solo cambia una vez por frame.
    lua["ProfilerLua"]["now"] = []() -> double {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    };
    // Zonas con nombre en la línea de tiempo de Tracy (build con BRAKEZA_TRACY y visor conectado; si no, no hacen nada).
    //   ProfilerLua.zoneBegin("HUD.avatars") ... ProfilerLua.zoneEnd("HUD.avatars")
    lua["ProfilerLua"]["zoneBegin"] = [](const std::string &name) { Profiler::ZoneBegin(name); };
    lua["ProfilerLua"]["zoneEnd"]   = [](const std::string &name) { Profiler::ZoneEnd(name); };
    // Para SectionTimer.lua: tracyConnected() para saber si hay visor; zoneBeginAnon() abre la zona y zoneEndNamed(name) la nombra y cierra
    lua["ProfilerLua"]["tracyConnected"] = []() -> bool { return Profiler::TracyConnected(); };
    lua["ProfilerLua"]["zoneBeginAnon"]  = [](sol::optional<std::string> name) { Profiler::ZoneBeginAnon(name ? *name : std::string()); };
    lua["ProfilerLua"]["zoneEndNamed"]   = [](const std::string &name) { Profiler::ZoneEndNamed(name); };
    lua["ProfilerLua"]["snapshot"] = [](sol::this_state st) -> sol::table {
        sol::state_view lua(st);
        sol::table out = lua.create_table();
        sol::table cpu = lua.create_table();
        for (auto& [name, m] : Profiler::get()->getComponentMeasures()) cpu[name] = m.diffTime;
        sol::table gpu = lua.create_table();
        for (auto& [name, m] : Profiler::get()->getGpuMeasures()) gpu[name] = m.lastGpuMs;
        sol::table scripts = lua.create_table();   // "[G] Nombre_update", "[O] objeto/script_update"...
        sol::table scriptsKB = lua.create_table();   // lo mismo, en KB de Lua asignados en esa llamada (solo con setTrackLuaAlloc)
        // Las claves de objetos ya eliminados conservan su ultimo diffTime en el mapa: sin este filtro el consumidor las sumaba
        // en cada frame (62 nubes de humo muertas daban "9 ms" de RTSSmokeZone cuando su coste real era ~0,5 ms; 2026-12-11).
        const double nowT = Profiler::Ticks();
        for (auto& [name, m] : Profiler::get()->getScriptMeasures()) {
            if (nowT - m.endTime > 0.5) continue;
            scripts[name] = m.diffTime;
            scriptsKB[name] = m.luaKB;
        }
        out["cpu"] = cpu;
        out["gpu"] = gpu;
        out["scripts"] = scripts;
        out["scriptsKB"] = scriptsKB;
        out["drawCalls"] = Profiler::get()->getLastDrawCalls();
        return out;
    };

    // Índice espacial bajo demanda (ver SpatialIndex.h). Los objetos entran con obj:setSpatialMask(bits);
    // la primera consulta de cada frame lo reconstruye. Resultados como números (id, x, y, z, d2), sin
    // crear userdata por resultado: el objeto se pide aparte (Brakeza:getObjectById) solo si hace falta.
    //   local id, x, y, z, d2 = Spatial.nearest(x, z, r, mask [, excludeId] [, enabledOnly])  -- nil si no hay
    //   local n = Spatial.queryInto(out, x, z, r, mask [, maxN] [, sorted] [, enabledOnly])
    //          out[(i-1)*5 + 1..5] = id, x, y, z, d2 para i = 1..n (la tabla se reutiliza; lo que sobra no se borra)
    //   local n = Spatial.count(x, z, r, mask [, enabledOnly])
    {
        lua["Obj"] = lua.create_table();
        lua_State *L = lua.lua_state();
        lua_getglobal(L, "Obj");
        lua_pushcfunction(L, luaObjPos);     lua_setfield(L, -2, "pos");
        lua_pushcfunction(L, luaObjSetPos);  lua_setfield(L, -2, "setPos");
        lua_pushcfunction(L, luaObjAlive);   lua_setfield(L, -2, "alive");
        lua_pushcfunction(L, luaObjRemoved); lua_setfield(L, -2, "removed");
        lua_pushcfunction(L, luaObjEnabled); lua_setfield(L, -2, "enabled");
        lua_pop(L, 1);
    }

    lua["Spatial"] = lua.create_table();
    lua["Spatial"]["setCellSize"] = [](float size) { Brakeza::get()->getSpatialIndex().setCellSize(size); };
    lua["Spatial"]["getCellSize"] = []() -> float { return Brakeza::get()->getSpatialIndex().getCellSize(); };
    lua["Spatial"]["size"] = []() -> int { return Brakeza::get()->getSpatialIndex().size(); };
    lua["Spatial"]["nearest"] = [](sol::this_state st, float x, float z, float r, double mask,
                                   sol::optional<unsigned int> excludeId, sol::optional<bool> enabledOnly) -> sol::variadic_results {
        sol::variadic_results res;
        SpatialIndex::Hit h{};
        if (Brakeza::get()->getSpatialIndex().nearest(x, z, r, (uint32_t) mask, excludeId.value_or(0), enabledOnly.value_or(false), h)) {
            res.push_back(sol::make_object(st, h.id));
            res.push_back(sol::make_object(st, h.x));
            res.push_back(sol::make_object(st, h.y));
            res.push_back(sol::make_object(st, h.z));
            res.push_back(sol::make_object(st, h.d2));
        } else {
            res.push_back(sol::make_object(st, sol::lua_nil));
        }
        return res;
    };
    lua["Spatial"]["queryInto"] = [](sol::table out, float x, float z, float r, double mask,
                                     sol::optional<int> maxN, sol::optional<bool> sorted, sol::optional<bool> enabledOnly) -> int {
        const auto &hits = Brakeza::get()->getSpatialIndex().query(x, z, r, (uint32_t) mask, maxN.value_or(0), sorted.value_or(false), enabledOnly.value_or(false));
        int k = 1;
        for (const auto &h : hits) {
            out.raw_set(k, h.id, k + 1, h.x, k + 2, h.y, k + 3, h.z, k + 4, h.d2);
            k += 5;
        }
        return (int) hits.size();
    };
    lua["Spatial"]["count"] = [](float x, float z, float r, double mask, sol::optional<bool> enabledOnly) -> int {
        return Brakeza::get()->getSpatialIndex().count(x, z, r, (uint32_t) mask, enabledOnly.value_or(false));
    };
    lua["Spatial"]["drawDebug"] = [](float r, float g, float b, float a) {
        Brakeza::get()->getSpatialIndex().drawDebug(r, g, b, a);
    };

    // Resolución de solapes entre agentes (ver CrowdSolver.h). Genérico: radio + prioridad + capas.
    //   Crowd.add(obj, radius [, priority=-1 (auto: parado resiste, en marcha cede)] [, layer=1] [, collidesWith=0xFFFFFFFF])
    //   Crowd.addHazard(obj, semilargo, semiancho [, collidesWith] [, rumboX, rumboZ])  -- amenaza movil (coche): el solver aparta a quien va a ser alcanzado
    //   Crowd.remove(obj)   Crowd.setPriority(obj, p)   Crowd.setRadius(obj, r)   Crowd.has(obj)   Crowd.clear()
    //   Crowd.configure{ iterations=, maxPushSpeed=, stiffness=, margin=, enabled=, autoStillSpeed=, autoStillDelay=,
    //                    autoMovingPriority=, autoStillPriority=,
    //                    avoidEnabled=, avoidHorizon=, avoidStrength=, avoidRange=, avoidMargin=, avoidSmooth=, avoidMinSpeed= }
    //   Crowd.getAvoidance(obj) -> x, z   -- evasión predictiva (u/s) para sumar a la velocidad deseada antes de integrar
    //   Crowd.setGroup(obj, g)   Crowd.getAlignment(obj) -> x, z   -- alineación con los vecinos del mismo grupo (configure: alignWeight=, alignRange=)
    //   Crowd.setWalkable(function(x, z) return bool end)  -- o nil: revierte/desliza correcciones a sitios prohibidos
    //   Crowd.stats() -> { agents, pairs, moved, reverted, maxPush, stepMs, avoiding, fleeing, hazards }
    // Geometría de puestos (listas planas { x1, z1, x2, z2, ... }, índices 1-based en assign):
    //   Crowd.ringSlots(cx, cz, radius, count [, startAngle])
    //   Crowd.packedSlots(cx, cz, count, spacing [, dirX, dirZ])
    //   Crowd.arcSlots(tx, tz, fromX, fromZ, dist, spacing, count)
    //   Crowd.assignSlots(fromFlat, slotsFlat) -> { slotIndex por punto (0 = sin puesto) }
    {
        auto slotsToTable = [](sol::this_state st, const std::vector<CrowdSolver::Slot> &v) {
            sol::state_view lv(st);
            sol::table t = lv.create_table((int) v.size() * 2, 0);
            int k = 1;
            for (const auto &p : v) { t.raw_set(k, p.x, k + 1, p.z); k += 2; }
            return t;
        };
        auto flatToSlots = [](sol::table t) {
            std::vector<CrowdSolver::Slot> v;
            const int n = (int) t.size() / 2;
            v.reserve(n);
            for (int i = 0; i < n; ++i) v.push_back({ t.get<float>(2 * i + 1), t.get<float>(2 * i + 2) });
            return v;
        };
        lua["Crowd"] = lua.create_table();
        lua["Crowd"]["add"] = [](Object3D *obj, float radius, sol::optional<int> priority, sol::optional<double> layer, sol::optional<double> collidesWith) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) { LOG_ERROR("[Crowd] add() sobre un objeto invalido (Lua)"); return; }
            Brakeza::get()->getCrowd().add(obj, radius, priority.value_or(-1), (uint32_t) layer.value_or(1.0),
                                           (uint32_t) collidesWith.value_or(4294967295.0));
        };
        // Amenaza (coche...): rectangulo orientado que el solver esquiva por su cuenta. Crowd.addHazard(obj, semilargo, semiancho [, collidesWith=todas] [, rumboX, rumboZ])
        lua["Crowd"]["addHazard"] = [](Object3D *obj, float halfLen, float halfWid, sol::optional<double> collidesWith, sol::optional<float> hx, sol::optional<float> hz) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) { LOG_ERROR("[Crowd] addHazard() sobre un objeto invalido (Lua)"); return; }
            Brakeza::get()->getCrowd().addHazard(obj, halfLen, halfWid, (uint32_t) collidesWith.value_or(4294967295.0), hx.value_or(1.0f), hz.value_or(0.0f));
        };
        lua["Crowd"]["getConflict"] = [](Object3D *obj) -> std::tuple<bool, float, float, bool, float> {
            float ttc = 0, dist = 0, osp = 0; bool yield = false;
            const bool ok = Brakeza::get()->isValidObjectPointer(obj) && Brakeza::get()->getCrowd().getConflict(obj, ttc, dist, yield, osp);
            return { ok, ttc, dist, yield, osp };
        };
        lua["Crowd"]["setHazardIntent"] = [](Object3D *obj, float speed) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getCrowd().setHazardIntent(obj, speed);
        };
        lua["Crowd"]["remove"] = [](Object3D *obj) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getCrowd().remove(obj);
            Brakeza::get()->getUnitSim().remove(obj);   // (--set unitSimGPU) el agente que sale de la multitud sale tambien de la GPU
        };
        lua["Crowd"]["setPriority"] = [](Object3D *obj, int p) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getCrowd().setPriority(obj, p);
        };
        lua["Crowd"]["setRadius"] = [](Object3D *obj, float r) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getCrowd().setRadius(obj, r);
        };
        lua["Crowd"]["has"] = [](Object3D *obj) -> bool {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return false;
            return Brakeza::get()->getCrowd().has(obj);
        };
        lua["Crowd"]["clear"] = []() { Brakeza::get()->getCrowd().clear(); };
        lua["Crowd"]["size"] = []() -> int { return Brakeza::get()->getCrowd().size(); };
        lua["Crowd"]["configure"] = [](sol::table t) {
            auto &c = Brakeza::get()->getCrowd().config();
            if (auto v = t.get<sol::optional<int>>("iterations"))     c.iterations = *v;
            if (auto v = t.get<sol::optional<float>>("maxPushSpeed")) c.maxPushSpeed = *v;
            if (auto v = t.get<sol::optional<float>>("stiffness"))    c.stiffness = *v;
            if (auto v = t.get<sol::optional<float>>("margin"))       c.margin = *v;
            if (auto v = t.get<sol::optional<bool>>("enabled"))       c.enabled = *v;
            if (auto v = t.get<sol::optional<float>>("autoStillSpeed"))     c.autoStillSpeed = *v;
            if (auto v = t.get<sol::optional<float>>("autoStillDelay"))     c.autoStillDelay = *v;
            if (auto v = t.get<sol::optional<int>>("autoMovingPriority"))   c.autoMovingPriority = *v;
            if (auto v = t.get<sol::optional<int>>("autoStillPriority"))    c.autoStillPriority = *v;
            if (auto v = t.get<sol::optional<bool>>("avoidEnabled"))        c.avoidEnabled = *v;
            if (auto v = t.get<sol::optional<float>>("avoidHorizon"))       c.avoidHorizon = *v;
            if (auto v = t.get<sol::optional<float>>("avoidStrength"))      c.avoidStrength = *v;
            if (auto v = t.get<sol::optional<float>>("avoidRange"))         c.avoidRange = *v;
            if (auto v = t.get<sol::optional<float>>("avoidMargin"))        c.avoidMargin = *v;
            if (auto v = t.get<sol::optional<float>>("avoidSmooth"))        c.avoidSmooth = *v;
            if (auto v = t.get<sol::optional<float>>("avoidMinSpeed"))      c.avoidMinSpeed = *v;
            if (auto v = t.get<sol::optional<bool>>("hazardEnabled"))       c.hazardEnabled = *v;
            if (auto v = t.get<sol::optional<float>>("hazardHorizon"))      c.hazardHorizon = *v;
            if (auto v = t.get<sol::optional<float>>("hazardFleeSpeed"))    c.hazardFleeSpeed = *v;
            if (auto v = t.get<sol::optional<float>>("hazardMargin"))       c.hazardMargin = *v;
            if (auto v = t.get<sol::optional<float>>("hazardMinSpeed"))     c.hazardMinSpeed = *v;
            if (auto v = t.get<sol::optional<float>>("hazardFleeFloor"))    c.hazardFleeFloor = *v;
            if (auto v = t.get<sol::optional<bool>>("hazardConflictEnabled"))   c.hazardConflictEnabled = *v;
            if (auto v = t.get<sol::optional<float>>("hazardConflictHorizon"))  c.hazardConflictHorizon = *v;
            if (auto v = t.get<sol::optional<float>>("hazardConflictMinSpeed")) c.hazardConflictMinSpeed = *v;
            if (auto v = t.get<sol::optional<float>>("hazardConflictMargin"))   c.hazardConflictMargin = *v;
            if (auto v = t.get<sol::optional<float>>("alignWeight"))        c.alignWeight = *v;
            if (auto v = t.get<sol::optional<float>>("alignRange"))         c.alignRange = *v;
        };
        // Vector de evasión predictiva del último step (u/s): x, z. (0, 0) si el objeto no es agente.
        lua["Crowd"]["getAvoidance"] = [](Object3D *obj) -> std::tuple<float, float> {
            float x = 0.0f, z = 0.0f;
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getCrowd().getAvoidance(obj, x, z);
            return { x, z };
        };
        lua["Crowd"]["setGroup"] = [](Object3D *obj, double group) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getCrowd().setGroup(obj, (uint32_t) group);
        };
        lua["Crowd"]["getAlignment"] = [](Object3D *obj) -> std::tuple<float, float> {
            float x = 0.0f, z = 0.0f;
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getCrowd().getAlignment(obj, x, z);
            return { x, z };
        };
        lua["Crowd"]["setWalkable"] = [](sol::object fn) {
            if (fn.is<sol::function>()) {
                sol::function f = fn.as<sol::function>();
                Brakeza::get()->getCrowd().setWalkable([f](float x, float z) -> bool {
                    sol::protected_function_result r = f(x, z);
                    if (!r.valid()) return true;      // un error del script no debe inmovilizar a todos
                    return r.get<bool>();
                });
            } else {
                Brakeza::get()->getCrowd().setWalkable(nullptr);
            }
        };
        lua["Crowd"]["stats"] = [](sol::this_state st) {
            sol::state_view lv(st);
            const auto &s = Brakeza::get()->getCrowd().getStats();
            sol::table t = lv.create_table();
            t["agents"] = s.agents; t["pairs"] = s.pairs; t["moved"] = s.moved;
            t["reverted"] = s.reverted; t["maxPush"] = s.maxPush; t["stepMs"] = s.stepMs; t["avoiding"] = s.avoiding; t["fleeing"] = s.fleeing; t["hazards"] = s.hazards; t["conflicts"] = s.conflicts;
            return t;
        };
        // ── UnitSim: movimiento de masas en compute shaders (ver UnitSimGPU.h) ─────────────────────────────
        //   UnitSim.enabled() -> bool          UnitSim.setEnabled(b)
        //   UnitSim.add(obj, radio)            UnitSim.remove(obj)   UnitSim.has(obj)   UnitSim.setRadius(obj, r)
        //   UnitSim.moveTo(obj, tx, tz [, fgx, fgz, useField, maxSpeed, arriveR, accel, decel])  -- la GPU la lleva; (fgx, fgz) = meta del campo de flujo
        //   UnitSim.setSpeed(obj, s)           UnitSim.release(obj)  -- vuelve a la CPU (la GPU solo la separa)
        //   UnitSim.driving(obj) -> bool       UnitSim.teleport(obj)
        //   UnitSim.setWake(obj, script)       -- ese script se despierta (ritmo 0) cuando la GPU avisa de llegada o atasco
        //   UnitSim.state(obj) -> vx, vz, rumbo (grados), llegada (bool), atascos, clip (0/1/2), tiempo del clip  (nil si no es agente)
        //   UnitSim.setGrid(grid, minX, minZ, lado, gs [, force])
        //   UnitSim.configure{ cellSize=, sepGain=, sepRange=, stiffness=, maxPush=, turnRate=, stuckTime=, stuckDist=, idleMax=, runMin=,
        //                      walkRef=, runRef=, accel=, decel=, slowRadius=, handoff=, relaxPerFrame=, applyRotation= }
        //   UnitSim.stats() -> { agents, gpuDriven, fields, events, applied, teleports, persistent, hazards }
        lua["UnitSim"] = lua.create_table();
        lua["UnitSim"]["enabled"] = []() -> bool { return Brakeza::get()->getUnitSim().isEnabled(); };
        lua["UnitSim"]["setEnabled"] = [](bool v) { Brakeza::get()->getUnitSim().setEnabled(v); };
        lua["UnitSim"]["add"] = [](Object3D *obj, float radius) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            if (!Brakeza::get()->getUnitSim().isEnabled()) return;
            Brakeza::get()->getUnitSim().add(obj, radius);
        };
        lua["UnitSim"]["remove"] = [](Object3D *obj) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getUnitSim().remove(obj);
        };
        lua["UnitSim"]["has"] = [](Object3D *obj) -> bool {
            return Brakeza::get()->isValidObjectPointer(obj) && Brakeza::get()->getUnitSim().has(obj);
        };
        lua["UnitSim"]["setRadius"] = [](Object3D *obj, float r) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setRadius(obj, r);
        };
        lua["UnitSim"]["moveTo"] = [](Object3D *obj, float tx, float tz, sol::optional<float> fgx, sol::optional<float> fgz, sol::optional<bool> useField,
                                      sol::optional<float> maxSpeed, sol::optional<float> arriveR, sol::optional<float> accel, sol::optional<float> decel) {
            if (!Brakeza::get()->isValidObjectPointer(obj)) return;
            Brakeza::get()->getUnitSim().moveTo(obj, tx, tz, fgx.value_or(tx), fgz.value_or(tz), useField.value_or(true), maxSpeed.value_or(3.0f),
                                                arriveR.value_or(0.6f), accel.value_or(0.0f), decel.value_or(0.0f));
        };
        lua["UnitSim"]["setSpeed"] = [](Object3D *obj, float s) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setMaxSpeed(obj, s);
        };
        lua["UnitSim"]["release"] = [](Object3D *obj) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().release(obj);
        };
        // Modo: UnitSim.setMode(unidades, civiles); UnitSim.unitsOn() / UnitSim.civiliansOn()
        lua["UnitSim"]["setMode"] = [](bool units, bool civilians) { Brakeza::get()->getUnitSim().setMode(units, civilians); };
        lua["UnitSim"]["unitsOn"] = []() -> bool { return Brakeza::get()->getUnitSim().unitsOn(); };
        lua["UnitSim"]["civiliansOn"] = []() -> bool { return Brakeza::get()->getUnitSim().civiliansOn(); };
        // Civiles (sin script propio): UnitSim.setNotify(obj, true) -> sus llegadas/atascos salen en UnitSim.arrivals() (tabla de ids)
        lua["UnitSim"]["setNotify"] = [](Object3D *obj, bool on) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setNotify(obj, on);
        };
        lua["UnitSim"]["arrivals"] = [](sol::this_state st) {
            static std::vector<unsigned int> ids;
            Brakeza::get()->getUnitSim().drainArrivals(ids);
            sol::state_view lv(st);
            sol::table t = lv.create_table((int) ids.size(), 0);
            for (size_t i = 0; i < ids.size(); ++i) t[i + 1] = ids[i];
            return t;
        };
        // UnitSim.notifyPositions(buf) -> n: buf[1..3n] = id, x, z de cada agente con aviso (civiles). buf se reutiliza (sin basura)
        lua["UnitSim"]["notifyPositions"] = [](sol::table buf) -> int {
            static std::vector<double> v;
            Brakeza::get()->getUnitSim().notifyPositions(v);
            for (size_t i = 0; i < v.size(); ++i) buf.raw_set((int) i + 1, v[i]);
            return (int) (v.size() / 3);
        };
        lua["UnitSim"]["setIgnoreGrid"] = [](Object3D *obj, bool on) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setIgnoreGrid(obj, on);
        };
        lua["UnitSim"]["setMass"] = [](Object3D *obj, float m) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setMass(obj, m);
        };
        lua["UnitSim"]["setSlowRadius"] = [](Object3D *obj, float r) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setSlowRadius(obj, r);
        };
        lua["UnitSim"]["setWake"] = [](Object3D *obj, const std::string &script) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().setWakeScript(obj, script);
        };
        lua["UnitSim"]["teleport"] = [](Object3D *obj) {
            if (Brakeza::get()->isValidObjectPointer(obj)) Brakeza::get()->getUnitSim().teleport(obj);
        };
        lua["UnitSim"]["driving"] = [](Object3D *obj) -> bool {
            return Brakeza::get()->isValidObjectPointer(obj) && Brakeza::get()->getUnitSim().isDriving(obj);
        };
        lua["UnitSim"]["state"] = [](sol::this_state st, Object3D *obj) -> sol::variadic_results {
            sol::variadic_results r;
            sol::state_view lv(st);
            UnitSimGPU::AgentState s;
            if (!Brakeza::get()->isValidObjectPointer(obj) || !Brakeza::get()->getUnitSim().getState(obj, s)) {
                r.push_back(sol::make_object(lv, sol::lua_nil));
                return r;
            }
            r.push_back(sol::make_object(lv, s.vx));
            r.push_back(sol::make_object(lv, s.vz));
            r.push_back(sol::make_object(lv, s.heading));
            r.push_back(sol::make_object(lv, s.arrived));
            r.push_back(sol::make_object(lv, s.stuck));
            r.push_back(sol::make_object(lv, s.clip));
            r.push_back(sol::make_object(lv, s.animT));
            return r;
        };
        lua["UnitSim"]["setGrid"] = [](Grid3D *g, float minX, float minZ, float size, int gridSize, sol::optional<bool> force) {
            Brakeza::get()->getUnitSim().setGrid(g, minX, minZ, size, gridSize, force.value_or(false));
        };
        lua["UnitSim"]["configure"] = [](sol::table t) {
            auto &c = Brakeza::get()->getUnitSim().config();
            if (auto v = t.get<sol::optional<float>>("cellSize"))   c.cellSize = *v;
            if (auto v = t.get<sol::optional<float>>("sepGain"))    c.sepGain = *v;
            if (auto v = t.get<sol::optional<float>>("sepRange"))   c.sepRange = *v;
            if (auto v = t.get<sol::optional<float>>("stiffness"))  c.stiffness = *v;
            if (auto v = t.get<sol::optional<float>>("maxPush"))    c.maxPush = *v;
            if (auto v = t.get<sol::optional<float>>("turnRate"))   c.turnRate = *v;
            if (auto v = t.get<sol::optional<float>>("stuckTime"))  c.stuckTime = *v;
            if (auto v = t.get<sol::optional<float>>("stuckDist"))  c.stuckDist = *v;
            if (auto v = t.get<sol::optional<float>>("idleMax"))    c.idleMax = *v;
            if (auto v = t.get<sol::optional<float>>("runMin"))     c.runMin = *v;
            if (auto v = t.get<sol::optional<float>>("walkRef"))    c.walkRef = *v;
            if (auto v = t.get<sol::optional<float>>("runRef"))     c.runRef = *v;
            if (auto v = t.get<sol::optional<float>>("accel"))      c.accel = *v;
            if (auto v = t.get<sol::optional<float>>("decel"))      c.decel = *v;
            if (auto v = t.get<sol::optional<float>>("slowRadius")) c.slowRadius = *v;
            if (auto v = t.get<sol::optional<float>>("handoff"))    c.handoff = *v;
            if (auto v = t.get<sol::optional<int>>("relaxPerFrame")) c.relaxPerFrame = *v;
            if (auto v = t.get<sol::optional<bool>>("applyRotation")) c.applyRotation = *v;
        };
        lua["UnitSim"]["stats"] = [](sol::this_state st) {
            sol::state_view lv(st);
            const auto &s = Brakeza::get()->getUnitSim().getStats();
            sol::table t = lv.create_table();
            t["agents"] = s.agents; t["gpuDriven"] = s.gpuDriven; t["fields"] = s.fields; t["events"] = s.events;
            t["applied"] = s.applied; t["teleports"] = s.teleports; t["persistent"] = s.persistent; t["hazards"] = s.hazards;
            return t;
        };
        lua["Crowd"]["ringSlots"] = [slotsToTable](sol::this_state st, float cx, float cz, float radius, int count, sol::optional<float> startAngle) {
            return slotsToTable(st, CrowdSolver::ringSlots(cx, cz, radius, count, startAngle.value_or(0.0f)));
        };
        lua["Crowd"]["packedSlots"] = [slotsToTable](sol::this_state st, float cx, float cz, int count, float spacing, sol::optional<float> dirX, sol::optional<float> dirZ) {
            return slotsToTable(st, CrowdSolver::packedSlots(cx, cz, count, spacing, dirX.value_or(0.0f), dirZ.value_or(1.0f)));
        };
        lua["Crowd"]["arcSlots"] = [slotsToTable](sol::this_state st, float tx, float tz, float fromX, float fromZ, float dist, float spacing, int count) {
            return slotsToTable(st, CrowdSolver::arcSlots(tx, tz, fromX, fromZ, dist, spacing, count));
        };
        lua["Crowd"]["assignSlots"] = [flatToSlots](sol::this_state st, sol::table from, sol::table slots) {
            sol::state_view lv(st);
            const std::vector<int> res = CrowdSolver::assignSlots(flatToSlots(from), flatToSlots(slots));
            sol::table t = lv.create_table((int) res.size(), 0);
            for (size_t i = 0; i < res.size(); ++i) t[i + 1] = res[i] + 1;   // 1-based; 0 = sin puesto
            return t;
        };
    }

    lua["ShadowConfig"] = lua.create_table();
    lua["ShadowConfig"]["setFrustumSize"]   = [](float v) { Config::get()->SHADOW_MAPPING_FRUSTUM_SIZE = v; };
    lua["ShadowConfig"]["getFrustumSize"]   = []() -> float { return Config::get()->SHADOW_MAPPING_FRUSTUM_SIZE; };
    lua["ShadowConfig"]["setFarPlane"]      = [](float v) { Config::get()->SHADOW_MAPPING_DEPTH_FAR_PLANE = v; };
    lua["ShadowConfig"]["getFarPlane"]      = []() -> float { return Config::get()->SHADOW_MAPPING_DEPTH_FAR_PLANE; };
    lua["ShadowConfig"]["setIntensity"]     = [](float v) { Config::get()->SHADOW_MAPPING_INTENSITY = v; };
    lua["ShadowConfig"]["getIntensity"]     = []() -> float { return Config::get()->SHADOW_MAPPING_INTENSITY; };
    lua["ShadowConfig"]["setShadowEnabled"] = [](bool v)  { Config::get()->ENABLE_SHADOW_MAPPING = v; };
    lua["ShadowConfig"]["isShadowEnabled"]  = []() -> bool { return Config::get()->ENABLE_SHADOW_MAPPING; };
    lua["ShadowConfig"]["setResolution"]    = [](int res) {
        res = std::max(256, std::min(res, 8192));
        Config::get()->SHADOW_MAP_RESOLUTION = res;
        Components::get()->Render()->getShaders()->shaderShadowPass->ResetFramebuffers();
    };
    lua["ShadowConfig"]["getResolution"]    = []() -> int { return Config::get()->SHADOW_MAP_RESOLUTION; };
    lua["ShadowConfig"]["setPCFKernelSize"] = [](int size) {
        Config::get()->SHADOW_MAPPING_PCF_KERNEL_SIZE = std::max(0, size);
    };
    lua["ShadowConfig"]["getPCFKernelSize"] = []() -> int { return Config::get()->SHADOW_MAPPING_PCF_KERNEL_SIZE; };
    lua["ShadowConfig"]["setFocus"] = [](float x, float y, float z) {
        Config::get()->SHADOW_MAPPING_FOCUS = glm::vec3(x, y, z);
    };
}
