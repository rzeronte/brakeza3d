/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Misc/UnitSimGPU.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "../../include/3D/Object3D.h"
#include "../../include/Brakeza.h"
#include "../../include/Components/Components.h"
#include "../../include/Config.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Render/Grid3D.h"
#include "../../include/Render/M3.h"
#include <SDL2/SDL.h>

namespace {
    constexpr uint32_t F_ACTIVE = 1u, F_GPU = 2u, F_TELEPORT = 4u, F_FRESH = 8u, F_NOGRID = 16u;
    constexpr uint32_t INF = 0xFFFFFFFFu;

    float bitsToFloat(uint32_t u) { float f; std::memcpy(&f, &u, sizeof f); return f; }

    const char *PROG_FILES[] = {
        "UnitSim_Upload.cs", "UnitSim_GridClear.cs", "UnitSim_GridCount.cs", "UnitSim_GridScan.cs", "UnitSim_GridScatter.cs",
        "UnitSim_Steer.cs", "UnitSim_Integrate.cs", "UnitSim_Anim.cs", "UnitSim_FlowRelax.cs"
    };

    std::string readFile(const std::string &path)
    {
        std::ifstream f(AssetPaths::Resolve(path));
        if (!f.is_open()) return {};
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }

    GLuint groupsFor(int n, int local) { return (GLuint) std::max(1, (n + local - 1) / local); }
}

UnitSimGPU::UnitSimGPU()
{
    agents.resize(MAX_AGENTS);
    inPos.assign(MAX_AGENTS * 4, 0.0f);
    agentIn.resize(MAX_AGENTS);
    std::memset(agentIn.data(), 0, sizeof(AgentInGPU) * agentIn.size());
}

UnitSimGPU::~UnitSimGPU() = default;   // el contexto GL ya no existe al cerrar: no se borra nada

// ── Encendido ────────────────────────────────────────────────────────────────────────────────────

bool UnitSimGPU::isEnabled()
{
    if (!cliChecked) {
        // (la opcion se declara en el proyecto: hasta que se carga no existe y se vuelve a mirar)
        auto &params = ::Config::get()->cliParams;
        auto it = params.find("unitSimGPU");
        if (it != params.end()) {
            cliChecked = true;
            const auto &v = it->second;
            if (v.type == ::Config::CliParamValue::Type::Bool) enabledFlag = v.b;
            else if (v.type == ::Config::CliParamValue::Type::Number) enabledFlag = v.n != 0.0;
            else enabledFlag = !v.s.empty() && v.s != "false" && v.s != "0";
            unitsFlag = enabledFlag;
        }
        if (enabledFlag) LOG_MESSAGE("[UnitSimGPU] encendido (--set unitSimGPU)");
    }
    return enabledFlag && !glFailed;
}

void UnitSimGPU::setMode(bool units, bool civilians)
{
    unitsFlag = units;
    civsFlag = civilians;
    setEnabled(units || civilians);
}

void UnitSimGPU::setEnabled(bool v)
{
    cliChecked = true;
    if (enabledFlag == v) return;
    enabledFlag = v;
    if (!v) {
        // Apagado en caliente: todo vuelve a la CPU
        for (int i = 0; i < highWater; ++i) {
            if (agents[i].active) { agents[i].gpuDriven = false; releaseField(agents[i].field); agents[i].field = -1; }
        }
    }
    LOG_MESSAGE("[UnitSimGPU] %s", v ? "encendido" : "apagado");
}

// ── GL ───────────────────────────────────────────────────────────────────────────────────────────

