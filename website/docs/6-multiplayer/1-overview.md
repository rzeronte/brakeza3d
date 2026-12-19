---
sidebar_position: 1
title: Multiplayer overview
description: Concepts behind Brakeza3D networking - layers, fixed tick, NetId, authority - and how to choose a sync model (lockstep, server-authoritative or rollback) for your genre.
---

# Multiplayer overview
---

**Brakeza3D** ships a networking layer that does not assume any game genre. The same `Net` Lua table is used for an
RTS with hundreds of units, a top-down shooter or a two-player fighting game: what changes is the **sync model** you
start, not the way your game talks to the engine.

Under the hood it uses **ENet** (reliable and unreliable UDP channels) and **FlatBuffers** for the control messages.
You never touch either from Lua.

## Layers
---

The network code is split in layers. Your game only sees the top one, through the `Net` table:

| Layer | What it does | You use it through |
|-------|--------------|--------------------|
| L0 Transport | UDP sockets (ENet), or an in-process loopback for tests | `Net.configure{transport=...}` |
| L1 Session | Host/join, handshake (game id + version), peers, ping, chat, clock sync | `Net.host`, `Net.join`, `Net.peers`, `Net.chat` ... |
| L2 Replication helpers | `NetId` registry, field schemas and quantization, session RNG | `Net.register`, `Net.defineCommand`, `Net.random` ... |
| L3 Sync model | Lockstep, server-authoritative or rollback | `Net.start(model, options)` |
| L4 Your simulation | Your game rules, written in Lua | `onNetTick`, `onNetChecksum`, `onNetSave` ... |

A **network conditioner** sits between L0 and L1, so you can add latency, jitter and packet loss to any session while
you test (see [Debugging](./5-determinism-and-debugging.md#network-conditioner)).

## Fixed tick
---

Networked games step their simulation at a **fixed rate** (`tickRate`, 30 by default), independent of the frame rate.
When fixed step is on, the engine calls the global function `onNetTick(tick, commands)` once per tick, as many times
per frame as needed to catch up (up to `maxTicksPerFrame`).

- `Net.tick()` is the current tick number. It is the same on every machine once a sync model is running.
- `Net.alpha()` (0..1) tells how far the frame is between the last tick and the next one: use it to interpolate what
  you draw.
- `onUpdate()` keeps running every frame: draw there, simulate in `onNetTick`.
- Slow motion (`timeScale`) does not change the tick rate of a networked game.

All the sync models turn fixed step on by themselves.

## Commands
---

A **command** is something a player does: "move unit 3 to (10, -2)", "the stick is pointing left", "fire". You define
its fields once (`Net.defineCommand`) and send it with `Net.send`. Depending on the sync model, the command reaches
every machine (lockstep, rollback) or only the server (server-authoritative), and it always arrives in `onNetTick` in
the same order on every machine that receives it, tagged with the peer that sent it.

Commands are the **only** way input should change the simulation. Reading the keyboard inside `onNetTick` and acting on
it directly would only change your own machine.

## NetId and entities
---

A **NetId** is a number that names the same thing on every machine. There are two ways to get one:

- **Your own objects** (lockstep, rollback): `Net.register(object [, id])`. In a deterministic game every machine
  creates the same objects in the same order, so you can pass the id explicitly and look objects up with
  `Net.object(id)`.
- **Replicated entities** (server-authoritative): the server calls `Net.spawn(type, owner, table)` and gets an id; the
  clients learn about it through `Net.onEntityEnter`. An entity type is a list of fields (`Net.defineEntity`) that the
  engine reads from your Lua table, quantizes and sends as delta snapshots.

`Net.bind(id, object)` attaches a 3D object to a replicated entity: the engine moves it every frame (interpolated on the
clients), so you do not have to.

## Authority
---

**Authority** answers "who decides what the state is":

| Model | Who decides | `Net.isAuthority()` |
|-------|-------------|---------------------|
| Lockstep | Everybody: every machine runs the same simulation with the same commands | `true` everywhere |
| Rollback | Everybody, after correcting its predictions | `true` everywhere |
| Server-authoritative | The host (server). Clients predict their own entity and draw the rest from snapshots | `true` only on the host |

`Net.isMine(id)` tells whether a replicated entity belongs to the local player (its `owner` is your peer).

## Choosing a sync model
---

| | Lockstep | Server-authoritative | Rollback |
|---|---|---|---|
| Typical genres | RTS, turn-based, tactics, city builders, many units | Shooters, driving, action, anything where cheating matters | Fighting games, sports duels, small fast-paced games |
| What travels | Only commands | Inputs up, quantized state snapshots down | Only inputs |
| Bandwidth | Tiny, independent of the number of units | Grows with the entities each client can see | Tiny |
| Simulation must be deterministic | **Yes** | No | **Yes** |
| Feels laggy? | Commands take effect after `inputDelay` ticks | Your own entity responds at once (prediction); others are slightly in the past | Responds at once; remote players can "snap" when a prediction was wrong |
| Players | 2..8 | Many | 2..4 |
| Engine needs from your game | `onNetTick`, `onNetChecksum` (desync detection) | `onNetTick`, `Net.defineEntity`, `Net.spawn` | `onNetTick`, `onNetSave`, `onNetLoad`, `onNetChecksum` |
| Replays | Yes (only commands are stored) | No | No |

Rules of thumb:

- **Many units and few players** → lockstep. Sending orders is cheaper than sending the state of 500 units.
- **Players must not be able to cheat, or the world is large** → server-authoritative. The server is the only one that
  runs the rules; clients only see what is relevant to them.
- **Two players, every frame counts** → rollback. Nobody waits for the other's input; mistakes are corrected by
  re-simulating a few ticks.

`Net.start` checks that your game defines what the chosen model needs and logs a clear error otherwise (for example,
rollback without `onNetSave`/`onNetLoad`).

## Next steps
---

- [Quick start](./2-quick-start.md): host and join in a few lines.
- [Net API reference](./3-net-api.md): every function of the `Net` table.
- [Sync model recipes](./4-sync-models.md): an RTS with lockstep, a shooter with server authority, a duel with rollback.
- [Determinism and debugging](./5-determinism-and-debugging.md): rules, the Network panel, desync dumps, replays and
  current limitations.
