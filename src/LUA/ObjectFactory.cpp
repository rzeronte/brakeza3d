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
// Created by Eduardo on 20/12/2025.
//

#include "../../include/LUA/ObjectFactory.h"
#include "../../include/Misc/AssetPaths.h"

#include "../../include/3D/Projectile.h"
#include "../../include/2D/Image2D.h"
#include "../../include/2D/Image2DAnimation.h"
#include "../../include/3D/Image3D.h"
#include "../../include/3D/Image3DAnimation.h"
#include "../../include/3D/Image3DAnimation360.h"
#include "../../include/3D/LightSpot.h"
#include "../../include/3D/Mesh3DAnimation.h"
#include "../../include/3D/ParticleEmitter.h"
#include "../../include/Components/Components.h"
#include "../../include/GUI/Windows/ScriptLuaGUI.h"
#include "../../include/Render/JSONSerializerRegistry.h"
#include "../../include/Render/TextWriter.h"
#include "../../include/Threads/ThreadJobLoadImage2D.h"
#include "../../include/Threads/ThreadJobLoadImage2DAnimation.h"
#include "../../include/Threads/ThreadJobLoadImage3D.h"
#include "../../include/Threads/ThreadJobRegisterImage3DAnimation.h"
#include "../../include/Threads/ThreadJobLoadImage3DAnimation360.h"
#include "../../include/Threads/ThreadJobLoadLightPoint.h"
#include "../../include/Threads/ThreadJobLoadLightSpot.h"
#include "../../include/Threads/ThreadJobLoadMesh3D.h"
#include "../../include/Threads/ThreadJobLoadMesh3DAnimation.h"
#include "../../include/Threads/ThreadJobLoadObject.h"
#include "../../include/Threads/ThreadJobLoadParticleEmitter.h"
#include "../../include/Threads/ThreadJobLoadSwarm.h"
#include "../../include/3D/Sound3D.h"
#include "../../include/Serializers/Sound3DSerializer.h"
#include "../../include/Threads/ThreadJobLoadSound3D.h"

Object3D* ObjectFactory::CreateObject3D(const Vertex3D &position)
{
    auto o = new Object3D();
    o->setPosition(position);

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadObject>(json));

    return o;
}

Image2D* ObjectFactory::CreateImage2D(const std::string &file, int x, int y, float w, float h)
{
    auto *o = new Image2D(file, w, h);
    o->setScreenPosition(x, y);
    o->setName(Brakeza::UniqueObjectLabel("Image2D"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadImage2D>(o, json));

    return o;
}

Image2DAnimation* ObjectFactory::CreateImage2DAnimation(const std::string &file, int x, int y, int sw, int sh, int frames, int fps)
{
    auto *o = new Image2DAnimation(
        x,
        y,
        false,
        new TextureAnimated(file,sw,sh, frames,fps)
    );

    o->setName(Brakeza::UniqueObjectLabel("Image2DAnimation"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadImage2DAnimation>(o, json));

    return o;
}

Image3D* ObjectFactory::CreateImage3D(const std::string &file, const Vertex3D &position, float width, float height)
{
    auto *o = new Image3D(position, width, height, file);
    o->setName(Brakeza::UniqueObjectLabel("Image3D"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadImage3D>(o, json));

    return o;
}

Image3DAnimation* ObjectFactory::CreateImage3DAnimation(const std::string &file, const Vertex3D &position, float width, float height, float sw, float sh, int frames, int fps)
{
    auto *o = new Image3DAnimation(position, width, height);
    o->setName(Brakeza::UniqueObjectLabel("Image3DAnimation"));

    // Reutiliza el sprite sheet ya cargado/recortado en TextureAnimatedCache (misma
    // clave sprite+sw+sh+frames+fps) en vez de recargarlo de disco por instancia — ver
    // WeaponFX.lua, que crea decenas de estas por combate. AddObject3D se difiere igual
    // que en los demás factories, para no mutar la lista de objetos mid-frame.
    o->CreateAnimationFromCache(file, (int) sw, (int) sh, frames, fps);
    o->setAnimation(0);
    o->UpdateBillboardSize();

    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobRegisterImage3DAnimation>(o));

    return o;
}

Image3DAnimation360* ObjectFactory::CreateImage3DAnimation360(const std::string &file, const Vertex3D &position, float w, float h)
{
    auto o = new Image3DAnimation360(position, w, h);
    o->setName(Brakeza::UniqueObjectLabel("Image3DAnimation360"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadImage3DAnimation360>(o, json));

    return o;
}

Mesh3D* ObjectFactory::CreateMesh3D(const std::string &file, const Vertex3D &position, bool mipmaps)
{
    auto *o = new Mesh3D(file);
    o->setName(Brakeza::UniqueObjectLabel("Mesh3D"));
    o->setPosition(position);
    o->setMipmaps(mipmaps);     // antes de serializar: el job lee "mipmaps" del JSON; un setMipmaps posterior desde Lua lo pisaria

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3D>(o, json));

    return o;
}

Mesh3DAnimation* ObjectFactory::CreateMesh3DAnimation(const std::string &file, const Vertex3D &position)
{
    auto *o = new Mesh3DAnimation();
    o->setSourceFile(file);
    o->setName(Brakeza::UniqueObjectLabel("Mesh3DAnimation"));
    o->setPosition(position);
    o->setMipmaps(true);        // unidades, civiles, jinetes...: personajes animados siempre con mipmaps (quita el granulado a distancia)

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3DAnimation>(o, json));

    return o;
}

LightPoint* ObjectFactory::CreateLightPoint(const Vertex3D &position, const Color &ambient, const Color &diffuse, const Color &specular)
{
    auto o = new LightPoint(
        glm::vec4(ambient.toGLM(), 0),
        glm::vec4(diffuse.toGLM(), 0),
        glm::vec4(specular.toGLM(), 0),
        1.0f,
        0.09f,
        0.032f
    );
    o->setName(Brakeza::UniqueObjectLabel("LightPoint"));
    o->setPosition(position);

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadLightPoint>(o, json));

    return o;
}

