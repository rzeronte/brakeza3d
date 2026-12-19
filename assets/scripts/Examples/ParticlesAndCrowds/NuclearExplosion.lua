--[[
 Brakeza3D - 3D/2D game engine
 Author:  Eduardo Rodríguez Álvarez
 GitHub:  https://github.com/rzeronte/brakeza3d
 Web:     https://brakeza.com
 Started: 2018-09-30
 Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 License: GNU General Public License v3.0 (see LICENSE)
--]]
-- NuclearExplosion.lua
-- Demo: explosión atómica (hongo nuclear) hecha solo con emisores de partículas del motor, sin C++ nuevo.
--
-- Cada explosión son 10 capas (un ParticleEmitter cada una, máx. 512 partículas por emisor) que un pequeño
-- "director" mueve y reajusta cada frame siguiendo una línea de tiempo de ~25 s:
--
--   flash        destello blanco esférico del primer instante (+ luz puntual que se enfría y se apaga)
--   shockwave    anillo de polvo a ras de suelo que sale disparado hacia fuera (SPIRAL_RADIAL_SPEED)
--   debris       cascotes incandescentes lanzados hacia arriba que caen con gravedad
--   baseSurge    nube de polvo baja que se expande por el suelo (toroide que crece)
--   stemFire     núcleo de fuego del tallo, columna estrecha muy rápida
--   stem         tallo de humo y polvo que sube en hélice (CYLINDER + SWIRL)
--   fireball     bola de fuego que asciende, crece y se va enfriando (los colores cambian con el tiempo)
--   capDome      cúpula del sombrero (superficie de esfera, OUTWARD)
--   capRing      el rodillo del sombrero (TORUS, OUTWARD): lo que da la forma de seta
--   condensation anillo blanco de condensación alrededor del tallo (nube de Wilson)
--
-- Hay varias VARIANTES (tamaño, forma y paleta): clásica, megatón, desierto, sucia de noche y plasma, y cuatro explosiones
-- normales que reutilizan las mismas capas (granada, coche bomba, bombona de gas y demolición).
--
-- Para usarlo en otro proyecto basta copiar la sección "EFECTO":
--   local n = Nuke.spawn(x, y, z, escala, "classic")   -- y = cota del suelo; variante opcional
--   Nuke.update(dt)                                     -- cada frame
--
-- CONTROLS
--   Space      detonar la variante actual (hasta 3 explosiones a la vez)
--   1 - 9      elegir variante y detonarla (6-9: explosiones normales)
--   A          detonación automática (alterna las variantes) on / off
--   Up / Down  escala
--   Left/Right girar la cámara
--   Wheel      zoom
--   H          mostrar / ocultar el panel

-- Variables del script (NuclearExplosion.json); estos valores son por si faltan
-- nukeScale, autoDetonate, autoInterval, cameraDistance, keyboard, exclusive, startVariant

-- ============================================================================
-- EFECTO
-- ============================================================================
local Nuke = {}
-- Las texturas nuke_* son blancas (el color lo pone el emisor): las del pack de partículas son grises (~0.4) y apagaban
-- el fuego y ensuciaban el humo, porque el color de la partícula se multiplica por el de la textura.
Nuke.TEX = {
    flash  = "../assets/images/Particles/nuke_flash.png",
    fire   = "../assets/images/Particles/nuke_fire.png",
    smoke  = "../assets/images/Particles/nuke_smoke_01.png",
    smoke2 = "../assets/images/Particles/nuke_smoke_02.png",
    dirt   = "../assets/images/Particles/dirt_02.png",
    spark  = "../assets/images/Particles/particle_spark.png",
}
Nuke.MAX_ALIVE = 3
Nuke.active = {}

