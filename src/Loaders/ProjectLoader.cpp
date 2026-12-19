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
// Created by Eduardo on 28/01/2025.
//

#include "../../include/Render/GeometryLOD.h"
#include "../../include/Render/CrowdLOD.h"
#include "../../include/Loaders/ProjectLoader.h"
#include "../../include/Brakeza.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Components/Components.h"
#include "../../include/GUI/Windows/FileSystemGUI.h"
#include "../../include/Misc/ToolsJSON.h"
#include "../../include/3D/Mesh3DAnimation.h"
#include <set>

std::vector<ProjectLoader::SkippedProjectScript> ProjectLoader::skippedProjectScripts;
std::vector<ProjectLoader::SkippedProjectScript> ProjectLoader::projectScriptEntries;
std::map<std::string, std::pair<std::string, std::string>> ProjectLoader::scriptConditions;

// Un --set key=value "activa" un script condicionado si llega con un valor distinto de vacío,
// "false" y "0" (bool true, ciclos > 0...). Se mira rawParams directamente: los scripts se leen
// antes que cli_params.
bool ProjectLoader::IsCliParamActive(const std::string &param)
{
    const auto &rawParams = Brakeza::get()->getCliOptions().rawParams;
    auto it = rawParams.find(param);
    if (it == rawParams.end()) return false;
    const std::string &v = it->second;
    return !v.empty() && v != "false" && v != "0";
}

