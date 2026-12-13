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
// Created by Eduardo on 24/11/2025.
//

#include "../include/Serializers/Mesh3DAnimationSerializer.h"
#include "../../include/Brakeza.h"
#include "../../include/3D/Mesh3D.h"
#include "../../include/3D/Mesh3DAnimation.h"
#include "../../include/Components/Components.h"
#include "../../include/Misc/ToolsJSON.h"
#include "../../include/Threads/ThreadJobLoadMesh3DAnimation.h"
#include "../../include/Render/JSONSerializerRegistry.h"
#include "../../include/Serializers/Mesh3DSerializer.h"

cJSON* Mesh3DAnimationSerializer::JsonByObject(Object3D *o)
{
    LOG_MESSAGE("[Mesh3DAnimationSerializer] JsonByObject: %d", (int) o->getTypeObject());

    auto *mesh = dynamic_cast<Mesh3DAnimation*>(o);

    auto root = Mesh3DSerializer().JsonByObject(o);

    cJSON_AddNumberToObject(root, "animationSpeed", mesh->animation_speed);
    cJSON_AddBoolToObject(root, "boneColliderEnabled", mesh->boneColliderEnabled);
    cJSON_AddNumberToObject(root, "indexCurrentAnimation", mesh->indexCurrentAnimation);
    if (mesh->animLodMode != AnimLODMode::Auto) cJSON_AddNumberToObject(root, "animLodMode", static_cast<int>(mesh->animLodMode));   // opcional: solo si no es el de por defecto
    if (mesh->getGeometryLODMode() != GeometryLODMode::Auto) cJSON_AddNumberToObject(root, "geoLodMode", static_cast<int>(mesh->getGeometryLODMode()));

    cJSON *bonesCollidersJSON = cJSON_CreateArray();
    for (const auto& b : mesh->boneMappingColliders) {
        cJSON *bonesColliderJSON = cJSON_CreateObject();

        cJSON_AddStringToObject(bonesColliderJSON, "nameMapping", b.nameMapping.c_str());

        cJSON *bonesInfoJSON = cJSON_CreateArray();
        for (const auto& boneInfoCollider : b.boneColliderInfo) {
            if (!boneInfoCollider.enabled) continue;

            cJSON *boneInfoColliderJSON = cJSON_CreateObject();

            cJSON_AddStringToObject(boneInfoColliderJSON, "name", boneInfoCollider.name.c_str());
            cJSON_AddNumberToObject(boneInfoColliderJSON, "boneId", boneInfoCollider.boneId);
            cJSON_AddBoolToObject(boneInfoColliderJSON, "enabled", boneInfoCollider.enabled);
            cJSON_AddNumberToObject(boneInfoColliderJSON, "shape", boneInfoCollider.shape);


            cJSON_AddItemToObject(boneInfoColliderJSON, "position", ToolsJSON::Vertex3DToJSON(boneInfoCollider.position));
            cJSON_AddItemToObject(boneInfoColliderJSON, "size", ToolsJSON::Vertex3DToJSON(boneInfoCollider.size));

            cJSON_AddItemToArray(bonesInfoJSON, boneInfoColliderJSON);
        }
        cJSON_AddItemToObject(bonesColliderJSON, "bonesInfoColliders", bonesInfoJSON);
        cJSON_AddItemToArray(bonesCollidersJSON, bonesColliderJSON);
    }
    cJSON_AddItemToObject(root, "bonesColliders", bonesCollidersJSON);

    return root;
}

void Mesh3DAnimationSerializer::ApplyJsonToObject(cJSON *json, Object3D *o)
{
    LOG_MESSAGE("[Mesh3DAnimationSerializer] ApplyJsonToObject %d", o->getTypeObject());

    auto mesh = dynamic_cast<Mesh3DAnimation*>(o);

    Mesh3DSerializer().ApplyJsonToObject(json, o);

    // speed
    mesh->setAnimationSpeed((float) cJSON_GetObjectItemCaseSensitive(json, "animationSpeed")->valuedouble);
    mesh->setIndexCurrentAnimation(cJSON_GetObjectItemCaseSensitive(json, "indexCurrentAnimation")->valueint);
    if (auto *glod = cJSON_GetObjectItemCaseSensitive(json, "geoLodMode"); cJSON_IsNumber(glod))
        mesh->setGeometryLODMode(glod->valueint == static_cast<int>(GeometryLODMode::Off) ? GeometryLODMode::Off : GeometryLODMode::Auto);
    if (auto *lod = cJSON_GetObjectItemCaseSensitive(json, "animLodMode"); cJSON_IsNumber(lod)) {
        mesh->setAnimLODMode(lod->valueint == static_cast<int>(AnimLODMode::Off) ? AnimLODMode::Off : AnimLODMode::Auto);
    }

    ApplyBonesColliders(mesh, json);
}

Object3D* Mesh3DAnimationSerializer::ObjectByJson(cJSON *json)
{
    LOG_MESSAGE("[Mesh3DAnimationSerializer] ObjectByJson");

    auto o = new Mesh3DAnimation();
    ApplyJsonToObject(json, o);

    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3DAnimation>(o, json));

    return o;
}

void Mesh3DAnimationSerializer::MenuLoad(const std::string& file)
{
    auto *o = new Mesh3DAnimation();
    o->setSourceFile(file);
    o->setName(Brakeza::UniqueObjectLabel("Mesh3DAnimation"));
    o->setPosition(Components::get()->Camera()->getCamera()->getPosition());

    auto json = Mesh3DAnimationSerializer::JsonByObject(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3DAnimation>(o, json));
}

void Mesh3DAnimationSerializer::ApplyBonesColliders(Mesh3DAnimation* mesh, cJSON *json)
{
    cJSON *currentMapCollider;
    cJSON_ArrayForEach(currentMapCollider, cJSON_GetObjectItemCaseSensitive(json, "bonesColliders")) {
        std::string nameMapping = cJSON_GetObjectItemCaseSensitive(currentMapCollider, "nameMapping")->valuestring;
        mesh->createBonesMappingColliders(nameMapping);

        cJSON *currentBoneInfoCollider;
        cJSON_ArrayForEach(currentBoneInfoCollider, cJSON_GetObjectItemCaseSensitive(currentMapCollider, "bonesInfoColliders")) {
            std::string boneName = cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "name")->valuestring;
            unsigned int boneId = cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "boneId")->valueint;
            unsigned int shape = cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "shape")->valueint;
            bool enabled = static_cast<bool>(cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "enabled")->valueint);

            //auto position = ToolsJSON::parseVertex3DJSON(cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "position"));
            //auto size = ToolsJSON::parseVertex3DJSON(cJSON_GetObjectItemCaseSensitive(currentBoneInfoCollider, "size"));

            mesh->SetMappingBoneColliderInfo(nameMapping, boneId, enabled, static_cast<BoneCollisionShape>(shape));
        }
    }
    }

void Mesh3DAnimationSerializer::ApplyGeometryAnimationFromFile(Mesh3DAnimation *m, cJSON *json)
{
    m->AssimpLoadAnimation(ExtractFileModelPath(json));
}

const char* Mesh3DAnimationSerializer::ExtractFileModelPath(cJSON *json)
{
    return cJSON_GetObjectItemCaseSensitive(json, "model")->valuestring;
}
