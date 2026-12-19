--[[
 Brakeza3D - 3D/2D game engine
 Author:  Eduardo Rodríguez Álvarez
 GitHub:  https://github.com/rzeronte/brakeza3d
 Web:     https://brakeza.com
 Started: 2018-09-30
 Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 License: GNU General Public License v3.0 (see LICENSE)
--]]
-- RollbackDuel.lua (RollbackProject): rollback netcode with two balls that push each other in a small arena.
--   Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=host
--   Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=join
-- Nobody waits for the other player: the remote input is predicted (its last known one repeated) and, when the real
-- one arrives and differs, the engine loads the saved state of that tick (onNetLoad) and simulates again up to now.
-- The input is a state ("which direction is held"), sent every tick: that is what makes repeating it a good guess.
-- With --set netBot=true both players are bots that change direction every now and then; without it, WASD.

local ARENA = 12            -- m: the arena is [-ARENA, ARENA]
local ACCEL = 30            -- m/s^2 while a direction is held
local FRICTION = 0.90       -- velocity kept per tick
local RADIUS = 0.8
local dt = 1 / 30

local role, seconds, useBot
local elapsed, nextReport = 0.0, 1.0
local finished = false
local started = false
local players = {}          -- peer -> {x, z, vx, vz, dir, hits}
local order = {}            -- peers in a fixed order (same on every machine)
local views = {}
local botDir, botUntil = 0, 0
local simTicks = 0

local DIRS = { [0] = { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } }

local function log(fmt, ...)
    local line = string.format("[Rollback] " .. fmt, ...)
    print((line:gsub("%%", "pct")))
end

local function readDir()
    if useBot then
        if Net.tick() >= botUntil then
            botDir = math.random(0, 8)
            botUntil = Net.tick() + math.random(8, 40)
        end
        return botDir
    end
    local input = Components:Input()
    local x, z = 0, 0
    if input:isCharPressed("A") then x = x - 1 end
    if input:isCharPressed("D") then x = x + 1 end
    if input:isCharPressed("W") then z = z - 1 end
    if input:isCharPressed("S") then z = z + 1 end
    for d = 0, 8 do
        if DIRS[d][1] == x and DIRS[d][2] == z then return d end
    end
    return 0
end

-- ---- Simulation: only reads the commands, keeps everything in `players`
local function step()
    for _, peer in ipairs(order) do
        local p = players[peer]
        local d = DIRS[p.dir]
        local len = (d[1] ~= 0 and d[2] ~= 0) and 0.7071 or 1
        p.vx = (p.vx + d[1] * len * ACCEL * dt) * FRICTION
        p.vz = (p.vz + d[2] * len * ACCEL * dt) * FRICTION
        p.x, p.z = p.x + p.vx * dt, p.z + p.vz * dt
        if p.x < -ARENA or p.x > ARENA then p.vx = -p.vx; p.x = math.max(-ARENA, math.min(ARENA, p.x)) end
        if p.z < -ARENA or p.z > ARENA then p.vz = -p.vz; p.z = math.max(-ARENA, math.min(ARENA, p.z)) end
    end
    -- The balls push each other: what one player does changes the other one (and so mispredictions matter)
    for i = 1, #order do
        for j = i + 1, #order do
            local a, b = players[order[i]], players[order[j]]
            local dx, dz = b.x - a.x, b.z - a.z
            local dist = math.sqrt(dx * dx + dz * dz)
            if dist > 0 and dist < RADIUS * 2 then
                local nx, nz = dx / dist, dz / dist
                local push = (RADIUS * 2 - dist) * 0.5
                a.x, a.z = a.x - nx * push, a.z - nz * push
                b.x, b.z = b.x + nx * push, b.z + nz * push
                local rel = (b.vx - a.vx) * nx + (b.vz - a.vz) * nz
                if rel < 0 then
                    a.vx, a.vz = a.vx + nx * rel, a.vz + nz * rel
                    b.vx, b.vz = b.vx - nx * rel, b.vz - nz * rel
                    a.hits, b.hits = a.hits + 1, b.hits + 1
                end
            end
        end
    end
end

function onNetTick(tick, commands)
    if not started then return end
    for i = 1, #commands do
        local c = commands[i]
        if c.name == "input" and players[c.peer] ~= nil then players[c.peer].dir = c.dir end
    end
    step()
    if not Net.isResimulating() then simTicks = simTicks + 1 end
    -- Our input for the coming ticks: one per tick, even when it does not change
    if not Net.isResimulating() then Net.send("input", { dir = readDir() }) end
end

