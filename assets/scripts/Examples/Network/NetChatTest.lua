--[[
 Brakeza3D - 3D/2D game engine
 Author:  Eduardo Rodríguez Álvarez
 GitHub:  https://github.com/rzeronte/brakeza3d
 Web:     https://brakeza.com
 Started: 2018-09-30
 Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 License: GNU General Public License v3.0 (see LICENSE)
--]]
-- NetChatTest.lua (NetTestProject): the smallest network session. Two instances on one machine:
--   Brakeza3D -p Examples/Network/NetTestProject.json --log-console --set netRole=host
--   Brakeza3D -p Examples/Network/NetTestProject.json --log-console --set netRole=join
-- Each one waits for the other, measures the ping, sends one chat message and, after netSeconds,
-- prints "[NetTest] RESULT ..." and quits. Add --net-lag 150 --net-loss 5 to test a bad network.
-- Fixed step is on: onNetTick runs at 30 Hz whatever the frame rate.

local role, seconds
local elapsed = 0.0
local nextReport = 1.0
local netTicks = 0
local chatSent = false
local chatReceived = 0
local otherPeer = -1
local maxPing = -1
local finished = false

-- print() hands its text to the engine log as a printf format: a literal "%" in a message (a chat line, for
-- instance) would be read as a format specifier, so they are removed before printing
local function log(fmt, ...)
    local line = string.format("[NetTest] " .. fmt, ...)
    print((line:gsub("%%", "pct")))
end

function onStart()
    role = Brakeza:getCliParam("netRole") or "host"
    seconds = tonumber(Brakeza:getCliParam("netSeconds")) or 10
    local address = Brakeza:getCliParam("netAddress") or "127.0.0.1"
    local port = tonumber(Brakeza:getCliParam("netPort")) or 27015

    Net.configure({
        gameId = "brakeza-net-test",
        gameVersion = "1",
        name = role,
        tickRate = 30,
        fixedStep = true,
    })
    Net.onConnected(function(peer) log("connected as peer %d (seed %.0f)", peer, Net.seed()) end)
    Net.onDisconnected(function(reason) log("disconnected: %s", reason) end)
    Net.onPeerJoined(function(peer, name)
        log("peer %d joined: %s", peer, name)
        otherPeer = peer
    end)
    Net.onPeerLeft(function(peer, reason) log("peer %d left: %s", peer, reason) end)
    Net.onChat(function(from, text)
        log("chat from %d: %s", from, text)
        if from ~= Net.localPeer() then chatReceived = chatReceived + 1 end
    end)

    local ok
    if role == "host" then ok = Net.host(port) else ok = Net.join(address, port) end
    log("%s on port %d: %s", role, port, ok and "started" or "FAILED")
end

function onNetTick(tick, commands)
    netTicks = netTicks + 1
end

function onUpdate()
    if finished then return end
    elapsed = elapsed + Brakeza:getDeltaTime()

    if otherPeer >= 0 then
        local ping = Net.ping(otherPeer)
        if ping > maxPing then maxPing = ping end
        -- The chat goes once the ping is known: the message travels over a measured connection
        if not chatSent and ping >= 0 then
            Net.chat("hello from " .. role .. " at tick " .. Net.tick())
            chatSent = true
        end
    end

    if elapsed >= nextReport then
        nextReport = nextReport + 1.0
        local s = Net.stats()
        log("t=%.0fs state=%s tick=%d ping=%.0fms loss=%.1fpct netTicks=%d", elapsed, s.state, s.tick, s.ping,
            s.loss * 100, netTicks)
    end

    if elapsed >= seconds then
        finished = true
        local s = Net.stats()
        local pass = otherPeer >= 0 and chatSent and chatReceived > 0 and maxPing >= 0
        log("RESULT %s role=%s peer=%d other=%d ping=%.0fms chatReceived=%d netTicks=%d tick=%d dropped=%d resent=%d invalid=%d",
            pass and "PASS" or "FAIL", role, Net.localPeer(), otherPeer, s.ping, chatReceived, netTicks, s.tick,
            s.conditioner.dropped or 0, s.conditioner.retransmitted or 0, s.invalid)
        Net.leave()
        Brakeza:requestExit(pass and 0 or 1)
    end
end