void ProjectLoader::LoadProject(const FilePath::ProjectFile &filename)
{
    auto scripting = Components::get()->Scripting();

    char* contentFile = Tools::ReadFile(filename);
    auto contentJSON = cJSON_Parse(contentFile);
    free(contentFile);

    // thread pools — resize antes de ClearWorld, pools aún sin tareas nuevas
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "thread_pools") != nullptr) {
        auto poolsJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "thread_pools");
        auto resizePool = [](ThreadPool &pool, cJSON *j) {
            if (!j) return;
            cJSON *item = cJSON_GetObjectItemCaseSensitive(j, "num_threads");
            if (item && cJSON_IsNumber(item) && (size_t)item->valueint != pool.getNumThreads()) {
                pool.resize((size_t)item->valueint);
            }
        };
        resizePool(Brakeza::get()->PoolCompute(), cJSON_GetObjectItemCaseSensitive(poolsJSON, "compute"));
        resizePool(Brakeza::get()->PoolImages(),  cJSON_GetObjectItemCaseSensitive(poolsJSON, "images"));
    }

    if (scripting->getCurrentScene() != nullptr) {
        SceneLoader::ClearWorld();
    }

    RemoveProjectScripts();
    RemoveProjectScenes();

    Components::get()->Scripting()->setCurrentProject(nullptr);
    Components::get()->Scripting()->setCurrentScene(nullptr);

    LOG_MESSAGE("[ProjectLoader] Loading project file '%s'...", filename.c_str());

    // Assets propios del proyecto: "assetsFolder" (p. ej. "../projects/MyGame/assets/"). Con ella, toda ruta "../assets/<tipo>/<fichero>" se busca
    // primero en esa carpeta y, si no está, en la del core (ver AssetPaths). Sin la clave, todo funciona como siempre. Se fija ANTES de cargar
    // scripts y escenas del proyecto.
    AssetPaths::SetCorePrefix(Config::get()->ASSETS_FOLDER);
    if (auto *assets = cJSON_GetObjectItemCaseSensitive(contentJSON, "assetsFolder"); cJSON_IsString(assets) && assets->valuestring != nullptr) {
        AssetPaths::SetProjectRoot(assets->valuestring);
        LOG_MESSAGE("[ProjectLoader] Project assets folder: '%s'", assets->valuestring);
    } else {
        AssetPaths::SetProjectRoot("");
    }
    // Proyecto construido sin código fuente (ProjectBuilder): los scripts se cargan de "<x>.luac" (bytecode). Se fija ANTES de
    // UpdateScriptSearchPath() y de crear cualquier ScriptLUA.
    Config::get()->PRECOMPILED_SCRIPTS = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(contentJSON, "precompiledScripts"));
    if (Config::get()->PRECOMPILED_SCRIPTS) LOG_MESSAGE("[ProjectLoader] Precompiled scripts mode (.luac)");
    scripting->UpdateScriptSearchPath();   // require(): scripts del proyecto antes que los del core

    // Bibliotecas de animaciones compartidas del proyecto (opcional, una por familia de esqueleto): los personajes exportados sin animaciones
    // propias toman las de la primera cuyo esqueleto coincide. Sin la clave quedan desactivadas y cada FBX usa las suyas. Se fijan antes de
    // cargar escenas.
    Mesh3DAnimation::sharedAnimationsFiles.clear();
    if (auto *shared = cJSON_GetObjectItemCaseSensitive(contentJSON, "sharedAnimationsFiles"); cJSON_IsArray(shared)) {
        cJSON *item = nullptr;
        cJSON_ArrayForEach(item, shared) {
            Mesh3DAnimation::SharedAnimationLibrary lib;
            if (cJSON_IsString(item) && item->valuestring != nullptr) {
                lib.file = item->valuestring;                                  // "fichero.fbx": modo por defecto (giro en el mundo)
            } else if (cJSON_IsObject(item)) {                                 // {"file": "...", "mode": "world" | "copy"}
                auto *f = cJSON_GetObjectItemCaseSensitive(item, "file");
                auto *m = cJSON_GetObjectItemCaseSensitive(item, "mode");
                if (cJSON_IsString(f) && f->valuestring != nullptr) lib.file = f->valuestring;
                lib.copyLocalRotations = cJSON_IsString(m) && m->valuestring != nullptr && std::string(m->valuestring) == "copy";
            }
            if (lib.file.empty()) continue;
            LOG_MESSAGE("[ProjectLoader] Shared animations file: '%s' (%s)", lib.file.c_str(), lib.copyLocalRotations ? "copy" : "world");
            Mesh3DAnimation::sharedAnimationsFiles.push_back(lib);
        }
    }
    Mesh3DAnimation::PreloadSharedAnimations();   // parseo en segundo plano: listas cuando los personajes las pidan

    // LOD de animación del proyecto (opcional): {"enabled": true, "fullDetailPx": 140, "farPx": 50, "midHz": 30, "farHz": 12}. Sin la clave queda apagado.
    Mesh3DAnimation::lodSettings = AnimationLODSettings();
    if (auto *lod = cJSON_GetObjectItemCaseSensitive(contentJSON, "animationLOD"); cJSON_IsObject(lod)) {
        auto num = [lod](const char *key, float dflt) {
            auto *v = cJSON_GetObjectItemCaseSensitive(lod, key);
            return cJSON_IsNumber(v) ? static_cast<float>(v->valuedouble) : dflt;
        };
        auto &c = Mesh3DAnimation::lodSettings;
        if (auto *e = cJSON_GetObjectItemCaseSensitive(lod, "enabled"); cJSON_IsBool(e)) c.enabled = cJSON_IsTrue(e);
        c.fullDetailPx = num("fullDetailPx", c.fullDetailPx);
        c.farPx        = num("farPx", c.farPx);
        c.midHz        = num("midHz", c.midHz);
        c.farHz        = num("farHz", c.farHz);
        Mesh3DAnimation::LodSanitizeSettings();
        LOG_MESSAGE("[ProjectLoader] Animation LOD: %s (full >= %.0f px, far < %.0f px, %.0f/%.0f Hz)", c.enabled ? "on" : "off", c.fullDetailPx, c.farPx, c.midHz, c.farHz);
    }

    // LOD de geometría del proyecto (opcional): {"enabled": true, "levels": 3, "px": [220,110,50], "ratio": [0.5,0.25,0.12], "maxError": 0.05, "minTriangles": 300, "hysteresis": 0.15}
    GeometryLOD::settings = GeometryLODSettings();
    GeometryLOD::Invalidate();
    if (auto *glod = cJSON_GetObjectItemCaseSensitive(contentJSON, "geometryLOD"); cJSON_IsObject(glod)) {
        auto &c = GeometryLOD::settings;
        auto num = [glod](const char *key, float dflt) {
            auto *v = cJSON_GetObjectItemCaseSensitive(glod, key);
            return cJSON_IsNumber(v) ? static_cast<float>(v->valuedouble) : dflt;
        };
        auto arr = [glod](const char *key, float *out) {
            auto *a = cJSON_GetObjectItemCaseSensitive(glod, key);
            if (!cJSON_IsArray(a)) return;
            for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS && i < cJSON_GetArraySize(a); i++) {
                auto *v = cJSON_GetArrayItem(a, i);
                if (cJSON_IsNumber(v)) out[i] = static_cast<float>(v->valuedouble);
            }
        };
        if (auto *e = cJSON_GetObjectItemCaseSensitive(glod, "enabled"); cJSON_IsBool(e)) c.enabled = cJSON_IsTrue(e);
        c.levels = static_cast<int>(num("levels", static_cast<float>(c.levels)));
        arr("px", c.px);
        arr("ratio", c.ratio);
        c.maxError = num("maxError", c.maxError);
        c.minTriangles = static_cast<int>(num("minTriangles", static_cast<float>(c.minTriangles)));
        c.hysteresis = num("hysteresis", c.hysteresis);
        c.buildBudgetMs = num("buildBudgetMs", c.buildBudgetMs);
        GeometryLOD::Sanitize();
        LOG_MESSAGE("[ProjectLoader] Geometry LOD: %s (%d levels)", c.enabled ? "on" : "off", c.levels);
    }

    // LOD por densidad del proyecto (opcional, ver CrowdLOD.h): {"enabled": true, "range": 3, "enterNeighbors": 6, "exitNeighbors": 4,
    // "interiorSectors": 7, "animDrop": 1, "crowdHz": 8, "geoDrop": 1, "keepPx": 160}. Sin la clave queda apagado.
    CrowdLOD::settings = CrowdLODSettings();
    if (auto *clod = cJSON_GetObjectItemCaseSensitive(contentJSON, "crowdLOD"); cJSON_IsObject(clod)) {
        auto &c = CrowdLOD::settings;
        auto num = [clod](const char *key, float dflt) {
            auto *v = cJSON_GetObjectItemCaseSensitive(clod, key);
            return cJSON_IsNumber(v) ? static_cast<float>(v->valuedouble) : dflt;
        };
        if (auto *e = cJSON_GetObjectItemCaseSensitive(clod, "enabled"); cJSON_IsBool(e)) c.enabled = cJSON_IsTrue(e);
        c.range           = num("range", c.range);
        c.enterNeighbors  = static_cast<int>(num("enterNeighbors", static_cast<float>(c.enterNeighbors)));
        c.exitNeighbors   = static_cast<int>(num("exitNeighbors", static_cast<float>(c.exitNeighbors)));
        c.interiorSectors = static_cast<int>(num("interiorSectors", static_cast<float>(c.interiorSectors)));
        c.animDrop        = static_cast<int>(num("animDrop", static_cast<float>(c.animDrop)));
        c.crowdHz         = num("crowdHz", c.crowdHz);
        c.geoDrop         = static_cast<int>(num("geoDrop", static_cast<float>(c.geoDrop)));
        c.keepPx          = num("keepPx", c.keepPx);
        CrowdLOD::Sanitize();
        LOG_MESSAGE("[ProjectLoader] Crowd LOD: %s (>= %d neighbors in %.1f u, %d/8 sectors; anim -%d, geo -%d)",
                    c.enabled ? "on" : "off", c.enterNeighbors, c.range, c.interiorSectors, c.animDrop, c.geoDrop);
    }

    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "name") != nullptr) {
        auto sceneName = cJSON_GetObjectItemCaseSensitive(contentJSON, "name")->valuestring;
        Components::get()->Window()->setWindowTitle(sceneName);
        Config::get()->ENGINE_TITLE = sceneName;
    }

    // sceneScripts. Una entrada con "onlyWithCliParam": "<param>" solo se carga si ese parámetro
    // llega activo por --set (scripts de test/escenarios automáticos): en una partida normal ni se
    // compila ni corre.
    // "skipWithCliParam": "<param>" es lo contrario: no se carga si ese parámetro llega activo (p. ej.
    // los scripts que simulan el mundo, en un cliente de red que solo lo pinta).
    skippedProjectScripts.clear();
    scriptConditions.clear();
    projectScriptEntries.clear();
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "scripts") != nullptr) {
        cJSON *currentScript;
        cJSON_ArrayForEach(currentScript, cJSON_GetObjectItemCaseSensitive(contentJSON, "scripts")) {
            std::string name = cJSON_GetObjectItemCaseSensitive(currentScript, "name")->valuestring;
            std::string codeScript = cJSON_GetObjectItemCaseSensitive(currentScript, "codeFile")->valuestring;
            std::string typesFile = cJSON_GetObjectItemCaseSensitive(currentScript, "typesFile")->valuestring;
            cJSON *condItem = cJSON_GetObjectItemCaseSensitive(currentScript, "onlyWithCliParam");
            cJSON *skipItem = cJSON_GetObjectItemCaseSensitive(currentScript, "skipWithCliParam");
            const std::string onlyParam = condItem && cJSON_IsString(condItem) ? condItem->valuestring : "";
            const std::string skipParam = skipItem && cJSON_IsString(skipItem) ? skipItem->valuestring : "";
            if (!onlyParam.empty() || !skipParam.empty()) scriptConditions[name] = { onlyParam, skipParam };
            projectScriptEntries.push_back({ name, codeScript, typesFile, onlyParam, skipParam });
            if (!onlyParam.empty() && !IsCliParamActive(onlyParam)) {
                skippedProjectScripts.push_back({ name, codeScript, typesFile, onlyParam, skipParam });
                LOG_MESSAGE("[ProjectLoader] Script '%s' not loaded (only with --set %s)", name.c_str(), onlyParam.c_str());
                continue;
            }
            if (!skipParam.empty() && IsCliParamActive(skipParam)) {
                skippedProjectScripts.push_back({ name, codeScript, typesFile, onlyParam, skipParam });
                LOG_MESSAGE("[ProjectLoader] Script '%s' not loaded (skipped with --set %s)", name.c_str(), skipParam.c_str());
                continue;
            }
            Components::get()->Scripting()->AddProjectLUAScript(new ScriptLUA(name, codeScript, typesFile));
        }
    }

    // scenes
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "scenes") != nullptr) {
        cJSON *currentScene;
        cJSON_ArrayForEach(currentScene, cJSON_GetObjectItemCaseSensitive(contentJSON, "scenes")) {
            std::string path = cJSON_GetObjectItemCaseSensitive(currentScene, "path")->valuestring;
            Components::get()->Scripting()->AddProjectScene(path);
        }
    }

    // RESOLUTION
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "resolution") != nullptr) {
        auto resolutionJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "resolution");
        const int rw = cJSON_GetObjectItemCaseSensitive(resolutionJSON, "width")->valueint;
        const int rh = cJSON_GetObjectItemCaseSensitive(resolutionJSON, "height")->valueint;

        // "locked": true -> resolución de render FIJA para este proyecto: setRendererSize() la marca
        // como personalizada (al redimensionar la ventana solo se adaptan ventana y UI) y recrea ya
        // los buffers a ese tamaño -- se crearon al arrancar la ventana, antes de cargar el proyecto.
        // Sin "locked" (por defecto): tamaño inicial que sigue a la ventana, como siempre.
        const cJSON* lockedJSON = cJSON_GetObjectItemCaseSensitive(resolutionJSON, "locked");
        if (cJSON_IsTrue(lockedJSON)) {
            Components::get()->Window()->setRendererSize(rw, rh);
        } else {
            Components::get()->Window()->setInitialRendererSize(rw, rh);
        }
    }

    // GRAVITY
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "gravity") != nullptr) {
        auto gravity = ToolsJSON::getVertex3DByJSON(cJSON_GetObjectItemCaseSensitive(contentJSON, "gravity"));
        Config::get()->gravity = gravity;
        Components::get()->Collisions()->setGravity(gravity);
    }

    // EDITOR CAMERA SETUP (sensibilidad del ratón y velocidades de teclado)
    if (const cJSON *camJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "camera"); camJSON != nullptr) {
        auto readF = [camJSON](const char *key, float &dst) {
            const cJSON *it = cJSON_GetObjectItemCaseSensitive(camJSON, key);
            if (cJSON_IsNumber(it)) dst = (float) it->valuedouble;
        };
        auto *cfg = Config::get();
        readF("mouse_sensitivity",        cfg->MOUSE_SENSITIVITY);
        readF("mouse_pitch_ratio",        cfg->MOUSE_PITCH_RATIO);
        readF("mouse_pan_sensitivity",    cfg->MOUSE_PAN_SENSITIVITY);
        readF("mouse_pan_vertical_ratio", cfg->MOUSE_PAN_VERTICAL_RATIO);
        readF("walking_speed",            cfg->WALKING_SPEED);
        readF("strafe_speed",             cfg->STRAFE_SPEED);
        readF("vertical_speed",           cfg->VERTICAL_SPEED);
        const cJSON *z = cJSON_GetObjectItemCaseSensitive(camJSON, "zoom_to_cursor");
        if (cJSON_IsBool(z)) cfg->ZOOM_TO_CURSOR = cJSON_IsTrue(z);
    }

    // volumes
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "sound") != nullptr) {
        auto soundJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "sound");
        Config::get()->SOUND_VOLUME_MUSIC = cJSON_GetObjectItemCaseSensitive(soundJSON, "volume_music")->valuedouble;
        Config::get()->SOUND_VOLUME_FX = cJSON_GetObjectItemCaseSensitive(soundJSON, "volume_fx")->valuedouble;
        Components::get()->Sound()->setSoundsVolume((int) Config::get()->SOUND_VOLUME_FX);
        Components::get()->Sound()->setMusicVolume((int) Config::get()->SOUND_VOLUME_MUSIC);
    }

    // thread pools
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "thread_pools") != nullptr) {
        auto poolsJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "thread_pools");

        auto applyPool = [](ThreadPool &pool, cJSON *j, const char *poolName) {
            if (!j) return;
            auto read = [&](const char *key, size_t current) -> size_t {
                cJSON *item = cJSON_GetObjectItemCaseSensitive(j, key);
                return (item && cJSON_IsNumber(item)) ? (size_t)item->valueint : current;
            };
            pool.setMaxConcurrentTasks(read("max_concurrent_tasks",      pool.getMaxConcurrentTasks()));
            pool.setMaxCallbacksPerFrame(read("max_callbacks_per_frame", pool.getMaxCallbacksPerFrame()));
            pool.setMaxEnqueuedTasks(read("max_enqueued_tasks",          pool.getMaxEnqueuedTasks()));
            pool.setMaxEnqueuedCallbacks(read("max_enqueued_callbacks",  pool.getMaxEnqueuedCallbacks()));
            LOG_SUCCESS("[ProjectLoader] ThreadPool '%s' => threads=%zu | concurrent=%zu | callbacks/frame=%zu | enqueued tasks=%zu | enqueued callbacks=%zu",
                poolName,
                pool.getNumThreads(),
                pool.getMaxConcurrentTasks(),
                pool.getMaxCallbacksPerFrame(),
                pool.getMaxEnqueuedTasks(),
                pool.getMaxEnqueuedCallbacks()
            );
        };

        applyPool(Brakeza::get()->PoolCompute(), cJSON_GetObjectItemCaseSensitive(poolsJSON, "compute"), "compute");
        applyPool(Brakeza::get()->PoolImages(),  cJSON_GetObjectItemCaseSensitive(poolsJSON, "images"),  "images");
    }

    // cli_params — parámetros que ESTE proyecto declara aceptar por línea de comandos
    // (--set key=value, ver Brakeza::ReadArgs). El motor solo lee nombre/tipo/default aquí;
    // qué significa cada uno (p.ej. "scenario") vive por completo en el Lua del proyecto
    // (ver AutoRun.lua en el RTS), nunca en este fichero.
    Config::get()->cliParams.clear();
    if (cJSON_GetObjectItemCaseSensitive(contentJSON, "cli_params") != nullptr) {
        const auto &rawParams = Brakeza::get()->getCliOptions().rawParams;
        std::set<std::string> declaredNames;

        cJSON *paramJSON;
        cJSON_ArrayForEach(paramJSON, cJSON_GetObjectItemCaseSensitive(contentJSON, "cli_params")) {
            cJSON *nameItem = cJSON_GetObjectItemCaseSensitive(paramJSON, "name");
            cJSON *typeItem = cJSON_GetObjectItemCaseSensitive(paramJSON, "type");
            if (!nameItem || !cJSON_IsString(nameItem)) continue;

            std::string name = nameItem->valuestring;
            std::string type = (typeItem && cJSON_IsString(typeItem)) ? typeItem->valuestring : "string";
            declaredNames.insert(name);

            cJSON *defItem = cJSON_GetObjectItemCaseSensitive(paramJSON, "default");
            auto rawIt = rawParams.find(name);
            bool provided = rawIt != rawParams.end();

            Config::CliParamValue value;
            if (type == "bool") {
                value.type = Config::CliParamValue::Type::Bool;
                value.b = provided ? (rawIt->second == "true" || rawIt->second == "1")
                                    : (defItem && cJSON_IsBool(defItem) && cJSON_IsTrue(defItem));
            } else if (type == "number") {
                value.type = Config::CliParamValue::Type::Number;
                value.n = provided ? atof(rawIt->second.c_str())
                                    : (defItem && cJSON_IsNumber(defItem) ? defItem->valuedouble : 0.0);
            } else {
                value.type = Config::CliParamValue::Type::String;
                value.s = provided ? rawIt->second
                                    : (defItem && cJSON_IsString(defItem) ? defItem->valuestring : "");
            }

            Config::get()->cliParams[name] = value;
            if (provided) {
                LOG_MESSAGE("[ProjectLoader] cli_param '%s' = '%s' (via --set)", name.c_str(), rawIt->second.c_str());
            }
        }

        // Aviso (no bloqueante) si llegó un --set que este proyecto no declara -- suele ser un typo.
        for (auto &kv : rawParams) {
            if (!declaredNames.count(kv.first)) {
                LOG_WARNING("[ProjectLoader] --set '%s' no está declarado en cli_params de este proyecto, se ignora", kv.first.c_str());
            }
        }
    }

    auto *project = new Project(filename);
    if (const cJSON *buildJSON = cJSON_GetObjectItemCaseSensitive(contentJSON, "build"); cJSON_IsObject(buildJSON)) {
        const cJSON *dest = cJSON_GetObjectItemCaseSensitive(buildJSON, "destination");
        const cJSON *exe  = cJSON_GetObjectItemCaseSensitive(buildJSON, "executableName");
        const cJSON *src  = cJSON_GetObjectItemCaseSensitive(buildJSON, "includeSource");
        if (cJSON_IsString(dest) && dest->valuestring) project->build.destination = dest->valuestring;
        if (cJSON_IsString(exe) && exe->valuestring)   project->build.executableName = exe->valuestring;
        if (cJSON_IsBool(src)) project->build.includeSource = cJSON_IsTrue(src);
    }
    Components::get()->Scripting()->setCurrentProject(project);
    FileSystemGUI::autoExpandProject = true;

    cJSON_Delete(contentJSON);
}

