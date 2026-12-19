/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
// ============================================================
// renderCommons.glsl - Código común de rendering
// ============================================================

#define NR_POINT_LIGHTS 512   // = ShaderOGLRenderForward::MAX_POINT_LIGHTS (bloque de 40 KB, < 64 KB)
#define NR_SPOT_LIGHTS 512    // = ShaderOGLRenderForward::MAX_SPOT_LIGHTS (bloque de 56 KB, < 64 KB)

// ============================================================
// ESTRUCTURAS
// ============================================================

struct Material {
    sampler2D diffuse;
    sampler2D specular;
    float shininess;
};

struct DirLight {
    vec3 direction;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};

struct PointLight {
    vec4 position;
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    float constant;
    float linear;
    float quadratic;
    float radius;
};

struct SpotLight {
    vec4 position;
    vec4 direction;
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    float constant;
    float linear;
    float quadratic;
    float cutOff;
    float outerCutOff;
    float radius;
};

// ============================================================
// UNIFORMS COMUNES
// ============================================================

uniform Material material;
uniform vec3 viewPos;
uniform DirLight dirLight;

uniform mat4 dirLightMatrix;
uniform sampler2D dirLightShadowMap;
uniform bool enableDirectionalLightShadowMapping;

uniform sampler2DArray shadowMapArray;
uniform int numShadowMaps;

uniform bool debugShadowMapping;
uniform float shadowIntensity;
uniform int pcfKernelSize;

uniform int numSpotLights;

// ============================================================
// UNIFORM BLOCKS
// ============================================================

layout (std140) uniform PointLightsBlock {
    PointLight pointLights[NR_POINT_LIGHTS];
};

layout (std140) uniform SpotLightsBlock {
    SpotLight spotLights[NR_SPOT_LIGHTS];
};

layout (std140) uniform SpotLightsShadowMapDepthTexturesBlock {
    mat4 spotLightsMatrix[NR_SPOT_LIGHTS];
};

// ============================================================
// FUNCIONES DE SHADOW CALCULATION
// ============================================================

float ShadowCalculationDir(vec3 fragPos, mat4 lightSpaceMatrix, vec3 normal, vec3 lightDir)
{
    vec4 fragPosLightSpace = lightSpaceMatrix * vec4(fragPos, 1.0);
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;

    if (projCoords.z > 1.0 || projCoords.x < 0.0 || projCoords.x > 1.0 ||
    projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }

    float currentDepth = projCoords.z;
    float bias = max(0.005 * (1.0 - dot(normal, lightDir)), 0.0005);

    float shadow = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(dirLightShadowMap, 0));
    int kernel = pcfKernelSize < 0 ? 0 : pcfKernelSize;

    for(int x = -kernel; x <= kernel; ++x) {
        for(int y = -kernel; y <= kernel; ++y) {
            vec2 offset = vec2(x, y) * texelSize;
            float pcfDepth = texture(dirLightShadowMap, projCoords.xy + offset).r;
            shadow += currentDepth - bias > pcfDepth ? 1.0 : 0.0;
        }
    }

    float tapCount = float((2 * kernel + 1) * (2 * kernel + 1));
    shadow /= max(tapCount, 1.0);
    return shadow;
}

float ShadowCalculationSpot(vec3 fragPos, int lightIndex, vec3 normal, vec3 lightDir)
{
    if (lightIndex < 0 || lightIndex >= numShadowMaps) {
        return 0.0;
    }

    vec4 fragPosLightSpace = spotLightsMatrix[lightIndex] * vec4(fragPos, 1.0);
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    projCoords = projCoords * 0.5 + 0.5;

    if (projCoords.z > 1.0 || projCoords.x < 0.0 || projCoords.x > 1.0 ||
    projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }

    float currentDepth = projCoords.z;
    float bias = max(0.005 * (1.0 - dot(normal, lightDir)), 0.0005);

    float shadow = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMapArray, 0).xy);
    int kernel = pcfKernelSize < 0 ? 0 : pcfKernelSize;

    for(int x = -kernel; x <= kernel; ++x) {
        for(int y = -kernel; y <= kernel; ++y) {
            vec2 offset = vec2(x, y) * texelSize;
            float pcfDepth = texture(shadowMapArray, vec3(projCoords.xy + offset, float(lightIndex))).r;
            shadow += currentDepth - bias > pcfDepth ? 1.0 : 0.0;
        }
    }

    float tapCount = float((2 * kernel + 1) * (2 * kernel + 1));
    shadow /= max(tapCount, 1.0);
    return shadow;
}

// ============================================================
// FUNCIONES DE CÁLCULO DE ILUMINACIÓN
// ============================================================

