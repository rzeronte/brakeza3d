#version 430
// Cabecera comun de los pases de UnitSimGPU (ver include/Misc/UnitSimGPU.h). El motor la antepone a cada UnitSim_*.cs.
// Una entrada por unidad en cada buffer (indice = hueco estable de la unidad en UnitSimGPU).

struct AgentIn {
    vec4 goal;     // tx, tz, radio de llegada, campo de flujo (-1 = ninguno)
    vec4 goal2;    // velocidad maxima, secuencia de la meta (0 = sin meta), radio de frenado, distancia de relevo (directo a la meta)
    vec4 params;   // radio, aceleracion, frenado, peso fijo en la separacion (0 = automatico)
};

struct Sim {
    vec4 pos;      // x, z, rumbo (rad, atan(vx, vz)), tiempo acumulado de atasco
    vec4 vel;      // vx, vz, clip de animacion (0 reposo, 1 andar, 2 correr), tiempo del clip
    vec4 misc;     // x, z de referencia del atasco, intentos de atasco, secuencia de la meta alcanzada
    vec4 pp;       // x, z al empezar el frame, desplazamiento aplicado (unidades conducidas por la CPU)
    vec4 steer;    // velocidad deseada xz, empuje de separacion xz
    vec4 extra;    // ultima secuencia de meta vista, -, -, -
};

layout(std430, binding = 0) buffer InPosBuf    { vec4 inPos[]; };        // x, y, z de la CPU + flags (bits en w)
layout(std430, binding = 1) buffer AgentsBuf   { AgentIn agents[]; };
layout(std430, binding = 2) buffer SimsBuf     { Sim sims[]; };
layout(std430, binding = 3) buffer CellCountBuf{ uint cellCount[]; };
layout(std430, binding = 4) buffer CellStartBuf{ uint cellStart[]; };
layout(std430, binding = 5) buffer SortedBuf   { uint sortedIdx[]; };
layout(std430, binding = 6) buffer UnitCellBuf { uvec2 unitCell[]; };
layout(std430, binding = 7) buffer WalkBuf     { uint walk[]; };
layout(std430, binding = 8) buffer FieldsBuf   { uint fields[]; };
layout(std430, binding = 9) buffer EventsBuf   { uint evCount; uint evPad0; uint evPad1; uint evPad2; uvec4 events[]; };
// Coches (amenazas del CrowdSolver): a = x, z, rumbo x, rumbo z; b = semilargo, semiancho, rapidez, -
struct Hazard { vec4 a; vec4 b; };
layout(std430, binding = 10) buffer HazardsBuf { Hazard hazards[]; };

uniform uint  uCount;       // huecos en uso (activos o no)
uniform float uDt;
uniform int   uGs;          // lado de la rejilla caminable (celdas)
uniform vec3  uWk;          // minX, minZ, lado del mundo de la rejilla caminable
uniform int   uHasGrid;
uniform float uCell;        // lado de la celda de vecinos (u)
uniform uint  uMaxEvents;

const uint BUCKETS    = 8192u;
const uint INF        = 0xFFFFFFFFu;
const uint F_ACTIVE   = 1u;
const uint F_GPU      = 2u;   // la mueve la GPU (si no, la mueve la CPU y aqui solo se separa)
const uint F_TELEPORT = 4u;   // la CPU la ha puesto en otro sitio: la GPU toma la posicion de la CPU
const uint F_FRESH    = 8u;   // alta nueva
const uint F_NOGRID   = 16u;  // no choca con la rejilla caminable (civiles)
const float PI = 3.14159265358979;

uint flagsOf(uint i) { return floatBitsToUint(inPos[i].w); }
bool isActive(uint i) { return (flagsOf(i) & F_ACTIVE) != 0u; }
bool isGpu(uint i) { return (flagsOf(i) & F_GPU) != 0u; }

ivec2 cellOf(vec2 p) { return ivec2(floor(p / uCell)); }
uint bucketOf(ivec2 c) { return ((uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u)) & (BUCKETS - 1u); }

ivec2 wkCell(vec2 p) {
    float gs = float(uGs);
    return clamp(ivec2(floor((p - uWk.xy) / uWk.z * gs)), ivec2(0), ivec2(uGs - 1));
}
int wkIndex(ivec2 c) { return c.y * uGs + c.x; }
bool walkableCell(ivec2 c) {
    if (c.x < 0 || c.y < 0 || c.x >= uGs || c.y >= uGs) return false;
    return walk[wkIndex(c)] != 0u;
}
bool walkableAt(vec2 p) {
    if (uHasGrid == 0) return true;
    return walk[wkIndex(wkCell(p))] != 0u;
}
vec2 wkCellCenter(ivec2 c) { return uWk.xy + (vec2(c) + 0.5) * (uWk.z / float(uGs)); }

// Una unidad en marcha (con meta pendiente) pesa 1; parada o quieta pesa 4: la que se mueve cede ante la parada
float massOf(uint j) {
    if (agents[j].params.w > 0.0) return agents[j].params.w;   // peso fijo (civiles: 1)
    if (isGpu(j)) {
        float seq = agents[j].goal2.y;
        return (seq > 0.0 && sims[j].misc.w != seq) ? 1.0 : 4.0;
    }
    return (dot(sims[j].vel.xy, sims[j].vel.xy) > 0.16) ? 1.0 : 4.0;
}

void emitEvent(uint i, uint type, uint seq, uint extra) {
    uint k = atomicAdd(evCount, 1u);
    if (k < uMaxEvents) events[k] = uvec4(i, type, seq, extra);
}
