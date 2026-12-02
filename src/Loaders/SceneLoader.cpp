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
// Created by eduardo on 10/10/23.
//

#include "../../include/Render/UndoManager.h"
#include <filesystem>
#include "../../include/Loaders/SceneLoader.h"
#include "../../include/Config.h"
#include "../../include/GUI/Windows/FileSystemGUI.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/3D/ParticleEmitter.h"
#include "../../include/Misc/ToolsJSON.h"
#include "../../include/Serializers/Image2DAnimationSerializer.h"
#include "../../include/Threads/ThreadJobLoadObject.h"
#include "../../include/Render/JSONSerializerRegistry.h"
#include "../../include/Serializers/LightPointSerializer.h"
#include "../../include/3D/LightPoint.h"
#include "../../include/Loaders/FBXLightLoader.h"
#include "../../include/Serializers/Object3DSerializer.h"
#include "../../include/Serializers/Mesh3DSerializer.h"
#include "../../include/Serializers/Mesh3DAnimationSerializer.h"
#include "../../include/Serializers/LightSpotSerializer.h"
#include "../../include/Serializers/ParticleEmmitterSerializer.h"
#include "../../include/Serializers/Image3DAnimation360Serializer.h"
#include "../../include/Serializers/Image2DSerializer.h"
#include "../../include/Serializers/Image3DSerializer.h"
#include "../../include/Serializers/Image3DAnimationSerializer.h"
#include "../../include/Serializers/SwarmSerializer.h"
#include "../../include/Serializers/Sound3DSerializer.h"
#include "../../include/Threads/ThreadJobCleanWorld.h"
#include "../../include/Threads/ThreadJobClearWorld.h"
#include "../../include/Threads/ThreadJobReadFileScene.h"
#include "../../include/Render/EngineObserver.h"

std::atomic<bool> SceneLoader::isLoading{false};
std::atomic<bool> SceneLoader::isClearing{false};
std::string SceneLoader::currentLightsFile;
bool SceneLoader::hasLightsAttenuation = false;
float SceneLoader::lightsAttenuation[3] = {1.0f, 0.09f, 0.032f};

SceneLoader::SceneLoader()
{
    InitSerializers();
}

void SceneLoader::LoadADSSettings(const cJSON *contentJSON)
{
    auto shaderRender = Components::get()->Render()->getShaders()->shaderOGLRender;

    cJSON *adsJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "ads");
    if (adsJSON == nullptr) return;

    auto direction = ToolsJSON::getVertex3DByJSON(cJSON_GetObjectItemCaseSensitive(adsJSON, "direction"));
    auto ambient   = ToolsJSON::getVertex3DByJSON(cJSON_GetObjectItemCaseSensitive(adsJSON, "ambient"));
    auto diffuse   = ToolsJSON::getVertex3DByJSON(cJSON_GetObjectItemCaseSensitive(adsJSON, "diffuse"));
    auto specular  = ToolsJSON::getVertex3DByJSON(cJSON_GetObjectItemCaseSensitive(adsJSON, "specular"));

    shaderRender->getDirectionalLight().direction = direction.toGLM();
    shaderRender->getDirectionalLight().ambient   = ambient.toGLM();
    shaderRender->getDirectionalLight().diffuse   = diffuse.toGLM();
    shaderRender->getDirectionalLight().specular  = specular.toGLM();
}

void SceneLoader::LoadCameraSettings(const cJSON *contentJSON)
{
    auto camera = Components::get()->Camera()->getCamera();

    cJSON *cameraJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "camera");
    if (cameraJSON == nullptr) return;

    auto cameraPositionJSON = cJSON_GetObjectItemCaseSensitive(cameraJSON, "position");
    auto cameraRotationJSON = cJSON_GetObjectItemCaseSensitive(cameraJSON, "rotation");

    auto cameraPosition = ToolsJSON::getVertex3DByJSON(cameraPositionJSON);
    camera->setPosition(cameraPosition);
    LOG_MESSAGE("[SceneLoader] Camera position set to (%f, %f, %f)", cameraPosition.x, cameraPosition.y, cameraPosition.z);

    auto pitch = static_cast<float>(cJSON_GetObjectItemCaseSensitive(cameraRotationJSON, "x")->valuedouble);
    auto yaw   = static_cast<float>(cJSON_GetObjectItemCaseSensitive(cameraRotationJSON, "y")->valuedouble);
    auto roll  = static_cast<float>(cJSON_GetObjectItemCaseSensitive(cameraRotationJSON, "z")->valuedouble);

    camera->getPitch() = pitch;
    camera->getYaw()   = yaw;
    camera->getRoll()  = roll;
    camera->setRotation(M3::getMatrixRotationForEulerAngles(pitch, yaw, roll));

    LOG_MESSAGE("[SceneLoader] Camera rotation set to (%f, %f, %f)", camera->getPitch(), camera->getYaw(), camera->getRoll());
}

