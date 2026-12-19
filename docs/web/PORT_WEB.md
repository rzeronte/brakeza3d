# Brakeza3D en la web (Emscripten + WebAssembly)

Objetivo: compilar el **core del motor** (sin el RTS) a WebAssembly y que una escena de ejemplo (`TutorialsProject`) arranque en el navegador con WebGL2.


## Resumen

| Parte | ¿Portable? | Qué hacer |
|---|---|---|
| Bucle principal (`Brakeza::MainLoop`) | Sí, con cambio | **Hecho**: el cuerpo está en `MainLoopStep()`; en la web lo llama `emscripten_set_main_loop_arg` (no se puede bloquear el hilo principal). `ControlFrameRate` no hace `SDL_Delay` en la web |
| SDL2, SDL2_image, SDL2_ttf | Sí | Ports de Emscripten: `-sUSE_SDL=2 -sUSE_SDL_IMAGE=2 -sSDL2_IMAGE_FORMATS=[png,jpg,tga] -sUSE_SDL_TTF=2` |
| OpenGL 4.3 core → WebGL2 | Casi todo | `-sMAX_WEBGL_VERSION=2 -sMIN_WEBGL_VERSION=2 -sFULL_ES3`. Contexto ES 3.0 en `ComponentWindow` (sin `glewInit`, Emscripten trae un `GL/glew.h` de compatibilidad). Detalle abajo |
| GLSL `#version 330 core` (94 shaders) | Sí, con cabecera nueva | **Hecho**: `GLSLPlatform::Adapt` cambia a `#version 300 es` + precisiones antes de cada `glShaderSource` (escritorio sin cambios). Quedan los shaders que usan cosas que ES no tiene |
| Compute shaders (`ParticleGPU.cs`, `UnitSim_*.cs`) | **No** | WebGL2 no tiene compute ni SSBO. Partículas: camino CPU o transform feedback. `UnitSimGPU` es del RTS: fuera |
| `samplerBuffer` / `glTexBuffer` (instancing en `Color.vs`, `GBuffer.vs`, `ShadowPass.vs`) | **No** | Sustituir el TBO por una textura RGBA32F 2D y `texelFetch(sampler2D, ivec2)` |
| `GL_CLAMP_TO_BORDER` (sombras) | **No** | `CLAMP_TO_EDGE` + comprobar en el shader si la UV sale de [0,1] |
| `glMapBuffer`, `glBufferStorage`, `glGetBufferSubData` | No | `glBufferSubData` / lectura síncrona; solo los usa `UnitSimGPU` y una captura de `ComponentWindow` |
| `glDebugMessageCallback`, `glPolygonMode` (wireframe) | No | Quitar en web; el wireframe se pierde (o se dibuja con líneas) |
| Programas solo con vertex shader + transform feedback | No tal cual | WebGL2 exige fragment shader al enlazar: añadir uno vacío |
| Hilos (`ThreadPool`, `ParallelFor`) | Sí, con condiciones | `-pthread -sPTHREAD_POOL_SIZE=N`. Requiere `SharedArrayBuffer` → el servidor tiene que mandar `Cross-Origin-Opener-Policy: same-origin` y `Cross-Origin-Embedder-Policy: require-corp`. Las llamadas GL ya están en el hilo principal (`processMainThreadCallbacks`), que es lo que pide WebGL. Plan B: compilar sin hilos y que el pool ejecute los jobs en el mismo hilo |
| Sistema de ficheros (`std::filesystem`, 17 ficheros) | Sí | MEMFS: los assets se empaquetan con `--preload-file assets@/assets` (o `.data` aparte con carga perezosa). Guardados en IDBFS |
| Lua | Sí, **Lua 5.2 de C**, no LuaJIT | LuaJIT no compila a wasm (es un JIT de código máquina). Compilar las fuentes de Lua 5.2 con `emcc` y quitar `SOL_LUAJIT` |
| Bullet Physics | Sí | Compilar de fuentes con `emcmake` (ammo.js es Bullet en wasm, así que funciona). Solo BulletDynamics/Collision/LinearMath |
| Assimp | Sí | Compilar de fuentes con `emcmake`, solo los importadores que usa el motor (FBX, OBJ, glTF) para no inflar el .wasm |
| Audio (miniaudio) | Sí | miniaudio tiene backend Web Audio. El audio no arranca hasta el primer clic del usuario (política de los navegadores) |
| ImGui + imgui_impl_opengl3/sdl2 | Sí | Los backends oficiales ya soportan Emscripten (`IMGUI_IMPL_OPENGL_ES3`) |
| Plugins C++ (DLL, `PluginManager`) | **No** (de momento) | Fuera en web. Más adelante: `SIDE_MODULE` con enlace dinámico de Emscripten |
| Vídeo (`VideoPlayer`, FFmpeg) | **No** | Fuera. Alternativa: reproducir el vídeo con un `<video>` HTML encima del canvas |
| cURL (`ResourceHubClient`, `ProjectBuilder`) | No | Fuera en web (o `emscripten_fetch`) |
| Red (ENet / UDP, `Net/`) | **No** | El navegador no tiene UDP. Fuera; más adelante WebSocket/WebRTC |
| Tracy, `dbghelp`, `windows.h`, recurso `.rc` | No | Fuera (ya van tras `#ifdef _WIN32` / opción `BRAKEZA_TRACY`) |
| Editor (ventanas ImGui, explorador de ficheros, node editor) | En gran parte | Funciona sobre MEMFS, pero "guardar" escribe en memoria del navegador. Primer objetivo: modo jugador (`autoload`, sin ImGui) |

