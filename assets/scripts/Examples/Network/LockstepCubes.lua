--[[
 Brakeza3D - 3D/2D game engine
 Author:  Eduardo Rodríguez Álvarez
 GitHub:  https://github.com/rzeronte/brakeza3d
 Web:     https://brakeza.com
 Started: 2018-09-30
 Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 License: GNU General Public License v3.0 (see LICENSE)
--]]
-- LockstepCubes.lua (LockstepCubesProject): deterministic lockstep with many units moved by orders.
--   Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=host
--   Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=join
--   Brakeza3D -p Examples/Network/LockstepCubesProject.json --log-console --set netRole=replay     (plays logs/net/lockstep_cubes.bzr)
-- Each peer runs a bot that gives "move" orders to its own cubes (host: even ones, client: odd ones) and now and
-- then a "shuffle" order that the simulation resolves with the session RNG (Net.random). The simulation only reads
-- the orders that arrive in onNetTick and keeps its state in whole millimetres: same orders, same result everywhere.
-- The host records the game and saves it when it ends; netRole=replay plays it back and compares the checksums.
-- --set desyncAt=N makes the client cheat N ticks after the start, to see the desync detection and the dumps.

local CUBES_MODEL = "../assets/models/basic/cube.fbx"
local AREA = 20000          -- mm: the units live in [-AREA, AREA] on X and Z
local SPEED = 90            -- mm per tick
local REPLAY_FILE = "lockstep_cubes.bzr"

local role, seconds, unitCount, inputDelay, desyncAt, replaySpeed
local cubes = {}            -- Mesh3D per unit (only the view)
local units = {}            -- simulation state: {x, z, tx, tz, px, pz} in mm (px/pz: position in the previous tick)
local simActive = false
local simStart = 0
local simTicks = 0
local lastTick = -1
local lastHash = 0
local ordersSeen = { mine = 0, others = 0 }
local localPeer = 0
local myParity = 0
local otherPeer = -1
local joinedAt = -1
local elapsed = 0.0
local nextReport = 1.0
local finished = false
local desynced = false
local desyncTick = -1
local desyncSeenAt = -1

local function log(fmt, ...)
    local line = string.format("[Lockstep] " .. fmt, ...)
    print((line:gsub("%%", "pct")))
end

local function clampInt(v, lo, hi)
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

-- Integer hash of the whole simulation state (whole numbers below 2^31, exact in a Lua double)
local function stateHash()
    local h = 7
    for i = 1, #units do
        local u = units[i]
        h = (h * 31 + u.x + AREA) % 2147483647
        h = (h * 31 + u.z + AREA) % 2147483647
        h = (h * 31 + u.tx + AREA) % 2147483647
        h = (h * 31 + u.tz + AREA) % 2147483647
    end
    return h
end

local function resetSimulation(tick)
    units = {}
    for i = 1, unitCount do
        local x = Net.random(-AREA, AREA)
        local z = Net.random(-AREA, AREA)
        units[i] = { x = x, z = z, tx = x, tz = z, px = x, pz = z }
    end
    simActive = true
    simStart = tick
    simTicks = 0
    lastHash = stateHash()
end

