---
sidebar_position: 4
title: Sync model recipes
description: How to write an RTS with lockstep, a shooter or driving game with a server-authoritative model, and a duel with rollback netcode in Brakeza3D.
---

# Sync model recipes
---

The three recipes share the same skeleton: configure, host or join, define commands, start the model from the host,
reset the game in `onSyncStart`, simulate in `onNetTick`, draw in `onUpdate`. Only the parts that differ are shown.

## RTS with lockstep
---

Every machine runs the whole simulation; only orders travel. An order given at tick `T` runs at `T + inputDelay` on
every machine at once, so pick an `inputDelay` that covers the latency (`4` ticks at 30 Hz is 133 ms).

```lua
local units = {}   -- simulation state: integers (millimetres), no floats needed

Net.defineCommand("move", { "unit:u16", "x:i32", "z:i32" })

Net.onSyncStart(function(tick, peers, model)
    units = {}
    for i = 1, 200 do
        units[i] = { x = (i % 20) * 1000, z = math.floor(i / 20) * 1000, tx = 0, tz = 0, owner = peers[(i % #peers) + 1] }
        units[i].tx, units[i].tz = units[i].x, units[i].z
    end
end)

function onNetTick(tick, commands)
    for _, c in ipairs(commands) do
        local u = units[c.unit]
        if c.name == "move" and u ~= nil and u.owner == c.peer then   -- validate: you only move your own units
            u.tx, u.tz = c.x, c.z
        end
    end
    for _, u in ipairs(units) do
        local dx, dz = u.tx - u.x, u.tz - u.z
        u.x = u.x + math.max(-90, math.min(90, dx))
        u.z = u.z + math.max(-90, math.min(90, dz))
    end
end

function onNetChecksum(tick)
    local h = 0
    for i, u in ipairs(units) do h = (h * 31 + u.x * 7 + u.z) % 2147483647 end
    return h
end

-- Host, when everybody is in:
Net.start("lockstep", { inputDelay = 4, checksumInterval = 30 })

-- Any player, on a right click:
Net.send("move", { unit = selected, x = math.floor(target.x * 1000), z = math.floor(target.z * 1000) })
```

Drawing: keep the position of the previous tick and interpolate with `Net.alpha()`.

Things to remember:

