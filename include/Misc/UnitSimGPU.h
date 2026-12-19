/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_UNITSIMGPU_H
#define BRAKEZA3D_UNITSIMGPU_H

#include <GL/glew.h>
#include <cstdint>
#include <string>
#include <vector>

class Object3D;
class Grid3D;

// Simulación de movimiento de masas de agentes en compute shaders (OpenGL 4.3, SSBO).
//
// Cada agente ocupa un hueco estable en unos buffers por campo. Por frame, en este orden:
//   1. Subida: posiciones de los agentes que mueve la CPU, teletransportes y altas (un glBufferSubData por buffer).
//   2. Rejilla de vecinos: contar por cubo, prefijo y ordenar (counting sort).
//   3. Steering: campo de flujo (o línea recta) + separación con los vecinos + frenado al llegar.
//   4. Integrar y colisionar con la rejilla caminable; llegada y atasco como eventos.
//   5. Animación: clip por velocidad (reposo, andar, correr) y su tiempo.
// Los campos de flujo (uno por meta de orden) se calculan en la GPU por oleadas sobre la rejilla caminable, unas cuantas por frame.
//
// Vuelta a la CPU sin esperas: el resultado se copia a un buffer de lectura (persistente y mapeado si el driver lo tiene) con una valla,
// y al empezar el frame siguiente se aplica a los Object3D (posición y giro de los que mueve la GPU, empuje de separación de los que
// mueve la CPU). Un frame de retraso.
//
// La GPU no escribe estado de juego: solo posiciones, velocidades, animación y eventos (llegó, atascado). Órdenes, combate y daño
// siguen en CPU/Lua. Un agente "conducido por la CPU" (combate, persecución, héroe, vehículos) solo recibe el empuje de separación.
//
// Se enciende con --set unitSimGPU=true (o UnitSim.setEnabled en Lua). Apagado no hace ningún trabajo y el CrowdSolver sigue como siempre.
// Solo hilo principal (contexto GL).
class UnitSimGPU
{
public:
    static constexpr int MAX_AGENTS = 8192;
    static constexpr int MAX_FIELDS = 32;
    static constexpr int MAX_EVENTS = 4096;
    static constexpr int BUCKETS    = 8192;   // igual que en GLSL/UnitSim_Common.glsl
    static constexpr int MAX_HAZARDS = 2048;  // coches (amenazas del CrowdSolver) que aparta la GPU por frame

    enum EventType : uint32_t { EV_ARRIVED = 1, EV_STUCK = 2 };

    struct Config {
        float cellSize   = 2.0f;    // u: celda de la rejilla de vecinos (>= suma de radios mayor)
        float sepGain    = 0.6f;
        float sepRange   = 1.6f;
        float stiffness  = 0.8f;
        float maxPush    = 6.0f;    // u/s
        float turnRate   = 9.0f;    // rad/s
        float stuckTime  = 1.5f;    // s
        float stuckDist  = 0.5f;    // u
        float idleMax    = 0.25f;   // u/s
        float runMin     = 5.5f;    // u/s
        float walkRef    = 3.0f;    // u/s
        float runRef     = 6.0f;    // u/s
        float accel      = 8.0f;    // u/s² por defecto (moveTo puede dar otros)
        float decel      = 14.0f;
        float slowRadius = 2.5f;    // u
        float handoff    = 6.0f;    // u: a menos de esto de su puesto, la unidad deja el campo y va directa
        int   relaxPerFrame = 48;   // oleadas de campo de flujo por frame y campo
        bool  applyRotation = true; // la GPU gira los Object3D que mueve (si no, lo hace el script con UnitSim.state)
        // Coches: los agentes de la GPU se apartan de las amenazas del CrowdSolver (mismos criterios que CrowdSolver::Config::hazard*)
        bool  hazardEnabled   = true;
        float hazardHorizon   = 1.2f;   // s
        float hazardFleeSpeed = 9.0f;   // u/s
        float hazardFleeFloor = 2.5f;   // u/s
        float hazardMargin    = 0.5f;   // u
    };

