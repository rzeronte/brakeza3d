/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <algorithm>
#include <cmath>
#include "../../include/OpenGL/ShaderOGLComputeParticles.h"
#include "../../include/Brakeza.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Render/Profiler.h"
#include "../../include/Components/Components.h"

ShaderOGLComputeParticles::ShaderOGLComputeParticles()
    : ShaderBaseCompute(Config::get()->SHADERS_FOLDER + "ParticleGPU.cs")
{
}

void ShaderOGLComputeParticles::LoadUniforms()
{
    auto loc = [this](const char *name) { return glGetUniformLocation(programID, name); };

    uNumParticles = loc("numParticles");
    uSpawnCount   = loc("spawnCount");
    uSpawnHead    = loc("spawnHead");
    uSeed         = loc("seed");
    uDeltaTime    = loc("deltaTime");

    uOrigin       = loc("origin");
    uAxis         = loc("axis");
    uEmitterBasis = loc("emitterBasis");

    uGravity           = loc("gravity");
    uParticleLifespan  = loc("particleLifespan");
    uSmokeAngleRange   = loc("smokeAngleRange");
    uMinVelocity       = loc("minVelocity");
    uMaxVelocity       = loc("maxVelocity");
    uAlphaMin          = loc("alphaMin");
    uAlphaMax          = loc("alphaMax");
    uPositionNoise     = loc("positionNoise");
    uVelocityNoise     = loc("velocityNoise");
    uDeceleration      = loc("deceleration");
    uParticleSizeScale = loc("particleSizeScale");

    uRotationRandomStart = loc("rotationRandomStart");
    uRotationSpeedMin    = loc("rotationSpeedMin");
    uRotationSpeedMax    = loc("rotationSpeedMax");
    uRotationRandomDir   = loc("rotationRandomDir");

    uSwirlSpeed        = loc("swirlSpeed");
    uSwirlPull         = loc("swirlPull");
    uSpiralRadialSpeed = loc("spiralRadialSpeed");
    uSpiralArms        = loc("spiralArms");
    uSpiralPhase       = loc("spiralPhase");
    uSpiralStep        = loc("spiralStep");
    uSpiralArmStart    = loc("spiralArmStart");

    uUseShape         = loc("useShape");
    uShapeType        = loc("shapeType");
    uShapeRadius      = loc("shapeRadius");
    uShapeHeight      = loc("shapeHeight");
    uShapeTubeRadius  = loc("shapeTubeRadius");
    uShapeSize        = loc("shapeSize");
    uShapeSurfaceOnly = loc("shapeSurfaceOnly");
    uShapeOutward     = loc("shapeOutward");
    uMeshTriCount     = loc("meshTriCount");
    uMeshModel        = loc("meshModel");
}

void ShaderOGLComputeParticles::simulate(const ParticleSimParams &p, const ParticlesContext &ctx)
{
    if (programID == 0) {
        LOG_ERROR("[ShaderOGLComputeParticles] programID=0, compute shader not compiled");
        return;
    }

    glUseProgram(programID);
    Profiler::get()->incrementProgramChanges();
    Components::get()->Render()->setLastProgramUsed(programID);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, p.ssbo);
    // binding 1 siempre con algo enlazado (aunque no haya malla): el shader lo declara
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, p.meshSSBO != 0 ? p.meshSSBO : p.ssbo);

    // Escalados por frame, igual que en la ruta CPU: ruido en grados a 60 fps y frenado por frame a 60 fps
    const float velocityNoise = ctx.VELOCITY_NOISE * 0.5f * p.deltaTime * 60.0f;
    const float deceleration  = std::pow(std::max(0.0f, ctx.DECELERATION_FACTOR), p.deltaTime * 60.0f);

    setIntUniform  (uNumParticles, NUM_GPU_PARTICLES);
    setIntUniform  (uSpawnCount,   p.spawnCount);
    setIntUniform  (uSpawnHead,    p.spawnHead);
    glUniform1ui(uSeed, p.seed);
    setFloatUniform(uDeltaTime,    p.deltaTime);

    setVec3Uniform(uOrigin, p.origin);
    setVec3Uniform(uAxis,   p.axis);
    setMat3Uniform(uEmitterBasis, p.emitterBasis);

    setFloatUniform(uGravity,           ctx.GRAVITY);
    setFloatUniform(uParticleLifespan,  ctx.PARTICLE_LIFESPAN);
    setFloatUniform(uSmokeAngleRange,   static_cast<float>(ctx.SMOKE_ANGLE_RANGE));
    setFloatUniform(uMinVelocity,       ctx.MIN_VELOCITY);
    setFloatUniform(uMaxVelocity,       ctx.MAX_VELOCITY);
    setFloatUniform(uAlphaMin,          static_cast<float>(ctx.MIN_ALPHA));
    setFloatUniform(uAlphaMax,          static_cast<float>(ctx.MAX_ALPHA));
    setFloatUniform(uPositionNoise,     ctx.POSITION_NOISE);
    setFloatUniform(uVelocityNoise,     velocityNoise);
    setFloatUniform(uDeceleration,      deceleration);
    setFloatUniform(uParticleSizeScale, ctx.PARTICLE_SIZE_SCALE);

    setBoolUniform (uRotationRandomStart, ctx.ROTATION_RANDOM_START);
    setFloatUniform(uRotationSpeedMin,    ctx.ROTATION_SPEED_MIN);
    setFloatUniform(uRotationSpeedMax,    ctx.ROTATION_SPEED_MAX);
    setBoolUniform (uRotationRandomDir,   ctx.ROTATION_RANDOM_DIR);

    setFloatUniform(uSwirlSpeed,        ctx.SWIRL_SPEED);
    setFloatUniform(uSwirlPull,         ctx.SWIRL_PULL);
    setFloatUniform(uSpiralRadialSpeed, ctx.SPIRAL_RADIAL_SPEED);
    setIntUniform  (uSpiralArms,        ctx.SPIRAL_ARMS);
    setFloatUniform(uSpiralPhase,       p.spiralPhase);
    setFloatUniform(uSpiralStep,        p.spiralStep);
    setIntUniform  (uSpiralArmStart,    p.spiralArmStart);

    setBoolUniform (uUseShape,         p.useShape);
    setIntUniform  (uShapeType,        static_cast<int>(ctx.SHAPE));
    setFloatUniform(uShapeRadius,      ctx.SHAPE_RADIUS);
    setFloatUniform(uShapeHeight,      ctx.SHAPE_HEIGHT);
    setFloatUniform(uShapeTubeRadius,  ctx.SHAPE_TUBE_RADIUS);
    setVec3Uniform (uShapeSize,        glm::vec3(ctx.SHAPE_SIZE_X, ctx.SHAPE_SIZE_Y, ctx.SHAPE_SIZE_Z));
    setBoolUniform (uShapeSurfaceOnly, ctx.SHAPE_SURFACE_ONLY);
    setBoolUniform (uShapeOutward,     ctx.SHAPE_DIRECTION == EmitterShapeDirection::OUTWARD);
    setIntUniform  (uMeshTriCount,     p.meshSSBO != 0 ? p.meshTriCount : 0);
    setMat4Uniform (uMeshModel,        p.meshModel);

    dispatch((NUM_GPU_PARTICLES + GPU_PARTICLES_WORK_GROUP - 1) / GPU_PARTICLES_WORK_GROUP);
    // El mismo buffer se lee a continuación como atributos de vértice en el dibujado
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
}