GLuint UnitSimGPU::compile(const std::string &file, const std::string &common)
{
    const std::string body = readFile(::Config::get()->SHADERS_FOLDER + file);
    if (body.empty()) {
        LOG_ERROR("[UnitSimGPU] No se puede leer %s", file.c_str());
        return 0;
    }
    const std::string src = common + "\n" + body;
    GLuint cs = glCreateShader(GL_COMPUTE_SHADER);
    const char *s = src.c_str();
    glShaderSource(cs, 1, &s, nullptr);
    glCompileShader(cs);
    GLint ok = GL_FALSE, len = 0;
    glGetShaderiv(cs, GL_COMPILE_STATUS, &ok);
    if (ok == GL_FALSE) {
        glGetShaderiv(cs, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> msg(len > 0 ? len + 1 : 1, '\0');
        if (len > 0) glGetShaderInfoLog(cs, len, nullptr, msg.data());
        LOG_ERROR("[UnitSimGPU] Error al compilar %s:\n%s", file.c_str(), msg.data());
        glDeleteShader(cs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, cs);
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDetachShader(p, cs);
    glDeleteShader(cs);
    if (ok == GL_FALSE) {
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> msg(len > 0 ? len + 1 : 1, '\0');
        if (len > 0) glGetProgramInfoLog(p, len, nullptr, msg.data());
        LOG_ERROR("[UnitSimGPU] Error al enlazar %s:\n%s", file.c_str(), msg.data());
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

void UnitSimGPU::initGL()
{
    if (glReady || glFailed) return;
    const std::string common = readFile(::Config::get()->SHADERS_FOLDER + "UnitSim_Common.glsl");
    if (common.empty()) {
        LOG_ERROR("[UnitSimGPU] Falta GLSL/UnitSim_Common.glsl: la simulación en GPU queda apagada");
        glFailed = true;
        return;
    }
    for (int p = 0; p < P_COUNT_; ++p) {
        programs[p] = compile(PROG_FILES[p], common);
        if (programs[p] == 0) { glFailed = true; destroyGL(); return; }
    }

    auto mk = [](GLuint &b, GLsizeiptr size) {
        glGenBuffers(1, &b);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, b);
        glBufferData(GL_SHADER_STORAGE_BUFFER, size, nullptr, GL_DYNAMIC_DRAW);
    };
    mk(bInPos,     (GLsizeiptr) MAX_AGENTS * 16);
    mk(bAgents,    (GLsizeiptr) MAX_AGENTS * sizeof(AgentInGPU));
    mk(bSims,      (GLsizeiptr) MAX_AGENTS * sizeof(SimGPU));
    mk(bCellCount, (GLsizeiptr) BUCKETS * 4);
    mk(bCellStart, (GLsizeiptr) BUCKETS * 4);
    mk(bSorted,    (GLsizeiptr) MAX_AGENTS * 4);
    mk(bUnitCell,  (GLsizeiptr) MAX_AGENTS * 8);
    mk(bWalk,      16);
    mk(bFields,    16);
    mk(bEvents,    16 + (GLsizeiptr) MAX_EVENTS * 16);
    mk(bHazards,   (GLsizeiptr) MAX_HAZARDS * 32);
    {
        std::vector<uint8_t> zero(MAX_AGENTS * sizeof(SimGPU), 0);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bSims);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr) zero.size(), zero.data());
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // Lectura: persistente y mapeada si hay glBufferStorage (GL 4.4 / ARB_buffer_storage); si no, glGetBufferSubData tras la valla
    // glBufferStorage se pide al driver y no a GLEW: el glew32.dll de algunas instalaciones de MinGW es anterior a GL 4.4 y no exporta
    // __glewBufferStorage (el exe no arrancaria: 0xC0000139 "entry point not found")
    using BufferStorageFn = void (GLAPIENTRY *)(GLenum, GLsizeiptr, const void *, GLbitfield);
    auto bufferStorage = reinterpret_cast<BufferStorageFn>(SDL_GL_GetProcAddress("glBufferStorage"));
    persistent = (bufferStorage != nullptr);
    for (auto &r : rb) {
        const GLsizeiptr simSize = (GLsizeiptr) MAX_AGENTS * sizeof(SimGPU);
        const GLsizeiptr evSize = 16 + (GLsizeiptr) MAX_EVENTS * 16;
        glGenBuffers(1, &r.simBuf);
        glGenBuffers(1, &r.evBuf);
        if (persistent) {
            const GLbitfield fl = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
            glBindBuffer(GL_COPY_WRITE_BUFFER, r.simBuf);
            bufferStorage(GL_COPY_WRITE_BUFFER, simSize, nullptr, fl);
            r.simPtr = glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, simSize, fl);
            glBindBuffer(GL_COPY_WRITE_BUFFER, r.evBuf);
            bufferStorage(GL_COPY_WRITE_BUFFER, evSize, nullptr, fl);
            r.evPtr = glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, evSize, fl);
            if (r.simPtr == nullptr || r.evPtr == nullptr) persistent = false;
        }
        if (!persistent) {
            glBindBuffer(GL_COPY_WRITE_BUFFER, r.simBuf);
            glBufferData(GL_COPY_WRITE_BUFFER, simSize, nullptr, GL_STREAM_READ);
            glBindBuffer(GL_COPY_WRITE_BUFFER, r.evBuf);
            glBufferData(GL_COPY_WRITE_BUFFER, evSize, nullptr, GL_STREAM_READ);
            r.simPtr = r.evPtr = nullptr;
        }
        r.count = 0;
        r.uid.assign(MAX_AGENTS, 0);
        r.gpu.assign(MAX_AGENTS, 0);
    }
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    stats.persistent = persistent;
    glReady = true;
    LOG_MESSAGE("[UnitSimGPU] listo: %d pases, lectura %s", (int) P_COUNT_, persistent ? "persistente mapeada" : "glGetBufferSubData");
}