- the simulation must be [deterministic](./5-determinism-and-debugging.md#determinism-rules);
- if a player's orders are late, **everybody** waits (the status shows *stalls*): lockstep goes at the pace of the
  slowest connection;
- record the game with `Net.record()` and play it back with `Net.playReplay`: a replay is just the list of orders.

Full example: `Examples/Network/LockstepCubesProject.json` (200 units, a desync cheat with `--set desyncAt=100`, replays).

## Shooter or driving game with a server-authoritative model
---

The host runs the rules. Clients send their input every tick, draw their own entity from a local **prediction** and
everybody else from **interpolated** snapshots, slightly in the past.

```lua
Net.defineCommand("input", { "mx:q:-1:1:8", "mz:q:-1:1:8", "fire:bool" })
Net.defineEntity("player", { "x:q:-100:100:16", "z:q:-100:100:16", "hp:u8" }, { x = "x", z = "z" })

local players = {}      -- server: peer -> {id, state}
local predicted         -- client: my predicted state

local function applyInput(s, c)       -- the SAME function on the server and in the prediction
    s.x = s.x + c.mx * 0.3
    s.z = s.z + c.mz * 0.3
end

-- Server: one entity per player
Net.onPeerJoined(function(peer)
    if not Net.isHost() then return end
    local state = { x = 0, z = 0, hp = 100 }
    players[peer] = { id = Net.spawn("player", peer, state), state = state }
    if Net.model() == "none" then Net.start("server", { snapshotInterval = 2, interpolation = 100, relevance = 40 }) end
end)

function onNetTick(tick, commands)
    local c = readLocalInput()
    Net.send("input", c)
    if Net.isAuthority() then
        for _, cmd in ipairs(commands) do
            local p = players[cmd.peer]
            if p ~= nil then applyInput(p.state, cmd) end   -- the engine reads p.state for the next snapshot
        end
    elseif predicted ~= nil then
        applyInput(predicted, c)                            -- prediction: no waiting for the server
    end
end

-- Client: the server's answer, plus my inputs it had not processed yet
Net.onReconcile(function(id, state, inputs)
    predicted = { x = state.x, z = state.z }
    for _, input in ipairs(inputs) do
        for _, c in ipairs(input.commands) do applyInput(predicted, c) end
    end
end)

-- Client: other entities are moved by the engine
Net.onEntityEnter(function(id, typeName, owner)
    local obj = ObjectFactory.Mesh3D("../assets/models/basic/icosphere.fbx", Vertex3D.new(0, 0.5, 0))
    if Net.isMine(id) then myObject = obj else Net.bind(id, obj) end
end)
```

Things to remember:

- **predict with quantized values**: the server only sends what fits in the field spec, so a prediction with more
  precision drifts and the client sees small corrections;
- `interpolation` must be larger than the snapshot interval plus a little jitter (100 ms works for 2-tick snapshots at
  30 Hz);
- `relevance` limits each client to the entities within that radius of its own, or of the point it gives with
  `Net.setView` (the camera, in a strategy game): bandwidth stops growing with the size of the world;
- one-off things (shots, impacts, sounds) go as `Net.event`, not as entity fields;
- the server merges a client's inputs when it receives too many at once (`maxInputQueue`) instead of dropping them;
- when the object you predict is also animated by the server (a character whose clips the server chooses), keep it
  bound with `Net.bind(id, obj, { pose = false })`: you place it from the prediction, the engine still applies the
  animation, scale and visibility. A small owned entity with only the movement state (position, speed, dash timer) is
  enough to reconcile against.

Full example: `Examples/Network/ServerAuthProject.json` (80 wandering cubes, relevance radius, error measurement, server events). With
`--set netWanderers=500 --set netRelevance=0` it is a load test: 500 moving entities, about 2.8 KB per snapshot in
three parts, 350 kbps per client.

### Spectating a game that was not written for the network

A game that already runs on one machine can be watched from another without rewriting its simulation:

1. **Host:** every now and then, `Brakeza:findMeshesByPrefix` lists the objects to show (units, cars...). Each new one
   goes out with `Net.mirror`; the engine reads its position, rotation, scale, visibility and clip before each snapshot.
   Announce each model (and its textures) once with a reliable `Net.event`, and put its index in an `extra` field.
2. **Client:** load the same scene, but not the scripts that simulate it. A project script entry with
   `"skipWithCliParam": "<param>"` is not loaded when that `--set` parameter is on (the opposite of
   `onlyWithCliParam`). For each entity that enters, create an object with the announced model and `Net.bind` it.
3. Global values (resources, time of day) go in one more entity without position, which is always relevant.

This is how the Candelabra sandbox spectator works (`NetBridge.lua` on the host, `NetView.lua` on the client): about
400 units, cars and pedestrians in a 200 vs 200 battle stay under 200 kbps per client with a camera-sized relevance,
10 snapshots per second, 16-bit positions and heading-only rotation for people.

### Letting the client give orders

The next step is a client that plays, not only watches. The client still does not simulate: it sends what the player
did and the host repeats it with its own code.

1. **Who is who:** the host sends each mirrored unit's name, faction, type and whether it can be selected in a
   reliable event (again to each client that joins). The client names its puppet like the host's object, makes it
   selectable and registers it where the game looks for selectable units. Selection is then local and needs no
   network.
2. **One command for every order:** the client keeps its input code, but where it would act it sends one command
   with the action and everything the action needs: the selected units by name, the world point, the clicked object
   and sub-mesh, the modifiers. Give the player immediate local feedback (sound, ring on the ground, highlight).
3. **Host:** in `onNetTick`, for each command, replace the selection with those units (only the ones that belong to
   the playing faction) and run the same function a local click runs. Answer with a small reliable event (`ack`)
   so the client knows it was applied.
4. **Latency:** each input queued on the host is one tick of delay; for orders keep `maxInputQueue` low (2). Events
   reach the client at render time, so an `ack` round trip includes the `interpolation` delay: subtract it to get
   the time the host took to apply the order.

Candelabra does this in `NetOrders.lua` (one `order` command with an action), `RTSOrders.lua` (`applyNetOrder`) and
`BuildingRegistry.lua` (`applyNetAction`). `NetOrderBot.lua` sends one order of each kind from a client
(`--set netOrderBot=true`); with host and client on the same machine the host applies them about 80 ms after the click.

Things only the host may do (Candelabra's sandbox tools: spawning, loading scenarios, time of day, weather, pause)
stay out of the command catalog: the client shows those panels disabled, and the host answers any such request from a
client with a refusal. Their results reach the client like everything else: new units as entities, time, rain and
pause as fields of the global entity, and building production queues as a small reliable event with the queued
actions and the progress of the first one (the client shows it but never advances it).

### Effects and sound on a client that does not simulate

Shots, impacts, deaths, explosions, smoke, speech bubbles and positional sounds are produced by the host's
simulation, so the client never runs the code that makes them. Wrap that code on the host at a few choke points and
send what it did as unreliable events with a position (`Net.event(name, data, {reliable = false, x = .., z = ..})`), so
each client only gets the ones inside its view. Hook a shot **before** the host checks whether it is on the host's
screen: the client is looking somewhere else. The client replays each event with the same functions, on its puppets
(same names as on the host), and does its own on-screen check. Send weapons and trail styles as indexes into lists
that are sorted the same on both sides, not as strings.

Candelabra does this in `NetFX.lua`: `shot`, `lob`, `lobhit`, `fx`, `death`, `sfx` and `bark`. Every 5 s the host also
sends how many of each it has sent, so a client can count what it lost: in a 100 vs 100 battle on one machine the
client received 10,048 of 10,049.

## Fog of war per player (versus)

In a competitive game the server must not send a client the enemies its fog of war hides: a player could read them from
the network. The server knows where every unit is, so it can work out what each client sees and leave the rest out with
`Net.setHidden`:

```lua
local hideTimer = 0
function onUpdate()
    hideTimer = hideTimer + Brakeza:getDeltaTime()
    if hideTimer < 0.5 then return end
    hideTimer = 0
    for peer, _ in pairs(clients) do
        local hidden = {}
        for id, e in pairs(replicated) do
            -- only the other side's units; a unit is seen if any unit or building of this player has it in its vision radius
            if e.side ~= sideOf(peer) and not seenBy(sideOf(peer), e.obj) then hidden[#hidden + 1] = id end
        end
        Net.setHidden(peer, hidden)
    end
end
```

Half a second is enough: a unit that walks out of sight stays on the client a moment longer, and the client hides it
under its own fog in the meantime. The client still draws its fog locally from its own units.

In Candelabra (`Systems/NetVersus.lua`) the second player leads the rival faction: the host keeps simulating everything,
the client sees the two factions swapped (its own units count as "player" for its interface, selection and fog), and
the host turns the client's orders into orders for that faction. A test bot on the client counts every enemy unit it
receives outside its own vision; a correct run has none.

## Duel with rollback
---

Nobody waits. Each machine runs every tick at once, guessing the remote input as "the same as last time"; when the real
input arrives and differs, the engine loads the state saved before that tick and simulates again up to now.

The input should be a **state** ("which direction is held"), not an event ("pressed jump"), and must be sent **every
tick**: repeating a held direction is usually a correct guess.

```lua
local players = {}

Net.defineCommand("input", { "dir:u8", "punch:bool" })

function onNetTick(tick, commands)
    for _, c in ipairs(commands) do players[c.peer].dir, players[c.peer].punch = c.dir, c.punch end
    stepFight(players)
    if not Net.isResimulating() then
        Net.send("input", readPad())          -- one input per tick, even if nothing changed
    end
end

function onNetSave(tick)                      -- a COPY of the state before this tick
    local copy = {}
    for peer, p in pairs(players) do copy[peer] = { x = p.x, vx = p.vx, hp = p.hp, dir = p.dir, punch = p.punch } end
    return copy
end

function onNetLoad(tick, saved)               -- put it back (copy again: saved is reused)
    players = {}
    for peer, p in pairs(saved) do players[peer] = { x = p.x, vx = p.vx, hp = p.hp, dir = p.dir, punch = p.punch } end
end

function onNetChecksum(tick)
    local s = ""
    for _, peer in ipairs(Net.participants()) do s = s .. string.format("%.5f,%d;", players[peer].x, players[peer].hp) end
    return s
end

-- Host, when the opponent joined:
Net.start("rollback", { inputDelay = 2, maxRollback = 8 })
```

Things to remember:

- `onNetSave` must return a **copy**: returning the live table would "save" a state that keeps changing;
- `onNetTick` may run several times for the same tick: no sounds, particles or `Net.send` while
  `Net.isResimulating()` is `true`, and nothing in the simulation may depend on the frame;
- `inputDelay` hides part of the latency (fewer and shorter rollbacks); `maxRollback` caps how far ahead of the last
  confirmed input a machine may run before it waits;
- the simulation must be [deterministic](./5-determinism-and-debugging.md#determinism-rules), exactly as in lockstep;
- the cost of a rollback is `depth × cost of one tick`: keep the simulation light.

Full example: `Examples/Network/RollbackProject.json` (two balls that push each other; `--set netBot=true` for bots).

## Switching role from a menu (no restart)

A game usually opens the session from its own menus: the player chooses "host" or "join" and, later, the match starts.
Scripts that only make sense for one role can be marked in the project JSON with `onlyWithCliParam` / `skipWithCliParam`,
and the role can be changed while the program runs:

```lua
Brakeza:setCliParam("netJoin", true)                 -- same effect as --set netJoin=true, but at run time
Components:Scripting():applyScriptConditions()       -- applied at the start of the next scripting update
-- on a later frame:
if not Components:Scripting():isScriptConditionsPending() then startTheMatch() end
```

`applyScriptConditions` rebuilds the project script list in the order of the project JSON: scripts that no longer pass
their condition get `onEnd` and are unloaded, and the ones that now pass are loaded (`onStart` runs if scripts are
running). Scripts added by hand in the editor are kept. `setCliParam` warns if the parameter is not declared in
`cli_params`.

A session opened in the menu (host or join) stays open when the match scripts load: they can adopt it instead of
calling `Net.host` / `Net.join` again. With the server-authoritative model the host needs at least one entity spawned
for clients to receive snapshots, and with them the events (a "match started" event sent from the lobby, for example).

## Typing text (chat, names, addresses)

Text input for chat boxes or menu fields comes from `ComponentInput`:

```lua
local input = Components:Input()
input:setTextCapture(true)                -- start: the rest of the game stops seeing key presses
local text, backspaces, enter, escape = input:takeTextInput()   -- each frame: what was typed since the last call
input:setTextCapture(false)               -- stop
```

While capturing, `isCharFirstEventDown` / `isCharPressed` report nothing, so typing a "T" in the chat does not also
fire the game's shortcut. For automated tests `input:virtualText("hello")` types text as if it came from the keyboard
(together with `setVirtualMode(true)` and `virtualKey`).

