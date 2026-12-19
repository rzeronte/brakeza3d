/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_PLUGINSGUI_H
#define BRAKEZA3D_PLUGINSGUI_H

// Ventana "Plugins": DLL de plugins/bin con su estado, ficha, fichero, modulo, lo que registran en Lua, exportaciones,
// dependencias y coste por frame (si exportan contadores). Acciones: reescanear, cargar en caliente las nuevas,
// apagar/encender al arrancar, interruptores de contadores, abrir la carpeta.
class PluginsGUI {
public:
    static void DrawWinPlugins();
};

#endif //BRAKEZA3D_PLUGINSGUI_H