void UnitSimGPU::destroyGL()
{
    for (auto &p : programs) { if (p != 0) glDeleteProgram(p); p = 0; }
    GLuint bufs[] = { bInPos, bAgents, bSims, bCellCount, bCellStart, bSorted, bUnitCell, bWalk, bFields, bEvents, bHazards };
    for (GLuint b : bufs) if (b != 0) glDeleteBuffers(1, &b);
    bInPos = bAgents = bSims = bCellCount = bCellStart = bSorted = bUnitCell = bWalk = bFields = bEvents = bHazards = 0;
    for (auto &r : rb) {
        if (r.fence != nullptr) { glDeleteSync(r.fence); r.fence = nullptr; }
        if (r.simBuf != 0) glDeleteBuffers(1, &r.simBuf);
        if (r.evBuf != 0) glDeleteBuffers(1, &r.evBuf);
        r.simBuf = r.evBuf = 0;
        r.simPtr = r.evPtr = nullptr;
    }
    glReady = false;
}

void UnitSimGPU::setCommonUniforms(GLuint p, float dt) const
{
    glUniform1ui(glGetUniformLocation(p, "uCount"), (GLuint) highWater);
    glUniform1f(glGetUniformLocation(p, "uDt"), dt);
    glUniform1i(glGetUniformLocation(p, "uGs"), std::max(1, gs));
    glUniform3f(glGetUniformLocation(p, "uWk"), wkMinX, wkMinZ, wkSize);
    glUniform1i(glGetUniformLocation(p, "uHasGrid"), (grid != nullptr && gs > 0) ? 1 : 0);
    glUniform1f(glGetUniformLocation(p, "uCell"), cfg.cellSize);
    glUniform1ui(glGetUniformLocation(p, "uMaxEvents"), (GLuint) MAX_EVENTS);
}

