---
sidebar_position: 7
title: Particle emitter
description: ParticleEmitter object in Brakeza3D for creating particle effects with configurable context and colors.
---

# Particle emitter
---

## ParticleEmitter object
---

**Brakeza3D** includes a dedicated object for emitting particles, called `ParticleEmitter`.

A ParticleEmitter emits 2D image-based particles according to a given configuration.

To configure a ParticleEmitter, the following parameters must be provided:

    - Position: 3D position of the particle emitter.
    - Lifetime: TTL of the particle emitter, in seconds.
    - Start Color (optional): Initial color of the particle at birth.
    - End Color (optional): Final color of the particle when it dies.
    - Context: Particle emitter context.
    - Image: Image file used by the particles.

The most important argument is the context. The context contains multiple parameters that can be
adjusted to modify the behavior of the particles. Particle emitter contexts are implemented through
the ParticlesContext object.

```lua
emitter = ObjectFactory.ParticleEmitter(
    Vertex3D.new(10, 10, 10),                       -- position
    Color.new(255, 255, 0, 255),                    -- color from
    Color.new(255, 255, 255, 255),                  -- color to
)
```

## Particle Context
---

ParticlesContext Properties:

| Parameter          | Type  | Description                                          |
|--------------------|-------|------------------------------------------------------|
| gravity            | float | Gravitational factor applied to the particles        |
| particlesByFrame   | float | Number of particles created per second               |
| particleLifespan   | float | Lifetime of each particle                            |
| angleRange         | int   | Emission cone angle for the particles                |
| minVelocity        | int   | Minimum velocity of a particle at birth              |
| maxVelocity        | int   | Maximum velocity of a particle at birth              |
| alphaMin           | int   | Minimum alpha channel value at birth                 |
| alphaMax           | int   | Maximum alpha channel value at birth                 |
| positionNoise      | int   | Random offset applied to the particle spawn position |
| velocityNoise      | int   | Random variation applied to the particle velocity    |
| decelerationFactor | float | Particle deceleration factor over time               |
| particleSizeScale  | float | Multiplier of the base particle size (1.0 = default) |

All ParticlesContext properties can be modified from the UI.

Example: Creating a Particle Emitter from Code

```lua
-- Create a custom particle context
particleContext = ParticlesContext.new(
    0.0,    -- GRAVITY
    10.0,   -- PARTICLES_BY_SECOND
    1.5,    -- PARTICLE_LIFESPAN
    30,     -- SMOKE_ANGLE_RANGE
    2,      -- MIN_VELOCITY
    12,     -- MAX_VELOCITY
    100,    -- MIN_ALPHA
    255,    -- MAX_ALPHA
    4,      -- POSITION_NOISE
    8,      -- VELOCITY_NOISE
    0.98    -- DECELERATION_FACTOR
)
emitter:setContext(particleContext)
```

The size multiplier is not part of the constructor; set it as a property before assigning the context:

```lua
particleContext.PARTICLE_SIZE_SCALE = 2.0   -- particles twice as big
emitter:setContext(particleContext)
```

The following methods allow you to configure and control the behavior of a ParticleEmitter. They provide
access to its particle context, color interpolation, texture assignment, and emission state, enabling
dynamic adjustment of particle effects at runtime through LUA scripts.

| Method                        | Description                                                                                         |
|-------------------------------|-----------------------------------------------------------------------------------------------------|
| setContext(ParticlesContext)  | Assigns a new particle context to the emitter, defining how particles are generated and behave      |
| setColorFrom(Color)           | Sets the initial color of particles at the moment they are spawned                                  |
| setColorTo(Color)             | Sets the final color of particles when they reach the end of their lifespan                         |
| setTexture(string)            | Sets the texture image used by the particle emitter                                                 |
| setStopAdd(bool)              | Enables or disables the emission of new particles while allowing existing ones to continue updating |
| isActive()                    | Returns whether the particle emitter is currently active                                            |
| getColorFrom()                | Returns the current start color used for newly spawned particles                                    |
| getColorTo()                  | Returns the current end color applied to particles at the end of their lifespan                     |
| getTexture()                  | Returns the file path of the texture currently used by the particle emitter                         |
| setGPUMode(bool)              | Switches the emitter between CPU mode (default) and GPU mode (compute shader simulation)            |
| isGPUMode()                   | Returns true if the emitter is running in GPU mode                                                  |
| ParticleEmitter.setForceGPU(bool) | Global switch (static call, no emitter needed): every emitter simulates on the GPU, whatever its own `gpuMode` |
| ParticleEmitter.isForceGPU()  | Returns true if the global GPU switch is on                                                         |

## GPU Mode
---

ParticleEmitter supports two simulation modes:

- **CPU mode** (default): Particles are simulated on the CPU each frame and uploaded to the GPU for rendering. Supports up to 512 particles per emitter.
- **GPU mode**: Both spawning and simulation run entirely on the GPU in an OpenGL compute shader (`GLSL/ParticleGPU.cs`); the CPU only decides how many particles are born each frame and passes the parameters. Supports up to 1024 particles per emitter with very low CPU overhead, ideal for dense effects like smoke, fire, or explosions. Particles are not sorted by camera distance in this mode (the CPU mode sorts them back to front), so overlapping semi-transparent particles can blend slightly differently.

The compute shader implements the same features as the CPU path:

- **Emission shapes**: point, box, sphere, cone, cylinder, torus and mesh surface (`SHAPE_*`), emitting along the axis or outward from the shape.
- **Spiral and vortex**: `SPIRAL_*` launch velocity (arms, spin) and `SWIRL_*` rotation/pull around the emitter axis.
- **Rotation**: per-particle start angle, spin speed and direction (`ROTATION_*`). Flutter of flat particles (`FLUTTER_*`) is computed by the particle vertex shader from that angle.
- **Alpha**: random birth alpha in `[MIN_ALPHA, MAX_ALPHA]`, faded out over the particle life.
- Gravity, direction noise (speed-preserving), deceleration, size scale and size over life.

GPU mode can be enabled from the editor inspector, the scene JSON (`"gpuMode": true`), or via Lua:

```lua
-- Enable GPU simulation
emitter:setGPUMode(true)

-- Check current mode
if emitter:isGPUMode() then
    print("Running on GPU")
end
```

:::note
GPU mode requires OpenGL 4.3 or higher (compute shader support). On hardware that does not support
compute shaders, the emitter will silently fall back to no output — use CPU mode in that case.
:::

Both modes share the same `ParticlesContext` parameters and color interpolation (`colorFrom` → `colorTo`).

To run every emitter of a game on the GPU without editing each one, use the global switch:

```lua
-- All emitters simulate on the GPU, even those with gpuMode = false
ParticleEmitter.setForceGPU(true)
```
The visual result is equivalent; GPU mode simply offloads the simulation work to the graphics card.
