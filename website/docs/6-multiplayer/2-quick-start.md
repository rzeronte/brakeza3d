---
sidebar_position: 2
title: Quick start
description: Host and join a Brakeza3D network session from Lua, exchange chat messages and start a sync model.
---

# Quick start
---

This page connects two instances of the engine on the same machine and starts a sync model. Everything goes in a
**global script** of your project.

## 1. Configure the session
---

```lua
function onStart()
    Net.configure({
        gameId = "my-game",      -- peers with a different gameId are rejected
        gameVersion = "1",       -- ... and so are peers with a different version
        name = "Player",
        tickRate = 30,
    })
end
```

`gameId` and `gameVersion` are checked in the handshake: an old build cannot join a new one by mistake.

## 2. Host or join
---

One instance hosts, the other joins. A simple way to choose is a [CLI parameter](../4-scripting-api/1-index.md)
declared in the project (`--set netRole=host` / `--set netRole=join`):

```lua
local role = Brakeza:getCliParam("netRole") or "host"
local port = 27015

Net.onConnected(function(localPeer) print("connected as peer " .. localPeer) end)
Net.onPeerJoined(function(peer, name) print(name .. " joined as peer " .. peer) end)
Net.onPeerLeft(function(peer, reason) print("peer " .. peer .. " left: " .. reason) end)
Net.onDisconnected(function(reason) print("disconnected: " .. reason) end)

if role == "host" then
    Net.host(port)
else
    Net.join("127.0.0.1", port)
end
```

The host is always peer `0`. Clients get `1`, `2`... in the order they join.

Run two instances:

```bash
Brakeza3D -p MyProject.json --log-console --set netRole=host
Brakeza3D -p MyProject.json --log-console --set netRole=join
```

## 3. Chat and session info
---

```lua
Net.onChat(function(fromPeer, text) print(fromPeer .. ": " .. text) end)
Net.chat("hello")

for _, p in ipairs(Net.peers()) do
    print(p.id, p.name, p.ping, p.isLocal)
end
```

## 4. Define commands and the tick
---

```lua
Net.defineCommand("move", { "unit:u16", "x:q:-100:100:16", "z:q:-100:100:16" })

function onNetTick(tick, commands)
    for _, c in ipairs(commands) do
        if c.name == "move" then
            -- c.peer sent it; c.unit, c.x and c.z are the fields
        end
    end
end
```

Send a command whenever the player does something:

```lua
Net.send("move", { unit = 3, x = 10.5, z = -2 })
```

## 5. Start a sync model
---

When everybody is connected, the host starts the model. Clients follow it on their own, and **every** machine gets
`onSyncStart` at the same tick: reset your game there.

```lua
Net.onSyncStart(function(tick, peers, model)
    resetGame(peers)   -- same initial state on every machine
end)

Net.onPeerJoined(function(peer, name)
    if Net.isHost() then
        Net.start("lockstep", { inputDelay = 4, checksumInterval = 30 })
    end
end)
```

Use `"server"` or `"rollback"` instead of `"lockstep"` to pick another model: the rest of the game keeps the same
shape. See [Sync model recipes](./4-sync-models.md) for what each one needs.

## Working examples
---

The engine ships one demo project per model, all with a bot so they run on their own:

| Project | Script | Model |
|---------|--------|-------|
| `Examples/Network/NetTestProject.json` | `assets/scripts/Examples/Network/NetChatTest.lua` | Session only: host, join, ping, chat |
| `Examples/Network/LockstepCubesProject.json` | `assets/scripts/Examples/Network/LockstepCubes.lua` | Lockstep with 200 units, desync test and replays |
| `Examples/Network/ServerAuthProject.json` | `assets/scripts/Examples/Network/ServerAuthDemo.lua` | Server-authoritative with prediction, interpolation and relevance |
| `Examples/Network/RollbackProject.json` | `assets/scripts/Examples/Network/RollbackDuel.lua` | Rollback duel between two balls |

```bash
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=host --set netBot=true
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=join --set netBot=true --net-lag 150 --net-loss 5
```