void SceneLoader::LoadSceneSettings(const cJSON *contentJSON)
{
    LoadADSSettings(contentJSON);
    LoadCameraSettings(contentJSON);
}

// Importa currentLightsFile y añade las luces resultantes a la escena, marcándolas para que
// SaveScene las excluya del guardado normal (se regeneran siempre desde el FBX).
static void ImportCurrentLightsFile(Scene *scene)
{
    if (SceneLoader::currentLightsFile.empty()) return;

    auto lights = FBXLightLoader::LoadLightsFromFile(SceneLoader::currentLightsFile);
    for (auto *light : lights) {
        if (auto *lp = dynamic_cast<LightPoint*>(light)) {     // LightSpot hereda de LightPoint
            lp->setImportedFromLightsFile(true);
            if (SceneLoader::hasLightsAttenuation) {
                lp->setConstant(SceneLoader::lightsAttenuation[0]);
                lp->setLinear(SceneLoader::lightsAttenuation[1]);
                lp->setCuadratic(SceneLoader::lightsAttenuation[2]);
            }
        }
        Brakeza::get()->AddObject3D(light, light->getName());
        if (scene != nullptr) {
            light->setBelongToScene(true);
            light->setScene(scene);
            scene->addObject(light);
        }
    }
    LOG_MESSAGE("[SceneLoader] lightsFile: %zu luces cargadas desde '%s'", lights.size(), SceneLoader::currentLightsFile.c_str());
}

void SceneLoader::LoadLightsFileAssociation(const cJSON *contentJSON, Scene *scene)
{
    cJSON *lightsFileJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "lightsFile");
    currentLightsFile = (lightsFileJSON != nullptr && cJSON_IsString(lightsFileJSON) && lightsFileJSON->valuestring != nullptr)
        ? lightsFileJSON->valuestring
        : "";

    // "lightsAttenuation": { "constant", "linear", "quadratic" } (opcional, ver SceneLoader.h)
    hasLightsAttenuation = false;
    cJSON *attJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "lightsAttenuation");
    if (attJSON != nullptr && cJSON_IsObject(attJSON)) {
        const char *keys[3] = {"constant", "linear", "quadratic"};
        const float defaults[3] = {1.0f, 0.09f, 0.032f};
        for (int i = 0; i < 3; i++) {
            cJSON *v = cJSON_GetObjectItemCaseSensitive(attJSON, keys[i]);
            lightsAttenuation[i] = (v != nullptr && cJSON_IsNumber(v)) ? static_cast<float>(v->valuedouble) : defaults[i];
        }
        hasLightsAttenuation = true;
    }

    ImportCurrentLightsFile(scene);
}

void SceneLoader::ReimportLightsFile(const std::string &path, Scene *scene)
{
    // Quitar las luces importadas anteriormente por esta misma asociación antes de recargar --
    // sin esto, cada reimport apilaría un juego de luces nuevo encima del anterior.
    for (auto *object : Brakeza::get()->copySceneObjects()) {
        if (auto *lp = dynamic_cast<LightPoint*>(object)) {
            if (lp->isImportedFromLightsFile()) lp->setRemoved(true);
        }
    }

    currentLightsFile = path;
    ImportCurrentLightsFile(scene);
}

void SceneLoader::LoadFolders(const cJSON *contentJSON, Scene *scene)
{
    if (scene == nullptr || contentJSON == nullptr) return;
    std::vector<SceneFolder> list;
    const cJSON *folders = cJSON_GetObjectItemCaseSensitive(contentJSON, "folders");
    const cJSON *f;
    cJSON_ArrayForEach(f, folders) {
        const cJSON *id   = cJSON_GetObjectItemCaseSensitive(f, "id");
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(f, "name");
        const cJSON *par  = cJSON_GetObjectItemCaseSensitive(f, "parent");
        if (!cJSON_IsNumber(id) || id->valueint <= 0) continue;
        SceneFolder sf;
        sf.id     = id->valueint;
        sf.name   = cJSON_IsString(name) ? name->valuestring : "Folder";
        sf.parent = cJSON_IsNumber(par) ? par->valueint : 0;
        list.push_back(sf);
    }
    scene->setFolders(list);
}