LightSpot* ObjectFactory::CreateLightSpot(const Vertex3D &position, const Color &ambient, const Color &diffuse, const Color &specular)
{
    auto o = new LightSpot(
    glm::vec4(ambient.toGLM(), 0),
    glm::vec4(diffuse.toGLM(), 0),
    glm::vec4(specular.toGLM(), 0),
        1.0f,
        0.09f,
        0.032f,
        0.9763,
        0.9659
    );

    o->setName(Brakeza::UniqueObjectLabel("LightSpot"));
    o->setPosition(position);

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadLightSpot>(o, json));

    return o;
}

Swarm* ObjectFactory::CreateSwarm(const Vertex3D &position, const Vertex3D &size)
{
    auto *o = new Swarm(position, size);
    o->setName(Brakeza::UniqueObjectLabel("Swarm"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadSwarm>(o, json));

    return o;
}

ParticleEmitter* ObjectFactory::CreateParticleEmitter(const Vertex3D &position, const Color &from, const Color &to)
{
    auto *o = new ParticleEmitter(
            DEFAULT,
            nullptr,
            position,
            9999,
            from,
            to,
            ParticlesContext(
            0.0f,
            50.0f,   // partículas/s
            1.5f,
            25.0f,
            1,
            10,
            125.0f,
            255.0f,
            1,
            1,
            0.99f
        ),
        nullptr
    );

    o->setName(Brakeza::UniqueObjectLabel("ParticleEmitter"));

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadParticleEmitter>(o, json));

    return o;
}

TextWriter* ObjectFactory::CreateTextWriter(const std::string& fontFile)
{
    if (!Tools::FileExists(fontFile.c_str())) {
        LOG_MESSAGE("[TextWriter] Cannot open font file: %s", fontFile.c_str());

        return nullptr;
    }

    return new TextWriter(
        Components::get()->Window()->getRenderer(),
        TTF_OpenFont(AssetPaths::Resolve(fontFile).c_str(), 35)
    );
}

Projectile* ObjectFactory::CreateProjectile(const std::string &file, const Vertex3D &position)
{
    auto *o = new Projectile(Vertex3D(0, 0, 0));
    o->setSourceFile(file);
    o->setName(Brakeza::UniqueObjectLabel("Projectile"));
    o->setPosition(position);
    o->setCollisionsEnabled(false);

    auto json = JSONSerializerRegistry::instance().serialize(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3D>(o, json));

    return o;
}

Sound3D* ObjectFactory::CreateSound3D(const std::string& file, const Vertex3D& position, float innerRadius, float outerRadius, int baseVolume)
{
    auto* o = new Sound3D();
    o->setName(Brakeza::UniqueObjectLabel("Sound3D"));
    o->setPosition(position);
    o->sourceFile   = file;
    o->innerRadius  = innerRadius;
    o->outerRadius  = outerRadius;
    o->baseVolume   = baseVolume;

    auto* json = Sound3DSerializer().JsonByObject(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadSound3D>(o, json));

    return o;
}

ScriptLUA * ObjectFactory::CreateScriptLUA(const std::string &pathFile)
{
    if (!Tools::FileExists(pathFile.c_str())) {
        LOG_ERROR("[ObjectFactory] Script JSON not found: %s", pathFile.c_str());
        return nullptr;
    }

    auto meta = ScriptLuaGUI::ExtractScriptMetainfo(pathFile);
    if (meta.name.empty() || meta.codeFile.empty()) {
        LOG_ERROR("[ObjectFactory] Invalid script meta in: %s", pathFile.c_str());
        return nullptr;
    }

    return new ScriptLUA(meta.name, meta.codeFile, meta.typesFile);
}
