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

#include <string>
#include <vector>
#include "../../sol/sol.hpp"

// Carga las DLL de plugins/bin/ (clases C++ de terceros expuestas a Lua) y les deja registrar sus tipos en el interprete.
// Las DLL se cargan una sola vez por proceso y no se descargan: los tipos registrados en Lua apuntan a su codigo.
class PluginManager
{
public:
    static constexpr const char *PLUGINS_DIR = "plugins/bin";

    // Llamar tras registrar los bindings del motor: los plugins pueden usar sus tipos.
    static void RegisterAll(sol::state &lua);

    static const std::vector<std::string> &GetLoaded() { return loaded; }

private:
    static void *LoadOnce(const std::string &path);

    static std::vector<std::string> loaded;
};

#endif //BRAKEZA3D_PLUGINMANAGER_H
