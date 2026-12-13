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
// Created by darkh on 22/01/2026.
//

#ifndef BRAKEZA3D_PROJECT_H
#define BRAKEZA3D_PROJECT_H

#include <string>
#include <cstring>
#include <cctype>
#include <filesystem>

#include "ProjectChecker.h"

// Ajustes de "Build" del proyecto (ventana Edit Project -> Build). Se guardan en la clave "build" del JSON del proyecto.
struct ProjectBuildSettings {
    std::string destination;                 // carpeta de salida
    std::string executableName;              // nombre del ejecutable (sin extensión)
    bool includeSource = true;               // false -> solo bytecode (.luac), sin .lua
};

class Project {
public:
    explicit Project(const std::string &filePath)
    :
        filePath(filePath)
    {
        checker.LoadProjectInfoFromDisk(filePath);
        name = checker.getStatus().name;
        description = checker.getStatus().description;

        // Initialize edit buffers
        strncpy(editName, name.c_str(), sizeof(editName) - 1);
        strncpy(editDescription, description.c_str(), sizeof(editDescription) - 1);
    }

    [[nodiscard]] std::string getFilePath() const           { return filePath; }

    ProjectBuildSettings build;
    [[nodiscard]] ProjectChecker getChecker() const         { return checker; }

    [[nodiscard]] std::string getName() const               { return name; }
    [[nodiscard]] std::string getDescription() const        { return description; }

    void setName(const std::string &value)                  { name = value; }
    void setDescription(const std::string &value)           { description = value; }

    void reloadChecker()                                    { checker.LoadProjectInfoFromDisk(filePath); }

    // Edit buffers for popup
    char editName[256] = "";
    char editDescription[1024] = "";
    char editBuildDestination[512] = "";
    char editBuildExecutable[128] = "";
    bool editBuildIncludeSource = true;

    void resetEditBuffers() {
        memset(editName, 0, sizeof(editName));
        memset(editDescription, 0, sizeof(editDescription));
        memset(editBuildDestination, 0, sizeof(editBuildDestination));
        memset(editBuildExecutable, 0, sizeof(editBuildExecutable));
        strncpy(editName, name.c_str(), sizeof(editName) - 1);
        strncpy(editDescription, description.c_str(), sizeof(editDescription) - 1);
        strncpy(editBuildDestination, build.destination.c_str(), sizeof(editBuildDestination) - 1);
        strncpy(editBuildExecutable, build.executableName.c_str(), sizeof(editBuildExecutable) - 1);
        editBuildIncludeSource = build.includeSource;

        // Por defecto: carpeta "build/<nombre del proyecto>" junto a la raíz del motor (ya ignorada por git) y ejecutable con el nombre del proyecto
        const std::string safeName = fileSafeName(name);
        if (build.destination.empty() && !safeName.empty())
            strncpy(editBuildDestination, absolutePath("../build/" + safeName).c_str(), sizeof(editBuildDestination) - 1);
        if (build.executableName.empty() && !safeName.empty())
            strncpy(editBuildExecutable, safeName.c_str(), sizeof(editBuildExecutable) - 1);
    }

    // Ruta absoluta (las relativas cuentan desde la carpeta del ejecutable, que es el directorio de trabajo del motor)
    static std::string absolutePath(const std::string &value) {
        std::error_code ec;
        auto p = std::filesystem::absolute(value, ec).lexically_normal();
        return ec ? value : p.generic_string();
    }

    // Nombre apto para carpeta/ejecutable: letras, dígitos, espacio, '_', '-' y '.'; el resto pasa a '_'
    static std::string fileSafeName(const std::string &value) {
        std::string out;
        for (unsigned char c : value) out += (std::isalnum(c) || c == ' ' || c == '_' || c == '-' || c == '.') ? (char) c : '_';
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
        return out;
    }

    void applyEditBuffers() {
        name = editName;
        description = editDescription;
        applyBuildEditBuffers();
    }

    void applyBuildEditBuffers() {
        build.destination = editBuildDestination;
        build.executableName = editBuildExecutable;
        build.includeSource = editBuildIncludeSource;
    }

private:
    std::string filePath;
    std::string name;
    std::string description;
    ProjectChecker checker;
};


#endif //BRAKEZA3D_PROJECT_H