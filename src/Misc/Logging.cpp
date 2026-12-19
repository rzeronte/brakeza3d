/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Misc/Logging.h"
#include "../../include/Config.h"
#include "../../include/Brakeza.h"
#include "../../include/Render/EngineObserver.h"

bool Logging::IsVerbose()
{
    return Config::get()->ENABLE_LOGGING_VERBOSE;
}

void Logging::Message(const char *message, ...)
{
    va_list args;
    va_start(args, message);
    OutputVa(message, false, args);
    va_end(args);
}

void Logging::Message(const std::string &message, ...)
{
    va_list args;
    va_start(args, message);
    OutputVa(message.c_str(), false, args);
    va_end(args);
}

void Logging::OutputVa(const char *message, bool forceSTD, va_list args)
{
    // Con el log apagado solo pasan los errores (forceSTD), a la salida estándar
#ifndef __EMSCRIPTEN__   // en la web todo va a la consola del navegador: no hay otra forma de verlo
    if (!Config::get()->ENABLE_LOGGING_CONSOLE && !forceSTD) return;
#endif

    va_list args_copy;
    va_copy(args_copy, args);

    int size = vsnprintf(nullptr, 0, message, args_copy);
    va_end(args_copy);

    char* buffer = new char[size + 1];
    vsnprintf(buffer, size + 1, message, args);

    if (Config::get()->ENABLE_LOGGING_CONSOLE && Brakeza::get()->GUI() != nullptr) {
        Brakeza::get()->GUI()->getConsole()->AddLog("%s", buffer);
    }

    if (Config::get()->ENABLE_LOGGING_STD || forceSTD) {
        std::cout << buffer << std::endl;
    }

    if (Config::get()->OBSERVER_AI_ENABLED) {
        std::string msg(buffer);
        if (msg.rfind("[Error]", 0) == 0)
            EngineObserver::appendEvent("error", msg);
        else if (msg.rfind("[Warning]", 0) == 0)
            EngineObserver::appendEvent("warning", msg);
        else
            EngineObserver::appendEvent("info", msg);
    }

    delete[] buffer;
}

void Logging::Error(const char *error, ...)
{
    std::string prefixed = std::string("[Error] " + std::string(error));
    va_list args;
    va_start(args, error);
    OutputVa(prefixed.c_str(), true, args);
    va_end(args);
}

void Logging::Warning(const char *warning, ...)
{
    std::string prefixed = std::string("[Warning] " + std::string(warning));
    va_list args;
    va_start(args, warning);
    OutputVa(prefixed.c_str(), false, args);
    va_end(args);
}

void Logging::Success(const char *message, ...)
{
    std::string prefixed = std::string("[Success] " + std::string(message));
    va_list args;
    va_start(args, message);
    OutputVa(prefixed.c_str(), false, args);
    va_end(args);
}