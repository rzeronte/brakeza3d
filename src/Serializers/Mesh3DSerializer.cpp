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
// Created by Eduardo on 23/11/2025.
//

#include "../../include/Serializers/Mesh3DSerializer.h"
#include "../../include/Components/Components.h"
#include "../../include/OpenGL/Code/ShaderOGLCustomCodeMesh3D.h"
#include "../../include/OpenGL/Code/ShaderBaseCustomOGLCode.h"
#include "../../include/OpenGL/Nodes/ShaderNodesMesh3D.h"
#include "../../include/GUI/ShaderNodeEditorManager.h"
#include "../../include/Brakeza.h"
#include "../../include/GUI/Windows/ShadersGUI.h"
#include "../../include/Threads/ThreadJobLoadMesh3D.h"
#include "../../include/Render/JSONSerializerRegistry.h"
#include "../../include/Serializers/Object3DSerializer.h"

cJSON* Mesh3DSerializer::JsonByObject(Object3D *o)
{
    LOG_MESSAGE("[Mesh3DSerializer] JsonByObject: %d",  o->getTypeObject());

    auto *mesh = dynamic_cast<Mesh3D*>(o);

    auto root = Object3DSerializer().JsonByObject(o);

    cJSON_AddStringToObject(root, "model", mesh->sourceFile.c_str());
    cJSON_AddBoolToObject(root, "enableLights", mesh->isEnableLights());
    cJSON_AddBoolToObject(root, "renderDefaultPipeline", mesh->isRenderPipelineDefault());
    cJSON_AddBoolToObject(root, "frustumCullSubmeshes", mesh->isFrustumCullSubmeshes());
    if (mesh->getGeometryLODMode() != GeometryLODMode::Auto) cJSON_AddNumberToObject(root, "geoLodMode", static_cast<int>(mesh->getGeometryLODMode()));   // opcional: solo si no es el de por defecto
    if (!mesh->getInstancesFile().empty()) {   // opcional: solo los Mesh3D con lista de instancias (MeshInstances)
        cJSON_AddStringToObject(root, "instancesFile", mesh->getInstancesFile().c_str());
        cJSON_AddNumberToObject(root, "instanceMaxDistance", mesh->getInstanceMaxDistance());
    }
    cJSON_AddBoolToObject(root, "emissionEnabled", mesh->isEmissionEnabled());
    cJSON_AddBoolToObject(root, "mipmaps", mesh->isMipmaps());
    cJSON_AddNumberToObject(root, "emissionIntensity", std::min(mesh->getEmissionIntensity(), 1.0f));   // >1 = destello transitorio, no se guarda
    if (mesh->getSurfaceMask() > 0.0f) cJSON_AddNumberToObject(root, "surfaceMask", mesh->getSurfaceMask());   // opcional: ausente = 0 (sin etiqueta)
    if (mesh->hasEmissiveMaterials()) {
        cJSON *mats = cJSON_CreateArray();
        for (int idx : mesh->getEmissiveMaterials()) cJSON_AddItemToArray(mats, cJSON_CreateNumber(idx));
        cJSON_AddItemToObject(root, "emissiveMaterials", mats);
    }

    // Shaders
    cJSON *effectsArrayJSON = cJSON_CreateArray();
    for (auto &s : mesh->customShaders) {
        cJSON_AddItemToArray(effectsArrayJSON, s->getTypesJSON());
    }
    cJSON_AddItemToObject(root, "shaders", effectsArrayJSON);

    // grid
    if (mesh->grid != nullptr) {
        cJSON_AddItemToObject(root, "grid", mesh->grid->getJSON());
    }

    // octree
    if (mesh->octree != nullptr) {
        cJSON_AddItemToObject(root, "octree", mesh->octree->getJSON());
    }

    return root;
}

