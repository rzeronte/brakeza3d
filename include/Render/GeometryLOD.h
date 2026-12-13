/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_GEOMETRYLOD_H
#define BRAKEZA3D_GEOMETRYLOD_H

#include <cstdint>
#include <vector>
#include <GL/glew.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

// LOD de geometría: Mesh3D y Mesh3DAnimation se dibujan con una versión simplificada de cada submesh cuando ocupan poco en pantalla.
// Los niveles se generan solos (simplificación de aristas de meshoptimizer, third_party/meshoptimizer) la primera vez que un objeto
// los necesita, y viven en el recurso compartido del modelo (ModelData / AnimationData): todas las instancias del mismo fichero los
// reutilizan y se liberan con él. El nivel 0 es la malla original, que no se toca.
//  - Estáticos: cada nivel es un buffer de vértices compacto + EBO.
//  - Animados: cada nivel es un stream expandido (3 vértices por triángulo, como el original) con sus pesos de hueso, así que el
//    skinning instanciado del vertex shader funciona igual; solo cambian los buffers que se enlazan.
// Se decide por el tamaño proyectado del objeto (como el LOD de animación), con histéresis para que no parpadee entre niveles.
// Ajustes globales (menú Render > LOD > Geometry LOD, bloque "geometryLOD" del JSON del proyecto, tabla Lua GeometryLOD) y un modo por
// objeto (inspector, obj:setGeometryLODMode). Apagado por defecto: sin tocar nada el motor se comporta como siempre.
// Solo afecta al pase de color principal; picking, sombras, contornos y cadenas de shaders de objeto siguen usando la malla original.

struct VertexBoneData;

constexpr int GEOMETRY_LOD_MAX_LEVELS = 4;

struct GeometryLODSettings
{
    bool  enabled = false;
    int   levels = 3;                                  // niveles extra por encima del original (1..4)
    // Fracción de índices que conserva cada nivel respecto al original
    float ratio[GEOMETRY_LOD_MAX_LEVELS] = {0.50f, 0.25f, 0.12f, 0.06f};
    // Tamaño proyectado (px de la resolución de render) por debajo del cual se pasa a ese nivel; decreciente
    float px[GEOMETRY_LOD_MAX_LEVELS]    = {220.0f, 110.0f, 50.0f, 25.0f};
    float maxError   = 0.05f;                          // error geométrico máximo permitido, relativo al tamaño del submesh
    int   minTriangles = 300;                          // submeshes con menos triángulos no generan LOD
    float hysteresis = 0.15f;                          // margen relativo para volver a un nivel más detallado
    float buildBudgetMs = 4.0f;                        // tiempo máximo por frame generando niveles (hilo principal)
};

enum class GeometryLODMode : int
{
    Auto = 0,   // sigue los ajustes globales
    Off  = 1    // este objeto se dibuja siempre con su malla original (héroe, protagonistas, cinemáticas)
};

// Una versión simplificada de un submesh, ya en GPU. Los buffers son del nivel, no se comparten con el original.
struct GeometryLODLevel
{
    GLuint vertexBuffer = 0;
    GLuint uvBuffer = 0;
    GLuint normalBuffer = 0;
    GLuint vertexBoneDataBuffer = 0;   // solo animados
    GLuint indexBuffer = 0;            // solo estáticos
    GLsizei vertexCount = 0;           // estáticos: vértices únicos; animados: stream expandido
    GLsizei indexCount = 0;            // 0 en animados (se dibujan sin índices)
    int triangles = 0;
    float error = 0.0f;                // error de la simplificación (relativo)
};

// Niveles de un submesh, dentro del recurso compartido del modelo
struct GeometryLODSet
{
    bool built = false;                // ya se intentó con la generación indicada (puede haber salido sin niveles)
    int generation = -1;
    int originalTriangles = 0;
    std::vector<GeometryLODLevel> levels;   // levels[k] = nivel k+1
};

struct GeometryLODFrameStats
{
    int objects[GEOMETRY_LOD_MAX_LEVELS + 1] = {};   // objetos por nivel (0 = original)
    int forced = 0;                    // objetos que van al original por modo Off o por no tener LOD
    long long trianglesDrawn = 0;      // triángulos encolados con el LOD aplicado
    long long trianglesFull = 0;       // los que serían sin LOD
};

class Mesh3D;

class GeometryLOD
{
public:
    static GeometryLODSettings settings;
    static GeometryLODFrameStats stats;       // el frame que acaba de terminar
    static GeometryLODFrameStats statsCur;    // el que se está recorriendo
    static int generation;                    // sube al cambiar ratios/errores: los niveles se regeneran
    static int levelsBuilt;                   // niveles generados desde el arranque (diagnóstico)
    static double buildSecondsTotal;

    static void BeginFrame();                 // cierra las estadísticas del frame anterior y reinicia el presupuesto
    static void Sanitize();                   // deja los ajustes en un rango válido
    static void Invalidate()                  { ++generation; }

    // Tamaño proyectado actual del objeto (px de la resolución de render), con la cámara de este frame. Sirve también al inspector.
    static float ProjectedPixels(const Mesh3D *o);

    // Nivel (0 = original) con el que dibujar este objeto este frame. Actualiza lodLevel/lodPx del objeto.
    static int SelectLevel(Mesh3D *o);

    // Genera (si hace falta y hay presupuesto) los niveles de un submesh y los sube a GPU. Hilo principal.
    // bones != nullptr => animado (stream expandido con pesos). Devuelve true si el submesh tiene niveles listos.
    static bool EnsureBuilt(GeometryLODSet &set,
                            const std::vector<glm::vec4> &vertices, const std::vector<glm::vec3> &normals,
                            const std::vector<glm::vec2> &uvs, const std::vector<VertexBoneData> *bones);

    // Libera los buffers GPU de los niveles (destructor del recurso compartido o regeneración). Hilo principal.
    static void Release(GeometryLODSet &set);

    [[nodiscard]] static bool HasBudget();
};

#endif //BRAKEZA3D_GEOMETRYLOD_H