-- Variantes. size: escala de todo; height/capR/stemR: proporciones de la seta; rise: segundos de subida (constante de tiempo);
-- fireTime: cuánto dura la bola de fuego. Colores {r,g,b}: *Lit = recién nacido (iluminado por el fuego), *Grey = ya frío.
Nuke.VARIANTS = {
    {
        id = "classic", name = "Classic", desc = "Tall stem, orange fireball cooling into a grey-brown cap",
        sky = { 0.24, 0.33, 0.47 }, size = 1.0, height = 1.0, capR = 1.0, stemR = 1.0, rise = 4.5, fireTime = 12,
        fireHot = { 1.0, 0.97, 0.78 }, fireCool = { 0.95, 0.38, 0.08 }, fireEdgeHot = { 1.0, 0.55, 0.10 }, fireEdgeCool = { 0.35, 0.08, 0.03 },
        capLit = { 1.0, 0.66, 0.32 }, capGrey = { 0.68, 0.60, 0.53 }, capShadeLit = { 0.60, 0.27, 0.12 }, capShadeGrey = { 0.38, 0.34, 0.31 },
        stemLit = { 0.98, 0.58, 0.28 }, stemGrey = { 0.62, 0.54, 0.48 }, stemShade = { 0.40, 0.35, 0.32 },
        dustLit = { 0.85, 0.62, 0.42 }, dustGrey = { 0.55, 0.48, 0.42 }, dustShade = { 0.32, 0.29, 0.27 },
        ring = 1.0, ringColor = { 1.0, 1.0, 1.0 }, light = { 1.0, 0.45, 0.12 }, flash = { 1.0, 0.97, 0.9 },
    },
    {
        id = "megaton", name = "Megaton", desc = "Huge and slow: wide white cap and a double condensation ring",
        sky = { 0.30, 0.40, 0.55 }, size = 1.0, height = 1.55, capR = 1.75, stemR = 1.5, rise = 6.5, fireTime = 16,
        fireHot = { 1.0, 1.0, 0.92 }, fireCool = { 1.0, 0.55, 0.18 }, fireEdgeHot = { 1.0, 0.75, 0.35 }, fireEdgeCool = { 0.55, 0.18, 0.06 },
        capLit = { 1.0, 0.85, 0.62 }, capGrey = { 0.86, 0.84, 0.82 }, capShadeLit = { 0.75, 0.48, 0.28 }, capShadeGrey = { 0.55, 0.55, 0.56 },
        stemLit = { 1.0, 0.75, 0.45 }, stemGrey = { 0.78, 0.74, 0.70 }, stemShade = { 0.52, 0.50, 0.49 },
        dustLit = { 0.92, 0.80, 0.62 }, dustGrey = { 0.72, 0.68, 0.64 }, dustShade = { 0.46, 0.44, 0.42 },
        ring = 1.6, ringColor = { 1.0, 1.0, 1.0 }, light = { 1.0, 0.70, 0.40 }, flash = { 1.0, 1.0, 1.0 },
    },
    {
        id = "desert", name = "Desert test", desc = "Sand and dust everywhere: a fat stem and a huge base surge",
        sky = { 0.55, 0.52, 0.45 }, size = 1.0, height = 0.85, capR = 1.15, stemR = 1.6, rise = 4.0, fireTime = 9,
        fireHot = { 1.0, 0.92, 0.65 }, fireCool = { 0.92, 0.45, 0.12 }, fireEdgeHot = { 1.0, 0.60, 0.20 }, fireEdgeCool = { 0.45, 0.20, 0.06 },
        capLit = { 0.98, 0.72, 0.42 }, capGrey = { 0.78, 0.64, 0.46 }, capShadeLit = { 0.62, 0.38, 0.18 }, capShadeGrey = { 0.52, 0.42, 0.30 },
        stemLit = { 0.95, 0.72, 0.45 }, stemGrey = { 0.80, 0.66, 0.48 }, stemShade = { 0.55, 0.44, 0.31 },
        dustLit = { 0.92, 0.76, 0.52 }, dustGrey = { 0.82, 0.68, 0.48 }, dustShade = { 0.60, 0.48, 0.33 },
        ring = 0.0, ringColor = { 1.0, 1.0, 1.0 }, light = { 1.0, 0.55, 0.20 }, flash = { 1.0, 0.95, 0.8 },
        surge = 1.6,
    },
    {
        id = "night", name = "Dirty night", desc = "At night: a blood-red fireball under black smoke lit from below",
        sky = { 0.03, 0.04, 0.08 }, size = 1.0, height = 1.0, capR = 1.1, stemR = 1.1, rise = 4.5, fireTime = 18,
        fireHot = { 1.0, 0.85, 0.55 }, fireCool = { 0.85, 0.15, 0.04 }, fireEdgeHot = { 1.0, 0.35, 0.05 }, fireEdgeCool = { 0.25, 0.03, 0.01 },
        capLit = { 0.95, 0.38, 0.12 }, capGrey = { 0.20, 0.16, 0.15 }, capShadeLit = { 0.40, 0.10, 0.04 }, capShadeGrey = { 0.08, 0.07, 0.07 },
        stemLit = { 0.95, 0.40, 0.12 }, stemGrey = { 0.22, 0.18, 0.16 }, stemShade = { 0.10, 0.08, 0.08 },
        dustLit = { 0.75, 0.35, 0.15 }, dustGrey = { 0.22, 0.18, 0.16 }, dustShade = { 0.10, 0.08, 0.08 },
        ring = 0.0, ringColor = { 1.0, 1.0, 1.0 }, light = { 1.0, 0.25, 0.05 }, flash = { 1.0, 0.85, 0.7 },
    },
    {
        id = "plasma", name = "Plasma", desc = "Science fiction: a cyan core, a violet cap and a green shock ring",
        sky = { 0.06, 0.04, 0.12 }, size = 1.0, height = 0.95, capR = 1.2, stemR = 0.8, rise = 3.5, fireTime = 14,
        fireHot = { 0.85, 1.0, 1.0 }, fireCool = { 0.30, 0.55, 1.0 }, fireEdgeHot = { 0.30, 0.85, 1.0 }, fireEdgeCool = { 0.25, 0.10, 0.60 },
        capLit = { 0.70, 0.55, 1.0 }, capGrey = { 0.45, 0.30, 0.70 }, capShadeLit = { 0.30, 0.20, 0.75 }, capShadeGrey = { 0.18, 0.10, 0.35 },
        stemLit = { 0.45, 0.85, 1.0 }, stemGrey = { 0.35, 0.30, 0.70 }, stemShade = { 0.15, 0.12, 0.35 },
        dustLit = { 0.40, 1.0, 0.70 }, dustGrey = { 0.25, 0.55, 0.55 }, dustShade = { 0.10, 0.25, 0.30 },
        ring = 1.0, ringColor = { 0.45, 1.0, 0.75 }, light = { 0.35, 0.65, 1.0 }, flash = { 0.85, 0.95, 1.0 },
    },
    -- ---- Explosiones normales (no nucleares): menos capas, más pequeñas y más rápidas ----
    -- layers: capas que se crean (las demás no); speed: la línea de tiempo corre así de rápido; interval: pausa del modo automático
    {
        id = "grenade", name = "Grenade", desc = "Small and fast: a flash, an orange puff, grey smoke and lots of debris",
        sky = { 0.24, 0.33, 0.47 }, size = 0.22, height = 0.15, capR = 0.45, stemR = 0.5, rise = 1.5, fireTime = 3, speed = 3.0, interval = 7,
        layers = { flash = true, shockwave = true, debris = true, fireball = true, capDome = true, baseSurge = true },
        fireHot = { 1.0, 0.95, 0.70 }, fireCool = { 1.0, 0.45, 0.10 }, fireEdgeHot = { 1.0, 0.55, 0.12 }, fireEdgeCool = { 0.40, 0.12, 0.04 },
        capLit = { 0.80, 0.62, 0.45 }, capGrey = { 0.50, 0.49, 0.48 }, capShadeLit = { 0.40, 0.30, 0.22 }, capShadeGrey = { 0.30, 0.30, 0.30 },
        stemLit = { 0.6, 0.55, 0.5 }, stemGrey = { 0.5, 0.5, 0.5 }, stemShade = { 0.3, 0.3, 0.3 },
        dustLit = { 0.70, 0.60, 0.48 }, dustGrey = { 0.55, 0.52, 0.48 }, dustShade = { 0.35, 0.33, 0.30 },
        ring = 0.0, ringColor = { 1, 1, 1 }, light = { 1.0, 0.50, 0.15 }, flash = { 1.0, 0.95, 0.85 },
    },
    {
        id = "carbomb", name = "Car bomb", desc = "A burning fuel fireball that rolls up into a column of black smoke",
        sky = { 0.24, 0.33, 0.47 }, size = 0.35, height = 0.45, capR = 0.55, stemR = 0.45, rise = 2.5, fireTime = 7, speed = 1.6, interval = 12,
        layers = { flash = true, shockwave = true, debris = true, fireball = true, stemFire = true, stem = true, capDome = true, baseSurge = true },
        fireHot = { 1.0, 0.85, 0.45 }, fireCool = { 0.95, 0.35, 0.06 }, fireEdgeHot = { 1.0, 0.40, 0.06 }, fireEdgeCool = { 0.30, 0.06, 0.02 },
        capLit = { 0.55, 0.30, 0.15 }, capGrey = { 0.12, 0.11, 0.11 }, capShadeLit = { 0.25, 0.12, 0.06 }, capShadeGrey = { 0.05, 0.05, 0.05 },
        stemLit = { 0.45, 0.25, 0.12 }, stemGrey = { 0.14, 0.13, 0.13 }, stemShade = { 0.06, 0.06, 0.06 },
        dustLit = { 0.60, 0.48, 0.38 }, dustGrey = { 0.40, 0.37, 0.35 }, dustShade = { 0.22, 0.21, 0.20 },
        ring = 0.0, ringColor = { 1, 1, 1 }, light = { 1.0, 0.40, 0.08 }, flash = { 1.0, 0.92, 0.75 },
    },
    {
        id = "gas", name = "Gas tank", desc = "A big round yellow fireball with little smoke, gone in a few seconds",
        sky = { 0.24, 0.33, 0.47 }, size = 0.4, height = 0.35, capR = 0.8, stemR = 0.5, rise = 2.0, fireTime = 5, speed = 2.0, interval = 9,
        layers = { flash = true, debris = true, fireball = true, capDome = true, capRing = true },
        fireHot = { 1.0, 1.0, 0.75 }, fireCool = { 1.0, 0.55, 0.10 }, fireEdgeHot = { 1.0, 0.70, 0.15 }, fireEdgeCool = { 0.80, 0.25, 0.05 },
        capLit = { 1.0, 0.70, 0.25 }, capGrey = { 0.45, 0.42, 0.40 }, capShadeLit = { 0.90, 0.35, 0.08 }, capShadeGrey = { 0.30, 0.28, 0.27 },
        stemLit = { 0.6, 0.55, 0.5 }, stemGrey = { 0.5, 0.5, 0.5 }, stemShade = { 0.3, 0.3, 0.3 },
        dustLit = { 0.70, 0.60, 0.48 }, dustGrey = { 0.55, 0.52, 0.48 }, dustShade = { 0.35, 0.33, 0.30 },
        ring = 0.0, ringColor = { 1, 1, 1 }, light = { 1.0, 0.65, 0.20 }, flash = { 1.0, 1.0, 0.85 },
    },
    {
        id = "demolition", name = "Demolition", desc = "Hardly any fire: a wide cloud of dust and rubble that spreads along the ground",
        sky = { 0.40, 0.45, 0.52 }, size = 0.45, height = 0.25, capR = 0.9, stemR = 0.8, rise = 2.0, fireTime = 1.5, speed = 1.5, interval = 12,
        layers = { flash = true, shockwave = true, debris = true, fireball = true, capDome = true, baseSurge = true },
        surge = 1.4,
        fireHot = { 1.0, 0.90, 0.60 }, fireCool = { 0.85, 0.45, 0.15 }, fireEdgeHot = { 0.90, 0.50, 0.15 }, fireEdgeCool = { 0.40, 0.20, 0.08 },
        capLit = { 0.80, 0.70, 0.56 }, capGrey = { 0.70, 0.64, 0.56 }, capShadeLit = { 0.52, 0.45, 0.36 }, capShadeGrey = { 0.48, 0.44, 0.39 },
        stemLit = { 0.75, 0.66, 0.54 }, stemGrey = { 0.68, 0.62, 0.55 }, stemShade = { 0.45, 0.41, 0.36 },
        dustLit = { 0.82, 0.72, 0.58 }, dustGrey = { 0.72, 0.66, 0.58 }, dustShade = { 0.50, 0.46, 0.40 },
        ring = 0.0, ringColor = { 1, 1, 1 }, light = { 1.0, 0.70, 0.40 }, flash = { 1.0, 0.95, 0.85 },
    },
}
Nuke.byId = {}
for i, v in ipairs(Nuke.VARIANTS) do Nuke.byId[v.id] = v; v.index = i end

