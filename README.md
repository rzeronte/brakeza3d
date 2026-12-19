<div align="center">

<img src="website/static/img/logo.png" alt="Brakeza3D" width="128" height="128">

# Brakeza3D

**A free, open source C++ game engine with Lua scripting, deferred OpenGL rendering and an integrated editor.**

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)
[![Version](https://img.shields.io/badge/version-0.26.12-green.svg)](https://github.com/rzeronte/brakeza3d/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux-lightgrey.svg)](https://brakeza.com/downloads)
[![C++](https://img.shields.io/badge/C++-17-00599C.svg?logo=c%2B%2B)](https://isocpp.org/)

[Website](https://brakeza.com) · [Online demo](https://brakeza.com/demo-online) · [Documentation](https://brakeza.com/docs/getting-started/intro) · [Downloads](https://brakeza.com/downloads) · [Gallery](https://brakeza.com/gallery) · [Blog](https://brakeza.com/blog)

<img src="website/static/img/gallery/01.png" alt="Brakeza3D editor with a 3D scene, node-based shaders and dockable panels">

</div>

## What is Brakeza3D?

Brakeza3D is a free, open source 2D/3D game engine written from scratch in C++. It has a component-based architecture, a deferred OpenGL 4.3 renderer, Lua scripting with full access to the engine API, Bullet physics, a node-based shader editor and a dockable editor with real-time preview.

It is made for indie developers and small teams who want to prototype and ship small to medium real-time games quickly, and for anyone who wants an engine they can read and understand.

- **2D and 3D in one engine.**
- **Visual and code shaders:** a node editor alongside plain GLSL.
- **Lua scripting:** change game logic without recompiling the engine.
- **Integrated editor:** drag and drop, with real-time preview.
- **Multiplayer:** an engine networking layer (ENet + FlatBuffers) with lockstep, server-authoritative and rollback sync models, driven from Lua.
- **Runs in the browser:** the engine and editor also compile to WebAssembly (WebGL 2). Try the [online demo](https://brakeza.com/demo-online).
- **Performance:** deferred rendering, instanced draw calls and shared GPU geometry.
- **AI-friendly:** text-based projects, a documented Lua API and command-line test scenarios (see [below](#ai-friendly-by-design)).

## What you can build

- **Prototypes and game jams:** open the editor, drop in a model, attach a Lua script and press play.
- **Strategy and simulation games:** [Candelabra](https://brakeza.com/blog/making-of-candelabra), a city-sized RTS, runs on it.
- **3D action and exploration games** with physics, dynamic lighting, particles and animated characters.
- **Shader and graphics experiments** with GLSL or the node editor.
- **Learning graphics programming:** readable C++ and a documented Lua API let you follow a feature from the script down to the renderer.

It is not a replacement for the largest commercial engines. It is the right fit when you want control over the pipeline and a small, understandable codebase.

## Made with Brakeza3D: Candelabra

Candelabra is a real-time strategy game set in a dark, rain-soaked city carved up between street gangs: civilians, traffic with traffic lights, police reacting to violence, a day/night cycle with weather, and a story on top. It is also the hardest stress test the engine has had, and every time the game needed something the engine could not do, the engine grew a new feature.

- [Candelabra preview on YouTube](https://www.youtube.com/watch?v=_719nP1fJsY)
- [Making of Candelabra: a city-scale RTS built with Brakeza3D](https://brakeza.com/blog/making-of-candelabra)
- [The RTS Editor: the tool that keeps the game's data standing](https://brakeza.com/blog/rts-editor-tooling)

## AI-friendly by design

Brakeza3D was not designed around AI, but its choices happen to be what coding agents need:

- **Everything is text:** projects, scenes and game data are JSON, gameplay is Lua, shaders are GLSL. Changes are reviewable in git.
- **A documented scripting API**, with the architecture and conventions described in the [documentation](https://brakeza.com/docs/getting-started/intro).
- **Fast feedback with Lua:** write a script, run the game, look at the result, with no engine rebuild in the loop.
- **Command-line parameters** (`--set name=value`) that turn the game into a scripted test, and a built-in profiler exposed to Lua that writes its numbers to a log.

More: [What you can build with Brakeza3D, and using it with AI agents](https://brakeza.com/blog/ai-friendly-game-engine).

## Quick start

### Pre-built binaries

| Platform | Package | Size |
|---|---|---|
| Windows 10/11 (amd64) | [Brakeza3D-x64-86-Windows-installer.exe](https://github.com/rzeronte/brakeza3d/releases/download/0.26.12/Brakeza3D-x64-86-Windows-installer.exe) | 188.6 MB |
| Ubuntu/Debian (amd64) | [Brakeza3D-x64_86-Linux-installer.deb](https://github.com/rzeronte/brakeza3d/releases/download/0.26.12/Brakeza3D-x64_86-Linux-installer.deb) | 93.9 MB |

All releases: [GitHub Releases](https://github.com/rzeronte/brakeza3d/releases) · [Downloads page](https://brakeza.com/downloads)

### Build from source

```bash
git clone https://github.com/rzeronte/brakeza3d.git
cd brakeza3d
mkdir build && cd build
cmake ..
make
```

Dependencies and platform-specific guides: [full documentation](https://brakeza.com/docs/getting-started/download-and-install).

## Features

**Rendering**
- Forward and deferred rendering pipelines
- Instanced rendering with shared GPU geometry, including skinned animated models
- Shadow mapping with configurable quality
- ADS lighting (ambient, diffuse, specular) with up to 512 point and 512 spot lights
- Extensible GLSL shaders and a visual node-based editor
- OpenGL 4.3 Core profile

**Editor**
- Dockable GUI with drag and drop
- Integrated profiler
- Code editor with syntax highlighting (Lua and GLSL)
- Scene management
- Real-time preview

**Core systems**
- Windows and Linux
- Thread-pool based multi-threading
- Bullet Physics integration
- Sound through miniaudio, including 3D positional audio
- Assimp for 3D model loading

**Networking and multiplayer**
- Networking layer built on ENet (reliable and unreliable UDP) and FlatBuffers (compact messages), with a `Net` API in Lua
- Three sync models: deterministic lockstep, server-authoritative (prediction, interpolation, per-client relevance) and rollback
- Fixed network tick, network ids for entities, authority and commands
- Testing tools: simulated lag, jitter and packet loss, desync detection, replays and a Network window in the editor
- Example projects in `assets/projects/Examples/Network`

**Scripting and input**
- LuaJIT scripting (Lua 5.2 compatible) with full engine API access
- Gamepad support (Xbox and PlayStation controllers)
- Component-based architecture, easy to extend

## Built with

| Technology | Purpose |
|---|---|
| [C++](https://isocpp.org) | Core engine language |
| [SDL2](https://www.libsdl.org) | Window management and input |
| [OpenGL](https://www.opengl.org) | Graphics rendering |
| [Bullet Physics](https://pybullet.org) | Physics simulation |
| [Assimp](https://www.assimp.org) | 3D model importing |
| [LuaJIT](https://luajit.org) | Scripting |
| [ImGui](https://github.com/ocornut/imgui) | Editor interface |
| [GLM](https://github.com/g-truc/glm) | Mathematics library |
| [ENet](http://enet.bespin.org) | Networking (UDP transport) |
| [FlatBuffers](https://flatbuffers.dev) | Network message serialization |
| [Emscripten](https://emscripten.org) | WebAssembly build for the browser |

## Gallery

<table>
  <tr>
    <td align="center"><img src="website/static/img/gallery/02.png" alt="Brakeza3D editor interface with dockable panels"><br><sub>Editor</sub></td>
    <td align="center"><img src="website/static/img/gallery/05.png" alt="Node-based shader editor in Brakeza3D"><br><sub>Node-based shaders</sub></td>
    <td align="center"><img src="website/static/img/gallery/03.png" alt="3D scene rendered with Brakeza3D"><br><sub>3D scene</sub></td>
  </tr>
  <tr>
    <td align="center"><img src="website/static/img/gallery/07.png" alt="Dynamic lighting and shadows in Brakeza3D"><br><sub>Lighting</sub></td>
    <td align="center"><img src="website/static/img/gallery/09.png" alt="Bullet physics demo in Brakeza3D"><br><sub>Physics</sub></td>
    <td align="center"><img src="website/static/img/gallery/11.png" alt="Material editor in Brakeza3D"><br><sub>Material editor</sub></td>
  </tr>
</table>

[Full gallery](https://brakeza.com/gallery)

## Documentation

- [Getting started](https://brakeza.com/docs/getting-started/intro): first steps
- [Editor manual](https://brakeza.com/docs/editor/overview): the editor interface
- [Engine concepts](https://brakeza.com/docs/engine-concepts/script-controls): core systems
- [Scripting API](https://brakeza.com/docs/scripting-api/index): complete Lua API reference
- [Advanced topics](https://brakeza.com/docs/advanced/core-shaders): engine internals
- [Multiplayer](https://brakeza.com/docs/multiplayer/overview): networking layer, sync models and the `Net` API
- [Web build](https://brakeza.com/docs/advanced/web-build): compiling the engine to WebAssembly

## Project status

Brakeza3D is under active development (latest release: [0.26.12](https://github.com/rzeronte/brakeza3d/releases/tag/0.26.12)). Some systems and APIs may change, and some features are still experimental. The [roadmap](https://brakeza.com/blog/2026-02-21-thanks-and-road-map) puts stabilizing the engine, exposing all of it to Lua and documenting the API first.

| Use | Suitability |
|---|---|
| Learning graphics and engine architecture | Good fit |
| Rapid prototyping | Good fit |
| Small to medium real-time projects | Good fit |
| Production games | Possible, but some features are experimental |

## Community

- [Twitter](https://twitter.com/brakeza3d): news and updates
- [YouTube](https://youtube.com/@brakeza3d): tutorials and showcases
- [LinkedIn](https://www.linkedin.com/in/eduardo-rodr%C3%ADguez-1796b8172/)
- [Blog](https://brakeza.com/blog): development notes
- [Assets Hub](https://hub.brakeza.com/): community Lua scripts and shaders

## Contributing

Starring the repository, reporting bugs, suggesting features, improving the documentation and sending pull requests are all welcome.

## License

Brakeza3D is licensed under the GNU General Public License v3.0 (GPL-3.0). You are free to use, modify and distribute it, provided that derivative works are also licensed under GPL-3.0, the source code is made available and the copyright and license notices are preserved.

See the [LICENSE](LICENSE) file or [gnu.org/licenses/gpl-3.0](https://www.gnu.org/licenses/gpl-3.0.html).

---

<div align="center">

Created by [Eduardo Rodríguez Álvarez](https://brakeza.com)

</div>
