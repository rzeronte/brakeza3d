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

// Escribe la etiqueta del objeto (0..1) en la textura R8 de GBuffer.surfaceMask (draw buffer 0 = COLOR_ATTACHMENT4 durante este pase).
out vec4 FragColor;

uniform float surfaceMask;

void main()
{
    FragColor = vec4(surfaceMask, 0.0, 0.0, 1.0);
}