cJSON *ProjectLoader::BuildSettingsToJSON(const ProjectBuildSettings &b)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "destination", b.destination.c_str());
    cJSON_AddStringToObject(o, "executableName", b.executableName.c_str());
    cJSON_AddBoolToObject(o, "includeSource", b.includeSource);
    return o;
}

// Escribe SOLO la clave "build" en el JSON del proyecto en disco, sin reserializar el resto (SaveProject no conserva todas las claves)
bool ProjectLoader::SaveBuildSettings(const FilePath::ProjectFile &filename, const ProjectBuildSettings &settings)
{
    char *raw = Tools::ReadFile(filename);
    if (raw == nullptr) return false;
    cJSON *root = cJSON_Parse(raw);
    free(raw);
    if (root == nullptr) return false;

    cJSON_DeleteItemFromObjectCaseSensitive(root, "build");
    cJSON_AddItemToObject(root, "build", BuildSettingsToJSON(settings));

    char *printed = cJSON_Print(root);
    Tools::WriteToFile(filename, printed);
    free(printed);
    cJSON_Delete(root);
    return true;
}

void ProjectLoader::SaveProject(const FilePath::ProjectFile &filename)
{
    cJSON *root = cJSON_CreateObject();

    auto project = Components::get()->Scripting()->getCurrentProject();
    std::string projectName = project != nullptr ? project->getName() : Config::get()->ENGINE_TITLE;
    std::string projectDesc = project != nullptr ? project->getDescription() : "";

    cJSON_AddStringToObject(root, "name", projectName.c_str());
    cJSON_AddStringToObject(root, "description", projectDesc.c_str());
    if (AssetPaths::IsActive()) {
        cJSON_AddStringToObject(root, "assetsFolder", AssetPaths::GetProjectRoot().c_str());   // se conserva al guardar
    }
    if (!Mesh3DAnimation::sharedAnimationsFiles.empty()) {
        cJSON *shared = cJSON_AddArrayToObject(root, "sharedAnimationsFiles");   // se conservan al guardar
        for (const auto &lib : Mesh3DAnimation::sharedAnimationsFiles) {
            if (!lib.copyLocalRotations) { cJSON_AddItemToArray(shared, cJSON_CreateString(lib.file.c_str())); continue; }
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "file", lib.file.c_str());
            cJSON_AddStringToObject(o, "mode", "copy");
            cJSON_AddItemToArray(shared, o);
        }
    }
    {
        const auto &c = Mesh3DAnimation::lodSettings;   // se conserva al guardar (y recoge lo cambiado desde el menú)
        cJSON *lod = cJSON_AddObjectToObject(root, "animationLOD");
        cJSON_AddBoolToObject(lod, "enabled", c.enabled);
        cJSON_AddNumberToObject(lod, "fullDetailPx", c.fullDetailPx);
        cJSON_AddNumberToObject(lod, "farPx", c.farPx);
        cJSON_AddNumberToObject(lod, "midHz", c.midHz);
        cJSON_AddNumberToObject(lod, "farHz", c.farHz);
    }
    {
        const auto &c = GeometryLOD::settings;
        cJSON *glod = cJSON_AddObjectToObject(root, "geometryLOD");
        cJSON_AddBoolToObject(glod, "enabled", c.enabled);
        cJSON_AddNumberToObject(glod, "levels", c.levels);
        cJSON *px = cJSON_AddArrayToObject(glod, "px");
        cJSON *ratio = cJSON_AddArrayToObject(glod, "ratio");
        for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS; i++) {
            cJSON_AddItemToArray(px, cJSON_CreateNumber(c.px[i]));
            cJSON_AddItemToArray(ratio, cJSON_CreateNumber(c.ratio[i]));
        }
        cJSON_AddNumberToObject(glod, "maxError", c.maxError);
        cJSON_AddNumberToObject(glod, "minTriangles", c.minTriangles);
        cJSON_AddNumberToObject(glod, "hysteresis", c.hysteresis);
        cJSON_AddNumberToObject(glod, "buildBudgetMs", c.buildBudgetMs);
    }
    {
        const auto &c = CrowdLOD::settings;
        cJSON *clod = cJSON_AddObjectToObject(root, "crowdLOD");
        cJSON_AddBoolToObject(clod, "enabled", c.enabled);
        cJSON_AddNumberToObject(clod, "range", c.range);
        cJSON_AddNumberToObject(clod, "enterNeighbors", c.enterNeighbors);
        cJSON_AddNumberToObject(clod, "exitNeighbors", c.exitNeighbors);
        cJSON_AddNumberToObject(clod, "interiorSectors", c.interiorSectors);
        cJSON_AddNumberToObject(clod, "animDrop", c.animDrop);
        cJSON_AddNumberToObject(clod, "crowdHz", c.crowdHz);
        cJSON_AddNumberToObject(clod, "geoDrop", c.geoDrop);
        cJSON_AddNumberToObject(clod, "keepPx", c.keepPx);
    }
    cJSON_AddItemToObject(root, "gravity", ToolsJSON::Vertex3DToJSON(Config::get()->gravity));
    if (Config::get()->PRECOMPILED_SCRIPTS) cJSON_AddBoolToObject(root, "precompiledScripts", true);   // se conserva al guardar
    if (project != nullptr) cJSON_AddItemToObject(root, "build", BuildSettingsToJSON(project->build));

    // scripts
    cJSON *sceneScriptsArray = cJSON_CreateArray();
    for (auto &script : Components::get()->Scripting()->getProjectScripts()) {
        cJSON *scriptSceneSON = cJSON_CreateObject();
        cJSON_AddStringToObject(scriptSceneSON, "name", script->getName().c_str());
        cJSON_AddStringToObject(scriptSceneSON, "codeFile", script->getScriptFilename().c_str());
        cJSON_AddStringToObject(scriptSceneSON, "typesFile", script->getTypesFile().c_str());
        auto cond = scriptConditions.find(script->getName());
        if (cond != scriptConditions.end()) {
            if (!cond->second.first.empty()) cJSON_AddStringToObject(scriptSceneSON, "onlyWithCliParam", cond->second.first.c_str());
            if (!cond->second.second.empty()) cJSON_AddStringToObject(scriptSceneSON, "skipWithCliParam", cond->second.second.c_str());
        }
        cJSON_AddItemToArray(sceneScriptsArray, scriptSceneSON);
    }
    // Los condicionados que no se cargaron (onlyWithCliParam / skipWithCliParam) se conservan tal cual
    for (auto &s : skippedProjectScripts) {
        cJSON *scriptJSON = cJSON_CreateObject();
        cJSON_AddStringToObject(scriptJSON, "name", s.name.c_str());
        cJSON_AddStringToObject(scriptJSON, "codeFile", s.codeFile.c_str());
        cJSON_AddStringToObject(scriptJSON, "typesFile", s.typesFile.c_str());
        if (!s.cliParam.empty()) cJSON_AddStringToObject(scriptJSON, "onlyWithCliParam", s.cliParam.c_str());
        if (!s.skipParam.empty()) cJSON_AddStringToObject(scriptJSON, "skipWithCliParam", s.skipParam.c_str());
        cJSON_AddItemToArray(sceneScriptsArray, scriptJSON);
    }
    cJSON_AddItemToObject(root, "scripts", sceneScriptsArray);

    // scenes
    cJSON *scenesArray = cJSON_CreateArray();
    for (auto &scenePath : Components::get()->Scripting()->getProjectScenes()) {
        cJSON *sceneJSON = cJSON_CreateObject();
        cJSON_AddStringToObject(sceneJSON, "path", scenePath.c_str());
        cJSON_AddItemToArray(scenesArray, sceneJSON);
    }
    cJSON_AddItemToObject(root, "scenes", scenesArray);

    // sound
    cJSON *soundJSON = cJSON_CreateObject();
    cJSON_AddNumberToObject(soundJSON, "volume_fx", Config::get()->SOUND_VOLUME_FX);
    cJSON_AddNumberToObject(soundJSON, "volume_music", Config::get()->SOUND_VOLUME_MUSIC);
    cJSON_AddItemToObject(root, "sound", soundJSON);

    // editor camera setup
    {
        auto *cfg = Config::get();
        cJSON *camJSON = cJSON_CreateObject();
        cJSON_AddNumberToObject(camJSON, "mouse_sensitivity",        cfg->MOUSE_SENSITIVITY);
        cJSON_AddNumberToObject(camJSON, "mouse_pitch_ratio",        cfg->MOUSE_PITCH_RATIO);
        cJSON_AddNumberToObject(camJSON, "mouse_pan_sensitivity",    cfg->MOUSE_PAN_SENSITIVITY);
        cJSON_AddNumberToObject(camJSON, "mouse_pan_vertical_ratio", cfg->MOUSE_PAN_VERTICAL_RATIO);
        cJSON_AddNumberToObject(camJSON, "walking_speed",            cfg->WALKING_SPEED);
        cJSON_AddNumberToObject(camJSON, "strafe_speed",             cfg->STRAFE_SPEED);
        cJSON_AddNumberToObject(camJSON, "vertical_speed",           cfg->VERTICAL_SPEED);
        cJSON_AddBoolToObject(camJSON,   "zoom_to_cursor",           cfg->ZOOM_TO_CURSOR);
        cJSON_AddItemToObject(root, "camera", camJSON);
    }

    // render resolution
    auto window = Components::get()->Window();
    cJSON *resolutionJSON = cJSON_CreateObject();
    cJSON_AddNumberToObject(resolutionJSON, "width", window->getWidthRender());
    cJSON_AddNumberToObject(resolutionJSON, "height", window->getHeightRender());
    if (window->isRenderResolutionLocked()) cJSON_AddBoolToObject(resolutionJSON, "locked", true);
    cJSON_AddItemToObject(root, "resolution", resolutionJSON);

    // thread pools
    auto serializePool = [](const ThreadPool &p) -> cJSON* {
        cJSON *j = cJSON_CreateObject();
        cJSON_AddNumberToObject(j, "num_threads",             (int)p.getNumThreads());
        cJSON_AddNumberToObject(j, "max_concurrent_tasks",    (int)p.getMaxConcurrentTasks());
        cJSON_AddNumberToObject(j, "max_callbacks_per_frame", (int)p.getMaxCallbacksPerFrame());
        cJSON_AddNumberToObject(j, "max_enqueued_tasks",      (int)p.getMaxEnqueuedTasks());
        cJSON_AddNumberToObject(j, "max_enqueued_callbacks",  (int)p.getMaxEnqueuedCallbacks());
        return j;
    };
    cJSON *threadPoolsJSON = cJSON_CreateObject();
    cJSON_AddItemToObject(threadPoolsJSON, "compute", serializePool(Brakeza::get()->PoolCompute()));
    cJSON_AddItemToObject(threadPoolsJSON, "images",  serializePool(Brakeza::get()->PoolImages()));
    cJSON_AddItemToObject(root, "thread_pools", threadPoolsJSON);

    // Claves del fichero actual que este guardado no genera (p. ej. "cli_params"): se conservan tal cual en vez de perderse
    if (char *previous = Tools::ReadFile(filename)) {
        if (cJSON *old = cJSON_Parse(previous)) {
            for (cJSON *item = old->child; item != nullptr; ) {
                cJSON *next = item->next;
                if (item->string != nullptr && !cJSON_HasObjectItem(root, item->string)) {
                    cJSON_AddItemToObject(root, item->string, cJSON_DetachItemViaPointer(old, item));
                }
                item = next;
            }
            cJSON_Delete(old);
        }
        free(previous);
    }

    char *printed = cJSON_Print(root);
    Tools::WriteToFile(filename, printed);
    free(printed);
    cJSON_Delete(root);
}