    struct Stats {
        int agents = 0;       // activos
        int gpuDriven = 0;
        int fields = 0;       // campos de flujo vivos
        int events = 0;       // eventos del último frame leído
        int applied = 0;      // Object3D actualizados en el último frame
        int teleports = 0;
        int hazards = 0;      // coches subidos en el último frame
        bool persistent = false;
    };

    struct AgentState {
        float vx = 0, vz = 0, heading = 0, clip = 0, animT = 0;
        bool driving = false, arrived = false;
        int stuck = 0;
    };

private:
    struct Agent {
        Object3D *obj = nullptr;
        uint64_t uid = 0;
        bool active = false;
        bool gpuDriven = false;
        bool teleport = false;
        bool fresh = false;
        bool noGrid = false;      // no choca con la rejilla caminable (civiles: siguen rutas dibujadas a mano que cruzan calzadas)
        float radius = 0.5f;
        float accel = 8.0f, decel = 14.0f;
        // meta
        float tx = 0, tz = 0, arriveR = 0.6f, maxSpeed = 3.0f, slowR = 2.5f, handoff = 6.0f;
        int field = -1;
        uint32_t goalSeq = 0;
        // lo que vuelve de la GPU
        float lastX = 0, lastZ = 0;   // última posición escrita en el Object3D (para notar teletransportes de la CPU)
        bool hasLast = false;
        AgentState st;
        uint32_t arrivedSeq = 0;
        int stuck = 0;
        std::string wakeScript;   // script que se despierta (ritmo 0) al llegar o atascarse; vacío = ninguno
        bool notify = false;      // llegada / atasco a la lista de avisos (drainArrivals): para agentes sin script propio (civiles)
        float ownSlowR = -1.0f;   // radio de frenada propio (< 0 = el de la configuración)
    };

    struct AgentInGPU { float goal[4]; float goal2[4]; float params[4]; };
    struct SimGPU { float pos[4]; float vel[4]; float misc[4]; float pp[4]; float steer[4]; float extra[4]; };

    struct Field {
        bool used = false;
        int goalCell = -1;
        int refs = 0;
        int iters = 0;
        uint64_t lastFrame = 0;
    };

    struct Readback {
        GLuint simBuf = 0, evBuf = 0;
        void *simPtr = nullptr, *evPtr = nullptr;   // mapeados de forma persistente (o null)
        GLsync fence = nullptr;
        int count = 0;
        std::vector<uint64_t> uid;
        std::vector<uint8_t> gpu;
    };

    enum Prog { P_UPLOAD, P_CLEAR, P_COUNT, P_SCAN, P_SCATTER, P_STEER, P_INTEGRATE, P_ANIM, P_RELAX, P_COUNT_ };

    Config cfg;
    Stats stats;
    bool enabledFlag = false;
    bool unitsFlag = false;            // unidades (marcha + separación) en la GPU
    bool civsFlag = false;             // civiles en la GPU
    std::vector<unsigned int> arrivals;   // ids (Object3D::getId) con aviso de llegada o atasco pendiente de leer
    bool cliChecked = false;
    bool glReady = false;
    bool glFailed = false;
    bool persistent = false;

    std::vector<Agent> agents;
    std::vector<int> freeSlots;
    int highWater = 0;
    uint64_t nextUid = 1;
    uint32_t nextSeq = 1;

    std::vector<float> inPos;          // 4 por hueco
    std::vector<AgentInGPU> agentIn;
    bool agentInDirty = true;

    // Rejilla caminable
    const Grid3D *grid = nullptr;
    float wkMinX = 0, wkMinZ = 0, wkSize = 1;
    int gs = 0;
    std::vector<uint32_t> walkMask;
    bool walkDirty = false;
    int fieldsGs = 0;

    Field fields[MAX_FIELDS];

    GLuint programs[P_COUNT_] = {};
    GLuint bInPos = 0, bAgents = 0, bSims = 0, bCellCount = 0, bCellStart = 0, bSorted = 0, bUnitCell = 0, bWalk = 0, bFields = 0, bEvents = 0;
    GLuint bHazards = 0;
    std::vector<float> hazardData;     // 8 por coche (CrowdSolver::exportHazards)
    Readback rb[2];
    int rbWrite = 0;
    uint64_t frame = 0;

