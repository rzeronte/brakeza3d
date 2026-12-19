---
sidebar_position: 2
title: C++ plugins
description: Expose your own C++ classes to Lua scripts without modifying the engine, using plugins compiled as shared libraries (DLL).
---

# C++ Plugins
---

A **plugin** is a small shared library (`.dll` on Windows) that registers your own C++ classes in the Lua interpreter. Once loaded, those classes are available in every script, exactly like `Vertex3D` or `Color`.

You do not need to edit any engine file: you write one `.cpp`, compile it with a script and restart the engine.

:::warning
Plugins run native code with the same permissions as the engine. Only load plugins you wrote or trust.
:::

## How it works
---

```
plugins/mine/Counter.cpp  --(build_plugin.ps1)-->  plugins/bin/Counter.dll  --(engine startup)-->  Lua: Counter.new(5)
```

1. At startup, when the Lua interpreter is created, the engine registers its own types first.
2. Then it loads every `.dll` found in `plugins/bin/` and calls the function exported by `BZ_PLUGIN`.
3. Your function receives the interpreter and registers its types with [Sol2](https://github.com/ThePhD/sol2), the same library the engine uses.

The engine looks for the folder in the current directory (`plugins/bin`) and, if it does not exist, one level up (`../plugins/bin`), the same way it looks for `assets/`. This covers running the engine from the repository root or from the build folder.

## Writing a plugin
---

Include `LUA/BrakezaPlugin.h` and put the registration inside `BZ_PLUGIN`. The macro takes the name you want for the Lua interpreter variable.

```cpp
#include "../../include/LUA/BrakezaPlugin.h"

class Counter {
public:
    Counter() = default;
    explicit Counter(int start) : value(start) {}
    void add(int n) { value += n; }
    int get() const { return value; }
    int value = 0;
};

BZ_PLUGIN(lua)
{
    lua.new_usertype<Counter>(
        "Counter",
        sol::constructors<Counter(), Counter(int)>(),
        "value", &Counter::value,   // public field, read and write
        "add",   &Counter::add,     // method
        "get",   &Counter::get
    );
}
```

Use it from any script:

```lua
local c = Counter.new(5)
c:add(3)
print(c:get(), c.value)   -- 8   8
```

### Registering things with Sol2

| You want | In `new_usertype` |
|----------|-------------------|
| Constructors | `sol::constructors<T(), T(int), T(float, float)>()` |
| Public field | `"x", &T::x` |
| Method | `"move", &T::move` |
| Overloaded method | `"get", sol::resolve<int(int)>(&T::get)` |
| Operator | `"__add", &T::operator+` (also `__sub`, `__mul`, `__eq`...) |
| Inheritance | `sol::bases<Base>()` |
| A global instance | `lua["manager"] = &myInstance;` |

### Using engine types

Plugins can use engine types, such as `Vertex3D`, as parameters and return values. The engine registers them before loading plugins, so they work on the Lua side with no extra code.

```cpp
#include "../../include/LUA/BrakezaPlugin.h"
#include "../../include/3D/Vertex3D.h"

class Spring {
public:
    Spring(float stiffness, float damping) : k(stiffness), c(damping) {}
    Vertex3D step(const Vertex3D &target, float dt);   // returns an engine Vertex3D
    ...
};
```

```lua
local p = spring:step(Vertex3D.new(10, 0, 0), 0.1)
print(p.x)
```

## Building a plugin
---

From the repository root:

```powershell
powershell plugins/build_plugin.ps1 plugins/example/Counter.cpp
```

The script:

- Uses the **same compiler** that built the engine (read from the CMake cache of the build folder), so both sides share the same ABI.
- Adds the include paths of the engine, LuaJIT, Assimp, Bullet and SDL2.
- Links against `libBrakeza3D.dll.a`, the import library generated when the engine is compiled.
- Writes `plugins/bin/<name>.dll`.

| Parameter | Default | Meaning |
|-----------|---------|---------|
| `-Source` (first argument) | required | The plugin `.cpp`, relative to the repository root |
| `-BuildDir` | `cmake-build-release-mingw-brakezabundle` | Build folder of the engine (where `libBrakeza3D.dll.a` lives) |
| `-Gxx` | read from the CMake cache | Path to `g++` |

If you build the engine in another configuration, pass its folder: `-BuildDir cmake-build-debug-mingw-brakezabundle`.

### Requirements

- The engine must be built with the CMake option `BRAKEZA_PLUGINS` set to `ON` (the default). It makes the executable export its symbols (Lua, Sol2 and engine types) and generate `libBrakeza3D.dll.a`.
- On Windows, the MinGW toolchain used for the engine must be available on the machine that builds the plugin.

:::warning
**Rebuild your plugins every time you rebuild the engine.** A plugin shares the Sol2 and Lua data layout with the executable. An old DLL used with a newer engine can crash. The engine only checks the plugin API version, not the engine build.
:::

## Examples
---

The `plugins/example/` folder has two ready-to-build examples.

| File | What it shows |
|------|---------------|
| `Counter.cpp` | The minimal plugin: one class with a constructor, a field and two methods |
| `Smooth.cpp` | Two classes: `Noise` (smooth 1D/2D noise) and `Spring` (damped follow), which returns an engine `Vertex3D` |
| `smooth_demo.lua` | A script that moves an object with `Noise` as a wandering target and `Spring` as inertia |

To try the second one:

1. `powershell plugins/build_plugin.ps1 plugins/example/Smooth.cpp`
2. Restart the engine.
3. Attach `plugins/example/smooth_demo.lua` to any object, then press `F1` (play).

## Checking that a plugin loaded
---

By default the engine only logs errors. A plugin that fails to load (missing symbols, wrong API version, error while registering) always reports an `[Plugin]` error in the standard output.

To also see the successful loads and the output of Lua `print`, start the engine with `--log-console` or enable *Output to Console* in the editor menu. Loading happens at startup, so only `--log-console` shows the `[Plugin] Cargado ...` lines.

The editor's **Plugins** window shows the same at a glance: every DLL in `plugins/bin` with its status, version, load time, exports, dependencies, the Lua globals it registered and its cost counters (if it exports them). From there you can rescan the folder, load new plugins without restarting, retry a failed one and choose which ones load at startup.

A quick check from the Lua console:

```lua
print(Counter ~= nil)   -- true when the plugin is loaded
```

## Limitations
---

- **No hot reload.** DLLs are loaded once per process and never unloaded, because Lua types point into their code. To update a plugin, close the engine, rebuild it and start again.
- **Plugins are compiled outside the editor.** There is no in-editor compile button yet.
- **Windows is the tested platform.** The loading code also supports Linux (`dlopen`, `.so`), but the build script and the symbol export have not been verified there.
- **Name collisions.** If two plugins register the same Lua name, the last one loaded replaces the first without warning. Plugins load in alphabetical order. Prefix your type names if you share them.

## Troubleshooting
---

| Symptom | Likely cause |
|---------|--------------|
| `No existe ...libBrakeza3D.dll.a` when building | The engine was built without `BRAKEZA_PLUGINS`, or `-BuildDir` points to another configuration |
| `undefined reference to lua_*` when building | The import library was generated without exporting all symbols. Rebuild the engine so it relinks |
| `Counter` is `nil` in Lua | The DLL was not loaded. Check that `plugins/bin/` is next to (or one level above) the folder you run the engine from, and run with `--log-console` |
| `[Plugin] ... no exporta BZ_PLUGIN` | The `.cpp` has no `BZ_PLUGIN(...) { }` block |
| `[Plugin] ... compilado con otra version de la API` | The plugin was built against a different `BZ_PLUGIN_API_VERSION`. Rebuild it |
| The engine crashes right after loading | The plugin was built against an older engine. Rebuild it |
