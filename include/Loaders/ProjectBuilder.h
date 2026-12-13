/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_PROJECTBUILDER_H
#define BRAKEZA3D_PROJECTBUILDER_H

#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include "Project.h"

// Build de un proyecto: genera en una carpeta de destino un juego autónomo (ejecutable + DLLs + GLSL + config + assets del core y del proyecto).
//
//   <destino>/bin/<NombreEjecutable>.exe (+ DLLs)
//   <destino>/GLSL, <destino>/config (con runtime.json: proyecto a arrancar sin "-p"), <destino>/assets, <destino>/<carpeta de assets del proyecto>
//
// includeSource = true : se copian los .lua tal cual.
// includeSource = false: todos los .lua del core y del proyecto se precompilan a bytecode ("<x>.luac", junto al .lua original) y al destino solo
//                        van los .luac. El JSON del proyecto copiado lleva "precompiledScripts": true, que hace que el motor cargue el código
//                        de los .luac (Config::PRECOMPILED_SCRIPTS, ScriptDataCache::CodePath, package.path). Los JSON y el resto se copian igual.
//
// Todo el trabajo corre en un hilo propio (con su propio lua_State para compilar): la ventana sigue respondiendo y el estado se consulta con
// IsRunning()/GetProgress()/GetLog().
class ProjectBuilder {
public:
    // Lanza la build en segundo plano. Devuelve false si ya hay una en marcha.
    static bool Start(const ProjectBuildSettings &settings, const std::string &projectFile);
    static void RequestCancel();

    static bool IsRunning()          { return running.load(); }
    static float GetProgress()       { return progress.load(); }
    static bool LastSucceeded()      { return succeeded.load(); }
    static bool HasFinished()        { return finished.load(); }
    static std::vector<std::string> GetLog();

private:
    static std::atomic<bool> running;
    static std::atomic<bool> cancel;
    static std::atomic<bool> succeeded;
    static std::atomic<bool> finished;
    static std::atomic<float> progress;
    static std::mutex logMutex;
    static std::vector<std::string> log;

    static void AddLog(const std::string &line);
};

#endif //BRAKEZA3D_PROJECTBUILDER_H
