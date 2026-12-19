/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_CROWDSOLVER_H
#define BRAKEZA3D_CROWDSOLVER_H

#include <cstdint>
#include <functional>
#include <vector>

class Object3D;

// Resolución de solapes entre "agentes" (objetos con un radio) en el plano XZ. Genérico: el motor no sabe qué es un agente
// (unidad, civil, coche...), solo tiene radio, prioridad y capas.
//
// - Restricción DURA: cada frame, tras ejecutar los scripts, los pares que se solapan se separan hasta tocarse (Gauss-Seidel
//   sobre un hash espacial). Sustituye a las fuerzas suaves de separación, que pierden contra la velocidad de la unidad.
// - Prioridad: al separar un par, el de mayor prioridad se mueve menos (masa = 4^prioridad). El script sube la prioridad de
//   quien debe "mantenerse firme" (disparando, parado) y la baja de quien debe ceder; un agente de prioridad CROWD_MAX_PRIORITY no
//   cede apenas (masa 1024 frente a 1). Prioridad AUTO (-1, por defecto en Lua): la decide el motor cada frame según lo que el
//   script mueva al agente: parado (menos de autoStillSpeed durante autoStillDelay s) = autoStillPriority, en marcha =
//   autoMovingPriority. Así el que se mueve cede ante el que está parado sin que cada IA tenga que decirlo.
// - Capas: un par solo interactúa si cada uno colisiona con la capa del otro (por defecto, todo con todo).
// - La corrección por agente y frame se limita (maxPushSpeed u/s) para no teletransportar a nadie a través de una pared, y un
//   callback opcional de "caminable" revierte (o desliza en un solo eje) las correcciones que dejarían al agente en un sitio
//   prohibido.
//
// - Evasión PREDICTIVA (solo publica, no mueve): antes de la corrección dura, cada agente en marcha calcula con la velocidad
//   relativa de sus vecinos cuándo chocaría (tiempo de colisión < avoidHorizon) y hacia qué lado desviarse. El resultado es un
//   vector de velocidad (u/s, suavizado) que el script lee con Crowd.getAvoidance(obj) y suma a su velocidad deseada antes de
//   integrar. La corrección dura queda como último recurso. Quien cede se reparte por masa igual que en la corrección.
//
// Alta/baja desde Lua (Crowd.add / Crowd.remove); ~Object3D() da de baja el objeto. Sin agentes no hace ningún trabajo.
// Solo hilo principal.
//
// Además, utilidades puras de geometría para repartir puestos (formaciones, arcos de ataque) y asignarlos: no tocan agentes.
class CrowdSolver
{
public:
    static constexpr int CROWD_MAX_PRIORITY = 5;

    struct Config {
        int   iterations   = 3;       // pasadas de relajación por frame
        float maxPushSpeed = 6.0f;    // u/s máximos de corrección por agente (0 = sin límite)
        float stiffness    = 0.9f;    // fracción del solape que se corrige por pasada (0..1)
        float margin       = 0.0f;    // holgura añadida a la suma de radios
        bool  enabled      = true;
        float autoStillSpeed        = 0.4f;   // u/s por debajo de los cuales el script "no mueve" al agente
        float autoStillDelay        = 0.25f;  // s seguidos parado para pasar a prioridad de parado
        int   autoMovingPriority    = 1;
        int   autoStillPriority     = 2;
        // Evasión predictiva (ver arriba). Solo se calcula; no cambia nada hasta que un script la lea.
        bool  avoidEnabled   = true;
        float avoidHorizon   = 0.4f;    // s: solo se evitan choques previstos dentro de este tiempo
        float avoidStrength  = 3.0f;    // u/s máximos del vector de evasión por agente
        float avoidRange     = 5.0f;    // u: radio de búsqueda de vecinos (celda del hash de evasión)
        float avoidMargin    = 0.15f;   // u: holgura extra sobre la suma de radios al predecir
        float avoidSmooth    = 0.12f;   // s: constante de tiempo del suavizado del vector publicado
        float avoidMinSpeed  = 0.2f;    // u/s: por debajo, el agente se considera parado y no esquiva
        // Amenazas (hazards): rectángulos orientados que se mueven (coches...). El solver APARTA por sí mismo a los agentes que van a ser
        // alcanzados dentro de hazardHorizon, aunque estén parados (ver addHazard).
        bool  hazardEnabled   = true;
        float hazardHorizon   = 1.2f;   // s: se huye de lo que alcanzará al agente dentro de este tiempo
        float hazardFleeSpeed = 9.0f;   // u/s máximos de huida por agente (aparte del tope de la separación normal)
        float hazardMargin    = 0.5f;   // u: holgura lateral extra sobre el radio del agente y el semiancho de la amenaza
        float hazardMinSpeed  = 1.0f;   // u/s: por debajo, la amenaza conserva su último rumbo y se trata como obstáculo parado
        // Conflictos entre amenazas (coches): se predice cada una como un arco (rumbo + giro medidos) y se busca el primer solape de cajas
        // dentro de hazardConflictHorizon. Quien debe ceder (golpearía el costado del otro; empate: el más lento, luego el índice mayor) lo lee
        // con Crowd.getConflict(obj) y frena; el solver NO mueve las amenazas.
        bool  hazardConflictEnabled  = true;
        float hazardConflictHorizon  = 1.6f;   // s
        float hazardConflictMinSpeed = 6.0f;   // u/s: rapidez mínima con la que se predice un coche (uno parado en cola 'quiere' avanzar)
        float hazardConflictMargin   = 0.4f;   // u de holgura sobre las cajas
        float hazardFleeFloor = 2.5f;   // u/s: rapidez mínima de huida de quien está dentro de la franja de peligro (no esperar al último instante)
        // Alineación ("boids" sin cohesión): media de la velocidad de los vecinos del mismo grupo (setGroup) que se mueven, a menos de
        // alignRange, por alignWeight. Solo se publica (getAlignment); quien mueve al agente la suma a su velocidad deseada.
        float alignWeight = 0.25f;
        float alignRange  = 4.0f;     // u
    };