void Mesh3DSerializer::ApplyJsonToObject(cJSON *json, Object3D *o)
{
    std::lock_guard<std::mutex> lock(mtx);
    LOG_MESSAGE("[Mesh3DSerializer] ApplyJsonToObject %d", o->getTypeObject());

    auto mesh = dynamic_cast<Mesh3D*>(o);

    Object3DSerializer().ApplyJsonToObject(json, o);
    mesh->setEnableLights(cJSON_GetObjectItemCaseSensitive(json, "enableLights")->valueint);
    auto *renderDefaultItem = cJSON_GetObjectItemCaseSensitive(json, "renderDefaultPipeline");
    if (renderDefaultItem) mesh->setRenderPipelineDefault(renderDefaultItem->valueint);
    auto *frustumCullItem = cJSON_GetObjectItemCaseSensitive(json, "frustumCullSubmeshes");
    if (frustumCullItem) mesh->setFrustumCullSubmeshes(frustumCullItem->valueint);
    if (auto *glod = cJSON_GetObjectItemCaseSensitive(json, "geoLodMode"); cJSON_IsNumber(glod))
        mesh->setGeometryLODMode(glod->valueint == static_cast<int>(GeometryLODMode::Off) ? GeometryLODMode::Off : GeometryLODMode::Auto);
    // Opcionales: solo los Mesh3D con lista de instancias. La distancia va ANTES del fichero (no hace falta, pero asi no se
    // recalcula la caja de culling con un valor a medias)
    auto *instMaxDistItem = cJSON_GetObjectItemCaseSensitive(json, "instanceMaxDistance");
    if (cJSON_IsNumber(instMaxDistItem)) mesh->setInstanceMaxDistance((float) instMaxDistItem->valuedouble);
    auto *instFileItem = cJSON_GetObjectItemCaseSensitive(json, "instancesFile");
    if (cJSON_IsString(instFileItem) && instFileItem->valuestring != nullptr) mesh->setInstancesFile(instFileItem->valuestring);
    auto *mipmapsItem = cJSON_GetObjectItemCaseSensitive(json, "mipmaps");      // opcional: escenas antiguas = false
    if (mipmapsItem) mesh->setMipmaps(cJSON_IsTrue(mipmapsItem));
    // Opcionales: escenas anteriores a la emisión no los tienen -> se quedan los defaults (false / 1.0)
    auto *emissionEnabledItem = cJSON_GetObjectItemCaseSensitive(json, "emissionEnabled");
    if (emissionEnabledItem) mesh->setEmissionEnabled(cJSON_IsTrue(emissionEnabledItem));
    auto *emissionIntensityItem = cJSON_GetObjectItemCaseSensitive(json, "emissionIntensity");
    if (emissionIntensityItem) mesh->setEmissionIntensity((float) emissionIntensityItem->valuedouble);
    auto *surfaceMaskItem = cJSON_GetObjectItemCaseSensitive(json, "surfaceMask");   // opcional: escenas anteriores = 0
    if (surfaceMaskItem) mesh->setSurfaceMask((float) surfaceMaskItem->valuedouble);
    auto *emissiveMatsItem = cJSON_GetObjectItemCaseSensitive(json, "emissiveMaterials");   // opcional: ausente = todo el mesh
    if (cJSON_IsArray(emissiveMatsItem)) {
        cJSON *it = nullptr;
        cJSON_ArrayForEach(it, emissiveMatsItem) mesh->setMaterialEmissive((int) it->valuedouble, true);
    }
}

Object3D* Mesh3DSerializer::ObjectByJson(cJSON *json)
{
    LOG_MESSAGE("[Mesh3DSerializer] ObjectByJson");

    auto o = new Mesh3D();
    ApplyJsonToObject(json, o);

    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3D>(o, json));

    return o;
}

void Mesh3DSerializer::MenuLoad(const std::string& model)
{
    auto *o = new Mesh3D(model);
    o->setName(Brakeza::UniqueObjectLabel("Mesh3D"));
    o->setPosition(Components::get()->Camera()->getCamera()->getPosition());

    auto json = Mesh3DSerializer::JsonByObject(o);
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobLoadMesh3D>(o, json));
}

void Mesh3DSerializer::ApplyGeometryFromFile(Mesh3D *m, cJSON* json)
{
    m->AssimpLoadGeometryFromFile(ExtractFileModelPath(json));
}

void Mesh3DSerializer::ApplyCollider(Mesh3D *m, cJSON* json)
{
    if (cJSON_GetObjectItemCaseSensitive(json, "isCollisionsEnabled") != nullptr) {
        bool collisionsEnabled = cJSON_GetObjectItemCaseSensitive(json, "isCollisionsEnabled")->valueint;
        cJSON *colliderJSON = cJSON_GetObjectItemCaseSensitive(json, "collider");

        if (collisionsEnabled) {
            m->setCollisionsEnabled(true);
            int mode = cJSON_GetObjectItemCaseSensitive(colliderJSON, "mode")->valueint;
            int shape = cJSON_GetObjectItemCaseSensitive(colliderJSON, "shape")->valueint;

            if (cJSON_GetObjectItemCaseSensitive(colliderJSON, "colliderStatic") != nullptr) {
                m->setColliderStatic(cJSON_GetObjectItemCaseSensitive(colliderJSON, "colliderStatic")->valueint);
            }
            if (cJSON_GetObjectItemCaseSensitive(colliderJSON, "collisionGroup") != nullptr) {
                m->collisionGroup = cJSON_GetObjectItemCaseSensitive(colliderJSON, "collisionGroup")->valueint;
            }
            if (cJSON_GetObjectItemCaseSensitive(colliderJSON, "collisionMask") != nullptr) {
                m->collisionMask = cJSON_GetObjectItemCaseSensitive(colliderJSON, "collisionMask")->valueint;
            }

            switch (mode) {
                case GHOST:
                    if (shape == SIMPLE_SHAPE) {
                        m->SetupGhostCollider(SIMPLE_SHAPE);
                    }
                    if (shape == CAPSULE_SHAPE) {
                        m->SetupGhostCollider(CAPSULE_SHAPE);
                    }

                    if (shape == TRIANGLE_MESH_SHAPE) {
                        m->SetupGhostCollider(TRIANGLE_MESH_SHAPE);
                    }
                    break;
                case BODY:
                    if (shape == SIMPLE_SHAPE) {
                        m->SetupRigidBodyCollider(SIMPLE_SHAPE);
                    }
                    if (shape == CAPSULE_SHAPE) {
                        m->SetupRigidBodyCollider(CAPSULE_SHAPE);
                    }
                    if (shape == TRIANGLE_MESH_SHAPE) {
                        m->SetupRigidBodyCollider(TRIANGLE_MESH_SHAPE);
                    }
                    break;
                case KINEMATIC:
                    m->setupKinematicCollider();
                    break;
                default: {
                    LOG_ERROR("[Mesh3D] Unknown collision mode: %d", mode);
                }
            }
        }
    }
}