void SceneLoader::LoadScene(const FilePath::SceneFile& filename)
{
    UndoManager::get().clear();
    if (isLoading) {
        LOG_ERROR("[SceneLoader] Cannot do loading or cleaning while another same operation is working... Ignoring : '%s'", filename.c_str());
        return;
    }

    LOG_MESSAGE("[SceneLoader] Loading scene: '%s'", filename.c_str());
    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setScene(filename.str());

    isLoading = true;
    auto *scene = new Scene(filename.str());
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(
        std::make_shared<ThreadJobReadFileScene>(filename, scene)
    );
    FileSystemGUI::autoExpandScene = true;
}

void SceneLoader::LoadSceneAdditive(
    const FilePath::SceneFile& filename,
    bool loadScripts,
    bool loadShaders,
    bool loadCamera,
    bool loadRenderSettings,
    bool startScripts
)
{
    if (isLoading) {
        LOG_ERROR("[SceneLoader] Cannot load while another operation is working... Ignoring: '%s'", filename.c_str());
        return;
    }

    LOG_MESSAGE("[SceneLoader] Additive scene load: '%s'", filename.c_str());
    isLoading = true;
    auto *scene = new Scene(filename.str());
    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(
        std::make_shared<ThreadJobReadFileScene>(filename, scene, true, loadScripts, loadShaders, loadCamera, loadRenderSettings, startScripts)
    );
}

void SceneLoader::setSceneActive(const std::string& name, bool active)
{
    auto *scene = Components::get()->Scripting()->getSceneByName(name);
    if (scene == nullptr) {
        LOG_ERROR("[SceneLoader] setSceneActive: scene '%s' not found", name.c_str());
        return;
    }
    scene->setActive(active);
}

void SceneLoader::setSceneHidden(const std::string& name, bool hidden)
{
    auto *scene = Components::get()->Scripting()->getSceneByName(name);
    if (scene == nullptr) {
        LOG_ERROR("[SceneLoader] setSceneHidden: scene '%s' not found", name.c_str());
        return;
    }
    scene->setHidden(hidden);
}

void SceneLoader::ReloadScene(const std::string& name)
{
    auto *scene = Components::get()->Scripting()->getSceneByName(name);
    if (scene == nullptr) {
        LOG_ERROR("[SceneLoader] ReloadScene: scene '%s' not found", name.c_str());
        return;
    }
    auto path = scene->getFilePath();
    UnloadScene(name);
    LoadSceneAdditive(FilePath::SceneFile(path), true, true, true, true);
}

void SceneLoader::UnloadScene(const std::string& name)
{
    UndoManager::get().clear();
    auto *scripting = Components::get()->Scripting();
    auto *render    = Components::get()->Render();

    auto *scene = scripting->getSceneByName(name);
    if (scene == nullptr) {
        LOG_ERROR("[SceneLoader] UnloadScene: scene '%s' not found", name.c_str());
        return;
    }

    for (auto *obj : scene->getObjects())
        obj->setRemoved(true);

    auto scriptsCopy = scripting->getSceneScripts();
    for (auto *script : scriptsCopy) {
        if (script->getScene() == scene)
            scripting->RemoveSceneScript(script);
    }

    auto shadersCopy = render->getSceneShaders();
    for (auto *shader : shadersCopy) {
        if (shader->getScene() == scene)
            render->RemoveSceneShader(shader);
    }

    scripting->removeScene(name);
    LOG_MESSAGE("[SceneLoader] UnloadScene: '%s' unloaded", name.c_str());
}

void SceneLoader::SaveSceneObjectsOnly(const FilePath::SceneFile &filename)
{
    SaveParts parts;   // objects + folders
    SaveSceneParts(filename, parts);
}

