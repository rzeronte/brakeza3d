/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_SHADEROGLCOMPUTEPARTICLES_H
#define BRAKEZA3D_SHADEROGLCOMPUTEPARTICLES_H

#include "Base/ShaderBaseCompute.h"
#include "../Render/ParticlesContext.h"
#include "../Render/Color.h"
#include <glm/vec3.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>

#define NUM_GPU_PARTICLES 1024
#define GPU_PARTICLES_WORK_GROUP 64

// Parámetros de un paso de simulación de un emisor (lo que no está en ParticlesContext)
struct ParticleSimParams {
    GLuint ssbo = 0;               // estado de las partículas (OCParticle[NUM_GPU_PARTICLES])
    GLuint meshSSBO = 0;           // triángulos de la malla de emisión (EmitterShape::MESH); 0 = ninguna
    int    meshTriCount = 0;
    glm::mat4 meshModel = glm::mat4(1.0f);
    glm::vec3 origin = glm::vec3(0.0f);
    glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);   // eje de emisión, unitario
    glm::mat3 emitterBasis = glm::mat3(1.0f);       // ejes locales del emisor en el mundo
    float deltaTime = 0.0f;
    unsigned int seed = 0;
    int   spawnCount = 0;
    int   spawnHead = 0;
    float spiralPhase = 0.0f;
    float spiralStep = 0.0f;
    int   spiralArmStart = 0;
    bool  useShape = false;
};

class ShaderOGLComputeParticles : public ShaderBaseCompute {
    GLint uNumParticles = -1, uSpawnCount = -1, uSpawnHead = -1, uSeed = -1, uDeltaTime = -1;
    GLint uOrigin = -1, uAxis = -1, uEmitterBasis = -1;
    GLint uGravity = -1, uParticleLifespan = -1, uSmokeAngleRange = -1, uMinVelocity = -1, uMaxVelocity = -1;
    GLint uAlphaMin = -1, uAlphaMax = -1, uPositionNoise = -1, uVelocityNoise = -1, uDeceleration = -1, uParticleSizeScale = -1;
    GLint uRotationRandomStart = -1, uRotationSpeedMin = -1, uRotationSpeedMax = -1, uRotationRandomDir = -1;
    GLint uSwirlSpeed = -1, uSwirlPull = -1, uSpiralRadialSpeed = -1, uSpiralArms = -1;
    GLint uSpiralPhase = -1, uSpiralStep = -1, uSpiralArmStart = -1;
    GLint uUseShape = -1, uShapeType = -1, uShapeRadius = -1, uShapeHeight = -1, uShapeTubeRadius = -1, uShapeSize = -1;
    GLint uShapeSurfaceOnly = -1, uShapeOutward = -1, uMeshTriCount = -1, uMeshModel = -1;
public:
    ShaderOGLComputeParticles();
    void LoadUniforms() override;

    // Nace (según spawnCount/spawnHead) y simula un frame de todas las partículas del emisor en la GPU
    void simulate(const ParticleSimParams &params, const ParticlesContext &ctx);
};

#endif //BRAKEZA3D_SHADEROGLCOMPUTEPARTICLES_H