local function clamp01(v) if v < 0 then return 0 elseif v > 1 then return 1 end return v end
local function lerp(a, b, k) return a + (b - a) * k end
local function lerpC(a, b, k) return lerp(a[1], b[1], k), lerp(a[2], b[2], k), lerp(a[3], b[3], k) end
local function setFrom(L, c, k2, k) local r, g, b = lerpC(c, k2, k); L.e:setColorFrom(Color.new(r, g, b, 1)) end
local function setTo(L, c, k2, k) local r, g, b = lerpC(c, k2, k); L.e:setColorTo(Color.new(r, g, b, 1)) end
-- 0 -> 1 con frenado exponencial (crecimiento que se va calmando)
local function easeExp(t, tau) if t <= 0 then return 0 end return 1 - math.exp(-t / tau) end
-- rampa de emisión: 0 antes de t0, 1 en [t0+fadeIn, t1-fadeOut], 0 después de t1
local function window(t, t0, t1, fadeIn, fadeOut)
    if t < t0 or t > t1 then return 0 end
    local k = 1
    if fadeIn and fadeIn > 0 then k = math.min(k, (t - t0) / fadeIn) end
    if fadeOut and fadeOut > 0 then k = math.min(k, (t1 - t) / fadeOut) end
    return clamp01(k)
