---
sidebar_position: 3
title: Web build (WebAssembly)
description: Compile the Brakeza3D engine and editor to WebAssembly with Emscripten, run it in the browser on WebGL 2, and publish it. What works, what does not, and how the browser-only code is organised.
---

# Web build (WebAssembly)
---

The engine core and the editor can be compiled to **WebAssembly** with [Emscripten](https://emscripten.org) and run in
a browser on **WebGL 2**, with nothing to install. This is the build behind the [Online demo](/demo-online).

It is the same source code as the desktop build: everything that only applies to the browser lives in
`platform/web/` or behind `#ifdef __EMSCRIPTEN__`, and the desktop build does not change.

:::warning Limited version
The web build is a reduced version of the engine. Use the desktop build for real projects.
:::

## What is different from desktop
---

| Feature | Web build |
|---|---|
| Graphics API | WebGL 2 (OpenGL ES 3.0). Shaders are rewritten at load time from `#version 330 core` to `#version 300 es` |
| Compute shaders | **Not available** (WebGL 2 has no compute shaders or SSBOs) |
| GPU particles | Run on the **CPU** |
| Threads | **None**: the thread pool runs its jobs on the main thread, with a time budget per frame. Scenes take longer to load |
| Lights | 32 point lights and 32 spot lights (512 on desktop) |
| Video playback | Not available (no FFmpeg) |
| Lua | Lua 5.2 compiled from source (LuaJIT does not compile to WebAssembly) |
| C++ plugins | Not available (no DLLs) |
| Networking, Assets Hub, project build | Not available (no UDP sockets or cURL in the browser) |
| Files | The `assets/`, `GLSL/` and `config/` folders are packed into `Brakeza3D.data` and loaded into memory. Saving writes to the browser's memory and is lost when the page is closed |
| Window size | The engine takes the whole page and follows its size (also in fullscreen) |

## Requirements
---

- **Emscripten SDK** (emsdk), about 2 GB:
  ```bash
  git clone https://github.com/emscripten-core/emsdk
  cd emsdk
  ./emsdk install latest
  ./emsdk activate latest
  ```
- **CMake** and **Ninja**.
- **Python 3**, to serve the build locally.
- A browser with WebGL 2: a recent Chrome, Edge or Firefox on a desktop computer.

### Dependencies

SDL2, SDL2_image, SDL2_ttf and zlib come with Emscripten as ports and are downloaded the first time you build. The
other libraries are built from source and go into `platform/web/deps/`, a folder that is not versioned:

| Library | Version | Where | How |
|---|---|---|---|
| Lua | 5.2.4 | `deps/lua-5.2.4/` | Unpack the official sources. CMake compiles `src/*.c` itself. Copy `lua.h`, `luaconf.h`, `lualib.h`, `lauxlib.h` and `lua.hpp` to `deps/include/lua5.2/` |
| Bullet Physics | 3.25 | `deps/bullet3/` | `git clone --branch 3.25 https://github.com/bulletphysics/bullet3`. CMake compiles `src/` itself (the Emscripten port is 2.82 and lacks API the engine uses) |
| glm | 1.0 | `deps/include/glm/` | Header-only: copy the `glm/` folder |
| Assimp | 5.2.5 | `deps/assimp525-install/` | Build with `emcmake` (below). Use 5.2.5, the same version as the desktop build: with 5.4 animated FBX characters lose the unit scale of their bones and show up 100 times bigger |

Assimp 5.2.5 needs one line added to compile with Emscripten's libc++: add `#include <exception>` after
`#include <set>` in `include/assimp/BaseImporter.h`. Then, from `platform/web/deps/`:

```bash
git clone --branch v5.2.5 https://github.com/assimp/assimp assimp-5.2.5
# add #include <exception> to assimp-5.2.5/include/assimp/BaseImporter.h
emcmake cmake -S assimp-5.2.5 -B assimp525-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=$PWD/assimp525-install -DBUILD_SHARED_LIBS=OFF \
  -DASSIMP_BUILD_TESTS=OFF -DASSIMP_BUILD_ASSIMP_TOOLS=OFF -DASSIMP_BUILD_SAMPLES=OFF -DASSIMP_NO_EXPORT=ON \
  -DASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT=OFF -DASSIMP_BUILD_FBX_IMPORTER=ON -DASSIMP_BUILD_OBJ_IMPORTER=ON \
  -DASSIMP_BUILD_GLTF_IMPORTER=ON -DASSIMP_BUILD_COLLADA_IMPORTER=ON \
  -DASSIMP_WARNINGS_AS_ERRORS=OFF -DASSIMP_BUILD_ZLIB=ON
cmake --build assimp525-build
cmake --install assimp525-build
```

Only the FBX, OBJ, glTF and Collada importers are built, to keep the `.wasm` small.

:::tip
To use the dependencies of another copy of the repository, pass `-DWEB_DEPS_DIR=<path>/platform/web/deps` when you
configure.
:::

## Build
---

Load the Emscripten environment in the shell first. With bash (Git Bash on Windows) either use the emsdk script or
`platform/web/emenv.sh`, which works around paths with `&` in the Windows `PATH` (set `EMSDK` to your emsdk folder):

```bash
source <emsdk>/emsdk_env.sh          # or: EMSDK=<emsdk> source platform/web/emenv.sh
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release .
cmake --build build-web
```

The result is in `build-web/`:

| File | What it is |
|---|---|
| `Brakeza3D.html` | The page: loading bar, fullscreen button, WebGL 2 check (from `platform/web/shell.html`) |
| `Brakeza3D.js` | Emscripten runtime |
| `Brakeza3D.wasm` | The engine (about 11 MB) |
| `Brakeza3D.data` | `assets/`, `GLSL/` and `config/` packed (about 43 MB). Videos (`.mp4`) and `.blend` files are left out |

CMake options for the web build:

| Option | Default | What it does |
|---|---|---|
| `BRAKEZA_WEB_REMOTE_LOG` | `OFF` | Sends the engine output to the local server, which writes it to `web_log.txt`. Debugging only |
| `BRAKEZA_WEB_THREADS` | `OFF` | Experimental build with pthreads. Needs the COOP/COEP headers and can block on file access |
| `WEB_DEPS_DIR` | `platform/web/deps` | Where the dependencies are |

:::note
The assets are packed when the engine is linked, and Ninja does not link again if only an asset changed (a script, a
scene...). Delete `build-web/Brakeza3D.html` before building to pack the change.
:::

## Run it locally
---

The page has to be served over HTTP (opening the file directly does not work):

```bash
python platform/web/serve.py build-web 8099
```

Then open `http://127.0.0.1:8099/Brakeza3D.html`. The engine starts empty, with the editor.

URL parameters are passed to the engine as command line arguments (`key=value` becomes `--key value`, a bare `key`
becomes `--key`):

| URL | Same as |
|---|---|
| `Brakeza3D.html?project=TutorialsProject.json` | `Brakeza3D --project TutorialsProject.json`: opens the tutorial project and its demo browser |
| `Brakeza3D.html?project=TutorialsProject.json&log-console` | Also turns on the log in the console |

Unknown parameters stop the engine at startup, so do not add your own (for example `?v=2`) to the URL.

## Publish it on the website
---

The [Online demo](/demo-online) page has two buttons that open `website/static/demo/index.html` in a new tab: the engine alone, and with `?project=TutorialsProject.json`. To update it:

```bash
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release -DBRAKEZA_WEB_REMOTE_LOG=OFF .
cmake --build build-web --target web_publish
```

`web_publish` builds the engine and copies the four files to `website/static/demo/` (with the page renamed to
`index.html`). That folder is not versioned: it is uploaded with the rest of the static files when the website is
deployed.

Any static host works, since the default build has no threads and needs no special headers. Serve `.wasm` files with
the `application/wasm` MIME type.

## How the browser code is organised
---

| Where | What |
|---|---|
| `platform/web/shell.html` | The page around the engine: canvas at 100% of the page, loading bar, fullscreen button, WebGL 2 check |
| `platform/web/url_args.js` | Turns the URL parameters into command line arguments |
| `platform/web/WebGLFixups.h` + `WebGLCompat.cpp` | WebGL compatibility layer: texture formats WebGL 2 does not accept, texture buffers emulated with 2D textures, `CLAMP_TO_BORDER`, depth textures |
| `platform/web/stubs/` | Empty headers for libraries the browser does not have (cURL) |
| `platform/web/serve.py`, `remote_log.js` | Local server and log forwarding, for development |
| `platform/web/emenv.sh` | Emscripten environment for Git Bash |
| `include/OpenGL/GLSLPlatform.h` | Rewrites every shader to GLSL ES 3.00 before compiling it |
| `CMakeLists.txt`, `if(EMSCRIPTEN)` | Ports, dependencies, packed folders, the `web_publish` target |
| `#ifdef __EMSCRIPTEN__` in `src/` | Main loop driven by the browser (`MainLoopStep`), thread pool on the main thread, resizable window, features turned off |

### Window size

The engine follows the size of the browser window, without black bars or stretching:

1. The CSS of `shell.html` gives the canvas the size of the page.
2. On the web the SDL window is created with `SDL_WINDOW_RESIZABLE` (`ComponentWindow::InitWindow`). Emscripten's SDL
   then sets the drawing size of the canvas to its CSS size at startup and on every browser resize, including
   fullscreen, and sends `SDL_WINDOWEVENT_SIZE_CHANGED`.
3. The engine handles that event as on desktop (`ComponentWindow::CheckForResizeOpenGLWindow`): it rebuilds the
   G-buffer, the post-processing chain and the other framebuffers at the new size.

The render size saved in a project is ignored on the web: the render always follows the canvas.

## Troubleshooting
---

| Symptom | Cause |
|---|---|
| Black page and `memory access out of bounds` in the browser console | A crash in the engine. Build with `-DCMAKE_EXE_LINKER_FLAGS=--profiling-funcs` to see function names in the stack |
| `Exception thrown, but exception catching is not enabled` at startup | Usually an unknown URL parameter |
| A script or scene change does not show up | The `.data` was not packed again: delete `build-web/Brakeza3D.html` and build |
| Animated FBX characters are huge | Assimp is not 5.2.5 |
| `Program linking FAILED` | A shader uses something GLSL ES 3.00 does not have |
| A scene loads slowly | No threads: models, textures and scripts are loaded one after another on the main thread |