    struct Stats {
        int   agents   = 0;           // agentes activos en el último step
        int   pairs    = 0;           // pares solapados corregidos (suma de todas las pasadas)
        int   moved    = 0;           // agentes desplazados
        int   reverted = 0;           // desplazamientos anulados por el callback de caminable
        float maxPush  = 0.0f;        // mayor corrección aplicada a un agente (u)
        int   avoiding = 0;           // agentes con evasión predictiva activa en el último step
        int   fleeing  = 0;           // agentes apartados de una amenaza en el último step
        int   conflicts = 0;          // pares de amenazas con choque previsto en el último step
        int   hazards  = 0;           // amenazas activas en el último step
        float stepMs   = 0.0f;
    };

    struct Slot { float x, z; };

private:
    struct Agent {
        Object3D *obj;
        float radius;
        int priority;               // -1 = automática (ver Config::auto*)
        uint32_t layer;
        uint32_t collidesWith;
        float lastX = 0.0f, lastZ = 0.0f;   // posición final del frame anterior (para medir lo que mueve el script)
        float stillT = 0.0f;
        bool hasLast = false;
        float avoidX = 0.0f, avoidZ = 0.0f;  // evasión predictiva publicada (u/s, suavizada)
        // Amenaza (addHazard): no entra en la separación por pares; es un rectángulo orientado (semilargo en su rumbo, semiancho)
        bool  hazard = false;
        float halfL = 0.0f, halfW = 0.0f;
        float headX = 1.0f, headZ = 0.0f;    // rumbo (unitario): el de su velocidad medida cuando se mueve; si no, el último
        float omega = 0.0f;                  // giro medido del rumbo (rad/s, suavizado)
        float confTtc = -1.0f, confDist = 0.0f, confOtherSpeed = 0.0f;   // conflicto previsto: tiempo y distancia (centro) hasta el solape; <0 = ninguno
        bool  confYield = false;             // true = a este le toca ceder
        float intent = 0.0f;                 // rapidez con la que QUIERE avanzar (u/s): parada pero con ganas (un coche frenado por una unidad) sigue apartando
        uint32_t group = 0;                  // grupo de alineación (0 = ninguno: ni se alinea ni cuenta para los demás)
        float alignX = 0.0f, alignZ = 0.0f;  // alineación publicada (u/s)
    };

    struct HazardWork {
        float x, z, vx, vz, speed, hx, hz, halfL, halfW;
        uint32_t collidesWith;
        int slot = -1;
        float omega = 0.0f;
    };

    struct Work {
        Object3D *obj;
        float x, z;          // posición actual (se va corrigiendo)
        float ox, oz;        // posición de partida del frame
        float radius;
        float mass;
        uint32_t layer, collidesWith;
        float vx, vz;        // velocidad que el script dio al agente este frame (u/s); 0 si no hay frame anterior
        float flee = 0.0f;   // desplazamiento (u) de huida de amenazas este frame: se suma al tope de corrección al escribir
        uint32_t group = 0;  // grupo de alineación del agente
    };

    static constexpr uint32_t BUCKETS = 4096;   // potencia de 2

    std::vector<Agent> agents;                  // Object3D::crowdSlot = posición aquí
    std::vector<Work> work;
    std::vector<HazardWork> hazards;
    std::vector<uint32_t> bucketStart;          // BUCKETS + 1
    std::vector<uint32_t> cursor;
    std::vector<uint32_t> order;                // índices de work ordenados por cubo
    std::vector<uint32_t> cellBucket;           // cubo de cada work
    std::function<bool(float, float)> walkable;
    Config cfg;
    Stats stats;

