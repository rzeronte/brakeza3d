---
sidebar_position: 3
title: Net API reference
description: Complete reference of the Net Lua table in Brakeza3D - session, fixed tick, sync models, commands, replicated entities, game callbacks, replays and utilities.
---

# Net API reference
---

Everything is in the global `Net` table. Functions that register a callback (`Net.onX(fn)`) keep **one** function each;
calling them again replaces it, and passing `nil` removes it. Stopping the scripts closes the session and forgets every
callback, command, entity type, binding and saved state.

Peers are numbers: the host is `0`, clients get `1`, `2`... `-1` means "none".

## Session
---

### Net.configure(options)

Sets the session parameters. Call it before `Net.host` / `Net.join`. Every key is optional.

| Key | Default | Meaning |
|-----|---------|---------|
| `gameId` | `""` | Peers with a different id are rejected in the handshake |
| `gameVersion` | `""` | Peers with a different version are rejected |
| `name` | `"player"` | Name other peers see |
| `tickRate` | `30` | Ticks per second of the fixed step (1..1000) |
| `maxPeers` | `8` | Maximum clients, not counting the host |
| `seed` | `0` | Seed of the session RNG; `0` lets the host pick one |
| `fixedStep` | `false` | Run `onNetTick` even without a sync model |
| `maxTicksPerFrame` | `5` | Ticks a slow frame can run to catch up; the rest are dropped |
| `pingInterval` | `500` | ms between pings |
| `transport` | `"enet"` | `"enet"` (UDP) or `"loopback"` (in-process, for tests) |
| `lag`, `jitter`, `loss` | `0` | Network conditioner, see `Net.setConditioner` |

```lua
Net.configure({ gameId = "space-race", gameVersion = "3", name = "Ana", tickRate = 60 })
```

### Net.host(port) → boolean

Opens a session as host (peer `0`) on the UDP port. Returns `true` if it started listening.

### Net.join(address, port) → boolean

Connects to a host. Returns `true` if the connection attempt started; `onConnected` or `onDisconnected` tells how it
ended.

### Net.leave()

Closes the session (and the running sync model).

### Net.state() → string

`"idle"`, `"hosting"`, `"connecting"`, `"connected"` or `"disconnected"`.

### Net.isHost() → boolean / Net.isConnected() → boolean / Net.localPeer() → number

`localPeer` is `-1` without a session.

### Net.peers() → table

Array of `{id, name, ping, isLocal}`, the local peer included.

### Net.ping(peer) → number

Round-trip time to the peer in ms, `-1` if unknown.

### Net.chat(text)

Sends a chat line to everybody. It also reaches the local `onChat`.

### Session callbacks

| Function | Called when |
|----------|-------------|
| `Net.onConnected(fn(localPeer))` | The handshake finished (client) or the session opened (host) |
| `Net.onDisconnected(fn(reason))` | The session closed or the connection failed |
| `Net.onPeerJoined(fn(peer, name))` | Another peer joined |
| `Net.onPeerLeft(fn(peer, reason))` | A peer left or timed out |
| `Net.onChat(fn(fromPeer, text))` | A chat line arrived |

### Net.stats() → table

Snapshot of the network state, refreshed every call:

| Field | Meaning |
|-------|---------|
| `state`, `tick`, `tickRate`, `alpha`, `peers` | Session state and fixed step |
| `dropped` | Ticks dropped because a frame took too long |
| `ping` | Client: ping to the host. Host: the highest ping among clients |
| `loss` | Packet loss measured by the transport (0..1) |
| `invalid` | Malformed packets received and ignored |
| `conditioner` | `{lag, jitter, loss, dropped, retransmitted}` |
| `channels` | Array of `{name, kbpsIn, kbpsOut, bytesIn, bytesOut, packetsIn, packetsOut}` per channel |
| `sync` | State of the sync model, see below |

`stats().sync` always has `model` (`"none"`, `"lockstep"`, `"server"`, `"rollback"` or `"replay"`), `status` (a
human-readable line), `running` and `recording`, plus:

