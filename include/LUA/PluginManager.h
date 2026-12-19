/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_PLUGINMANAGER_H
#define BRAKEZA3D_PLUGINMANAGER_H

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>
#include "../../sol/sol.hpp"

// Carga las DLL de plugins/bin/ (clases C++ de terceros expuestas a Lua) y les deja registrar sus tipos en el interprete.
// Las DLL se cargan una sola vez por proceso y no se descargan: los tipos registrados en Lua apuntan a su codigo.
// Ademas guarda la ficha de cada DLL de la carpeta (cargada o no) para la ventana Plugins del editor.
class PluginManager
{
public:
    static constexpr const char *PLUGINS_DIR = "plugins/bin";
    static constexpr int API_VERSION = 1;   // debe coincidir con BZ_PLUGIN_API_VERSION de BrakezaPlugin.h

    enum class Status {
        Loaded,         // registrado en Lua
        Disabled,       // apagado en plugins/plugins.json: no se carga al arrancar
        NotLoaded,      // aparecio en la carpeta despues de arrancar (o se encendio): se puede cargar en caliente
        LoadFailed,     // LoadLibrary/dlopen fallo (dependencia que falta, arquitectura...)
        NotAPlugin,     // no exporta bz_plugin_register / bz_plugin_api_version
        ApiMismatch,    // compilado con otra version de la API
        RegisterError,  // bz_plugin_register lanzo una excepcion
    };

    struct Counter {
        std::string name;
        uint64_t    calls = 0;
        double      ms = 0.0;
        int         enabled = -1;   // -1 = sin interruptor
    };

    struct LuaGlobal {
        std::string name;
        std::string type;           // table, function, userdata...
    };

    struct Plugin {
        std::string file;           // ruta tal como se cargo (relativa a la carpeta de trabajo)
        std::string absolutePath;
        std::string name;           // nombre del fichero sin extension
        Status      status = Status::NotLoaded;
        std::string error;
        bool        enabledAtStartup = true;

        // Disco
        uintmax_t   fileSize = 0;
        std::time_t fileTime = 0;           // fecha de modificacion al cargar (o al escanear si no esta cargado)
        std::time_t fileTimeNow = 0;        // fecha de modificacion en el ultimo escaneo
        int64_t     fileStamp = 0;          // marca exacta del sistema de ficheros al cargar (para detectar recompilados)
        int64_t     fileStampNow = 0;
        bool        missingOnDisk = false;

        // Modulo
        void       *handle = nullptr;
        int         apiVersion = -1;
        double      loadMs = 0.0;
        double      registerMs = 0.0;
        std::time_t loadedAt = 0;
        uintptr_t   imageBase = 0;
        uint32_t    imageSize = 0;
        std::time_t linkTime = 0;           // marca de enlazado de la cabecera PE
        std::vector<std::string> exports;
        std::vector<std::string> imports;   // DLL de las que depende

        // Ficha opcional (BZ_PLUGIN_INFO)
        bool        hasInfo = false;
        std::string displayName, version, author, description;

        // Lo que registro en Lua (globales nuevos tras bz_plugin_register)
        std::vector<LuaGlobal> luaGlobals;

        // Contadores opcionales (bz_plugin_counters)
        bool        hasCounters = false;
        bool        canToggleCounters = false;
        bool        canResetCounters = false;

        [[nodiscard]] bool isLoaded() const { return status == Status::Loaded; }
        [[nodiscard]] bool changedOnDisk() const { return isLoaded() && fileStampNow != fileStamp; }
    };

    // Llamar tras registrar los bindings del motor: los plugins pueden usar sus tipos.
    static void RegisterAll(sol::state &lua);

    // ---- Ventana Plugins ----
    static std::vector<Plugin> &GetPlugins() { return plugins; }
    static const std::string &GetFolder() { return folder; }
    static const char *StatusName(Status s);

    // Relee la carpeta: tamanos/fechas, DLL nuevas (NotLoaded) y borradas
    static void Rescan();
    // Carga y registra en el interprete actual una DLL que no esta cargada (nueva, apagada o que fallo y se ha recompilado)
    static bool LoadNow(Plugin &p);
    // Enciende/apaga la carga al arrancar (plugins/plugins.json). No descarga nada en caliente.
    static void SetEnabledAtStartup(Plugin &p, bool on);

    static std::vector<Counter> ReadCounters(const Plugin &p);
    static bool SetCounterEnabled(const Plugin &p, const std::string &counter, bool on);
    static void ResetCounters(const Plugin &p);

    static void ShowInFolder(const Plugin &p);
    static void OpenFolder();

private:
    static void *LoadOnce(const std::string &path, std::string &error);
    static void ReleaseHandle(const std::string &path);
    static bool Register(Plugin &p, sol::state &lua);
    static void ReadDiskInfo(Plugin &p);
    static void ReadModuleInfo(Plugin &p);
    static void LoadSettings();
    static void SaveSettings();
    static std::string SettingsPath();
    static Plugin *Find(const std::string &file);

    static std::vector<Plugin> plugins;
    static std::vector<std::string> disabled;
    static std::string folder;
    static sol::state *luaState;
};

#endif //BRAKEZA3D_PLUGINMANAGER_H