void SceneLoader::SaveSceneParts(const FilePath::SceneFile &filename, const SaveParts &parts)
{
    // Parte del JSON ya guardado y solo sustituye las capas elegidas por el estado actual del editor
    char *existing = Tools::ReadFile(filename.str());
    cJSON *root = existing ? cJSON_Parse(existing) : nullptr;
    free(existing);
    if (root == nullptr) {
        LOG_ERROR("[SceneLoader] SaveSceneParts: '%s' no existe o no es JSON valido; no se guarda nada", filename.c_str());
        return;
    }

    std::string saved;
    auto mark = [&](const char *name) { saved += (saved.empty() ? "" : ", "); saved += name; };

    // Reemplaza un campo del JSON (lo quita antes si ya estaba)
    auto replace = [&](const char *key, cJSON *value) {
        cJSON_DeleteItemFromObject(root, key);
        cJSON_AddItemToObject(root, key, value);
    };

    if (parts.objects) {
        cJSON *objectsArray = cJSON_CreateArray();
        for (auto &object : Brakeza::get()->copySceneObjects()) {
            if (auto *lp = dynamic_cast<LightPoint*>(object)) {
                if (lp->isImportedFromLightsFile()) continue;
            }
            auto objectJson = JSONSerializerRegistry::instance().serialize(object);
            cJSON_AddNumberToObject(objectJson, "type", (int) object->getTypeObject());
            cJSON_AddItemToArray(objectsArray, objectJson);
        }
        replace("objects", objectsArray);
        mark("objects");
    }

    if (parts.folders) {
        Scene *folderScene = nullptr;
        for (auto *s : Components::get()->Scripting()->getLoadedScenes()) {
            if (folderScene == nullptr) folderScene = s;
            if (std::filesystem::path(s->getFilePath()).filename() == std::filesystem::path(filename.str()).filename()) {
                folderScene = s;
                break;
            }
        }
        cJSON_DeleteItemFromObject(root, "folders");
        if (folderScene != nullptr && !folderScene->getFolders().empty()) {
            cJSON *foldersArray = cJSON_CreateArray();
            for (const auto &f : folderScene->getFolders()) {
                cJSON *fj = cJSON_CreateObject();
                cJSON_AddNumberToObject(fj, "id", f.id);
                cJSON_AddStringToObject(fj, "name", f.name.c_str());
                cJSON_AddNumberToObject(fj, "parent", f.parent);
                cJSON_AddItemToArray(foldersArray, fj);
            }
            cJSON_AddItemToObject(root, "folders", foldersArray);
        }
        mark("folders");
    }

    if (parts.lighting) {
        auto render = Components::get()->Render()->getShaders()->shaderOGLRender;
        cJSON *adsJSON = cJSON_CreateObject();
        cJSON_AddItemToObject(adsJSON, "direction", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().direction)));
        cJSON_AddItemToObject(adsJSON, "diffuse", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().diffuse)));
        cJSON_AddItemToObject(adsJSON, "specular", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().specular)));
        cJSON_AddItemToObject(adsJSON, "ambient", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().ambient)));
        replace("ads", adsJSON);

        replace("lightsFile", cJSON_CreateString(currentLightsFile.c_str()));
        cJSON_DeleteItemFromObject(root, "lightsAttenuation");
        if (hasLightsAttenuation && !currentLightsFile.empty()) {
            cJSON *attJSON = cJSON_CreateObject();
            cJSON_AddNumberToObject(attJSON, "constant", lightsAttenuation[0]);
            cJSON_AddNumberToObject(attJSON, "linear", lightsAttenuation[1]);
            cJSON_AddNumberToObject(attJSON, "quadratic", lightsAttenuation[2]);
            cJSON_AddItemToObject(root, "lightsAttenuation", attJSON);
        }
        mark("lighting");
    }

    if (parts.camera) {
        auto camera = Components::get()->Camera()->getCamera();
        cJSON *cameraJSON = cJSON_CreateObject();
        cJSON_AddItemToObject(cameraJSON, "position", ToolsJSON::Vertex3DToJSON(camera->getPosition()));
        cJSON_AddItemToObject(cameraJSON, "rotation", ToolsJSON::Vertex3DToJSON(Vertex3D(camera->getPitch(), camera->getYaw(), camera->getRoll())));
        replace("camera", cameraJSON);
        mark("camera");
    }

    if (parts.shaders) {
        cJSON *shadersArrayJSON = cJSON_CreateArray();
        for (auto &shader : Components::get()->Render()->getSceneShaders()) {
            auto shaderJson = shader->getTypesJSON();
            cJSON_AddBoolToObject(shaderJson, "enabled", shader->isEnabled());
            cJSON_AddItemToArray(shadersArrayJSON, shaderJson);
        }
        replace("shaders", shadersArrayJSON);
        mark("shaders");
    }

    if (parts.scripts) {
        cJSON *sceneScriptsArray = cJSON_CreateArray();
        for (auto &script : Components::get()->Scripting()->getSceneScripts()) {
            cJSON_AddItemToArray(sceneScriptsArray, script->getTypesJSON());
        }
        replace("scripts", sceneScriptsArray);
        mark("scripts");
    }

    char *printed = cJSON_Print(root);
    // Se lee con ReadFile (proyecto primero, core de respaldo): se escribe en el MISMO fichero, no en la ruta literal del core
    Tools::WriteToFile(AssetPaths::Resolve(filename.str()), printed);
    free(printed);
    cJSON_Delete(root);
    LOG_MESSAGE("[SceneLoader] Special save in '%s': %s", filename.c_str(), saved.empty() ? "(nothing selected)" : saved.c_str());
}

