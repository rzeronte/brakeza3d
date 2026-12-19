---
slug: brakeza3d-in-the-browser-and-multiplayer
title: "Brakeza3D in the Browser (WebAssembly) and a New Multiplayer Layer"
description: "Brakeza3D now compiles to WebAssembly and runs in the browser with WebGL 2, with an online demo on the website. Also new: an engine networking layer with lockstep, server-authoritative and rollback models, GPU crowd simulation, a Plugins window for C++ plugins and a nuclear explosion particle demo."
authors: [eduardo]
tags: [brakeza3d]
---

Two big things have landed in the engine since 0.26.12: **Brakeza3D now runs in the browser**, compiled to
WebAssembly, and it has a **networking layer** for multiplayer games. You can try the first one right now, without
installing anything, from the new [Online demo](/demo-online) page.

<!-- truncate -->

## The engine in your browser

The engine core, the editor included, compiles with **Emscripten** to WebAssembly and draws with **WebGL 2**. It is
the same code as the desktop build: the browser-only parts live behind `#ifdef __EMSCRIPTEN__` and in their own files,
so the desktop engine does not change or get slower because of them.

The [Online demo](/demo-online) page has two buttons:

- **Open the engine** starts the editor with an empty scene, so you can play with it as you would on desktop.
- **Open the tutorial demos** loads the tutorial project, with the demo browser at the bottom to jump between the
  example scenes (shaders, lights, physics, particles, UI...).

The engine fills the whole browser window and follows its size, and there is a fullscreen button in the top right corner.

It is a **limited version** of the engine, and I want to be clear about it:

- WebGL 2 has **no compute shaders**, so GPU particles run on the CPU and GPU-only features are off.
- There are **no threads**: loading and everything else run on a single thread, so some scenes take longer to load.
- There is **no video playback** yet.

For the full engine, the desktop builds on the [Downloads](/downloads) page are still the way to go. If you want to
build the web version yourself, everything is in the new [Web build (WebAssembly)](/docs/advanced/web-build) guide:
dependencies, build commands, running it locally, publishing it and troubleshooting.

Getting there also uncovered an old bug: `Vertex3D::toFloat` wrote four floats into three-float arrays (camera menu,
gravity and several inspectors). On desktop it went unnoticed; in the browser it crashed the Camera menu. It is fixed
for both.

## Multiplayer: an engine networking layer

The engine now has its own **networking layer**, built on **ENet** (reliable and unreliable UDP) and **FlatBuffers**
(compact messages), and driven from Lua through the `Net` API. The idea is that any kind of game made with Brakeza3D (a
shooter, a strategy game, a card game, a fighting game) can be multiplayer, choosing the **sync model** that fits it:

- **Lockstep:** every machine runs the same deterministic simulation and only orders travel. Good for many units and
  few inputs: strategy, tactics, turn-based games.
- **Server-authoritative:** the host simulates and sends snapshots, clients predict and interpolate, and each client
  only receives what is relevant to it.
- **Rollback:** both sides predict the other player's input and rewind when they were wrong. Good for fast duels such
  as fighting games.

There are also tools to test the hard parts on one machine: simulated lag and packet loss (`--net-lag`, `--net-loss`),
desync detection, replays and a Network window in the editor.

Four example projects show each model, now tidied up in `assets/projects/Examples/Network/` next to their scripts
(the editor's project browser can open subfolders now):

| Project | What it shows |
|---------|---------------|
| `NetTestProject.json` | The smallest session: host, join, ping and chat |
| `LockstepCubesProject.json` | Lockstep with 200 units, a desync test and replays |
| `ServerAuthProject.json` | Server authority with prediction, interpolation and relevance |
| `RollbackProject.json` | A rollback duel between two balls |

```
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=host
Brakeza3D -p Examples/Network/RollbackProject.json --log-console --set netRole=join --net-lag 150 --net-loss 5
```

The new [Multiplayer](/docs/multiplayer/overview) section of the documentation covers the architecture, a quick start,
the full `Net` API, recipes for each sync model and how to keep a simulation deterministic and debug it.

![The Network window of the editor on a host running the server-authoritative demo with one client](/img/blog/web-and-multiplayer/network-window.png)

## GPU crowd simulation

Moving hundreds of agents with steering, separation and flow fields is expensive on the CPU. The engine can now do it in
**compute shaders**: a neighbour grid, flow fields computed on the GPU, steering, collision with the walkable grid and
animation selection by speed. The GPU only writes positions, velocities and animation; orders, combat and game logic
stay in Lua. It is off by default and can be turned on with `--set unitSimGPU=true` or `UnitSim.setEnabled(true)` from
Lua. It is desktop only, since the browser has no compute shaders.

## A Plugins window for C++ plugins

[C++ plugins](/docs/advanced/cpp-plugins), introduced in 0.26.12, now have their own **Plugins** window in the editor.
It lists every DLL in `plugins/bin` with its status (loaded, failed, disabled or new on disk) and, for each one, its
details: name, version and author, plugin API version, load time, file, module, exports and dependencies, the globals it
registers in Lua and, if the plugin exports them, its cost counters per frame. From there you can rescan the folder,
load new plugins without restarting the engine, retry one that failed, decide which ones load at startup and open
the folder. No more digging in the console log to find out why a plugin did not load.

![The Plugins window with the two example plugins, Counter and Smooth, loaded](/img/blog/web-and-multiplayer/plugins-window.png)

## A new demo: nuclear explosion

The tutorial project has a new demo in the **Particles and crowds** category: a mushroom cloud made only of particle
emitters. Each detonation spawns ten emitters (flash, shockwave, debris, base surge, fiery core, stem, fireball, cap and
rings) that a small Lua director retunes every frame, plus a light that follows the fireball. There are five nuclear
variants and four ordinary explosions built from the same layers, and the effect can be copied into any project.

![The nuclear explosion demo inside the editor: the fireball rising](/img/blog/web-and-multiplayer/nuke-editor-1.jpg)

![The nuclear explosion demo inside the editor: the mushroom cloud](/img/blog/web-and-multiplayer/nuke-editor-2.jpg)

## What's next

The web build will keep growing: video playback in the browser is the next obvious gap. On the networking side, the
plan is more examples and documentation. As always, feedback and bug reports are welcome on
[GitHub](https://github.com/rzeronte/brakeza3d).
