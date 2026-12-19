/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
//
// Created by Eduardo on 28/01/2025.
//

#ifndef BRAKEZA3D_PROJECTLOADER_H
#define BRAKEZA3D_PROJECTLOADER_H

#include <string>
#include <vector>
#include <map>
#include "../Misc/FilePaths.h"
#include "Project.h"
#include "../Misc/cJSON.h"

class ProjectLoader
{
    // Entrada "scripts" con "onlyWithCliParam" que no se cargó porque ese parámetro no llegó por
    // --set (p. ej. scripts de test): se guarda tal cual para que SaveProject no la pierda.
    struct SkippedProjectScript {
        std::string name;
        std::string codeFile;
        std::string typesFile;
        std::string cliParam;    // onlyWithCliParam
        std::string skipParam;   // skipWithCliParam
    };
    static std::vector<SkippedProjectScript> skippedProjectScripts;
    // Condiciones de las entradas que sí se cargaron (nombre -> {onlyWithCliParam, skipWithCliParam}), para guardarlas
    static std::map<std::string, std::pair<std::string, std::string>> scriptConditions;
    // Todas las entradas "scripts" del proyecto, en su orden, cargadas o no (para reevaluar las condiciones en caliente)
    static std::vector<SkippedProjectScript> projectScriptEntries;

    static bool IsCliParamActive(const std::string &param);
    static cJSON *BuildSettingsToJSON(const ProjectBuildSettings &b);
public:
    // Guarda solo la clave "build" del fichero de proyecto (no toca el resto)
    static bool SaveBuildSettings(const FilePath::ProjectFile &filename, const ProjectBuildSettings &settings);
    ProjectLoader() = default;

    static void LoadProject(const FilePath::ProjectFile& filename);
    static void SaveProject(const FilePath::ProjectFile& filename);
    static void RemoveProjectScenes();
    static void CreateProject(const FilePath::ProjectFile& filename);
    static void RemoveProject(const FilePath::ProjectFile& filename);
    static void RemoveProjectScripts();
    static void CloseCurrentProject();
    // Reevalúa onlyWithCliParam / skipWithCliParam con los parámetros actuales (Brakeza::setCliParam): quita los scripts de
    // proyecto que ya no tocan (onEnd y fuera) y añade los que ahora sí, en su sitio del orden del proyecto (con su onStart si
    // los scripts están en marcha). Devuelve cuántos añadió y quitó. Llamarla fuera del recorrido de los scripts
    // (ComponentScripting::applyScriptConditions la aplaza a un punto seguro).
    static void ApplyScriptConditions(int &added, int &removed);
};

#endif //BRAKEZA3D_PROJECTLOADER_H