void UnitSimGPU::dispatch(Prog p, GLuint groups) const
{
    glDispatchCompute(groups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    (void) p;
}

// ── Agentes ──────────────────────────────────────────────────────────────────────────────────────

int UnitSimGPU::slotOf(const Object3D *obj) const
{
    if (obj == nullptr) return -1;
    const int s = obj->unitSimSlot;
    if (s < 0 || s >= highWater || agents[s].obj != obj || !agents[s].active) return -1;
    return s;
}

void UnitSimGPU::add(Object3D *obj, float radius)
{
    if (obj == nullptr) return;
    int s = slotOf(obj);
    if (s >= 0) { setRadius(obj, radius); return; }
    if (!freeSlots.empty()) { s = freeSlots.back(); freeSlots.pop_back(); }
    else if (highWater < MAX_AGENTS) s = highWater++;
    else { LOG_ERROR("[UnitSimGPU] sin huecos (%d agentes)", MAX_AGENTS); return; }
    Agent &a = agents[s];
    a = Agent();
    a.obj = obj;
    a.uid = nextUid++;
    a.active = true;
    a.fresh = true;
    a.radius = radius;
    a.accel = cfg.accel;
    a.decel = cfg.decel;
    obj->unitSimSlot = s;
    // La separación de este agente la hace ahora la GPU
    Brakeza::get()->getCrowd().remove(obj);
    auto &in = agentIn[s];
    std::memset(&in, 0, sizeof in);
    in.goal[3] = -1.0f;
    in.params[0] = radius; in.params[1] = a.accel; in.params[2] = a.decel;
    agentInDirty = true;
}

void UnitSimGPU::remove(Object3D *obj)
{
    if (obj == nullptr) return;
    const int s = obj->unitSimSlot;
    obj->unitSimSlot = -1;
    if (s < 0 || s >= highWater || agents[s].obj != obj) return;
    releaseField(agents[s].field);
    agents[s] = Agent();
    std::memset(&agentIn[s], 0, sizeof(AgentInGPU));
    agentIn[s].goal[3] = -1.0f;
    agentInDirty = true;
    freeSlots.push_back(s);
}

bool UnitSimGPU::has(const Object3D *obj) const { return slotOf(obj) >= 0; }

void UnitSimGPU::setRadius(Object3D *obj, float r)
{
    const int s = slotOf(obj);
    if (s < 0) return;
    agents[s].radius = r;
    agentIn[s].params[0] = r;
    agentInDirty = true;
}

void UnitSimGPU::clear()
{
    for (int i = 0; i < highWater; ++i) {
        if (agents[i].obj != nullptr && Brakeza::get()->isValidObjectPointer(agents[i].obj)) agents[i].obj->unitSimSlot = -1;
        agents[i] = Agent();
    }
    freeSlots.clear();
    highWater = 0;
    for (auto &f : fields) f = Field();
    agentInDirty = true;
}

void UnitSimGPU::moveTo(Object3D *obj, float tx, float tz, float fgx, float fgz, bool useField, float maxSpeed, float arriveR,
                        float accel, float decel)
{
    const int s = slotOf(obj);
    if (s < 0) return;
    Agent &a = agents[s];
    if (!a.gpuDriven) {
        a.gpuDriven = true;
        a.teleport = true;   // la GPU parte de donde la tiene la CPU
        a.hasLast = false;
    }
    const int nf = (useField && grid != nullptr) ? requestField(fgx, fgz) : -1;
    if (nf != a.field) { releaseField(a.field); a.field = nf; }
    else if (nf >= 0) { /* misma meta: requestField ya sumó una referencia */ releaseField(nf); }
    a.tx = tx; a.tz = tz;
    a.maxSpeed = std::max(0.1f, maxSpeed);
    a.arriveR = std::max(0.1f, arriveR);
    a.slowR = (a.ownSlowR >= 0.0f) ? a.ownSlowR : cfg.slowRadius;
    a.handoff = cfg.handoff;
    if (accel > 0) a.accel = accel;
    if (decel > 0) a.decel = decel;
    a.goalSeq = nextSeq++;
    if (nextSeq >= (1u << 23)) nextSeq = 1;   // cabe exacto en un float
    a.stuck = 0;
    a.st.arrived = false;
    auto &in = agentIn[s];
    in.goal[0] = tx; in.goal[1] = tz; in.goal[2] = a.arriveR; in.goal[3] = (float) a.field;
    in.goal2[0] = a.maxSpeed; in.goal2[1] = (float) a.goalSeq; in.goal2[2] = a.slowR; in.goal2[3] = a.handoff;
    in.params[0] = a.radius; in.params[1] = a.accel; in.params[2] = a.decel;
    agentInDirty = true;
}

void UnitSimGPU::setMaxSpeed(Object3D *obj, float sp)
{
    const int s = slotOf(obj);
    if (s < 0) return;
    if (std::fabs(agents[s].maxSpeed - sp) < 0.01f) return;
    agents[s].maxSpeed = std::max(0.1f, sp);
    agentIn[s].goal2[0] = agents[s].maxSpeed;
    agentInDirty = true;
}

void UnitSimGPU::setNotify(Object3D *obj, bool on)
{
    const int s = slotOf(obj);
    if (s >= 0) agents[s].notify = on;
}

void UnitSimGPU::drainArrivals(std::vector<unsigned int> &out)
{
    out.swap(arrivals);
    arrivals.clear();
}

void UnitSimGPU::notifyPositions(std::vector<double> &out) const
{
    out.clear();
    for (int i = 0; i < highWater; ++i) {
        const Agent &a = agents[i];
        if (!a.active || !a.notify || a.obj == nullptr) continue;
        const Vertex3D p = a.obj->getPosition();
        out.push_back((double) a.obj->getId());
        out.push_back(p.x);
        out.push_back(p.z);
    }
}

void UnitSimGPU::setSlowRadius(Object3D *obj, float r)
{
    const int s = slotOf(obj);
    if (s >= 0) agents[s].ownSlowR = r;
}

void UnitSimGPU::setIgnoreGrid(Object3D *obj, bool on)
{
    const int s = slotOf(obj);
    if (s >= 0) agents[s].noGrid = on;
}

void UnitSimGPU::setMass(Object3D *obj, float m)
{
    const int s = slotOf(obj);
    if (s < 0) return;
    agentIn[s].params[3] = std::max(m, 0.0f);
    agentInDirty = true;
}

void UnitSimGPU::setWakeScript(Object3D *obj, const std::string &script)
{
    const int s = slotOf(obj);
    if (s >= 0) agents[s].wakeScript = script;
}

void UnitSimGPU::release(Object3D *obj)
{
    const int s = slotOf(obj);
    if (s < 0) return;
    Agent &a = agents[s];
    if (!a.gpuDriven) return;
    a.gpuDriven = false;
    a.teleport = true;   // la CPU manda desde ya: la GPU toma su posición
    releaseField(a.field);
    a.field = -1;
    a.goalSeq = 0;
    auto &in = agentIn[s];
    in.goal[3] = -1.0f;
    in.goal2[1] = 0.0f;
    agentInDirty = true;
}

bool UnitSimGPU::isDriving(const Object3D *obj) const
{
    const int s = slotOf(obj);
    return s >= 0 && agents[s].gpuDriven;
}

bool UnitSimGPU::getState(const Object3D *obj, AgentState &out) const
{
    const int s = slotOf(obj);
    if (s < 0) return false;
    const Agent &a = agents[s];
    out = a.st;
    out.driving = a.gpuDriven;
    out.arrived = a.goalSeq != 0 && a.arrivedSeq == a.goalSeq;
    out.stuck = a.stuck;
    return true;
}

void UnitSimGPU::teleport(Object3D *obj)
{
    const int s = slotOf(obj);
    if (s >= 0) agents[s].teleport = true;
}

// ── Rejilla caminable y campos de flujo ──────────────────────────────────────────────────────────

void UnitSimGPU::setGrid(const Grid3D *g, float minX, float minZ, float size, int gridSize, bool force)
{
    const bool changed = g != grid || minX != wkMinX || minZ != wkMinZ || size != wkSize || gridSize != gs;
    grid = g; wkMinX = minX; wkMinZ = minZ; wkSize = std::max(0.001f, size); gs = gridSize;
    if (grid == nullptr || gs <= 0) return;
    refreshWalkMask(changed || force);
}

void UnitSimGPU::refreshWalkMask(bool force)
{
    std::vector<uint32_t> m((size_t) gs * gs);
    for (int z = 0; z < gs; ++z)
        for (int x = 0; x < gs; ++x)
            m[(size_t) z * gs + x] = grid->isCellWalkable(x, z) ? 1u : 0u;
    if (!force && m == walkMask) return;
    walkMask.swap(m);
    walkDirty = true;
}

int UnitSimGPU::worldToCell(float x, float z) const
{
    if (gs <= 0) return -1;
    int gx = (int) std::floor((x - wkMinX) / wkSize * (float) gs);
    int gz = (int) std::floor((z - wkMinZ) / wkSize * (float) gs);
    gx = std::clamp(gx, 0, gs - 1);
    gz = std::clamp(gz, 0, gs - 1);
    if (!walkMask.empty() && walkMask[(size_t) gz * gs + gx] == 0u) {
        // meta en un obstáculo: la celda libre más cercana (anillos de hasta 10)
        for (int r = 1; r <= 10; ++r) {
            int best = -1; int bestD = 1 << 30;
            for (int dz = -r; dz <= r; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
                    const int nx = gx + dx, nz = gz + dz;
                    if (nx < 0 || nz < 0 || nx >= gs || nz >= gs) continue;
                    if (walkMask[(size_t) nz * gs + nx] == 0u) continue;
                    const int d = dx * dx + dz * dz;
                    if (d < bestD) { bestD = d; best = nz * gs + nx; }
                }
            }
            if (best >= 0) return best;
        }
    }
    return gz * gs + gx;
}

