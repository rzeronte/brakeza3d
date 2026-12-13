/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_ANIMATIONLOD_H
#define BRAKEZA3D_ANIMATIONLOD_H

// LOD de animación: las mallas animadas pequeñas en pantalla recalculan su pose (jerarquía de huesos + matrices) menos veces por
// segundo. El reloj de la animación NO se toca (corre cada frame: isAnimationEnds(), muertes, etc. siguen exactos); lo único que
// se reutiliza entre dos evaluaciones es la última pose. Se decide por el tamaño proyectado del objeto en pantalla, así que
// funciona igual con cámara cenital (RTS), en tercera persona o con zoom.
//
// Ajustes globales (menú Render > Animation LOD, bloque "animationLOD" del JSON del proyecto, tabla Lua AnimationLOD) y un modo por
// objeto (inspector de Mesh3DAnimation, obj:setAnimLODMode). Apagado por defecto: sin tocar nada el motor se comporta como siempre.

struct AnimationLODSettings
{
    bool  enabled      = false;
    // Altura proyectada del objeto en píxeles de la resolución de render (diámetro de su esfera envolvente)
    float fullDetailPx = 140.0f;   // >= : pose en cada frame
    float farPx        = 50.0f;    // <  : pose a farHz; entre farPx y fullDetailPx: a midHz
    float midHz        = 30.0f;
    float farHz        = 12.0f;
};

enum class AnimLODMode : int
{
    Auto = 0,   // sigue los ajustes globales
    Off  = 1    // este objeto se anima siempre a pleno ritmo (héroe, protagonistas, cinemáticas)
};

enum class AnimLODTier : int
{
    Full     = 0,
    Mid      = 1,
    Far      = 2,
    Disabled = 3   // LOD apagado, objeto en modo Off o con una razón para ir a pleno ritmo (colliders de huesos, seleccionado...)
};

// Contadores de UN frame (el de la última pasada completa de objetos). evaluated + held = objetos animados visibles.
struct AnimationLODFrameStats
{
    int tierFull = 0, tierMid = 0, tierFar = 0, disabled = 0;
    int evaluated = 0;   // poses recalculadas
    int held = 0;        // poses reutilizadas (ahorro)
};

#endif //BRAKEZA3D_ANIMATIONLOD_H