void Mesh3DSerializer::ApplyShadersFileRead(Mesh3D *mesh, cJSON* json)
{
    if (cJSON_GetObjectItemCaseSensitive(json, "shaders") != nullptr) {
        cJSON *currentShaderJSON;
        cJSON_ArrayForEach(currentShaderJSON, cJSON_GetObjectItemCaseSensitive(json, "shaders")) {
            auto typesFile = cJSON_GetObjectItemCaseSensitive(currentShaderJSON, "typesFile")->valuestring;
            auto metaInfo = ShadersGUI::ExtractShaderCustomCodeMetainfo(typesFile);

            ShaderBaseCustom* shader = nullptr;

            if (ShaderBaseCustom::getShaderTypeFromString(metaInfo.type) == SHADER_OBJECT) {
                auto s = new ShaderOGLCustomCodeMesh3D(mesh, metaInfo.name, metaInfo.typesFile, metaInfo.vsFile, metaInfo.fsFile);
                s->PrepareBackground();
                shader = s;
            } else if (ShaderBaseCustom::getShaderTypeFromString(metaInfo.type) == SHADER_NODE_OBJECT) {
                // Este código corre en el hilo de carga: el gestor de nodos (OpenGL + editor de ImGui) lo
                // crea y carga el propio shader en PrepareMainThread(), ya en el hilo principal
                shader = new ShaderNodesMesh3D(metaInfo.name, metaInfo.typesFile, SHADER_NODE_OBJECT, nullptr, mesh);
            } else {
                LOG_ERROR("[Mesh3D] Unsupported shader type for Mesh3D: %s", metaInfo.type.c_str());
                continue;
            }

            if (shader != nullptr) {
                auto typesArray = cJSON_GetObjectItemCaseSensitive(currentShaderJSON, "types");
                if (typesArray) {
                    if (auto* codeShader = dynamic_cast<ShaderBaseCustomOGLCode*>(shader)) {
                        codeShader->overrideDataTypesFromJSON(typesArray);
                    }
                }
                mesh->AddCustomShader(shader);
            } else {
                LOG_ERROR("[Mesh3D] Cannot load shader %s...", typesFile);
            }
        }
    }
}

void Mesh3DSerializer::ApplyShadersBackground(Mesh3D *m)
{
    for (auto &s : m->getCustomShaders()) {
        s->PrepareBackground();
    }
}

void Mesh3DSerializer::ApplyCustomShadersMainThread(Mesh3D *m)
{
    for (auto &s : m->getCustomShaders()) {
        s->PrepareMainThread();
    }
}

const char* Mesh3DSerializer::ExtractFileModelPath(cJSON *json)
{
    return cJSON_GetObjectItemCaseSensitive(json, "model")->valuestring;
}

Mesh3D* Mesh3DSerializer::CloneMesh3D(Mesh3D* src)
{
    auto* json = Mesh3DSerializer().JsonByObject(src);

    auto* dst = new Mesh3D(src->sourceFile);
    dst->setName(Brakeza::UniqueObjectLabel(src->getName().c_str()));

    Vertex3D p = src->getPosition();
    dst->setPosition(Vertex3D(p.x + 1.0f, p.y, p.z + 1.0f));
    dst->setScaleV(src->getScaleV());
    dst->setRotation(src->getRotation());
    dst->setEnabled(src->isEnabled());
    dst->setAlpha(src->getAlpha());
    dst->getRenderSettings() = src->getRenderSettings();
    dst->setEnableLights(src->isEnableLights());
    dst->setRenderPipelineDefault(src->isRenderPipelineDefault());
    dst->setFrustumCullSubmeshes(src->isFrustumCullSubmeshes());
    dst->setInstanceMaxDistance(src->getInstanceMaxDistance());
    if (!src->getInstancesFile().empty()) dst->setInstancesFile(src->getInstancesFile());
    dst->setEmissionEnabled(src->isEmissionEnabled());
    dst->setEmissionIntensity(std::min(src->getEmissionIntensity(), 1.0f));
    for (int idx : src->getEmissiveMaterials()) dst->setMaterialEmissive(idx, true);

    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(
        std::make_shared<ThreadJobLoadMesh3D>(dst, json));
    cJSON_Delete(json);

    return dst;
}