void SceneLoader::SaveScene(const FilePath::SceneFile &filename)
{
    cJSON *root = cJSON_CreateObject();

    auto render = Components::get()->Render()->getShaders()->shaderOGLRender;

    auto sceneBaseName = std::filesystem::path(filename.str()).stem().string();
    auto screenshotPath = std::string(Config::get()->SCREENSHOTS_FOLDER + sceneBaseName + ".png");
    ComponentRender::MakeScreenShot(screenshotPath);
    cJSON_AddStringToObject(root, "screenshot", screenshotPath.c_str());

    // illumination ADS
    cJSON *adsJSON = cJSON_CreateObject();
    cJSON_AddItemToObject(adsJSON, "direction", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().direction)));
    cJSON_AddItemToObject(adsJSON, "diffuse", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().diffuse)));
    cJSON_AddItemToObject(adsJSON, "specular", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().specular)));
    cJSON_AddItemToObject(adsJSON, "ambient", ToolsJSON::Vertex3DToJSON(Vertex3D::fromGLM(render->getDirectionalLight().ambient)));
    cJSON_AddItemToObject(root, "ads", adsJSON);

    // Asociación con fichero de luces FBX (ver FBXLightLoader / LoadLightsFileAssociation)
    cJSON_AddStringToObject(root, "lightsFile", currentLightsFile.c_str());
    if (hasLightsAttenuation && !currentLightsFile.empty()) {
        cJSON *attJSON = cJSON_CreateObject();
        cJSON_AddNumberToObject(attJSON, "constant", lightsAttenuation[0]);
        cJSON_AddNumberToObject(attJSON, "linear", lightsAttenuation[1]);
        cJSON_AddNumberToObject(attJSON, "quadratic", lightsAttenuation[2]);
        cJSON_AddItemToObject(root, "lightsAttenuation", attJSON);
    }

    //Objects
    cJSON *objectsArray = cJSON_CreateArray();
    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto &object : sceneObjects) {
        // Las luces importadas desde lightsFile se regeneran siempre al recargar la escena --
        // guardarlas también las duplicaría en cada recarga.
        if (auto *lp = dynamic_cast<LightPoint*>(object)) {
            if (lp->isImportedFromLightsFile()) continue;
        }

        auto objectJson = JSONSerializerRegistry::instance().serialize(object);

        cJSON_AddNumberToObject(objectJson, "type", (int) object->getTypeObject());
        cJSON_AddItemToArray(objectsArray, objectJson);
    }
    cJSON_AddItemToObject(root, "objects", objectsArray);

    // Carpetas organizativas: las de la escena que se guarda (la cargada desde este fichero; si no
    // hay ninguna, la primera cargada)
    Scene *folderScene = nullptr;
    for (auto *s : Components::get()->Scripting()->getLoadedScenes()) {
        if (folderScene == nullptr) folderScene = s;
        if (std::filesystem::path(s->getFilePath()).filename() == std::filesystem::path(filename.str()).filename()) {
            folderScene = s;
            break;
        }
    }
    if (folderScene != nullptr && !folderScene->getFolders().empty()) {
        cJSON *foldersArray = cJSON_CreateArray();
        for (const auto &f : folderScene->getFolders()) {
            cJSON *fj = cJSON_CreateObject();
            cJSON_AddNumberToObject(fj, "id", f.id);
            cJSON_AddStringToObject(fj, "name", f.name.c_str());
            cJSON_AddNumberToObject(fj, "parent", f.parent);
            cJSON_AddItemToArray(foldersArray, fj);
        }
        cJSON_AddItemToObject(root, "folders", foldersArray);
    }

    //shaders
    cJSON *shadersArrayJSON = cJSON_CreateArray();
    for (auto &shader : Components::get()->Render()->getSceneShaders()) {
        auto shaderJson = shader->getTypesJSON();
        cJSON_AddBoolToObject(shaderJson, "enabled", shader->isEnabled());
        cJSON_AddItemToArray(shadersArrayJSON, shaderJson);
    }
    cJSON_AddItemToObject(root, "shaders", shadersArrayJSON);

    //sceneScripts
    cJSON *sceneScriptsArray = cJSON_CreateArray();
    for (auto &script : Components::get()->Scripting()->getSceneScripts()) {
        auto scriptJson = script->getTypesJSON();
        cJSON_AddItemToArray(sceneScriptsArray, scriptJson);
    }
    cJSON_AddItemToObject(root, "scripts", sceneScriptsArray);

    auto camera = Components::get()->Camera()->getCamera();

    cJSON *cameraJSON = cJSON_CreateObject();
    cJSON_AddItemToObject(cameraJSON, "position", ToolsJSON::Vertex3DToJSON(camera->getPosition()));
    cJSON_AddItemToObject(cameraJSON, "rotation", ToolsJSON::Vertex3DToJSON(Vertex3D(camera->getPitch(), camera->getYaw(), camera->getRoll())));
    cJSON_AddItemToObject(root, "camera", cameraJSON);

    Tools::WriteToFile(filename, cJSON_Print(root));
}