    void initGL();
    void destroyGL();
    GLuint compile(const std::string &file, const std::string &common);
    void setCommonUniforms(GLuint p, float dt) const;
    void dispatch(Prog p, GLuint groups) const;

    int slotOf(const Object3D *obj) const;
    void refreshWalkMask(bool force);
    int requestField(float gx, float gz);
    void releaseField(int f);
    void resetField(int f);
    int worldToCell(float x, float z) const;
    void applyReadback();

public:
    UnitSimGPU();
    ~UnitSimGPU();

    // Encendido: --set unitSimGPU=true al arrancar, o setEnabled en caliente
    [[nodiscard]] bool isEnabled();
    void setEnabled(bool v);
    // Qué va en la GPU: unidades y/o civiles (el sistema se enciende si va alguno). --set unitSimGPU solo da el de las unidades
    void setMode(bool units, bool civilians);
    [[nodiscard]] bool unitsOn() { return isEnabled() && unitsFlag; }
    [[nodiscard]] bool civiliansOn() { return isEnabled() && civsFlag; }

    // Alta (radio en u) / baja. ~Object3D() da de baja el objeto.
    void add(Object3D *obj, float radius);
    void remove(Object3D *obj);
    [[nodiscard]] bool has(const Object3D *obj) const;
    void setRadius(Object3D *obj, float r);
    void clear();

    // La GPU lleva al agente a (tx, tz). (fgx, fgz) = meta del campo de flujo (el centro de la orden; varias unidades comparten campo).
    // useField = false: línea recta + separación (distancias cortas)
    void moveTo(Object3D *obj, float tx, float tz, float fgx, float fgz, bool useField, float maxSpeed, float arriveR, float accel, float decel);
    void setMaxSpeed(Object3D *obj, float s);
    // Vuelve a manos de la CPU (combate, orden de parar, vehículo...): la GPU solo la separa
    void release(Object3D *obj);
    // Script del objeto que se despierta (setScriptTickRate 0) cuando la GPU avisa de llegada o atasco: así puede dormir mientras marcha
    void setWakeScript(Object3D *obj, const std::string &script);
    // Agentes sin script (civiles): su llegada o atasco se apunta en una lista que se lee con drainArrivals (ids de Object3D)
    void setNotify(Object3D *obj, bool on);
    void drainArrivals(std::vector<unsigned int> &out);
    // Posición actual de los agentes con aviso (civiles), de 3 en 3: id, x, z
    void notifyPositions(std::vector<double> &out) const;
    // Radio de frenada propio al acercarse a la meta (0 = no frena: tramos encadenados); < 0 = el de la configuración
    void setSlowRadius(Object3D *obj, float r);
    // Peso fijo en la separación (0 = automático: 1 en marcha, 4 parado). Civiles = 1: el que espera en un bordillo cede al que pasa
    void setMass(Object3D *obj, float m);
    // true = el agente no choca con la rejilla caminable (la del pathfinding). Civiles: sus rutas cruzan calles que la rejilla no deja pisar
    void setIgnoreGrid(Object3D *obj, bool on);
    [[nodiscard]] bool isDriving(const Object3D *obj) const;
    [[nodiscard]] bool getState(const Object3D *obj, AgentState &out) const;
    // La CPU ha puesto al agente en otro sitio: la GPU toma esa posición en el siguiente frame
    void teleport(Object3D *obj);

    // Rejilla caminable activa (la misma que el pathfinding). Se relee si cambian los parámetros o si force.
    void setGrid(const Grid3D *g, float minX, float minZ, float size, int gridSize, bool force);

    // Al empezar el frame (antes de los scripts): aplica el resultado del frame anterior a los Object3D
    void beginFrame();
    // Tras los scripts: sube los cambios y lanza los pases
    void step(float dt);

    Config &config() { return cfg; }
    [[nodiscard]] const Stats &getStats() const { return stats; }
    [[nodiscard]] int size() const { return stats.agents; }
};

#endif //BRAKEZA3D_UNITSIMGPU_H
