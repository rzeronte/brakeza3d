/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#ifndef BRAKEZA3D_GLSLPLATFORM_H
#define BRAKEZA3D_GLSLPLATFORM_H

#pragma once
#include <string>

// Adapta el GLSL de escritorio (#version 330/430 core) a la plataforma en la que corre el motor, justo antes
// de glShaderSource. En escritorio no toca nada. En la web (WebGL2 = GLSL ES 3.00) cambia la cabecera
// #version y añade las precisiones por defecto que exige ES; el cuerpo del shader no se reescribe, así que
// lo que no existe en ES 3.00 (samplerBuffer, compute, CLAMP_TO_BORDER...) hay que resolverlo en el propio
// shader o en el código C++ que lo usa.
class GLSLPlatform
{
public:
    enum class Stage { Vertex, Fragment, Compute };

    static std::string Adapt(const std::string &source, Stage stage)
    {
#ifndef __EMSCRIPTEN__
        (void) stage;
        return source;
#else
        static const char *precision =
            "precision highp float;\n"
            "precision highp int;\n"
            "precision highp sampler2D;\n"
            "precision highp sampler2DArray;\n"
            "precision highp sampler2DShadow;\n"
            "precision highp sampler3D;\n"
            "precision highp isampler2D;\n"
            "precision highp usampler2D;\n";

        std::string out = source;
        const size_t versionPos = out.find("#version");
        if (versionPos != std::string::npos) {
            const size_t lineEnd = out.find('\n', versionPos);
            out.erase(versionPos, lineEnd == std::string::npos ? std::string::npos : lineEnd - versionPos + 1);
        }
        std::string header = "#version 300 es\n";
        // Las #extension tienen que ir antes de cualquier otra cosa que no sea #version: se suben a la cabecera
        size_t extPos;
        while ((extPos = out.find("#extension")) != std::string::npos) {
            const size_t lineEnd = out.find('\n', extPos);
            const size_t len = lineEnd == std::string::npos ? std::string::npos : lineEnd - extPos + 1;
            header += out.substr(extPos, len);
            out.erase(extPos, len);
        }
        if (stage != Stage::Compute) header += precision;
        out = ReplaceBufferSamplers(out);
        ReplaceDefine(out, "NR_POINT_LIGHTS", WEB_MAX_LIGHTS);
        ReplaceDefine(out, "NR_SPOT_LIGHTS", WEB_MAX_LIGHTS);
        return header + out;
#endif
    }

#ifdef __EMSCRIPTEN__
    // ES 3.00 no tiene samplerBuffer (TBO). Cada `uniform samplerBuffer X;` pasa a sampler2D de WEB_TBO_WIDTH texels de
    // ancho y sus texelFetch(X, i) a una lectura 2D; el C++ tiene que subir esos datos como textura RGBA32F de ese ancho.
    static constexpr int WEB_TBO_WIDTH = 4096;
    static constexpr int WEB_MAX_LIGHTS = 32;     // = ShaderOGLRenderForward::MAX_*_LIGHTS en la web

    static void ReplaceDefine(std::string &src, const std::string &name, int value)
    {
        const std::string key = "#define " + name + " ";
        const size_t p = src.find(key);
        if (p == std::string::npos) return;
        const size_t valStart = p + key.size();
        const size_t valEnd = src.find_first_of(" \t\r\n/", valStart);
        src.replace(valStart, valEnd - valStart, std::to_string(value));
    }

    static std::string ReplaceBufferSamplers(std::string src)
    {
        const std::string decl = "samplerBuffer";
        size_t helperAt = std::string::npos;
        size_t pos = 0;
        while ((pos = src.find(decl, pos)) != std::string::npos) {
            const size_t nameStart = src.find_first_not_of(" \t", pos + decl.size());
            const size_t nameEnd = src.find_first_of(" \t;[", nameStart);
            const std::string name = src.substr(nameStart, nameEnd - nameStart);
            src.replace(pos, decl.size(), "sampler2D");
            if (helperAt == std::string::npos) helperAt = src.find('\n', pos) + 1;   // tras la primera declaración
            const std::string call = "texelFetch(" + name + ",";
            const std::string repl = "bzTexelFetchBuffer(" + name + ",";
            size_t c = 0;
            while ((c = src.find(call, c)) != std::string::npos) {
                src.replace(c, call.size(), repl);
                c += repl.size();
            }
        }
        if (helperAt == std::string::npos) return src;
        src.insert(helperAt, "vec4 bzTexelFetchBuffer(sampler2D s, int i) { return texelFetch(s, ivec2(i % "
            + std::to_string(WEB_TBO_WIDTH) + ", i / " + std::to_string(WEB_TBO_WIDTH) + "), 0); }\n");
        return src;
    }
#endif

    static bool ComputeShadersAvailable()
    {
#ifdef __EMSCRIPTEN__
        return false;   // WebGL2 no tiene compute shaders ni SSBO
#else
        return true;
#endif
    }
};

#endif //BRAKEZA3D_GLSLPLATFORM_H