- lockstep and rollback: `desynced`, `stalls`, `verified` (checksums compared), `inputDelay`;
- rollback: `rollbacks`, `resimulated` (ticks), `maxDepth`, `mispredictions`, `confirmedTick`;
- server-authoritative: `isServer`, `snapshots`, `parts`, `avgSnapshotBytes`, `lastSnapshotBytes`,
  `lastSnapshotParts`, `relevantEntities` (entities in the client's view), `reconciles`, `inputsLost`, `inputsMerged`,
  `inputGaps`, `inputQueue` (server: the longest queue of client inputs in the last tick; each queued input is one
  tick of delay), `leaves`, `events` (sent or received); on the server also `deferred` (entities that did not fit in the
  32 parts of a snapshot and wait for the next) and `fullResends`; on clients `completeSnapshots` (all parts
  arrived), `maxGapMs` (longest time without any part), `droppedSnapshots` (parts that could not be decoded) and
  `sinceSnapshotMs` (milliseconds since the last snapshot part arrived, -1 before the first one; 0 on the server): a lag
  indicator can show a warning when it grows past a threshold (half a second, for example);
- replay: `checked`, `mismatches`.

## Fixed tick
---

### Net.setFixedStep(enabled)

Turns the fixed step on or off without a sync model (they turn it on themselves).

### Net.tick() → number / Net.tickRate() → number / Net.time() → number

Current tick, ticks per second, and network time in seconds (synchronized with the host's clock).

### Net.alpha() → number

0..1: position of the current frame between the last tick and the next one. Draw at
`previous + (current - previous) * Net.alpha()` for smooth movement at any frame rate.

### onNetTick(tick, commands) — global function

Your simulation step. `commands` is an array of `{peer, name, <fields>...}` in the same order on every machine that
receives them.

```lua
function onNetTick(tick, commands)
    for _, c in ipairs(commands) do
        if c.name == "move" then moveUnit(c.peer, c.unit, c.x, c.z) end
    end
    stepWorld()
end
```

## Sync model
---

### Net.start(model, options) → boolean

Starts a sync model. **Host only**, with the players already connected; clients follow it automatically. Returns
`false` and logs the reason if something is missing.

| Model | Options (all optional) | The game must define |
|-------|------------------------|----------------------|
| `"lockstep"` | `inputDelay` (4, 1..120 ticks), `checksumInterval` (30 ticks, 0 = off) | `onNetTick`; `onNetChecksum` to detect desyncs (warning if missing) |
| `"server"` | `snapshotInterval` (2 ticks), `interpolation` (100 ms), `relevance` (0 = everything, else radius in world units around each client's view), `redundancy` (32 inputs), `maxInputQueue` (6) | `onNetTick`, at least one `Net.defineEntity` |
| `"rollback"` | `inputDelay` (2, 1..30), `maxRollback` (8, 1..60 ticks), `checksumInterval` (30) | `onNetTick`, `onNetSave`, `onNetLoad`; `onNetChecksum` recommended |

```lua
Net.start("rollback", { inputDelay = 2, maxRollback = 10 })
```

### Net.onSyncStart(fn(tick, peers, model))

Called on **every** machine when the model starts (and when a replay starts playing), at the same tick. `peers` is the
array of participants and `model` its name. Reset your game here: same initial state everywhere.

### Net.model() → string

`"none"`, `"lockstep"`, `"server"`, `"rollback"` or `"replay"`.

### Net.participants() → table

Peers taking part in the running model (lockstep/rollback/replay), or the session peers otherwise.

### Net.isAuthority([id]) → boolean

Whether this machine decides the state. `true` everywhere except on server-authoritative clients.

### Net.isMine(id) → boolean

Whether the replicated entity `id` is owned by the local peer (server-authoritative).

### Net.isResimulating() → boolean

`true` while rollback is re-running past ticks. Do not play sounds, spawn effects or send commands then.

### Net.onDesync(fn(tick, peer))

Lockstep or rollback found different checksums at `tick` (`peer` is the one that differs). The model stops and dumps
are written to `logs/net/`.

## Commands
---

### Net.defineCommand(name, fields) → boolean

Declares a command. `fields` is an array of `"name:type"` strings (see [field types](#field-types)). Define the same
commands in the same order on every machine. Redefining a name keeps its id. `name` and `peer` cannot be field names:
`onNetTick` puts the command name and the sender in them.

```lua
Net.defineCommand("fire", { "weapon:u8", "aimX:q:-1:1:10", "aimZ:q:-1:1:10" })
```

### Net.send(name, values) → boolean

Queues a command for the next tick. Missing fields are sent as zero. Where it goes depends on the model:

- no model: it arrives in your own next `onNetTick`;
- lockstep and rollback: it reaches every machine for tick `now + inputDelay`;
- server-authoritative: it goes to the server, which receives it in `onNetTick` (one input per tick per client); the
  client keeps it to replay it in `onReconcile`.

## Replicated entities (server-authoritative)
---

### Net.defineEntity(name, fields [, position]) → number

Declares an entity type. `fields` are numeric field specs (no `str`). `position` maps the fields that hold the
position, `{x = "x", y = "y", z = "z"}` (any subset): the engine uses them for relevance, interpolation and
`Net.bind`. Returns the type index, or `-1` on error. Define the same types on every machine.

```lua
Net.defineEntity("ship", { "x:q:-500:500:18", "z:q:-500:500:18", "angle:q:0:6.2832:10", "hp:u8" }, { x = "x", z = "z" })
```

### Net.spawn(type, owner, table) → id

**Server only.** Creates a replicated entity. `owner` is the peer that controls it, or `-1`. The engine reads the
fields from `table` every snapshot: just change the table.

### Net.despawn(id)

**Server only.** Removes the entity on every client.

### Net.mirror(object, type [, owner, extra]) → id / Net.mirrorOf(object) → id

**Server only.** Replicates a 3D object as it is, with no Lua per frame. Before each snapshot the engine reads, from the
object, every *standard object field* the type has (table below). Any other field comes from the optional `extra`
table, which you can keep changing like the table of `Net.spawn`. When the object is removed, its entity is despawned
on its own. Returns the entity id, or `0` on error. `Net.mirrorOf(object)` returns the id that mirrors an object, or `0`.

| Field name | What the engine reads (server) and applies (client, through `Net.bind`) |
|------------|---------------------------------------------------------------------------|
| `x`, `y`, `z` | Position (the fields named in `position` of `Net.defineEntity`) |
| `fx`, `fy`, `fz` / `ux`, `uy`, `uz` | Rotation: the object's Z axis and Y axis. Use `q:-1:1:9` or more bits |
| `hx`, `hz` | Heading only (used when the type has no full rotation): the object's Z axis on the ground plane, for objects that only turn around the vertical axis (people, animals). A third of the bits of a full rotation |
| `scale` | Uniform scale |
| `vis` | Enabled / disabled |
| `anim`, `aspeed`, `aloop` | `Mesh3DAnimation` only: clip index, animation speed and loop |

The client creates an object with the same model and binds it with `Net.bind`: position, rotation, scale, visibility
and clip then follow the server, interpolated. The clip index is only meaningful if both sides load the same model.

```lua
-- Both sides
Net.defineEntity("actor", { "x:q:0:1000:18", "y:q:-50:200:14", "z:q:0:1000:18",
                            "fx:q:-1:1:9", "fy:q:-1:1:9", "fz:q:-1:1:9", "ux:q:-1:1:9", "uy:q:-1:1:9", "uz:q:-1:1:9",
                            "anim:u16", "aspeed:q:0:4:8", "aloop:bool", "hp:u8" }, { x = "x", y = "y", z = "z" })
-- Server
local extra = { hp = 100 }
local id = Net.mirror(soldier, "actor", -1, extra)
extra.hp = 40   -- read on the next snapshot
```

To find what to mirror, `Brakeza:findMeshesByPrefix({"unit_", "car_"})` returns the meshes whose name starts with one
of the prefixes, as `{obj, id, name, model, animated, look, loaded}` (`look` is the model file plus the texture of each
material, separated by `|`). Call it now and then, not every frame.

### Net.entities() → table

Ids of the entities this machine knows (on clients: the relevant ones).

### Net.entityState(id) → table | nil

Server: the current state. Client: the interpolated state to draw now. Includes `type` and `owner`.

### Net.bind(id, object [, options]) → boolean / Net.unbind(id)

Attaches a 3D object to an entity: the engine moves it to the entity's position every frame (server: current state;
client: interpolated). On clients it also applies the standard object fields the type has (see `Net.mirror`): rotation,
scale, visibility and animation. Do not bind the local player's entity if you draw it from your own prediction.

`options.pose = false` keeps the binding but leaves position and rotation to your script: scale, visibility and
animation still arrive. Use it when the client predicts an object the server also animates, such as a character the
player drives while the server picks its clips. Calling `Net.bind` again on the same id changes the option:

```lua
Net.bind(id, obj, { pose = false })   -- my prediction places it; the server still sends the animation
Net.bind(id, obj)                      -- back to the engine's interpolated position
```

### Entity callbacks (clients)

| Function | Called when |
|----------|-------------|
| `Net.onEntityEnter(fn(id, type, owner))` | An entity appears (spawned, or became relevant) |
| `Net.onEntityLeave(fn(id))` | An entity was despawned or is no longer relevant |
| `Net.onReconcile(fn(id, state, inputs))` | A snapshot brought the authoritative state of an entity you own. `inputs` is `{{seq, commands}}`: your inputs the server had not processed yet, to re-apply on top of `state` |

### Net.setView(x, y, z [, radius]) / Net.clearView()

**Clients.** Tells the server where this player is looking, sent with every input packet. Relevance (the `relevance`
option of `Net.start`) is then measured from this point instead of from the player's first entity: in an RTS, call it
every tick with the ground point under the camera. `radius` overrides the server's `relevance` for this client (0 or
missing: the server's). An entity that is in view leaves it 15 % further away than where it entered, so units on the
edge do not flicker. Without a radius anywhere, everything is relevant. `Net.clearView()` goes back to the entity.

```lua
function onNetTick(tick, commands)
    if not Net.isAuthority() then
        local p = cameraGroundPoint()
        Net.setView(p.x, 0, p.z, 90)
    end
end
```

### Net.setHidden(peer, ids)

**Server.** Entities that this client must not receive, usually the ones its fog of war hides. The list replaces the previous
one; `{}` sends everything again. Hidden entities leave the client's view as if they had walked away, and come back
(complete, with a fresh baseline) when they are no longer in the list. The client's own entities are always sent. Events
are not filtered: an event with a position still goes to every client that has that point in its view.

```lua
-- Server, a few times per second: what the second player's units cannot see
local hidden = {}
for id, unit in pairs(myUnits) do
    if not seenByPeer(peer, unit) then hidden[#hidden + 1] = id end
end
Net.setHidden(peer, hidden)
```

### How snapshots travel

Each snapshot is split into parts of less than 1000 bytes that fit in one network packet and are decoded on their own,
up to 32 parts (about 3,000 changing entities). Every entity is sent as the difference from **its own** last state the
client acknowledged, so a lost part only delays the entities that were in it, and the next snapshot sends them again.
Entities that did not change and whose last state was acknowledged are not sent at all. Entities that leave a client's
view, or are despawned, go through the reliable channel. A client that joins in the middle of a game receives the
full state of everything in its view in the first snapshot (500 entities: about 300 ms with 150 ms of lag).

## Server events
---

Things that happen once (a shot, an impact, a death, a sound, a "the match is restarting" notice) are not state and
should not be entity fields. The server sends them as events.

### Net.defineEvent(name [, fields]) → boolean

Declares an event, with the same field specs as commands (`str` allowed). Define the same events in the same order
on every machine. `name` cannot be a field name: `Net.onEvent` puts the event name in it.

### Net.event(name, values [, options]) → boolean

**Server only, with the `"server"` model running.** Sends the event to the clients at the end of the current tick.
`options`:

| Key | Default | Meaning |
|-----|---------|---------|
| `reliable` | `true` | `false`: may be lost, never delayed by a resend (effects, sounds). Several unreliable events of one tick travel in packets under 1 MTU. The ENet transport does not thin unreliable packets when the ping rises: the game budgets its own bandwidth |
| `peer` | all | Only to this client |
| `x`, `y`, `z` | none | With `x` and `z`, only to clients whose view (see `Net.setView`) includes that point |

The server does not receive its own events: it already ran the code that produced them.

### Net.onEvent(name, fn(data, tick))

**Clients.** Called when the event's `tick` reaches the render time, so it happens at the same moment as the
interpolated entities it refers to (about `interpolation` ms after the server). `data` has the fields and `name`.
Reliable events of a client arrive in order and none is missing.

```lua
Net.defineEvent("explosion", { "x:q:-500:500:16", "z:q:-500:500:16", "size:u8" })

-- server, inside onNetTick
Net.event("explosion", { x = b.x, z = b.z, size = 3 }, { reliable = false, x = b.x, z = b.z })

-- clients
Net.onEvent("explosion", function(e, tick) spawnExplosion(e.x, e.z, e.size) end)
```

## Game state callbacks (global functions)
---

| Function | Used by | Returns |
|----------|---------|---------|
| `onNetChecksum(tick)` | lockstep, rollback, replays | A number or a string that summarizes the whole simulation state |
| `onNetDump(tick)` | lockstep, rollback | Readable text of the state, written to disk on a desync |
| `onNetSave(tick)` | rollback | Any Lua value with a **copy** of the state before `tick` |
| `onNetLoad(tick, state)` | rollback | Nothing: restore the value `onNetSave` returned |

They are looked up in every global script, so different scripts can each save their own part of the state.

## Replays
---

### Net.record() / Net.stopRecord(file) → boolean

Starts recording the commands of a lockstep game / stops and writes the file. A name without folder goes to
`logs/net/`; with a folder, relative to the project root.

### Net.playReplay(file [, speed]) → boolean

Plays a recorded game: `onSyncStart`, then `onNetTick` with the recorded commands, comparing `onNetChecksum` against the
recorded checksums.

### Net.onReplayEnd(fn(checked, mismatches))

The replay finished. `mismatches > 0` means the simulation is not deterministic (or changed since it was recorded).

## Utilities
---

### Net.random() / Net.random(n) / Net.random(a, b)

Session RNG with the same shape as `math.random`: `[0, 1)`, `[1, n]` or `[a, b]`. It is seeded identically on every
machine when a model starts. Use it instead of `math.random` in the simulation.

### Net.seed() → number

Current seed of the session RNG.

### Net.setConditioner(options)

`options` is `{lag, jitter, loss}`: adds artificial latency (ms of round trip), jitter (ms) and packet loss (0..100 %) to this machine's traffic. Same as
the `--net-lag`, `--net-jitter` and `--net-loss` command line options.

### Net.register(object [, id]) → id / Net.unregister(id) / Net.object(id) / Net.idOf(object)

`NetId` registry for your own objects. `register` without id picks the next free one. `object` returns `nil` if the
object was removed.

## Field types
---

| Spec | Bits | Lua value | Notes |
|------|------|-----------|-------|
| `u8` | 8 | integer 0..255 | Clamped |
| `u16` | 16 | integer 0..65535 | Clamped |
| `u32` | 32 | integer 0..4294967295 | Clamped |
| `i32` | 32 | signed integer | Clamped |
| `f32` | 32 | number | Full float |
| `bool` | 1 | boolean | |
| `str` | variable | string | Commands only |
| `q:min:max:bits` | `bits` | number | Quantized: clamped to `[min, max]` and stored in `bits` bits |

Quantization trades precision for bandwidth. The step is `(max - min) / (2^bits - 1)`: `q:-60:60:16` stores a position
in a 120 m arena with a precision of about 1.8 mm. In server-authoritative games, predict with quantized values (apply
the same rounding the network applies) so the client and the server compute the same thing.

Snapshots only send fields that changed since the last snapshot the client acknowledged, one bit per field, so a
mostly-static world costs almost nothing.