int UnitSimGPU::requestField(float gx, float gz)
{
    const int cell = worldToCell(gx, gz);
    if (cell < 0) return -1;
    for (int f = 0; f < MAX_FIELDS; ++f) {
        if (fields[f].used && fields[f].goalCell == cell) {
            fields[f].refs++;
            fields[f].lastFrame = frame;
            return f;
        }
    }
    int pick = -1;
    for (int f = 0; f < MAX_FIELDS; ++f) if (!fields[f].used) { pick = f; break; }
    if (pick < 0) {   // el menos usado sin referencias
        uint64_t oldest = UINT64_MAX;
        for (int f = 0; f < MAX_FIELDS; ++f)
            if (fields[f].refs <= 0 && fields[f].lastFrame < oldest) { oldest = fields[f].lastFrame; pick = f; }
    }
    if (pick < 0) return -1;   // todos en uso: esa unidad irá en línea recta
    fields[pick].used = true;
    fields[pick].goalCell = cell;
    fields[pick].refs = 1;
    fields[pick].lastFrame = frame;
    resetField(pick);
    return pick;
}

void UnitSimGPU::releaseField(int f)
{
    if (f < 0 || f >= MAX_FIELDS) return;
    if (fields[f].refs > 0) fields[f].refs--;
}

void UnitSimGPU::resetField(int f)
{
    fields[f].iters = 0;
    if (!glReady || bFields == 0 || fieldsGs != gs || gs <= 0) return;   // se rehace al subir la rejilla
    const size_t n = (size_t) gs * gs;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bFields);
    const uint32_t inf = INF;
    glClearBufferSubData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, (GLintptr) (f * n * 4), (GLsizeiptr) (n * 4), GL_RED_INTEGER, GL_UNSIGNED_INT, &inf);
    const uint32_t zero = 0;
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, (GLintptr) ((f * n + (size_t) fields[f].goalCell) * 4), 4, &zero);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