end

local function alive(o)
    if o == nil then return false end
    local ok, removed = pcall(function() return o:isRemoved() end)
    return ok and not removed
end

-- Altura de la bola de fuego / sombrero y radio del sombrero a lo largo del tiempo
local function capHeight(t, S, v) return S * 26.0 * v.height * easeExp(t, v.rise) end
local function capRadius(t, S, v) return S * (1.5 + 10.0 * v.capR * easeExp(t - 0.4, v.rise * 1.2)) end

-- Definición de las capas. Orden = orden de dibujo (las últimas quedan por encima).
--   t0/t1: ventana de emisión (s); life: vida de partícula (s); pbs: partículas/s a pleno
--   ctx(S, v): parámetros fijos del ParticlesContext (S = escala, v = variante)
--   step(L, t, S, n): ajusta posición, forma, colores y ritmo cada frame; devuelve el factor de emisión 0..1
local LAYERS = {
    {
        key = "baseSurge", tex = "smoke", t0 = 0.3, t1 = 17.0, life = 5.0, pbs = 95,
        ctx = function(S, v) return {
            GRAVITY = 0.12 * S, SMOKE_ANGLE_RANGE = 30, MIN_VELOCITY = 0.2 * S, MAX_VELOCITY = 0.8 * S,
            MIN_ALPHA = 190, MAX_ALPHA = 240, POSITION_NOISE = 0.6 * S, VELOCITY_NOISE = 2, DECELERATION_FACTOR = 0.99,
            PARTICLE_SIZE_SCALE = 10 * S * (v.surge or 1), SIZE_START = 0.6, SIZE_END = 1.7,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 4, ROTATION_SPEED_MAX = 18, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.TORUS, SHAPE_TUBE_RADIUS = 1.2 * S, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
            SPIRAL_RADIAL_SPEED = 1.6 * S * (v.surge or 1),
        } end,
        step = function(L, t, S, n)
            local v = n.v
            L.e:setPosition(Vertex3D.new(n.x, n.y + 0.8 * S, n.z))
            L.c.SHAPE_RADIUS = S * (2.0 + 13.0 * (v.surge or 1) * easeExp(t - 0.3, 4.0))
            local k = clamp01((t - 0.3) / 6.0)
            setFrom(L, v.dustLit, v.dustGrey, k)
            setTo(L, v.dustShade, v.dustShade, 0)
            return window(t, 0.3, 17.0, 0.3, 5.0)
        end,
    },
    {
        key = "shockwave", tex = "dirt", t0 = 0.05, t1 = 0.4, life = 1.9, pbs = 1500,
        ctx = function(S, v) return {
            GRAVITY = 0.4 * S, SMOKE_ANGLE_RANGE = 20, MIN_VELOCITY = 0.3 * S, MAX_VELOCITY = 1.6 * S,
            MIN_ALPHA = 200, MAX_ALPHA = 255, POSITION_NOISE = 0.2 * S, VELOCITY_NOISE = 1, DECELERATION_FACTOR = 0.965,
            PARTICLE_SIZE_SCALE = 5 * S, SIZE_START = 0.5, SIZE_END = 2.4,
            ROTATION_RANDOM_START = true,
            SHAPE = EmitterShape.TORUS, SHAPE_RADIUS = 0.8 * S, SHAPE_TUBE_RADIUS = 0.3 * S,
            SHAPE_DIRECTION = EmitterShapeDirection.AXIS, SPIRAL_RADIAL_SPEED = 30 * S * v.capR,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            L.e:setPosition(Vertex3D.new(n.x, n.y + 0.4 * S, n.z))
            setFrom(L, v.flash, v.dustLit, 0.3)
            setTo(L, v.dustGrey, v.dustGrey, 0)
            return window(t, 0.05, 0.4)
        end,
    },
    {
        key = "debris", tex = "spark", t0 = 0.05, t1 = 0.8, life = 3.0, pbs = 650,
        ctx = function(S, v) return {
            GRAVITY = -9.0 * S, SMOKE_ANGLE_RANGE = 150, MIN_VELOCITY = 8 * S, MAX_VELOCITY = 20 * S,
            MIN_ALPHA = 220, MAX_ALPHA = 255, POSITION_NOISE = 0.5 * S, VELOCITY_NOISE = 1, DECELERATION_FACTOR = 0.993,
            PARTICLE_SIZE_SCALE = 1.6 * S, SIZE_START = 1.0, SIZE_END = 0.3,
            SHAPE = EmitterShape.SPHERE, SHAPE_RADIUS = 1.0 * S,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            L.e:setPosition(Vertex3D.new(n.x, n.y + 0.6 * S, n.z))
            setFrom(L, v.fireHot, v.fireHot, 0)
            setTo(L, v.fireEdgeHot, v.fireEdgeCool, 0.5)
            return window(t, 0.05, 0.8, 0, 0.3)
        end,
    },
    {
        key = "stemFire", tex = "fire", t0 = 0.25, t1 = 7.5, life = 1.2, pbs = 400,
        ctx = function(S, v) return {
            GRAVITY = 1.0 * S, SMOKE_ANGLE_RANGE = 10, MIN_VELOCITY = 4 * S * v.height, MAX_VELOCITY = 8 * S * v.height,
            MIN_ALPHA = 180, MAX_ALPHA = 255, POSITION_NOISE = 0.3 * S, VELOCITY_NOISE = 3, DECELERATION_FACTOR = 0.99,
            PARTICLE_SIZE_SCALE = 4.5 * S * v.stemR, SIZE_START = 1.2, SIZE_END = 0.5,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 40, ROTATION_SPEED_MAX = 160, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.CYLINDER, SHAPE_RADIUS = 0.6 * S * v.stemR, SWIRL_SPEED = 60, SWIRL_PULL = 1.0,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            local h = capHeight(t, S, v)
            L.e:setPosition(Vertex3D.new(n.x, n.y + h * 0.3, n.z))
            L.c.SHAPE_HEIGHT = math.max(0.5 * S, h * 0.6)
            local k = clamp01(t / 7.0)
            setFrom(L, v.fireHot, v.fireCool, k)
            setTo(L, v.fireEdgeHot, v.fireEdgeCool, k)
            return window(t, 0.25, 7.5, 0.2, 3.0)
        end,
    },
    {
        key = "stem", tex = "smoke", t0 = 0.5, t1 = 21.0, life = 3.4, pbs = 145,
        ctx = function(S, v) return {
            GRAVITY = 0.6 * S, SMOKE_ANGLE_RANGE = 14, MIN_VELOCITY = 1.5 * S * v.height, MAX_VELOCITY = 3.5 * S * v.height,
            MIN_ALPHA = 205, MAX_ALPHA = 250, POSITION_NOISE = 0.4 * S, VELOCITY_NOISE = 2, DECELERATION_FACTOR = 0.99,
            PARTICLE_SIZE_SCALE = 10 * S * v.stemR, SIZE_START = 0.7, SIZE_END = 1.5,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 10, ROTATION_SPEED_MAX = 40, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.CYLINDER, SWIRL_SPEED = 40, SWIRL_PULL = 0.6,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            local h = capHeight(t, S, v)
            L.e:setPosition(Vertex3D.new(n.x, n.y + h * 0.42, n.z))
            L.c.SHAPE_HEIGHT = math.max(0.5 * S, h * 0.8)
            L.c.SHAPE_RADIUS = S * v.stemR * (0.8 + 0.9 * easeExp(t, 5.0))
            local k = clamp01((t - 0.5) / 8.0)
            setFrom(L, v.stemLit, v.stemGrey, k)
            setTo(L, v.stemShade, v.stemShade, 0)
            return window(t, 0.5, 21.0, 0.5, 6.0)
        end,
    },
    {
        key = "fireball", tex = "fire", t0 = 0.0, t1 = 12.0, life = 1.4, pbs = 360,
        ctx = function(S, v) return {
            GRAVITY = 0.8 * S, SMOKE_ANGLE_RANGE = 40, MIN_VELOCITY = 0.3 * S, MAX_VELOCITY = 1.6 * S,
            MIN_ALPHA = 235, MAX_ALPHA = 255, POSITION_NOISE = 0.4 * S, VELOCITY_NOISE = 4, DECELERATION_FACTOR = 0.97,
            PARTICLE_SIZE_SCALE = 11 * S * math.sqrt(v.capR), SIZE_START = 1.1, SIZE_END = 0.6,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 30, ROTATION_SPEED_MAX = 120, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.SPHERE, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
        } end,
        light = true,
        step = function(L, t, S, n)
            local v = n.v
            local ft = v.fireTime
            local h = capHeight(t, S, v)
            L.e:setPosition(Vertex3D.new(n.x, n.y + math.max(1.2 * S, h * 0.97), n.z))
            L.c.SHAPE_RADIUS = S * math.sqrt(v.capR) * (1.4 + 3.6 * easeExp(t, 2.5))
            -- la bola se enfría: del color "hot" al "cool" a lo largo de fireTime
            local k = clamp01(t / ft)
            setFrom(L, v.fireHot, v.fireCool, k)
            setTo(L, v.fireEdgeHot, v.fireEdgeCool, k)
            -- luz: un golpe muy intenso que pasa al color de la variante y se apaga
            local light = L.light
            if light ~= nil then
                local i = (t < 0.15) and 1.0 or (0.25 + 0.75 * math.exp(-(t - 0.15) / 1.2)) * (1 - clamp01((t - ft * 0.5) / (ft * 0.5)))
                local lr, lg, lb = lerpC(v.flash, v.light, clamp01(t / 2.5))
                pcall(function()
                    light:setColor(Color.new(lr * i, lg * i, lb * i, 1))
                    light:setColorSpecular(Color.new(lr * i, lg * i, lb * i, 1))
                    light:setPosition(L.e:getPosition())
                end)
            end
            return window(t, 0.0, ft, 0, ft * 0.35)
        end,
    },
    {
        key = "capDome", tex = "smoke2", t0 = 0.7, t1 = 22.0, life = 5.0, pbs = 95,
        ctx = function(S, v) return {
            GRAVITY = 0.12 * S, SMOKE_ANGLE_RANGE = 30, MIN_VELOCITY = 0.3 * S, MAX_VELOCITY = 0.9 * S,
            MIN_ALPHA = 215, MAX_ALPHA = 255, POSITION_NOISE = 0.5 * S, VELOCITY_NOISE = 2, DECELERATION_FACTOR = 0.985,
            PARTICLE_SIZE_SCALE = 14 * S * v.capR, SIZE_START = 0.6, SIZE_END = 1.5,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 5, ROTATION_SPEED_MAX = 20, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.SPHERE, SHAPE_SURFACE_ONLY = true, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
            SWIRL_SPEED = 10,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            local h, R = capHeight(t, S, v), capRadius(t, S, v)
            L.e:setPosition(Vertex3D.new(n.x, n.y + h + R * 0.22, n.z))
            L.c.SHAPE_RADIUS = R * 0.55
            local k = clamp01((t - 0.7) / (v.fireTime * 0.85))
            setFrom(L, v.capLit, v.capGrey, k)
            setTo(L, v.capShadeLit, v.capShadeGrey, k)
            return window(t, 0.7, 22.0, 0.5, 6.0)
        end,
    },
    {
        key = "capRing", tex = "smoke", t0 = 0.6, t1 = 22.0, life = 5.5, pbs = 92,
        ctx = function(S, v) return {
            GRAVITY = 0.1 * S, SMOKE_ANGLE_RANGE = 25, MIN_VELOCITY = 0.4 * S, MAX_VELOCITY = 1.2 * S,
            MIN_ALPHA = 220, MAX_ALPHA = 255, POSITION_NOISE = 0.5 * S, VELOCITY_NOISE = 2, DECELERATION_FACTOR = 0.985,
            PARTICLE_SIZE_SCALE = 15 * S * v.capR, SIZE_START = 0.7, SIZE_END = 1.6,
            ROTATION_RANDOM_START = true, ROTATION_SPEED_MIN = 5, ROTATION_SPEED_MAX = 22, ROTATION_RANDOM_DIR = true,
            SHAPE = EmitterShape.TORUS, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
            SWIRL_SPEED = 12,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            local h, R = capHeight(t, S, v), capRadius(t, S, v)
            L.e:setPosition(Vertex3D.new(n.x, n.y + h, n.z))
            L.c.SHAPE_RADIUS = R * 0.72
            L.c.SHAPE_TUBE_RADIUS = R * 0.32
            local k = clamp01((t - 0.6) / (v.fireTime * 0.85))
            setFrom(L, v.capLit, v.capGrey, k)
            setTo(L, v.capShadeLit, v.capShadeGrey, k)
            return window(t, 0.6, 22.0, 0.5, 6.0)
        end,
    },
    {
        key = "condensation", tex = "smoke2", t0 = 1.4, t1 = 4.2, life = 2.2, pbs = 220,
        ctx = function(S, v) return {
            GRAVITY = 0.0, SMOKE_ANGLE_RANGE = 40, MIN_VELOCITY = 0.1 * S, MAX_VELOCITY = 0.4 * S,
            MIN_ALPHA = 90, MAX_ALPHA = 150, POSITION_NOISE = 0.3 * S, VELOCITY_NOISE = 1, DECELERATION_FACTOR = 0.98,
            PARTICLE_SIZE_SCALE = 5 * S * v.capR, SIZE_START = 0.6, SIZE_END = 1.5,
            ROTATION_RANDOM_START = true,
            SHAPE = EmitterShape.TORUS, SHAPE_TUBE_RADIUS = 0.35 * S, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
            SPIRAL_RADIAL_SPEED = 2.5 * S,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            if v.ring <= 0 then return 0 end
            -- con ring > 1 (megatón) el anillo se repite más arriba: dos faldones
            local up = (v.ring > 1 and t > 2.8) and 0.78 or 0.58
            L.e:setPosition(Vertex3D.new(n.x, n.y + capHeight(t, S, v) * up, n.z))
            L.c.SHAPE_RADIUS = S * v.capR * (3.0 + 6.0 * clamp01((t - 1.4) / 2.8))
            setFrom(L, v.ringColor, v.ringColor, 0)
            setTo(L, v.ringColor, v.sky, 0.25)
            return window(t, 1.4, 4.2, 0.3, 1.0)
        end,
    },
    {
        key = "flash", tex = "flash", t0 = 0.0, t1 = 0.12, life = 0.7, pbs = 4000,
        ctx = function(S, v) return {
            GRAVITY = 0.0, SMOKE_ANGLE_RANGE = 0, MIN_VELOCITY = 2 * S, MAX_VELOCITY = 6 * S,
            MIN_ALPHA = 230, MAX_ALPHA = 255, POSITION_NOISE = 0.2 * S, VELOCITY_NOISE = 0, DECELERATION_FACTOR = 0.95,
            PARTICLE_SIZE_SCALE = 40 * S * v.capR, SIZE_START = 1.6, SIZE_END = 0.4,
            SHAPE = EmitterShape.SPHERE, SHAPE_RADIUS = 1.5 * S, SHAPE_DIRECTION = EmitterShapeDirection.OUTWARD,
        } end,
        step = function(L, t, S, n)
            local v = n.v
            L.e:setPosition(Vertex3D.new(n.x, n.y + 1.5 * S, n.z))
            setFrom(L, v.flash, v.flash, 0)
            setTo(L, v.fireHot, v.fireEdgeHot, 0.5)
            return window(t, 0.0, 0.12)
        end,
    },
}

local function newLayer(def, n)
    local S, v = n.scale, n.v
    local e = ObjectFactory.ParticleEmitter(Vertex3D.new(n.x, n.y, n.z), Color.new(1, 1, 1, 1), Color.new(0.5, 0.5, 0.5, 1))
    if e == nil then return nil end
    local L = { def = def, e = e }
    pcall(function()
        e:setTexture(Nuke.TEX[def.tex])
        e:setSelectable(false)
        local c = e:getContext()
        c.PARTICLE_LIFESPAN = def.life
        c.PARTICLES_BY_SECOND = 0
        for k, val in pairs(def.ctx(S, v)) do c[k] = val end
        L.c = c
        e:setStopAdd(true)
        if def.light then
            local fl = v.flash
            e:createAttachedLight(Color.new(fl[1], fl[2], fl[3], 1), Color.new(0.08, 0.05, 0.02, 1),
                                  Color.new(fl[1], fl[2], fl[3], 1), 140 * S * v.capR)
            L.light = e:getAttachedLight()
        end
    end)
    return L
end

-- Lanza una explosión. y = cota del suelo; variant = id de Nuke.VARIANTS ("classic" si falta).
-- Devuelve la explosión, o nil si ya hay MAX_ALIVE.
function Nuke.spawn(x, y, z, scale, variant)
    if #Nuke.active >= Nuke.MAX_ALIVE then return nil end
    local v = Nuke.byId[variant or "classic"] or Nuke.VARIANTS[1]
    local n = { x = x, y = y, z = z, scale = (scale or 1.0) * v.size, v = v, t = 0.0, layers = {} }
    local speed = v.speed or 1.0
    n.tEnd = 0   -- en segundos reales
    for _, def in ipairs(LAYERS) do
        if v.layers == nil or v.layers[def.key] then
            local L = newLayer(def, n)
            if L ~= nil then n.layers[#n.layers + 1] = L end
            n.tEnd = math.max(n.tEnd, def.t1 / speed + def.life)
        end
    end
    Nuke.active[#Nuke.active + 1] = n
    return n
end

local function removeNuke(n)
    for _, L in ipairs(n.layers) do
        if alive(L.e) then pcall(function() L.e:removeAttachedLight(); L.e:setRemoved(true) end) end
    end
    n.layers = {}
end

function Nuke.update(dt)
    for i = #Nuke.active, 1, -1 do
        local n = Nuke.active[i]
        n.t = n.t + dt
        for _, L in ipairs(n.layers) do
            if alive(L.e) and L.c ~= nil then
                local ok, k = pcall(L.def.step, L, n.t * (n.v.speed or 1.0), n.scale, n)
                if not ok then print("[Nuke] " .. L.def.key .. ": " .. tostring(k)); k = 0 end
                local rate = L.def.pbs * k
                if rate > 0.5 then
                    L.c.PARTICLES_BY_SECOND = rate
                    if L.stopped ~= false then L.e:setStopAdd(false); L.stopped = false end
                elseif L.stopped ~= true then
                    L.e:setStopAdd(true); L.stopped = true
                end
            end
        end
        if n.t > n.tEnd + 0.5 then
            removeNuke(n)
            table.remove(Nuke.active, i)
        end
    end
end

function Nuke.clear()
    for _, n in ipairs(Nuke.active) do removeNuke(n) end
    Nuke.active = {}
end

-- Sacudida de cámara para quien la quiera: amplitud (u) de las explosiones recientes
function Nuke.shake()
    local a = 0
    for _, n in ipairs(Nuke.active) do
        local t = n.t
        if t > 0.15 and t < 2.5 then a = math.max(a, n.scale * n.v.capR * 0.6 * (1 - (t - 0.15) / 2.35)) end
    end
    return a
end

-- Destello para el fondo: 0..1 durante el primer instante
function Nuke.flash()
    local f = 0
    for _, n in ipairs(Nuke.active) do
        if n.t < 0.6 then f = math.max(f, 1 - n.t / 0.6) end
    end
    return f * f
end

-- ============================================================================
-- DEMO
-- ============================================================================
local C_TITLE = Color.new(1.00, 0.62, 0.20, 1.0)
local C_WHITE = Color.new(1.00, 1.00, 1.00, 1.0)
local C_DIM   = Color.new(0.60, 0.60, 0.65, 1.0)
local C_ON    = Color.new(0.20, 1.00, 0.30, 1.0)
local C_OFF   = Color.new(1.00, 0.55, 0.20, 1.0)
local C_KEY   = Color.new(1.00, 0.90, 0.20, 1.0)
local C_DESC  = Color.new(0.80, 0.85, 0.95, 1.0)

local state = {}
local input, win, tw

local function cfgNum(v, def)
    v = tonumber(v)
    if v == nil then return def end
    return v
end
-- Interruptores como "int" 1/0 en el JSON: las variables de tipo "bool" llegan al script siempre como 0
local function cfgBool(v, def)
    if v == false or v == 0 or v == "false" or v == "0" then return false end
    if v == true or v == 1 or v == "true" or v == "1" then return true end
    return def
end

local function variant() return Nuke.VARIANTS[state.variant] end

local function detonate()
    if state.exclusive then Nuke.clear() end
    local v = variant()
    local n = Nuke.spawn(0, 0, 0, state.scale, v.id)
    if n ~= nil then
        state.count = state.count + 1
        state.sinceLast = 0
        print("[NuclearExplosion] detonation " .. state.count .. " " .. v.id .. " (scale " .. state.scale .. ")")
    end
end

local function updateCamera(dt)
    local cam = Components:Camera():getCamera()
    local wheel = input:getMouseWheelY()
    if state.keys then
        if wheel ~= 0 then state.dist = math.max(25, math.min(260, state.dist - wheel * 8)) end
        if input:isCharPressed("Left")  then state.yaw = state.yaw - 35 * dt end
        if input:isCharPressed("Right") then state.yaw = state.yaw + 35 * dt end
    end

    -- encuadre según la variante (la megatón es más alta y ancha): se suaviza para no dar saltos
    local v = variant()
    local goal = math.max(v.height, v.capR * 0.85, 0.35) * v.size
    state.frame = lerp(state.frame or goal, goal, math.min(1, dt * 1.5))
    local S = state.scale * state.frame
    local yr = math.rad(state.yaw)
    local d = math.max(10, state.dist * S)
    local tx, ty, tz = 0, math.max(2.0, 17 * state.scale * v.height * v.size), 0
    state.lookY = lerp(state.lookY or ty, ty, math.min(1, dt * 1.5))
    local px, py, pz = tx + math.sin(yr) * d, math.max(1.6, 6 * S), tz + math.cos(yr) * d

    local amp = Nuke.shake()
    if amp > 0 then
        px = px + (math.random() - 0.5) * amp
        py = py + (math.random() - 0.5) * amp
    end
    cam:setPosition(Vertex3D.new(px, py, pz))

    local dx, dy, dz = tx - px, state.lookY - py, tz - pz
    local yaw     = math.deg(math.atan2(dx, -dz))
    local pitchUp = math.deg(math.atan2(dy, math.sqrt(dx * dx + dz * dz)))
    cam:setRotationFromEulerAngles(-pitchUp, yaw, 0)
end

local function updateSky(dt)
    local sky = variant().sky
    state.sky = state.sky or { sky[1], sky[2], sky[3] }
    for i = 1, 3 do state.sky[i] = lerp(state.sky[i], sky[i], math.min(1, dt * 1.2)) end
    local f = Nuke.flash()
    local fl = variant().flash
    win:setClearColor(lerp(state.sky[1], fl[1], f), lerp(state.sky[2], fl[2], f), lerp(state.sky[3], fl[3], f), 0.0)
end

local function drawHUD()
    if not state.showHUD then
        tw:writeTextAtlasCache(14, 14, "H - show panel", C_DIM, 0.52)
        return
    end
    local v = variant()
    tw:writeTextAtlasCache(14, 40, "NUCLEAR EXPLOSION", C_TITLE, 0.70)
    tw:writeTextAtlas(14, 82, v.index .. "/" .. #Nuke.VARIANTS .. "  " .. v.name, C_WHITE, 0.70)
    tw:writeTextAtlas(14, 112, v.desc, C_DESC, 0.50)
    tw:writeTextAtlas(14, 140, string.format("Scale: %.2f    Detonations: %d    Alive: %d", state.scale, state.count, #Nuke.active), C_WHITE, 0.52)
    tw:writeTextAtlas(14, 164, "Auto detonate (cycles the variants): " .. (state.auto and "ON" or "OFF"), state.auto and C_ON or C_OFF, 0.52)
    local y = 200
    local keys = {
        { "Space",      "detonate" },
        { "1 - 9",      "pick a variant and detonate (6-9: normal explosions)" },
        { "A",          "auto detonate on/off" },
        { "Up/Down",    "scale" },
        { "Left/Right", "orbit camera" },
        { "Wheel",      "zoom" },
        { "H",          "hide panel" },
    }
    for _, k in ipairs(keys) do
        tw:writeTextAtlasCache(14, y, k[1], C_KEY, 0.55)
        tw:writeTextAtlasCache(150, y, k[2], C_DIM, 0.55)
        y = y + 24
    end
end

function onStart()
    input = Components:Input()
    win   = Components:Window()
    tw    = Components:Render():getTextWriter()
    Nuke.clear()
    state = {
        scale     = cfgNum(nukeScale, 1.0),
        auto      = cfgBool(autoDetonate, true),
        interval  = cfgNum(autoInterval, 26.0),
        dist      = cfgNum(cameraDistance, 52.0),
        keys      = cfgBool(keyboard, true),     -- false = demo desatendida (pruebas): ignora el teclado
        exclusive = cfgBool(exclusive, false),   -- true = cada detonación borra las anteriores
        variant   = math.max(1, math.min(#Nuke.VARIANTS, math.floor(cfgNum(startVariant, 1)))),
        yaw       = 0.0,
        count     = 0,
        sinceLast = 0.0,
        startIn   = 1.0,     -- deja cargar la escena antes de la primera detonación
        waited    = 0.0,
        showHUD   = true,
    }
    print("[NuclearExplosion] Space = detonate, 1-9 = variant, A = auto, Up/Down = scale, Left/Right = orbit, H = panel")
end

local function _update()
    local dt = Brakeza:getDeltaTime()
    if not state.running then
        state.running = true
        print("[NuclearExplosion] running (keyboard " .. tostring(state.keys) .. ", auto " .. tostring(state.auto) .. ")")
    end

    if state.keys then
        if input:isCharFirstEventDown("Space") then detonate() end
        for i = 1, #Nuke.VARIANTS do
            if input:isCharFirstEventDown(tostring(i)) then state.variant = i; detonate() end
        end
        if input:isCharFirstEventDown("A")    then state.auto = not state.auto end
        if input:isCharFirstEventDown("H")    then state.showHUD = not state.showHUD end
        if input:isCharFirstEventDown("Up")   then state.scale = math.min(4.0, state.scale + 0.25) end
        if input:isCharFirstEventDown("Down") then state.scale = math.max(0.25, state.scale - 0.25) end
    end

    state.sinceLast = state.sinceLast + dt
    if state.startIn > 0 then
        -- espera a que la escena termine de cargar (con un tope de 4 s: hay proyectos con trabajos en segundo plano)
        state.waited = state.waited + dt
        if Brakeza:getPendingJobsCount() == 0 or state.waited > 4.0 then state.startIn = state.startIn - dt end
        if state.startIn <= 0 and state.auto then detonate() end
    elseif state.auto and state.sinceLast >= (variant().interval or state.interval) then
        -- automático: pasa a la siguiente variante
        state.variant = state.variant % #Nuke.VARIANTS + 1
        detonate()
    end

    Nuke.update(dt)
    updateCamera(dt)
    updateSky(dt)
    drawHUD()
end

function onUpdate()
    local ok, err = pcall(_update)
    if not ok then print("[NuclearExplosion] ERROR: " .. tostring(err)) end
end

function onEnd()
    Nuke.clear()
    pcall(function() Components:Window():setClearColor(0.0, 0.0, 0.0, 0.0) end)
end
