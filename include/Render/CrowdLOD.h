/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_CROWDLOD_H
#define BRAKEZA3D_CROWDLOD_H

#include <algorithm>

// LOD por densidad: un agente del CrowdSolver que está DENTRO de un grupo apretado (muchas vecinas cerca y repartidas en todas
// direcciones) baja su detalle un escalón más de lo que le toca por tamaño en pantalla. En un amasijo nadie nota que la pose de las
// unidades de en medio se recalcule menos o que su malla sea más simple; las del borde, que son las que se ven, quedan igual.
//
// - Quién está "dentro": el CrowdSolver cuenta, en cada step, las vecinas a menos de `range` y en cuántos de 8 sectores (45 grados)
//   alrededor hay alguna. Entra en el grupo con >= enterNeighbors vecinas y >= interiorSectors sectores ocupados; sale con menos de
//   exitNeighbors vecinas o con dos sectores menos (histéresis: no parpadea al entrar y salir).
// - Qué baja: animación `animDrop` escalones (pleno -> medio -> lejos -> crowdHz) y geometría `geoDrop` niveles.
// - Nunca baja: objetos que ocupan >= keepPx en pantalla (primer plano), seleccionados y los que tengan el LOD en modo Off.
//
// Ajustes globales (menú Render > LOD > Crowd LOD, bloque "crowdLOD" del JSON del proyecto, tabla Lua CrowdLOD). Apagado por defecto.
// Solo afecta a objetos dados de alta como agentes en el CrowdSolver (Crowd.add).

struct CrowdLODSettings
{
    bool  enabled         = false;
    float range           = 3.0f;    // u: radio en el que se cuentan vecinas
    int   enterNeighbors  = 6;       // vecinas para entrar en el grupo
    int   exitNeighbors   = 4;       // por debajo de esto sale
    int   interiorSectors = 7;       // sectores (de 8) con alguna vecina para contar como interior; sale con 2 menos
    int   animDrop        = 1;       // escalones de animación que baja (0..3)
    float crowdHz         = 8.0f;    // ritmo de pose del escalón extra, por debajo del "lejos"
    int   geoDrop         = 1;       // niveles de geometría que baja (0..2)
    float keepPx          = 160.0f;  // a partir de este tamaño en pantalla nunca baja (primer plano)
};

struct CrowdLODFrameStats
{
    int agents   = 0;   // agentes evaluados por el CrowdSolver
    int interior = 0;   // de ellos, dentro de un grupo
    int animDropped = 0;   // mallas animadas a las que se bajó la animación
    int geoDropped  = 0;   // objetos a los que se bajó la geometría
};

class CrowdLOD
{
public:
    static inline CrowdLODSettings settings;
    static inline CrowdLODFrameStats stats;      // el frame que acaba de terminar
    static inline CrowdLODFrameStats statsCur;   // el que se está recorriendo

    static void BeginFrame() { stats = statsCur; statsCur = {}; }
    static void Sanitize()
    {
        auto &c = settings;
        c.range           = std::max(c.range, 0.5f);
        c.enterNeighbors  = std::max(c.enterNeighbors, 1);
        c.exitNeighbors   = std::clamp(c.exitNeighbors, 0, c.enterNeighbors);
        c.interiorSectors = std::clamp(c.interiorSectors, 1, 8);
        c.animDrop        = std::clamp(c.animDrop, 0, 3);
        c.crowdHz         = std::max(c.crowdHz, 1.0f);
        c.geoDrop         = std::clamp(c.geoDrop, 0, 2);
        c.keepPx          = std::max(c.keepPx, 0.0f);
    }
};

#endif //BRAKEZA3D_CROWDLOD_H