// ── Frame ────────────────────────────────────────────────────────────────────────────────────────

void UnitSimGPU::beginFrame()
{
    if (!isEnabled() || !glReady) return;
    applyReadback();
}

void UnitSimGPU::applyReadback()
{
    Readback &r = rb[rbWrite ^ 1];
    if (r.fence == nullptr) return;
    GLenum res = glClientWaitSync(r.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
    if (res == GL_TIMEOUT_EXPIRED) res = glClientWaitSync(r.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 20000000);   // 20 ms como mucho
    if (res == GL_TIMEOUT_EXPIRED || res == GL_WAIT_FAILED) return;   // se intenta en el frame siguiente
    glDeleteSync(r.fence);
    r.fence = nullptr;

    const int n = r.count;
    static std::vector<SimGPU> simTmp;
    static std::vector<uint32_t> evTmp;
    const SimGPU *sim = nullptr;
    const uint32_t *ev = nullptr;
    if (persistent) {
        sim = static_cast<const SimGPU *>(r.simPtr);
        ev = static_cast<const uint32_t *>(r.evPtr);
    } else {
        simTmp.resize(std::max(1, n));
        evTmp.resize(4 + MAX_EVENTS * 4);
        glBindBuffer(GL_COPY_READ_BUFFER, r.simBuf);
        if (n > 0) glGetBufferSubData(GL_COPY_READ_BUFFER, 0, (GLsizeiptr) n * sizeof(SimGPU), simTmp.data());
        glBindBuffer(GL_COPY_READ_BUFFER, r.evBuf);
        glGetBufferSubData(GL_COPY_READ_BUFFER, 0, (GLsizeiptr) evTmp.size() * 4, evTmp.data());
        glBindBuffer(GL_COPY_READ_BUFFER, 0);
        sim = simTmp.data();
        ev = evTmp.data();
    }

    int applied = 0, teleports = 0;
    for (int i = 0; i < n; ++i) {
        Agent &a = agents[i];
        if (!a.active || a.uid != r.uid[i] || a.obj == nullptr) continue;
        const SimGPU &s = sim[i];
        a.st.vx = s.vel[0]; a.st.vz = s.vel[1]; a.st.clip = s.vel[2]; a.st.animT = s.vel[3];
        a.st.heading = s.pos[2] * 57.29577951f;
        Object3D *obj = a.obj;
        Vertex3D p = obj->getPosition();
        if (a.gpuDriven && r.gpu[i] != 0) {
            if (a.teleport) continue;   // la CPU la acaba de recolocar: manda la CPU hasta la próxima subida
            if (a.hasLast && (std::fabs(p.x - a.lastX) > 0.05f || std::fabs(p.z - a.lastZ) > 0.05f)) {
                a.teleport = true;   // alguien la movió por su cuenta (script, empujón, salto): la GPU parte de ahí
                ++teleports;
                continue;
            }
            p.x = s.pos[0];
            p.z = s.pos[1];
            obj->setPosition(p);
            a.lastX = p.x; a.lastZ = p.z; a.hasLast = true;
            if (cfg.applyRotation && (s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1]) > 0.0025f)
                obj->setRotation(M3::getMatrixRotationForEulerAngles(0.0f, a.st.heading, 0.0f));
            ++applied;
        } else if (!a.gpuDriven && r.gpu[i] == 0) {
            const float dx = s.pp[2], dz = s.pp[3];
            if ((dx != 0.0f || dz != 0.0f) && std::fabs(dx) < 1.0f && std::fabs(dz) < 1.0f) {
                p.x += dx; p.z += dz;
                obj->setPosition(p);
                ++applied;
            }
        }
    }

    const int evN = (int) std::min<uint32_t>(ev[0], (uint32_t) MAX_EVENTS);
    for (int k = 0; k < evN; ++k) {
        const uint32_t *e = ev + 4 + k * 4;
        const int i = (int) e[0];
        if (i < 0 || i >= n) continue;
        Agent &a = agents[i];
        if (!a.active || a.uid != r.uid[i] || e[2] != a.goalSeq) continue;
        if (e[1] == EV_ARRIVED) a.arrivedSeq = e[2];
        else if (e[1] == EV_STUCK) a.stuck = (int) e[3];
        if (!a.wakeScript.empty() && a.obj != nullptr) a.obj->setScriptTickRate(0, a.wakeScript);
        if (a.notify && a.obj != nullptr) arrivals.push_back(a.obj->getId());
    }
    stats.events = evN;
    stats.applied = applied;
    stats.teleports = teleports;
}