vec3 CalcDirLight(DirLight light, vec3 normal, vec3 viewDir, vec3 fragPos, vec2 texCoords, float specIntensity)
{
    vec3 lightDir = normalize(-light.direction);
    float diff = max(dot(normal, lightDir), 0.0);
    vec3 reflectDir = reflect(-lightDir, normal);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), material.shininess);

    vec3 ambient = light.ambient * vec3(texture(material.diffuse, texCoords));
    // specIntensity también anula diffuse, no solo specular: en un plano grande sin detalle (agua)
    // el término (1-shadow)*diffuse es lo que dibuja el borde del frustum de sombras (recto, sigue
    // a la cámara vía ShadowConfig.setFocus en CycleDayNight.lua) como un corte visible; con
    // specIntensity=0.0 diffuse+specular quedan a 0 y shadow deja de tener efecto alguno.
    vec3 diffuse = light.diffuse * diff * specIntensity * vec3(texture(material.diffuse, texCoords));
    vec3 specular = light.specular * spec * specIntensity * vec3(texture(material.specular, texCoords));

    float shadow = 0.0;
    if (enableDirectionalLightShadowMapping) {
        shadow = ShadowCalculationDir(fragPos, dirLightMatrix, normal, lightDir);
    }

    if (debugShadowMapping) {
        return mix(vec3(1.0, 0.0, 0.0), vec3(0.0, 0.0, 1.0), shadow * shadowIntensity);
    }

    return (ambient + (1.0 - shadow * shadowIntensity) * (diffuse + specular));
}

// Compatibilidad con el forward pass (GLSL/Render.fs), que no tiene por-objeto un canal de
// intensidad especular -- se comporta exactamente igual que antes (specIntensity=1.0).
vec3 CalcDirLight(DirLight light, vec3 normal, vec3 viewDir, vec3 fragPos, vec2 texCoords)
{
    return CalcDirLight(light, normal, viewDir, fragPos, texCoords, 1.0);
}

vec3 CalcPointLight(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec2 texCoords, float specIntensity)
{
    vec3 lightDir = normalize(light.position.xyz - fragPos);
    float diff = max(dot(normal, lightDir), 0.0);
    vec3 reflectDir = reflect(-lightDir, normal);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), material.shininess);

    float distance = length(light.position.xyz - fragPos);
    float attenuation = 1.0 / (light.constant + light.linear * distance +
    light.quadratic * (distance * distance));

    vec3 ambient = light.ambient.xyz * vec3(texture(material.diffuse, texCoords));
    vec3 diffuse = light.diffuse.xyz * diff * specIntensity * vec3(texture(material.diffuse, texCoords));
    vec3 specular = light.specular.xyz * spec * specIntensity * vec3(texture(material.specular, texCoords));

    ambient *= attenuation;
    diffuse *= attenuation;
    specular *= attenuation;

    return (ambient + diffuse + specular);
}

vec3 CalcPointLight(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec2 texCoords)
{
    return CalcPointLight(light, normal, fragPos, viewDir, texCoords, 1.0);
}

vec3 CalcSpotLight(SpotLight light, vec3 normal, vec3 fragPos, vec3 viewDir,
int lightIndex, vec2 texCoords, float specIntensity)
{
    vec3 lightDir = normalize(light.position.xyz - fragPos);

    // Fuera del cono el foco no aporta nada (ambient, diffuse y specular se multiplican por intensity = 0): salir antes de
    // las lecturas de textura y del PCF de sombras, que son lo caro. Mismo resultado que antes.
    float theta = dot(lightDir, normalize(-light.direction.xyz));
    float epsilon = light.cutOff - light.outerCutOff;
    float intensity = clamp((theta - light.outerCutOff) / epsilon, 0.0, 1.0);
    if (intensity <= 0.0 && !debugShadowMapping) {
        return vec3(0.0);
    }

    float diff = max(dot(normal, lightDir), 0.0);
    vec3 reflectDir = reflect(-lightDir, normal);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), material.shininess);

    float distance = length(light.position.xyz - fragPos);
    float attenuation = 1.0 / (light.constant + light.linear * distance +
    light.quadratic * (distance * distance));

    vec3 ambient = light.ambient.xyz * vec3(texture(material.diffuse, texCoords));
    vec3 diffuse = light.diffuse.xyz * diff * specIntensity * vec3(texture(material.diffuse, texCoords));
    vec3 specular = light.specular.xyz * spec * specIntensity * vec3(texture(material.specular, texCoords));

    ambient *= attenuation * intensity;
    diffuse *= attenuation * intensity;
    specular *= attenuation * intensity;

    float shadow = ShadowCalculationSpot(fragPos, lightIndex, normal, lightDir);

    if (debugShadowMapping) {
        return mix(vec3(1.0, 0.0, 0.0), vec3(0.0, 0.0, 1.0), shadow * shadowIntensity);
    }

    return (ambient + (1.0 - shadow * shadowIntensity) * (diffuse + specular));
}

vec3 CalcSpotLight(SpotLight light, vec3 normal, vec3 fragPos, vec3 viewDir,
int lightIndex, vec2 texCoords)
{
    return CalcSpotLight(light, normal, fragPos, viewDir, lightIndex, texCoords, 1.0);
}