-- ---- Rollback contract: a copy of the state before a tick, and putting it back
function onNetSave(tick)
    local copy = {}
    for peer, p in pairs(players) do
        copy[peer] = { x = p.x, z = p.z, vx = p.vx, vz = p.vz, dir = p.dir, hits = p.hits }
    end
    return copy
end

function onNetLoad(tick, state)
    players = {}
    for peer, p in pairs(state) do
        players[peer] = { x = p.x, z = p.z, vx = p.vx, vz = p.vz, dir = p.dir, hits = p.hits }
    end
end

function onNetChecksum(tick)
    local parts = {}
    for _, peer in ipairs(order) do
        local p = players[peer]
        parts[#parts + 1] = string.format("%d:%.6f,%.6f,%.6f,%.6f,%d", peer, p.x, p.z, p.vx, p.vz, p.hits)
    end
    return table.concat(parts, "|")
end

function onNetDump(tick)
    return "tick " .. tick .. "\n" .. onNetChecksum(tick):gsub("|", "\n")
end

local function finish(pass)
    if finished then return end
    finished = true
    local s = Net.stats()
    local sync = s.sync
    local hits = 0
    for _, p in pairs(players) do hits = hits + p.hits end
    log("RESULT %s role=%s simTicks=%d rollbacks=%d resimulated=%d maxDepth=%d mispredictions=%d stalls=%d verified=%d desynced=%s hits=%d ping=%.0fms",
        pass and "PASS" or "FAIL", role, simTicks, sync.rollbacks or 0, sync.resimulated or 0, sync.maxDepth or 0,
        sync.mispredictions or 0, sync.stalls or 0, sync.verified or 0, tostring(sync.desynced), hits, s.ping)
    Net.leave()
    Brakeza:requestExit(pass and 0 or 1)
end

function onStart()
    role = Brakeza:getCliParam("netRole") or "host"
    seconds = tonumber(Brakeza:getCliParam("netSeconds")) or 30
    useBot = (Brakeza:getCliParam("netBot") or "false") == "true"
    local address = Brakeza:getCliParam("netAddress") or "127.0.0.1"
    local port = tonumber(Brakeza:getCliParam("netPort")) or 27018
    local delay = tonumber(Brakeza:getCliParam("inputDelay")) or 2
    if not useBot then Components:Input():setKeyboardEnabled(true) end

    local cam = Components:Camera():getCamera()
    cam:setPosition(Vertex3D.new(0, 26, 20))
    cam:setRotationFromEulerAngles(52, 0, 0)

    Net.configure({ gameId = "brakeza-rollback-duel", gameVersion = "1", name = role, tickRate = 30, fixedStep = true })
    Net.defineCommand("input", { "dir:u8" })

    Net.onSyncStart(function(tick, peers, model)
        players, order = {}, {}
        for i, peer in ipairs(peers) do
            order[i] = peer
            players[peer] = { x = (i == 1) and -4 or 4, z = 0, vx = 0, vz = 0, dir = 0, hits = 0 }
            if views[peer] == nil then
                views[peer] = ObjectFactory.Mesh3D("../assets/models/basic/icosphere.fbx", Vertex3D.new(0, RADIUS, 0))
                views[peer]:setScale(RADIUS)
            end
        end
        started = true
        log("%s start at tick %d with %d peers", model, tick, #peers)
    end)
    Net.onDesync(function(tick, peer) log("DESYNC at tick %d (peer %d): dumps in logs/net/", tick, peer) end)
    Net.onPeerJoined(function(peer, name)
        log("peer %d joined: %s", peer, name)
        if Net.isHost() then Net.start("rollback", { inputDelay = delay, maxRollback = 10, checksumInterval = 30 }) end
    end)
    Net.onPeerLeft(function(peer, reason) log("peer %d left: %s", peer, reason) end)

    local ok
    if role == "host" then ok = Net.host(port) else ok = Net.join(address, port) end
    log("%s on port %d: %s", role, port, ok and "started" or "FAILED")
end

function onUpdate()
    elapsed = elapsed + Brakeza:getDeltaTime()
    for peer, view in pairs(views) do
        local p = players[peer]
        if p ~= nil then view:setPosition(Vertex3D.new(p.x, RADIUS, p.z)) end
    end
    if finished then return end
    if elapsed >= nextReport then
        nextReport = nextReport + 5.0
        log("t=%.0fs %s", elapsed, Net.stats().sync.status or "")
    end
    if elapsed >= seconds then
        local sync = Net.stats().sync
        finish(started and simTicks > 0 and not sync.desynced and (role ~= "host" or (sync.verified or 0) > 0))
    end
end