void UnitSimGPU::step(float dt)
{
    if (!isEnabled()) return;
    initGL();
    if (!glReady) return;
    ++frame;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    dt = std::min(dt, 0.1f);

    // Rejilla caminable nueva: buffers de rejilla y campos
    if (walkDirty && gs > 0) {
        walkDirty = false;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bWalk);
        glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr) walkMask.size() * 4, walkMask.data(), GL_DYNAMIC_DRAW);
        if (fieldsGs != gs) {
            fieldsGs = gs;
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, bFields);
            glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr) MAX_FIELDS * gs * gs * 4, nullptr, GL_DYNAMIC_DRAW);
        }
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        for (int f = 0; f < MAX_FIELDS; ++f) if (fields[f].used) resetField(f);
    }

    // Pase 1 (CPU): posiciones y flags de este frame
    int active = 0, driven = 0;
    for (int i = 0; i < highWater; ++i) {
        Agent &a = agents[i];
        uint32_t fl = 0;
        if (a.active && a.obj != nullptr) {
            fl |= F_ACTIVE;
            if (a.gpuDriven) { fl |= F_GPU; ++driven; }
            if (a.teleport) fl |= F_TELEPORT;
            if (a.fresh) fl |= F_FRESH;
            if (a.noGrid) fl |= F_NOGRID;
            const Vertex3D &p = a.obj->getPosition();
            inPos[i * 4 + 0] = p.x; inPos[i * 4 + 1] = p.y; inPos[i * 4 + 2] = p.z;
            if (a.teleport) { a.lastX = p.x; a.lastZ = p.z; a.hasLast = true; }
            a.teleport = false;
            a.fresh = false;
            ++active;
        }
        inPos[i * 4 + 3] = bitsToFloat(fl);
    }
    stats.agents = active;
    stats.gpuDriven = driven;
    int liveFields = 0;
    for (auto &f : fields) if (f.used && f.refs > 0) ++liveFields;
    stats.fields = liveFields;
    if (highWater == 0) return;

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bInPos);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr) highWater * 16, inPos.data());
    if (agentInDirty) {
        agentInDirty = false;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bAgents);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr) highWater * sizeof(AgentInGPU), agentIn.data());
    }
    // Coches: las amenazas que ha medido el CrowdSolver en este mismo frame (corre justo antes)
    int nHaz = 0;
    if (cfg.hazardEnabled) {
        nHaz = Brakeza::get()->getCrowd().exportHazards(hazardData, MAX_HAZARDS);
        if (nHaz > 0) {
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, bHazards);
            glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr) nHaz * 32, hazardData.data());
        }
    }
    stats.hazards = nHaz;
    const uint32_t zero4[4] = { 0, 0, 0, 0 };
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bEvents);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, zero4);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    const GLuint binds[] = { bInPos, bAgents, bSims, bCellCount, bCellStart, bSorted, bUnitCell, bWalk, bFields, bEvents, bHazards };
    for (GLuint k = 0; k < 11; ++k) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, k, binds[k]);

    const GLuint gAgents = groupsFor(highWater, 64);
    auto use = [&](Prog p) {
        glUseProgram(programs[p]);
        setCommonUniforms(programs[p], dt);
        return programs[p];
    };

    // Campos de flujo: unas cuantas oleadas por frame en los campos que aún no cubren la rejilla
    if (grid != nullptr && gs > 0 && fieldsGs == gs) {
        const GLuint p = use(P_RELAX);
        const GLint locBase = glGetUniformLocation(p, "uFieldBase");
        const int maxIters = gs * 3;
        const GLuint gCells = groupsFor(gs * gs, 256);
        for (int f = 0; f < MAX_FIELDS; ++f) {
            if (!fields[f].used || fields[f].refs <= 0 || fields[f].iters >= maxIters) continue;
            glUniform1ui(locBase, (GLuint) (f * gs * gs));
            const int k = std::min(cfg.relaxPerFrame, maxIters - fields[f].iters);
            for (int it = 0; it < k; ++it) dispatch(P_RELAX, gCells);
            fields[f].iters += k;
        }
    }

    use(P_UPLOAD);
    dispatch(P_UPLOAD, gAgents);

    use(P_CLEAR);
    dispatch(P_CLEAR, groupsFor(BUCKETS, 256));
    use(P_COUNT);
    dispatch(P_COUNT, gAgents);
    use(P_SCAN);
    dispatch(P_SCAN, 1);
    use(P_SCATTER);
    dispatch(P_SCATTER, gAgents);

    {
        const GLuint p = use(P_STEER);
        glUniform1f(glGetUniformLocation(p, "uSepGain"), cfg.sepGain);
        glUniform1f(glGetUniformLocation(p, "uSepRange"), cfg.sepRange);
        glUniform1f(glGetUniformLocation(p, "uStiff"), cfg.stiffness);
        glUniform1f(glGetUniformLocation(p, "uMaxPush"), cfg.maxPush);
        glUniform1ui(glGetUniformLocation(p, "uHazards"), (GLuint) nHaz);
        glUniform1f(glGetUniformLocation(p, "uHzMargin"), cfg.hazardMargin);
        dispatch(P_STEER, gAgents);
    }
    {
        const GLuint p = use(P_INTEGRATE);
        glUniform1f(glGetUniformLocation(p, "uTurnRate"), cfg.turnRate);
        glUniform1f(glGetUniformLocation(p, "uStuckTime"), cfg.stuckTime);
        glUniform1f(glGetUniformLocation(p, "uStuckDist"), cfg.stuckDist);
        glUniform1ui(glGetUniformLocation(p, "uHazards"), (GLuint) nHaz);
        glUniform4f(glGetUniformLocation(p, "uHz"), cfg.hazardHorizon, cfg.hazardFleeSpeed, cfg.hazardFleeFloor, cfg.hazardMargin);
        dispatch(P_INTEGRATE, gAgents);
    }
    {
        const GLuint p = use(P_ANIM);
        glUniform1f(glGetUniformLocation(p, "uIdleMax"), cfg.idleMax);
        glUniform1f(glGetUniformLocation(p, "uRunMin"), cfg.runMin);
        glUniform1f(glGetUniformLocation(p, "uWalkRef"), cfg.walkRef);
        glUniform1f(glGetUniformLocation(p, "uRunRef"), cfg.runRef);
        dispatch(P_ANIM, gAgents);
    }

    for (GLuint k = 0; k < 11; ++k) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, k, 0);
    Components::get()->Render()->setLastProgramUsed(programs[P_ANIM]);

    // Copia para la CPU (se lee al empezar el frame siguiente)
    Readback &r = rb[rbWrite];
    if (r.fence != nullptr) { glDeleteSync(r.fence); r.fence = nullptr; }
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
    glBindBuffer(GL_COPY_READ_BUFFER, bSims);
    glBindBuffer(GL_COPY_WRITE_BUFFER, r.simBuf);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, (GLsizeiptr) highWater * sizeof(SimGPU));
    glBindBuffer(GL_COPY_READ_BUFFER, bEvents);
    glBindBuffer(GL_COPY_WRITE_BUFFER, r.evBuf);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 16 + (GLsizeiptr) MAX_EVENTS * 16);
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    if (persistent) glMemoryBarrier(GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT);
    r.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    r.count = highWater;
    for (int i = 0; i < highWater; ++i) {
        r.uid[i] = agents[i].active ? agents[i].uid : 0;
        r.gpu[i] = agents[i].gpuDriven ? 1 : 0;
    }
    rbWrite ^= 1;
}
