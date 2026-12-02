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
// Created by Eduardo on 15/12/2025.
//

#ifndef BRAKEZA3D_OBJECTFACTORY_H
#define BRAKEZA3D_OBJECTFACTORY_H

#include "../2D/Image2D.h"
#include "../2D/Image2DAnimation.h"
#include "../3D/Image3D.h"
#include "../3D/Image3DAnimation.h"
#include "../3D/Image3DAnimation360.h"
#include "../3D/LightSpot.h"
#include "../3D/Sound3D.h"
#include "../3D/Mesh3D.h"
#include "../3D/Mesh3DAnimation.h"
#include "../3D/ParticleEmitter.h"
#include "../3D/Swarm.h"
#include "../3D/Projectile.h"
#include "../Render/TextWriter.h"

class ObjectFactory {

    public:
    static Object3D* CreateObject3D(const Vertex3D &position);
    static Image2D* CreateImage2D(const std::string &file, int x, int y, float w, float h);
    static Image2DAnimation* CreateImage2DAnimation(const std::string &file, int x, int y, int sw, int sh, int frames, int fps);
    static Image3D* CreateImage3D(const std::string &file, const Vertex3D &position, float width, float height);
    static Image3DAnimation* CreateImage3DAnimation(const std::string &file, const Vertex3D &position, float width, float height, float sw, float sh, int frames, int fps);
    static Image3DAnimation360* CreateImage3DAnimation360(const std::string &file, const Vertex3D &position, float w, float h);
    static Mesh3D* CreateMesh3D(const std::string &file, const Vertex3D &position, bool mipmaps = false);   // mipmaps: ver Mesh3D::setMipmaps (hay que fijarlo AQUI: el job de carga relee el flag del JSON)
    static Mesh3DAnimation* CreateMesh3DAnimation(const std::string &file, const Vertex3D &position);
    static LightPoint* CreateLightPoint(const Vertex3D &position, const Color &ambient, const Color &diffuse, const Color &specular);
    static LightSpot* CreateLightSpot(const Vertex3D &position, const Color &ambient, const Color &diffuse, const Color &specular);
    static Swarm* CreateSwarm(const Vertex3D &position, const Vertex3D &size);
    static ParticleEmitter* CreateParticleEmitter(const Vertex3D &position, const Color &from, const Color &to);
    static Projectile* CreateProjectile(const std::string &file, const Vertex3D &position);
    static TextWriter* CreateTextWriter(const std::string& fontFile);
    static ScriptLUA* CreateScriptLUA(const std::string& pathFile);
    static Sound3D*   CreateSound3D(const std::string& file, const Vertex3D& position, float innerRadius, float outerRadius, int baseVolume);

};

#endif //BRAKEZA3D_OBJECTFACTORY_H