    [[nodiscard]] static uint32_t bucketOf(int cx, int cz);

public:
    CrowdSolver();

    // Alta o actualización (si ya estaba, cambia sus valores)
    void add(Object3D *obj, float radius, int priority, uint32_t layer, uint32_t collidesWith);
    // Alta como AMENAZA: un rectángulo orientado (semilargo en su rumbo, semiancho) que se mueve por script (un coche). Cada frame el solver
    // mide su velocidad (rumbo y rapidez) y aparta lateralmente, por sí mismo y con tope propio (hazardFleeSpeed), a los agentes que choca-
    // rían con él dentro de hazardHorizon o que ya están dentro, hacia el lado caminable más cercano. Los agentes parados también huyen.
    // headX/headZ = rumbo inicial (mientras no se mueva). collidesWith = capas de agente a las que afecta.
    void addHazard(Object3D *obj, float halfLen, float halfWid, uint32_t collidesWith, float headX, float headZ);
    // Rapidez de avance deseada de una amenaza (0 = ninguna): la franja de peligro usa max(medida, deseada); así un coche frenado por una unidad la aparta
    void setHazardIntent(Object3D *obj, float speed);
    // Conflicto previsto de una amenaza con otra: ttc (s), dist (u que recorrerá su centro hasta el solape), yield (le toca ceder), otherSpeed. false = ninguno.
    [[nodiscard]] bool getConflict(const Object3D *obj, float &ttc, float &dist, bool &yield, float &otherSpeed) const;
    void remove(Object3D *obj);            // también lo llama ~Object3D()
    void clear();
    void setPriority(Object3D *obj, int priority);
    void setRadius(Object3D *obj, float radius);
    [[nodiscard]] bool has(const Object3D *obj) const;
    // Vector de evasión predictiva (u/s) calculado en el último step; (0,0) si no es agente o está desactivada
    [[nodiscard]] bool getAvoidance(const Object3D *obj, float &x, float &z) const;
    // Grupo de alineación (bando, facción...): solo se alinea con agentes de su mismo grupo; 0 = sin alineación
    void setGroup(Object3D *obj, uint32_t group);
    // Alineación (u/s) calculada en el último step; (0,0) si no es agente, no tiene grupo o está desactivada
    [[nodiscard]] bool getAlignment(const Object3D *obj, float &x, float &z) const;
    [[nodiscard]] int size() const { return (int) agents.size(); }

    Config &config() { return cfg; }
    [[nodiscard]] const Stats &getStats() const { return stats; }
    // Amenazas (coches) medidas en el último step, 8 floats cada una: x, z, rumbo x, rumbo z, semilargo, semiancho, rapidez, 0.
    // UnitSimGPU las sube a su compute shader para que los agentes de la GPU (unidades y civiles) también se aparten de los coches.
    int exportHazards(std::vector<float> &out, int maxCount) const;
    void setWalkable(std::function<bool(float, float)> fn) { walkable = std::move(fn); }

    // Una vez por frame, después de los scripts
    void step(float dt);

    // ── Geometría de puestos (sin estado) ────────────────────────────────────────────────────────
    // count puestos en un círculo de radio `radius` alrededor de (cx, cz), empezando en startAngle (rad)
    static std::vector<Slot> ringSlots(float cx, float cz, float radius, int count, float startAngle);
    // count puestos en retícula hexagonal compacta alrededor de (cx, cz), del centro hacia fuera; la retícula se orienta con
    // (dirX, dirZ) = hacia dónde "mira" la formación (la fila delantera es perpendicular a esa dirección)
    static std::vector<Slot> packedSlots(float cx, float cz, int count, float spacing, float dirX, float dirZ);
    // count puestos en arco a distancia `dist` de (tx, tz), centrados en la dirección hacia (fromX, fromZ), por orden de
    // preferencia (centro, derecha, izquierda, ...). Si el anillo se llena, siguientes anillos a dist + spacing, +2 spacing...
    static std::vector<Slot> arcSlots(float tx, float tz, float fromX, float fromZ, float dist, float spacing, int count);
    // Asigna a cada punto de `from` un puesto de `slots` (sin repetir) minimizando el recorrido de forma voraz: se toman los
    // pares más cortos primero. Devuelve, por cada punto, el índice (0-based) de su puesto, o -1 si no hay puestos suficientes.
    static std::vector<int> assignSlots(const std::vector<Slot> &from, const std::vector<Slot> &slots);
};

#endif //BRAKEZA3D_CROWDSOLVER_H
