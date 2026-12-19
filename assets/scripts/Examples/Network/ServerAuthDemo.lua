--[[
 Brakeza3D - 3D/2D game engine
 Author:  Eduardo Rodríguez Álvarez
 GitHub:  https://github.com/rzeronte/brakeza3d
 Web:     https://brakeza.com
 Started: 2018-09-30
 Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 License: GNU General Public License v3.0 (see LICENSE)
--]]
-- ServerAuthDemo.lua (ServerAuthProject): authoritative server, one controllable object per player.
--   Brakeza3D -p Examples/Network/ServerAuthProject.json --log-console --set netRole=host
--   Brakeza3D -p Examples/Network/ServerAuthProject.json --log-console --set netRole=join
-- The server (host) simulates everything: every player's ball and a crowd of wandering cubes. Clients send their
-- input (WASD or, with --set netBot=true, a bot that walks in circles), predict their own ball and correct it when a
-- snapshot says otherwise (onReconcile). The other entities are drawn interpolated about 100 ms in the past, and
-- only those near your ball arrive (relevance). The Network panel shows the snapshot size and the kbps.
-- Server events: when a cube reaches its target the server sends an unreliable "arrived" event with its position (only
-- clients looking near it get it), and every second a reliable "beat" event with a counter (none may be missing).
-- Load test: --set netWanderers=500 --set netRelevance=0 (everything to everyone; the snapshot goes in several parts).
-- --set netView=true makes the client send its view (its ball) instead of relying on its entity, like an RTS camera.
-- --set netExpect=N: the client measures how long after joining it has N entities (join in the middle of a match).

local BALL_MODEL = "../assets/models/basic/icosphere.fbx"
local CUBE_MODEL = "../assets/models/basic/cube.fbx"
local AREA = 60             -- m: the world is [-AREA, AREA] on X and Z
local SPEED = 8             -- m/s of a player
local WANDERER_SPEED = 3

local role, seconds, useBot, wandererCount, relevance, useView, expected
local elapsed, nextReport = 0.0, 1.0
local finished = false
local dt = 1 / 30

-- server
local players = {}          -- peer -> {id, state={x, z}}
local wanderers = {}        -- {id, state={x, z}, tx, tz}
local views = {}            -- netId -> Mesh3D

-- client
local myId = nil
local predicted = nil       -- {x, z}: my ball as I predict it
local errors = { count = 0, sum = 0, max = 0 }
local seenMin, seenMax = 1e9, 0
local joinAt, syncAt, joinMs = nil, nil, nil
local beats = { count = 0, last = nil, missing = 0 }
local arrivals = 0
local beatCounter, nextBeat = 0, 1.0

local function log(fmt, ...)
    local line = string.format("[ServerAuth] " .. fmt, ...)
    print((line:gsub("%%", "pct")))
end

local function clamp(v, lo, hi) return math.max(lo, math.min(hi, v)) end

-- The same movement on the server and in the client prediction. The input travels as whole numbers (-100..100
-- stored as 0..200 in a byte), so both sides use exactly the same value.
local function applyInput(state, cmd)
    local mx, mz = (cmd.mx - 100) / 100, (cmd.mz - 100) / 100
    state.x = clamp(state.x + mx * SPEED * dt, -AREA, AREA)
    state.z = clamp(state.z + mz * SPEED * dt, -AREA, AREA)
end

local function readInput(tick)
    if useBot then
        -- Each peer walks its own circle; the radius changes slowly so it also crosses the crowd
        local peer = math.max(Net.localPeer(), 0)
        local a = tick * 0.035 + peer * 2.1
        return math.cos(a), math.sin(a)
    end
    local input = Components:Input()
    local mx, mz = 0, 0
    if input:isCharPressed("A") then mx = mx - 1 end
    if input:isCharPressed("D") then mx = mx + 1 end
    if input:isCharPressed("W") then mz = mz - 1 end
    if input:isCharPressed("S") then mz = mz + 1 end
    return mx, mz
end

-- Net.bind: the engine places the object at the entity's position every frame (the server's current state on the
-- host, the interpolated one on clients). The y of the object is kept: these entities only replicate x and z.
local function makeView(id, model, scale, bound)
    local obj = ObjectFactory.Mesh3D(model, Vertex3D.new(0, scale, 0))
    obj:setName("Net_" .. id)
    obj:setScale(scale)
    views[id] = obj
    if bound then Net.bind(id, obj) end
    return obj
end

local function removeView(id)
    Net.unbind(id)
    if views[id] ~= nil then
        views[id]:setRemoved(true)
        views[id] = nil
    end
end

local function spawnPlayer(peer)
    local state = { x = Net.random(-10, 10), z = Net.random(-10, 10) }
    local id = Net.spawn("player", peer, state)
    players[peer] = { id = id, state = state }
    makeView(id, BALL_MODEL, 0.6, true)
    log("spawned player entity %d for peer %d", id, peer)