void SceneLoader::ClearWorld()
{
    if (isClearing) {
        LOG_ERROR("[SceneLoader] Cannot do a load or cleaning while another same operation is working... Ignoring");
    }

    UndoManager::get().clear();
    isClearing = true;
    LOG_MESSAGE("[SceneLoader] ClearWorld");

    Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(std::make_shared<ThreadJobClearWorld>());
}

void SceneLoader::CleanWorld()
{
    LOG_MESSAGE("[SceneLoader] CleanWorld");
    Brakeza::get()->PoolCompute().enqueue(std::make_shared<ThreadJobCleanWorld>());
}

void SceneLoader::CreateScene(const FilePath::SceneFile &filename)
{
    auto sceneJsonFile = std::string(filename + ".json");

    LOG_MESSAGE("Creating new scene file: %s", sceneJsonFile.c_str());
    SaveScene(sceneJsonFile);
}

void SceneLoader::RemoveScene(const FilePath::SceneFile &filename)
{
    if (!Tools::FileExists(filename.c_str())) {
        LOG_MESSAGE("File %s not found", filename.c_str());
        return;
    }

    LOG_MESSAGE("Deleting scene: %s", filename.c_str());

    Tools::RemoveFile(filename);
}

void SceneLoader::InitSerializers()
{
    auto& registry = JSONSerializerRegistry::instance();

    registry.registerSerializer(ObjectType::Object3D, std::make_shared<Object3DSerializer>());
    registry.registerSerializer(ObjectType::Image2D, std::make_unique<Image2DSerializer>());
    registry.registerSerializer(ObjectType::Mesh3D, std::make_unique<Mesh3DSerializer>());
    registry.registerSerializer(ObjectType::Mesh3DAnimation, std::make_unique<Mesh3DAnimationSerializer>());
    registry.registerSerializer(ObjectType::Image3D, std::make_unique<Image3DSerializer>());
    registry.registerSerializer(ObjectType::Image3DAnimation, std::make_unique<Image3DAnimationSerializer>());
    registry.registerSerializer(ObjectType::Image3DAnimation360, std::make_unique<Image3DAnimation360Serializer>());
    registry.registerSerializer(ObjectType::LightPoint, std::make_unique<LightPointSerializer>());
    registry.registerSerializer(ObjectType::LightSpot, std::make_unique<LightSpotSerializer>());
    registry.registerSerializer(ObjectType::ParticleEmitter, std::make_unique<ParticleEmmitterSerializer>());
    registry.registerSerializer(ObjectType::Image2DAnimation, std::make_unique<Image2DAnimationSerializer>());
    registry.registerSerializer(ObjectType::Swarm, std::make_unique<SwarmSerializer>());
    registry.registerSerializer(ObjectType::Sound3D, std::make_unique<Sound3DSerializer>());
}

void SceneLoader::SceneLoaderCreateObject(cJSON *object)
{
    auto job = std::make_shared<ThreadJobLoadObject>(object);
    Brakeza::get()->PoolCompute().enqueue(job);
}