## Qué instalar

- **emsdk** (Emscripten SDK): `git clone https://github.com/emscripten-core/emsdk`, `emsdk install latest`, `emsdk activate latest`. Unos 1,5–2 GB (LLVM, node, python, binaryen). Lo pondría en `.worktrees/emsdk` (dentro del repo, ignorado por git).
- CMake y Ninja/Make ya están (CLion). Con `emcmake cmake` se usa el toolchain de Emscripten.
- Bullet, Assimp y Lua 5.2: fuentes (con `FetchContent` o en `third_party/`), compiladas una vez con `emcmake`.
- Un servidor local con las cabeceras COOP/COEP para probar con hilos (un script de Python de 10 líneas basta).

**Ojo con el disco**: C: tiene ~6 GB libres.

## Estado (2026-12-19)

El editor arranca en Chrome (~80 FPS) y carga FBX con Assimp. Cómo compilar y probar:

```bash
source platform/web/emenv.sh                     # emsdk en .worktrees/emsdk
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release [-DBRAKEZA_WEB_REMOTE_LOG=ON] .
cmake --build build-web
python platform/web/serve.py build-web 8099      # http://127.0.0.1:8099/Brakeza3D.html
```

Para la sección «Demo Online» de la web: compilar sin `BRAKEZA_WEB_REMOTE_LOG` y ejecutar
`cmake --build build-web --target web_publish`, que copia la build a `website/static/demo/` (fuera de git). El deploy
de la web la sube con el resto de ficheros estáticos. Los `.mp4` y `.blend` de `assets/` no entran en el `.data`.

Los assets van empaquetados en `Brakeza3D.data` al enlazar, y Ninja no vuelve a enlazar si solo cambia un asset
(un `.lua`, una escena...). Para que entre el cambio, borra `build-web/Brakeza3D.html` antes de compilar.

Dependencias en `platform/web/deps/` (fuera de git): Lua 5.2.4, Bullet 3.25 (`src/`), Assimp 5.2.5 compilado con emcmake
(FBX/OBJ/glTF/Collada) e instalado en `assimp525-install/`. Es la misma versión que la de escritorio: con Assimp 5.4.3
los personajes animados de FBX salían 100 veces más grandes. 5.2.5 necesita `#include <exception>` en
`include/assimp/BaseImporter.h` para compilar con el libc++ de Emscripten, y cabeceras de glm.

Decisiones tomadas:
- Sin hilos: el ThreadPool ejecuta los trabajos en el hilo principal (presupuesto de 12 ms por frame). Con pthreads el
  acceso a ficheros desde los workers se proxifica al hilo principal y se bloqueaba.
- 32 luces puntuales/focales en la web (512 hacía que ANGLE tardase minutos en compilar los shaders de iluminación).
- `WebGLFixups.h` (incluido a la fuerza) cambia formatos de textura/renderbuffer que WebGL2 no acepta.
- `samplerBuffer` se reescribe a `sampler2D` en `GLSLPlatform`, pero el C++ todavía no sube los datos como textura:
  el skinning por instancias no funciona aún.

## Orden de trabajo propuesto

1. ~~Bucle principal compatible con el navegador~~ (hecho).
2. ~~Cabecera GLSL ES para todos los shaders~~ (hecho).
3. Instalar emsdk.
4. `CMakeLists.txt`: rama `if(EMSCRIPTEN)` con la lista de fuentes del core (sin `Net/`, `HttpClient/`, `VideoPlayer`, `PluginManager`, `UnitSimGPU`, Tracy), ports de SDL, Lua 5.2/Bullet/Assimp de fuentes y `--preload-file` de `assets/` + `GLSL/`.
5. Contexto WebGL2 en `ComponentWindow` (ES 3.0, sin GLEW ni comprobación de GL 4.3).
6. Compilar hasta que enlace, guardando con `#ifdef __EMSCRIPTEN__` lo que no aplica.
7. Arrancar una escena simple de `TutorialsProject` sin ImGui; luego arreglar shaders uno a uno (TBO, sombras, partículas).
8. ImGui/editor en web.

## Tamaño de la ventana en el navegador

El motor ocupa toda la página y sigue su tamaño, sin bandas negras ni imagen estirada. Las piezas, todas solo para la web:

| Pieza | Dónde | Qué hace |
|---|---|---|
| Canvas al 100 % | `platform/web/shell.html` (`#canvas`) | El CSS da al canvas el tamaño de la página (o del iframe de la web) |
| Ventana redimensionable | `ComponentWindow::InitWindow`, `#ifdef __EMSCRIPTEN__` | `SDL_WINDOW_RESIZABLE`: el SDL de Emscripten iguala el tamaño de dibujo del canvas a su tamaño CSS al arrancar y en cada `resize` del navegador (también al entrar en pantalla completa) y manda `SDL_WINDOWEVENT_SIZE_CHANGED` |
| Redimensionado | `ComponentWindow::CheckForResizeOpenGLWindow` (común con escritorio) | Rehace G-buffer, cadena de postproceso y demás framebuffers al nuevo tamaño |
| Tamaño del proyecto | `ComponentWindow::setInitialRendererSize`, `#ifdef __EMSCRIPTEN__` | Se ignora: el render sigue siempre al canvas |
| Página «Demo Online» | `website/src/pages/demo-online.*` | El recuadro del motor ocupa la ventana bajo la barra de navegación |