end

local function finish(pass, extra)
    if finished then return end
    finished = true
    local s = Net.stats()
    local sync = Net.stats().sync
    local snapKbps = 0
    for _, ch in ipairs(s.channels) do
        if ch.name == "Snapshots" then snapKbps = (role == "host") and ch.kbpsOut or ch.kbpsIn end
    end
    log("RESULT %s role=%s snapshots=%d complete=%d parts=%d avgBytes=%d snapKbps=%.1f maxGap=%.0fms entitiesSeen=%d..%d reconciles=%d errAvg=%.3fm errMax=%.3fm inputsLost=%d dropped=%d events=%d beats=%d beatsMissing=%d arrivals=%d join=%s ping=%.0fms %s",
        pass and "PASS" or "FAIL", role, sync.snapshots or 0, sync.completeSnapshots or 0, sync.parts or 0,
        sync.avgSnapshotBytes or 0, snapKbps, sync.maxGapMs or 0,
        seenMin < 1e9 and seenMin or 0, seenMax, sync.reconciles or 0,
        errors.count > 0 and errors.sum / errors.count or 0, errors.max, sync.inputsLost or 0, sync.dropped or 0,
        sync.events or 0, beats.count, beats.missing, arrivals, joinMs and string.format("%.0fms", joinMs) or "-",
        s.ping, extra or "")
    Net.leave()
    Brakeza:requestExit(pass and 0 or 1)
end

