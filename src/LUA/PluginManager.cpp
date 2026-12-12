/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/LUA/PluginManager.h"

#include <algorithm>
#include <filesystem>
#include <map>

#include "../../include/Misc/Logging.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

std::vector<std::string> PluginManager::loaded;

namespace {
    constexpr int PLUGIN_API_VERSION = 1;   // debe coincidir con BZ_PLUGIN_API_VERSION de BrakezaPlugin.h

    using RegisterFn = void (*)(sol::state *);
    using VersionFn  = int (*)();

    // Handles por ruta: cada DLL se carga una vez aunque se recree el interprete (reinicio de escena).
    std::map<std::string, void *> handles;

    void *Symbol(void *handle, const char *name)
    {
#if defined(_WIN32)
        return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(handle), name));
#else
        return dlsym(handle, name);
#endif
    }

    const char *Extension()
    {
#if defined(_WIN32)
        return ".dll";
#elif defined(__APPLE__)
        return ".dylib";
#else
        return ".so";
#endif
    }
}

void *PluginManager::LoadOnce(const std::string &path)
{
    auto it = handles.find(path);
    if (it != handles.end()) {
        return it->second;
    }

#if defined(_WIN32)
    void *h = reinterpret_cast<void *>(LoadLibraryA(path.c_str()));
#else
    void *h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    handles[path] = h;
    return h;
}

void PluginManager::RegisterAll(sol::state &lua)
{
    // Mismo criterio que ../assets: el motor se ejecuta desde la raiz del repo o desde una subcarpeta (carpeta de build)
    std::error_code ec;
    std::string dir;
    for (const char *candidate : {PLUGINS_DIR, "../plugins/bin"}) {
        if (fs::is_directory(candidate, ec)) {
            dir = candidate;
            break;
        }
    }
    if (dir.empty()) {
        return;     // sin carpeta de plugins no hay nada que hacer
    }

    std::vector<std::string> files;
    for (const auto &entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == Extension()) {
            files.push_back(entry.path().generic_string());
        }
    }
    std::sort(files.begin(), files.end());   // orden estable entre ejecuciones

    loaded.clear();
    for (const auto &file : files) {
        void *h = LoadOnce(file);
        if (h == nullptr) {
            Logging::Error("[Plugin] No se pudo cargar %s", file.c_str());
            continue;
        }

        auto version = reinterpret_cast<VersionFn>(Symbol(h, "bz_plugin_api_version"));
        auto reg     = reinterpret_cast<RegisterFn>(Symbol(h, "bz_plugin_register"));
        if (version == nullptr || reg == nullptr) {
            Logging::Error("[Plugin] %s no exporta BZ_PLUGIN (bz_plugin_register)", file.c_str());
            continue;
        }
        if (version() != PLUGIN_API_VERSION) {
            Logging::Error("[Plugin] %s compilado con otra version de la API (%d, esperada %d): recompilalo",
                             file.c_str(), version(), PLUGIN_API_VERSION);
            continue;
        }

        try {
            reg(&lua);
            loaded.push_back(file);
            Logging::Message("[Plugin] Cargado %s", file.c_str());
        } catch (const std::exception &e) {
            Logging::Error("[Plugin] Error registrando %s: %s", file.c_str(), e.what());
        }
    }
}
