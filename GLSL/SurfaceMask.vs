/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#version 330 core

// Pase de etiqueta de superficie (Mesh3D::surfaceMask). Se dibuja DESPUES del G-Buffer, en el mismo FBO y comparando contra su
// profundidad con GL_LEQUAL: el resultado solo cuenta donde esta malla es lo que se ve (un objeto delante la tapa).
// Para que ese test sea fiable la posicion TIENE que salir identica a la de GBuffer.vs: misma formula, mismo orden de operaciones,
// y gl_Position invariante en ambos.
invariant gl_Position;

layout (location = 0) in vec4 aPos;

uniform mat4 model;
uniform vec3 drawOffset;

layout (std140) uniform CameraBlock {
    mat4 projection;
    mat4 view;
};

void main()
{
    mat4 usedModel = model;
    vec4 worldPos = usedModel * aPos;
    vec3 FragPos = worldPos.xyz + drawOffset;

    gl_Position = projection * view * vec4(FragPos, 1.0);
}