void ProjectLoader::RemoveProjectScenes()
{
    auto scripting = Components::get()->Scripting();
    for (auto &o: scripting->getProjectScenes()) {
        scripting->RemoveProjectScene(o);
    }
}

void ProjectLoader::ApplyScriptConditions(int &added, int &removed)
{
    added = removed = 0;
    auto *scripting = Components::get()->Scripting();
    auto &current = scripting->getProjectScripts();
    std::vector<ScriptLUA*> rest(current.begin(), current.end());
    auto takeByName = [&rest](const std::string &name) -> ScriptLUA* {
        for (auto it = rest.begin(); it != rest.end(); ++it) {
            if ((*it)->getName() == name) { ScriptLUA *s = *it; rest.erase(it); return s; }
        }
        return nullptr;
    };
    std::vector<ScriptLUA*> next, toStart, toDelete;
    skippedProjectScripts.clear();
    for (const auto &e : projectScriptEntries) {
        const bool wanted = (e.cliParam.empty() || IsCliParamActive(e.cliParam)) && (e.skipParam.empty() || !IsCliParamActive(e.skipParam));
        ScriptLUA *s = takeByName(e.name);
        if (wanted) {
            if (s == nullptr) {
                s = new ScriptLUA(e.name, e.codeFile, e.typesFile);
                if (s->getScriptFilename().empty()) { delete s; continue; }
                toStart.push_back(s);
                LOG_MESSAGE("[ProjectLoader] Script '%s' loaded (conditions changed)", e.name.c_str());
            }
            next.push_back(s);
        } else {
            skippedProjectScripts.push_back(e);
            if (s != nullptr) {
                toDelete.push_back(s);
                LOG_MESSAGE("[ProjectLoader] Script '%s' unloaded (conditions changed)", e.name.c_str());
            }
        }
    }
    for (auto *s : rest) next.push_back(s);   // añadidos a mano en el editor, fuera del fichero de proyecto: se quedan al final

    const bool running = scripting->isExecuting();
    for (auto *s : toDelete) {
        if (running) s->RunGlobal("onEnd");
        delete s;
    }
    current = next;
    scripting->rebuildScriptIndex();
    for (auto *s : toStart) {
        s->ReloadGlobals();
        if (running) s->RunGlobal("onStart");
    }
    added = static_cast<int>(toStart.size());
    removed = static_cast<int>(toDelete.size());
}

