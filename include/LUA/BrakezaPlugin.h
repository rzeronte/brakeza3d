/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_BRAKEZAPLUGIN_H
#define BRAKEZA3D_BRAKEZAPLUGIN_H

// Cabecera para quien escribe un plugin (una clase C++ propia usable desde Lua) sin tocar el motor.
//
//   #include "LUA/BrakezaPlugin.h"
//   BZ_PLUGIN(lua) {
//       lua.new_usertype<Counter>("Counter", sol::constructors<Counter(), Counter(int)>(), "add", &Counter::add);
//   }
//
// Se compila a una DLL en plugins/bin/ (plugins/build_plugin.ps1) y el motor la carga al crear el interprete de Lua.

#include "../../sol/sol.hpp"

#if defined(_WIN32)
#define BZ_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define BZ_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#define BZ_PLUGIN_API_VERSION 1

BZ_PLUGIN_EXPORT int bz_plugin_api_version();

#define BZ_PLUGIN(luaVar)                                                  \
    BZ_PLUGIN_EXPORT int bz_plugin_api_version() { return BZ_PLUGIN_API_VERSION; } \
    static void bz_plugin_body(sol::state &luaVar);                        \
    BZ_PLUGIN_EXPORT void bz_plugin_register(sol::state *lua) { bz_plugin_body(*lua); } \
    static void bz_plugin_body(sol::state &luaVar)

// ---- Opcional: lo que enseña la ventana Plugins del editor (nada de esto es obligatorio ni cambia la version de la API) ----
//
// Ficha del plugin:
//   BZ_PLUGIN_INFO("Counter", "1.0", "Autor", "Contador de ejemplo para Lua");
//
// Contadores de coste (llamadas y milisegundos ACUMULADOS; la ventana calcula el coste por frame con la diferencia):
//   BZ_PLUGIN_EXPORT int bz_plugin_counters(BzPluginCounter *out, int max) { ...rellena hasta max, devuelve el total... }
//   BZ_PLUGIN_EXPORT int bz_plugin_counter_enable(const char *name, int on) { ...1 si existe... }   // interruptor por contador
//   BZ_PLUGIN_EXPORT void bz_plugin_counters_reset() { ... }
// Los punteros name deben seguir vivos hasta la siguiente llamada a bz_plugin_counters.

struct BzPluginInfo {
    const char *name;
    const char *version;
    const char *author;
    const char *description;
};

struct BzPluginCounter {
    const char        *name;
    unsigned long long calls;     // acumuladas
    double             ms;        // acumulados
    int                enabled;   // -1 = el contador no tiene interruptor
};

#define BZ_PLUGIN_INFO(name, version, author, description)                 \
    BZ_PLUGIN_EXPORT const BzPluginInfo *bz_plugin_info() {                \
        static const BzPluginInfo info{name, version, author, description}; \
        return &info;                                                       \
    }

#endif //BRAKEZA3D_BRAKEZAPLUGIN_H