local function applyCommand(cmd)
    if cmd.name == "move" then
        local u = units[cmd.unit]
        if u ~= nil then
            u.tx = clampInt(cmd.x, -AREA, AREA)
            u.tz = clampInt(cmd.z, -AREA, AREA)
        end
    elseif cmd.name == "shuffle" then
        -- Resolved by the simulation with the session RNG: every machine draws the same numbers in the same order
        for _ = 1, cmd.count do
            local u = units[Net.random(1, #units)]
            u.tx = Net.random(-AREA, AREA)
            u.tz = Net.random(-AREA, AREA)
        end
    end
end

local function stepUnits()
    for i = 1, #units do
        local u = units[i]
        u.px, u.pz = u.x, u.z
        local dx, dz = u.tx - u.x, u.tz - u.z
        u.x = u.x + clampInt(dx, -SPEED, SPEED)
        u.z = u.z + clampInt(dz, -SPEED, SPEED)
    end
end

-- Local bot: decides orders for its own units. It may use math.random: what travels is the order, not the decision.
local function botOrders(tick)
    if (tick % 6) ~= 0 then return end
    for _ = 1, 3 do
        local i = math.random(1, unitCount)
        if (i % 2) ~= myParity then i = (i % unitCount) + 1 end
        Net.send("move", { unit = i, x = math.random(-AREA, AREA), z = math.random(-AREA, AREA) })
    end
    if (tick % 90) == 0 then Net.send("shuffle", { count = 5 }) end
end

local function finish(pass, extra)
    if finished then return end
    finished = true
    local s = Net.stats()
    local sync = Net.stats().sync
    log("RESULT %s role=%s units=%d simTicks=%d lastTick=%d hash=%d ordersMine=%d ordersOthers=%d stalls=%d verified=%d desynced=%s ping=%.0fms %s",
        pass and "PASS" or "FAIL", role, unitCount, simTicks, lastTick, lastHash, ordersSeen.mine, ordersSeen.others,
        sync.stalls or 0, sync.verified or 0, tostring(desynced), s.ping, extra or "")
    Net.leave()
    Brakeza:requestExit(pass and 0 or 1)
end

function onStart()
    role = Brakeza:getCliParam("netRole") or "host"
    seconds = tonumber(Brakeza:getCliParam("netSeconds")) or 30
    unitCount = tonumber(Brakeza:getCliParam("netCubes")) or 200
    inputDelay = tonumber(Brakeza:getCliParam("inputDelay")) or 4
    desyncAt = tonumber(Brakeza:getCliParam("desyncAt")) or -1
    replaySpeed = tonumber(Brakeza:getCliParam("replaySpeed")) or 1
    local address = Brakeza:getCliParam("netAddress") or "127.0.0.1"
    local port = tonumber(Brakeza:getCliParam("netPort")) or 27016

    for i = 1, unitCount do
        local cube = ObjectFactory.Mesh3D(CUBES_MODEL, Vertex3D.new(0, 0.3, 0))
        cube:setName("LockstepCube_" .. i)
        cube:setScale(0.3)
        cubes[i] = cube
    end
    local cam = Components:Camera():getCamera()
    cam:setPosition(Vertex3D.new(0, 38, 30))
    cam:setRotationFromEulerAngles(52, 0, 0)

    Net.configure({ gameId = "brakeza-lockstep-cubes", gameVersion = "1", name = role, tickRate = 30, fixedStep = true })
    Net.defineCommand("move", { "unit:u16", "x:i32", "z:i32" })
    Net.defineCommand("shuffle", { "count:u8" })

    Net.onSyncStart(function(tick, peers, model)
        localPeer = math.max(Net.localPeer(), 0)
        myParity = (localPeer == 0) and 0 or 1
        log("lockstep start at tick %d with %d peers (seed %.0f)", tick, #peers, Net.seed())
        resetSimulation(tick)
    end)
    Net.onDesync(function(tick, peer)
        desynced = true
        desyncTick = tick
        desyncSeenAt = elapsed
        log("DESYNC detected at tick %d (peer %d): dumps in logs/net/", tick, peer)
    end)
    Net.onReplayEnd(function(checked, mismatches)
        finish(checked > 0 and mismatches == 0, string.format("checked=%d mismatches=%d", checked, mismatches))
    end)
    Net.onPeerJoined(function(peer, name)
        log("peer %d joined: %s", peer, name)
        otherPeer = peer
        joinedAt = elapsed
    end)
    Net.onPeerLeft(function(peer, reason) log("peer %d left: %s", peer, reason) end)
    Net.onDisconnected(function(reason) log("disconnected: %s", reason) end)

    if role == "replay" then
        log("replay %s: %s", REPLAY_FILE, Net.playReplay(REPLAY_FILE, replaySpeed) and "playing" or "FAILED")
        return
    end
    local ok
    if role == "host" then ok = Net.host(port) else ok = Net.join(address, port) end
    log("%s on port %d: %s", role, port, ok and "started" or "FAILED")
end

function onNetTick(tick, commands)
    if not simActive then return end
    for i = 1, #commands do
        local cmd = commands[i]
        applyCommand(cmd)
        if cmd.peer == localPeer and role ~= "replay" then ordersSeen.mine = ordersSeen.mine + 1
        else ordersSeen.others = ordersSeen.others + 1 end
    end
    stepUnits()
    -- Forced cheat for the desync test: only the client, once
    if role == "join" and desyncAt >= 0 and tick == simStart + desyncAt then
        -- a different target: the unit walks somewhere else for a while, long enough for the next checksum
        units[1].tx = clampInt(units[1].tx + 5000, -AREA, AREA)
        log("cheating at tick %d (desyncAt)", tick)
    end
    simTicks = simTicks + 1
    lastTick = tick
    lastHash = stateHash()
    if role ~= "replay" then botOrders(tick) end
end

function onNetChecksum(tick)
    return stateHash()
end

function onNetDump(tick)
    local lines = { string.format("tick %d units %d hash %d", tick, #units, stateHash()) }
    for i = 1, #units do
        local u = units[i]
        lines[#lines + 1] = string.format("%d %d %d %d %d", i, u.x, u.z, u.tx, u.tz)
    end
    return table.concat(lines, "\n")
end

function onUpdate()
    elapsed = elapsed + Brakeza:getDeltaTime()

    -- View: interpolates between the last two ticks
    if simActive then
        local a = math.min(math.max(Net.alpha(), 0), 1)
        for i = 1, #units do
            local u = units[i]
            local x = (u.px + (u.x - u.px) * a) / 1000
            local z = (u.pz + (u.z - u.pz) * a) / 1000
            cubes[i]:setPosition(Vertex3D.new(x, 0.3, z))
        end
    end
    if finished or role == "replay" then return end

    if role == "host" and not simActive and otherPeer >= 0 and elapsed - joinedAt > 1.0 then
        Net.record()
        Net.start("lockstep", { inputDelay = inputDelay, checksumInterval = 30 })
    end

    if elapsed >= nextReport then
        nextReport = nextReport + 5.0
        local s = Net.stats()
        local sync = Net.stats().sync
        log("t=%.0fs %s | %s | hash=%d ping=%.0fms", elapsed, sync.model, sync.status or "", lastHash, s.ping)
    end

    -- Desync: a couple of seconds so the dumps reach the host before leaving
    if desynced and elapsed - desyncSeenAt > 2.0 then
        finish(desyncAt >= 0, string.format("desyncTick=%d", desyncTick))
        return
    end
    if elapsed >= seconds then
        if role == "host" then Net.stopRecord(REPLAY_FILE) end
        local sync = Net.stats().sync
        local pass = simActive and simTicks > 0 and ordersSeen.mine > 0 and ordersSeen.others > 0 and not desynced
        if role == "host" then pass = pass and (sync.verified or 0) > 0 end
        finish(pass)
    end
end