void ProjectLoader::RemoveProjectScripts()
{
    auto scripting = Components::get()->Scripting();
    for (auto &o: scripting->getProjectScripts()) {
        scripting->RemoveProjectScript(o);
    }
}

void ProjectLoader::CloseCurrentProject()
{
    LOG_MESSAGE("[ProjectLoader] Closing current project...");

    auto scripting = Components::get()->Scripting();

    if (scripting->getCurrentScene() != nullptr) {
        SceneLoader::ClearWorld();
    }

    scripting->StopLUAScripts();
    auto projectScripts = scripting->getProjectScripts();
    for (auto *s : projectScripts) {
        scripting->RemoveProjectScript(s);
    }

    scripting->setCurrentProject(nullptr);
    FileSystemGUI::autoExpandProject = false;
}

void ProjectLoader::CreateProject(const FilePath::ProjectFile &filename)
{
    LOG_MESSAGE("Creating new project file: %s", filename.c_str());

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "name", filename.c_str());

    auto projectJsonFile = std::string(filename + ".json");

    Tools::WriteToFile(projectJsonFile, cJSON_Print(root));
}

void ProjectLoader::RemoveProject(const FilePath::ProjectFile &filename)
{
    LOG_MESSAGE("Deleting project: %s", filename.c_str());

    Tools::RemoveFile(filename);
}


