---
sidebar_position: 5
title: Determinism and debugging
description: Determinism rules for lockstep and rollback games, the Network panel, the network conditioner, desync dumps, replays and current limitations of Brakeza3D multiplayer.
---

# Determinism and debugging
---

## Determinism rules
---

Lockstep and rollback only send inputs, so every machine must compute **exactly** the same state from the same
inputs. A difference of one bit grows until the games are different. These rules keep a Lua simulation deterministic:

1. **Only `onNetTick` changes the simulation**, and only from its `commands` and the previous state. Never read the
   keyboard, the mouse, `Brakeza:getDeltaTime()` or the wall clock inside the simulation.
2. **Use `Net.random`**, never `math.random`, in the simulation. It is seeded identically on every machine when the
   model starts. Using it outside the simulation (effects, UI) on only one machine desynchronizes the sequence: keep a
   separate `math.random` for cosmetic things.
3. **Iterate in a fixed order.** `pairs()` over a table with non-sequential keys may visit them in a different order on
   each machine. Use arrays and `ipairs`, or sort the keys.
4. **Prefer integers.** Floating point is deterministic on the same build and CPU family, but different compilers or
   math libraries can round differently. Positions in millimetres and angles in thousandths avoid the question.
5. **Do not let engine physics or animation drive the simulation.** Bullet, skeletal animation and particles run per
   frame: use them to draw, not to decide.
6. **Do not touch the simulation from `onUpdate`.** Draw there, using `Net.alpha()` to interpolate.
7. **Everybody starts from the same state**: build it in `onSyncStart`, from `peers` and `Net.random`.
8. **Rollback only**: `onNetSave` returns a copy of *everything* the simulation reads, and `onNetLoad` restores all of
   it. Anything left out is not rolled back.

## Network panel
---

The editor's **Network** window shows the live state of the session:

- session: state, local peer, tick, tick rate, seed, ping per peer;
- traffic per channel (Control, Commands, Snapshots, Events, Chat, Inputs) in kbps and packets;
- conditioner: current lag, jitter and loss, and how many packets it dropped;
- sync: the running model and its status line (stalls, checksums verified, rollbacks, snapshot size, reconciles...),
  and whether a recording is in progress.

From Lua, the same data is in `Net.stats()` and `Net.stats().sync`.

## Network conditioner
---

Testing on one machine hides latency and packet loss. The conditioner adds them to every packet this instance sends
and receives:

```bash
Brakeza3D -p MyProject.json --set netRole=join --net-lag 150 --net-jitter 20 --net-loss 5
```

| Option | Meaning |
|--------|---------|
| `--net-lag <ms>` | Added round-trip latency |
| `--net-jitter <ms>` | Random variation of that latency |
| `--net-loss <pct>` | Percentage of packets lost (0..100) |

The same can be changed while running with `Net.setConditioner{lag = 150, jitter = 20, loss = 5}` or the `lag`,
`jitter` and `loss` keys of `Net.configure`. Test every game at least with `--net-lag 150 --net-loss 5`.

Lost packets on reliable channels are resent by ENet. Inputs travel on an unreliable channel that repeats every input
not yet acknowledged, so a lost packet does not block the following ones.

Loss is drawn per transport fragment (about 1200 bytes), as on a real network: a 3 KB packet is lost more often than a
small one. Like ENet, an unreliable packet bigger than one fragment is delivered reliably, late and in order. That is
why server-authoritative snapshots go in parts under 1 MTU.

## Desyncs and dumps
---

With `checksumInterval` above `0`, lockstep and rollback call `onNetChecksum(tick)` every that many ticks; clients send
the value to the host, which compares them. On the first mismatch:

1. every machine receives `Net.onDesync(tick, peer)` and the model stops;
2. each machine calls `onNetDump(tick)` and writes the text to `logs/net/net_desync_t<tick>_peer<peer>.txt`
   (`net_rollback_desync_...` for rollback);
3. compare the files of both machines: the first line that differs points at the state that diverged.

Make `onNetDump` print the state in a stable order, one entity per line, with every field that `onNetChecksum` uses.

```lua
function onNetDump(tick)
    local lines = { "tick " .. tick }
    for i, u in ipairs(units) do lines[#lines + 1] = string.format("%d %d %d %d %d", i, u.x, u.z, u.tx, u.tz) end
    return table.concat(lines, "\n")
end
```

A desync is always a [determinism rule](#determinism-rules) being broken. The lockstep demo has a deliberate one to
try the tools: `--set desyncAt=100` on the client.

## Replays
---

A lockstep game can be recorded and played back, because it is fully defined by its initial seed and the commands of
every tick:

```lua
Net.record()                                  -- after Net.start("lockstep")
...
Net.stopRecord("match.bzr")                   -- logs/net/match.bzr

Net.onReplayEnd(function(checked, mismatches)
    print("replay checked " .. checked .. " checksums, " .. mismatches .. " different")
end)
Net.playReplay("match.bzr", 4)                -- 4x speed, no network needed
```

The file also stores the checksums. Playing it compares them again, which makes replays a cheap **determinism test**:
record a long game, change your code, play it back, and `mismatches > 0` tells you the change broke determinism (or
changed the rules).

## Limitations
---

- **No dedicated server or headless mode**: the host is one of the players and needs a window.
- **No NAT traversal, relay or lobby**: players connect by IP and port. On the Internet the host must open or forward
  the UDP port; there is no matchmaking.
- **No encryption or authentication** beyond the game id and version check.
- **Rollback and lockstep are for small groups** (2..8 and 2..4 players): every machine waits for, or predicts, every
  other player.
- **Replays exist only for lockstep.**
- **Late join** is not supported once a lockstep or rollback game has started: the host closes the session to new peers.
- Server-authoritative entities replicate numeric fields only; strings travel as commands, events or chat.
- A server event sent before a client receives the start of the model is not delivered to that client.
