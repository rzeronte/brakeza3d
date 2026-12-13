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
// Created by Eduardo on 03/01/2026.
//

#include "../../../include/OpenGL/Code/ShaderCustomOGLCodeTypes.h"

std::map<std::string, ShaderTypeInfo> GLSLTypeMapping = {
    {"int", {ShaderOpenGLCustomDataType::INT, "Integer" }},
    {"float", {ShaderOpenGLCustomDataType::FLOAT, "Float" }},
    {"vec2", {ShaderOpenGLCustomDataType::VEC2, "Vec2" }},
    {"vec3", {ShaderOpenGLCustomDataType::VEC3, "Vec3" }},
    {"vec4", {ShaderOpenGLCustomDataType::VEC4, "Vec4" }},
    {"vec4_array", {ShaderOpenGLCustomDataType::VEC4_ARRAY, "Vec4 array" }},
    {"texture", {ShaderOpenGLCustomDataType::TEXTURE2D, "Texture"}},
    {"diffuse", {ShaderOpenGLCustomDataType::DIFFUSE, "Diffuse Mesh3D texture (internal)" }},
    {"specular", {ShaderOpenGLCustomDataType::SPECULAR, "Specular Mesh3D texture (internal)" }},
    {"delta_time", {ShaderOpenGLCustomDataType::DELTA_TIME, "Delta time (internal)" }},
    {"execution_time", {ShaderOpenGLCustomDataType::EXECUTION_TIME, "Execution time (internal)" }},
    {"scene", {ShaderOpenGLCustomDataType::SCENE, "Scene texture (internal)" }},
    {"depth", {ShaderOpenGLCustomDataType::DEPTH, "Depth texture (internal)" }},
    {"gposition", {ShaderOpenGLCustomDataType::GPOSITION, "G-Buffer world positions (internal)" }},
    {"gsurface", {ShaderOpenGLCustomDataType::GSURFACE, "G-Buffer surface mask 0..1 (internal)" }}
};

std::mutex GLSLTypeMappingMutex;

ShaderTypeInfo GetGLSLTypeInfo(const std::string& key)
{
    std::lock_guard<std::mutex> lock(GLSLTypeMappingMutex);
    return GLSLTypeMapping[key];
}