function onStart()
    role = Brakeza:getCliParam("netRole") or "host"
    seconds = tonumber(Brakeza:getCliParam("netSeconds")) or 30
    useBot = (Brakeza:getCliParam("netBot") or "false") == "true"
    wandererCount = tonumber(Brakeza:getCliParam("netWanderers")) or 80
    relevance = tonumber(Brakeza:getCliParam("netRelevance")) or 30
    useView = (Brakeza:getCliParam("netView") or "false") == "true"
    expected = tonumber(Brakeza:getCliParam("netExpect")) or 0
    local address = Brakeza:getCliParam("netAddress") or "127.0.0.1"
    local port = tonumber(Brakeza:getCliParam("netPort")) or 27017

    if not useBot then Components:Input():setKeyboardEnabled(true) end
    local cam = Components:Camera():getCamera()
    cam:setPosition(Vertex3D.new(0, 70, 55))
    cam:setRotationFromEulerAngles(52, 0, 0)

    Net.configure({ gameId = "brakeza-server-auth-demo", gameVersion = "1", name = role, tickRate = 30, fixedStep = true })
    Net.defineCommand("input", { "mx:u8", "mz:u8" })
    -- Position quantized to 16 bits over [-AREA, AREA] (about 2 mm); x/z are also the relevance position
    Net.defineEntity("player", { "x:q:-60:60:16", "z:q:-60:60:16" }, { x = "x", z = "z" })
    Net.defineEntity("wanderer", { "x:q:-60:60:12", "z:q:-60:60:12" }, { x = "x", z = "z" })
    Net.defineEvent("arrived", { "x:q:-60:60:12", "z:q:-60:60:12" })
    Net.defineEvent("beat", { "n:u32" })

    Net.onSyncStart(function(tick, peers, model) syncAt = elapsed end)
    Net.onEvent("arrived", function(data, tick) arrivals = arrivals + 1 end)
    Net.onEvent("beat", function(data, tick)
        beats.count = beats.count + 1
        if beats.last ~= nil and data.n ~= beats.last + 1 then
            beats.missing = beats.missing + math.max(0, data.n - beats.last - 1)
            log("beat %d after %d", data.n, beats.last)
        end
        beats.last = data.n
    end)

    Net.onPeerJoined(function(peer, name)
        log("peer %d joined: %s", peer, name)
        if Net.isHost() then spawnPlayer(peer) end
    end)
    Net.onPeerLeft(function(peer, reason)
        log("peer %d left: %s", peer, reason)
        local p = players[peer]
        if Net.isHost() and p ~= nil then
            Net.despawn(p.id)
            removeView(p.id)
            players[peer] = nil
        end
    end)
    Net.onDisconnected(function(reason) log("disconnected: %s", reason) end)

    -- Client: entities that arrive and leave (by relevance or because the server destroyed them)
    Net.onEntityEnter(function(id, typeName, owner)
        local mine = Net.isMine(id)
        if mine and typeName == "player" then
            myId = id
            log("my entity is %d", id)
        end
        -- My own ball is drawn from the prediction, not bound to the (older) server state
        makeView(id, typeName == "player" and BALL_MODEL or CUBE_MODEL, typeName == "player" and 0.6 or 0.4, not mine)
    end)
    Net.onEntityLeave(function(id) removeView(id) end)

    -- Client: authoritative state of my ball + my inputs the server had not processed yet
    Net.onReconcile(function(id, state, inputs)
        local before = predicted
        predicted = { x = state.x, z = state.z }
        for i = 1, #inputs do
            local cmds = inputs[i].commands
            for j = 1, #cmds do
                if cmds[j].name == "input" then applyInput(predicted, cmds[j]) end
            end
        end
        if before ~= nil then
            local e = math.sqrt((before.x - predicted.x) ^ 2 + (before.z - predicted.z) ^ 2)
            errors.count = errors.count + 1
            errors.sum = errors.sum + e
            if e > errors.max then errors.max = e end
            if e > 0.5 then log("large correction %.2fm at t=%.1fs (%d inputs pending, first seq %d, tick %d) before %.2f,%.2f server %.2f,%.2f", e, elapsed, #inputs, #inputs > 0 and inputs[1].seq or -1, Net.tick(), before.x, before.z, state.x, state.z) end
        end
    end)

    local ok
    if role == "host" then
        ok = Net.host(port)
        Net.start("server", { snapshotInterval = 2, interpolation = 100, relevance = relevance })
        spawnPlayer(0)
        for i = 1, wandererCount do
            local state = { x = Net.random(-AREA, AREA), z = Net.random(-AREA, AREA) }
            local id = Net.spawn("wanderer", -1, state)
            wanderers[i] = { id = id, state = state, tx = state.x, tz = state.z }
            makeView(id, CUBE_MODEL, 0.4, true)
        end
    else
        joinAt = elapsed
        ok = Net.join(address, port)
    end
    log("%s on port %d: %s", role, port, ok and "started" or "FAILED")
end

function onNetTick(tick, commands)
    -- My input, for everyone (the host too: its commands arrive in this same tick as peer 0)
    local mx, mz = readInput(tick)
    local cmd = { mx = math.floor(mx * 100 + 100.5), mz = math.floor(mz * 100 + 100.5) }
    Net.send("input", cmd)

    if Net.isAuthority() then
        for i = 1, #commands do
            local c = commands[i]
            local p = players[c.peer]
            if p ~= nil and c.name == "input" then applyInput(p.state, c) end
        end
        for i = 1, #wanderers do
            local w = wanderers[i]
            local dx, dz = w.tx - w.state.x, w.tz - w.state.z
            local d = math.sqrt(dx * dx + dz * dz)
            if d < 0.5 then
                Net.event("arrived", { x = w.state.x, z = w.state.z }, { reliable = false, x = w.state.x, z = w.state.z })
                w.tx, w.tz = math.random(-AREA, AREA), math.random(-AREA, AREA)
            else
                local step = math.min(d, WANDERER_SPEED * dt)
                w.state.x = w.state.x + dx / d * step
                w.state.z = w.state.z + dz / d * step
            end
        end
        if tick % 30 == 0 then
            beatCounter = beatCounter + 1
            Net.event("beat", { n = beatCounter })
        end
    elseif predicted ~= nil then
        applyInput(predicted, cmd)   -- prediction: my ball moves now, without waiting for the server
        if useView then Net.setView(predicted.x, 0, predicted.z, relevance) end
    end
end

function onUpdate()
    elapsed = elapsed + Brakeza:getDeltaTime()

    if not Net.isAuthority() then
        if myId ~= nil and predicted ~= nil and views[myId] ~= nil then
            views[myId]:setPosition(Vertex3D.new(predicted.x, 0.6, predicted.z))
        end
        local seen = #Net.entities()
        if joinMs == nil and syncAt ~= nil and expected > 0 and seen >= expected then
            joinMs = (elapsed - joinAt) * 1000
            log("all %d entities %.0f ms after Net.join (%.0f ms after the sync start)", seen, joinMs, (elapsed - syncAt) * 1000)
        end
        if elapsed > 5 and seen > 0 then
            seenMin = math.min(seenMin, seen)
            seenMax = math.max(seenMax, seen)
        end
    end

    if finished then return end
    if elapsed >= nextReport then
        nextReport = nextReport + 5.0
        local sync = Net.stats().sync
        log("t=%.0fs %s", elapsed, sync.status or "")
    end
    if elapsed >= seconds then
        local sync = Net.stats().sync
        local pass
        if role == "host" then
            pass = (sync.snapshots or 0) > 0
        else
            pass = myId ~= nil and (sync.reconciles or 0) > 0 and errors.max < 0.5 and seenMax > 1
                and (sync.maxGapMs or 0) < 1000 and beats.count > 0 and beats.missing == 0
                and (expected == 0 or (joinMs ~= nil and joinMs < 1000))
        end
        finish(pass)
    end
end
