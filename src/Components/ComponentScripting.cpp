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
// Created by Eduardo on 30/01/2025.
//

#include "../../include/Render/UndoManager.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Components/ComponentScripting.h"
#include "../../include/Loaders/ProjectLoader.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Brakeza.h"
#include "../../include/Render/Profiler.h"
#include "../../include/GUI/Windows/ScriptLuaGUI.h"
#include "../../include/LUA/BrakezaLuaBridge.h"
#include "../../include/LUA/ObjectFactory.h"
#include "../../include/Loaders/SceneLoader.h"

void ComponentScripting::onStart()
{
    Component::onStart();
    InitLUATypes();
}

void ComponentScripting::preUpdate()
{
    Component::preUpdate();

    // Barrido de escenas retiradas (ver retireScene): las que ya no tienen ningun
    // ThreadJob en vuelo referenciandolas se liberan aqui. Mismo patron que
    // ComponentRender::DeleteRemovedObjects para Object3D.
    for (auto it = scenesPendingDelete.begin(); it != scenesPendingDelete.end(); ) {
        if ((*it)->canBeDeletedNow()) {
            delete *it;
            it = scenesPendingDelete.erase(it);
        } else {
            ++it;
        }
    }
}

void ComponentScripting::retireScene(Scene *scene)
{
    if (scene == nullptr) return;

    // No se puede borrar de golpe por dos motivos distintos:
    // 1) ThreadJobLoadObject/ReadSceneScript/ReadSceneShaders guardan un Scene* crudo y lo
    //    tocan en su fnCallback(), que corre en un salto async posterior a su construccion
    //    (ver ThreadPool::enqueueWithMainThreadCallback) -- Scene::hasPendingJobs().
    // 2) Object3D::~Object3D() llama a scene->removeObject(this) si el objeto tenia esta
    //    escena asignada, y ese delete va diferido un frame completo
    //    (ComponentRender::DeleteRemovedObjects) tras marcarse removed=true -- puede seguir
    //    pendiente aunque ya no quede ningun ThreadJob en vuelo. Scene::hasLiveObjects().
    // Sin ninguno de los dos pendiente (el caso normal) el comportamiento es identico a un
    // delete directo.
    if (scene->canBeDeletedNow()) {
        delete scene;
    } else {
        scenesPendingDelete.push_back(scene);
    }
}

void ComponentScripting::onUpdate()
{
    if (!isEnabled()) return;

    if (stateScripts == Config::LUA_PLAY) {
        // La matriz de cámara (UBO) la refresca ComponentRender::onUpdate, que va DESPUÉS de los scripts: lo que un script dibuja
        // directo (tinte/contorno de edificios...) usaba la de la trama anterior y, con la cámara moviéndose, iba un frame retrasado.
        Components::get()->Render()->UpdateCameraUBO();
        if (scriptConditionsPending) {
            scriptConditionsPending = false;
            int added = 0, removed = 0;
            ProjectLoader::ApplyScriptConditions(added, removed);
            LOG_MESSAGE("[Scripting] Script conditions applied: %d loaded, %d unloaded", added, removed);
        }
        RunScripts();
        // El CrowdSolver ya NO corre aqui: tras los scripts globales aun faltan los de objeto (UnitController...), que corren en
        // ComponentRender::onUpdateSceneObjects; el solver va justo despues de ellos (ver alli) para corregir la posicion final del fotograma.
    }
}

void ComponentScripting::postUpdate()
{
    Component::postUpdate();
    if (stateScripts == Config::LUA_PLAY) {
        RunPostUpdateScripts();
    }
}

void ComponentScripting::onEnd()
{
}

void ComponentScripting::onSDLPollEvent(SDL_Event *event, bool &finish)
{
}

void ComponentScripting::PlayLUAScripts()
{
    LOG_MESSAGE("[Scripting] Start scripts execution...");
    UndoManager::get().clear();   // los scripts mueven objetos: lo anterior ya no vale

    Components::get()->Camera()->setEnabled(false);
    Components::get()->Scripting()->setEnabled(true);
    Components::get()->Input()->setEnabled(false);
    Components::get()->Render()->setSelectedObject(nullptr);
    Components::get()->Collisions()->setEnabled(true);

    onStartScripts();

    stateScripts = Config::LuaStateScripts::LUA_PLAY;
}

void ComponentScripting::StopLUAScripts()
{
    LOG_MESSAGE("LUA Scripts state changed to STOP");
    ScriptLUA::ClearExternalHandlers();

    Components::get()->Camera()->setEnabled(true);
    Components::get()->Scripting()->setEnabled(false);
    Components::get()->Input()->setEnabled(true);
    Components::get()->Input()->setMouseEnabled(true);
    Components::get()->Input()->setKeyboardEnabled(true);
    Components::get()->Collisions()->setEnabled(false);
    Components::get()->Window()->setImGuiMouse();

    for (auto &script : projectScripts) {
        script->setGlobalLoaded(false);
    }
    for (auto &script : sceneScripts) {
        script->setGlobalLoaded(false);
    }

    stateScripts = Config::LuaStateScripts::LUA_STOP;
}

void ComponentScripting::ReloadLUAScripts()
{
    LOG_MESSAGE("Reloading LUA Scripts...");

    auto &lua = Components::get()->Scripting()->getLua();
    lua.collect_garbage();

    for (auto &s : projectScripts) {
        s->ReloadScriptCode();
    }

    for (auto &s : sceneScripts) {
        s->ReloadScriptCode();
    }

    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto &object : sceneObjects) {
        object->ReloadScriptsCode();
        object->ReloadScriptsEnvironment();
    }

    ReloadScriptGlobals();
}

void ComponentScripting::ReloadScriptEnvironment(const std::string &name)
{
    auto it = scriptsByName.find(name);
    if (it == scriptsByName.end()) {
        LOG_ERROR("[Scripting] ReloadScriptEnvironment: script '%s' not found", name.c_str());
        return;
    }

    ScriptLUA *script = it->second;
    LOG_MESSAGE("[Scripting] ReloadScriptEnvironment: reloading '%s'", name.c_str());

    script->RunGlobal("onEnd");
    script->ReloadScriptCode();
    script->setGlobalLoaded(false);
    script->ReloadGlobals();
    script->RunGlobal("onStart");
}

void ComponentScripting::AddProjectScene(const std::string &value)
{
    LOG_MESSAGE("[Scripting] Adding scene '%s' to Project...", value.c_str());

    if (std::find(projectScenes.begin(), projectScenes.end(), value) == projectScenes.end()) {
        projectScenes.push_back(value);
    }
}

void ComponentScripting::AddSceneLUAScript(ScriptLUA *script)
{
    if (script->getScriptFilename().empty()) {
        delete script;
        LOG_ERROR("[Scripting] Script refused...Deleting!");
        return;
    }

    sceneScripts.push_back(script);
    rebuildScriptIndex();
    ReloadScriptGlobals();
}

void ComponentScripting::AddProjectLUAScript(ScriptLUA *script)
{
    if (script->getScriptFilename().empty()) {
        delete script;
        LOG_ERROR("[Scripting] Script refused...Deleting!");
        return;
    }

    projectScripts.push_back(script);
    rebuildScriptIndex();
    ReloadScriptGlobals();
}

void ComponentScripting::ReloadScriptGlobals()
{
    for (auto &script : projectScripts) {
        script->ReloadGlobals();
    }

    for (auto &script : sceneScripts) {
        script->ReloadGlobals();
    }
}

void ComponentScripting::RunProjectScriptsOnStart()
{
    for (auto &script : projectScripts) {
        script->RunGlobal("onStart");
    }
}

void ComponentScripting::RemoveSceneScript(ScriptLUA *script)
{
    LOG_MESSAGE("[Scripting] Removing SceneScript '%s'...", script->scriptFilename.c_str());

    for (auto it = sceneScripts.begin(); it != sceneScripts.end(); ++it) {
        if ((*it)->scriptFilename == script->scriptFilename) {
            delete *it;
            sceneScripts.erase(it);
            rebuildScriptIndex();
            return;
        }
    }
}

void ComponentScripting::RemoveProjectScene(const std::string &scenePath)
{
    LOG_MESSAGE("[Scripting] Removing project scene %s", scenePath.c_str());

    for (auto it = projectScenes.begin(); it != projectScenes.end(); ++it) {
        if (*it == scenePath) {
            projectScenes.erase(it);
            return;
        }
    }}

void ComponentScripting::RemoveProjectScript(ScriptLUA *script)
{
    LOG_MESSAGE("Removing PROJECT script %s", script->scriptFilename.c_str());

    for (auto it = projectScripts.begin(); it != projectScripts.end(); ++it) {
        if ((*it)->scriptFilename == script->scriptFilename) {
            delete *it;
            projectScripts.erase(it);
            rebuildScriptIndex();
            return;
        }
    }
}

void ComponentScripting::onStartScripts() const
{
    for (auto script : projectScripts) {
        script->RunGlobal("onStart");
    }

    for (auto script : sceneScripts) {
        script->RunGlobal("onStart");
    }

    auto sceneObjects = Brakeza::get()->copySceneObjects();
    for (auto object : sceneObjects) {
        object->RunStartScripts();
    }
}

void ComponentScripting::RunScripts() const
{
    auto* profiler   = Profiler::get();
    bool  profileOn  = profiler->isScriptDetailEnabled();
    auto& sm         = profiler->getScriptMeasures();

    for (auto &script : projectScripts) {
        if (profileOn) {
            const std::string key = "[G] " + script->getName() + "_update";
            Profiler::StartMeasure(sm, key);
            script->RunGlobal("onUpdate");
            Profiler::EndMeasure(sm, key);
            Profiler::CountTick(sm, key, script->getTicksPerSecond(), script->didTickThisFrame());
        } else {
            script->RunGlobal("onUpdate");
        }
    }

    for (auto &script : sceneScripts) {
        if (profileOn) {
            const std::string key = "[S] " + script->getName() + "_update";
            Profiler::StartMeasure(sm, key);
            script->RunGlobal("onUpdate");
            Profiler::EndMeasure(sm, key);
            Profiler::CountTick(sm, key, script->getTicksPerSecond(), script->didTickThisFrame());
        } else {
            script->RunGlobal("onUpdate");
        }
    }
}

void ComponentScripting::RunPostUpdateScripts() const
{
    auto* profiler   = Profiler::get();
    bool  profileOn  = profiler->isScriptDetailEnabled();
    auto& sm         = profiler->getScriptMeasures();

    for (auto &script : projectScripts) {
        if (profileOn) {
            const std::string key = "[G] " + script->getName() + "_post";
            Profiler::StartMeasure(sm, key);
            script->RunGlobal("postUpdate");
            Profiler::EndMeasure(sm, key);
        } else {
            script->RunGlobal("postUpdate");
        }
    }

    for (auto &script : sceneScripts) {
        if (profileOn) {
            const std::string key = "[S] " + script->getName() + "_post";
            Profiler::StartMeasure(sm, key);
            script->RunGlobal("postUpdate");
            Profiler::EndMeasure(sm, key);
        } else {
            script->RunGlobal("postUpdate");
        }
    }
}

// require(): con un proyecto que tenga assets propios, sus scripts se buscan antes que los del core ("../assets/scripts/")
void ComponentScripting::UpdateScriptSearchPath()
{
    std::string path = "../assets/scripts/?.lua;../assets/scripts/?/init.lua";
    const std::string root = AssetPaths::GetProjectRoot();
    if (!root.empty()) {
        path = root + "scripts/?.lua;" + root + "scripts/?/init.lua;" + path;
    }
    if (Config::get()->PRECOMPILED_SCRIPTS) {
        // Build sin código fuente: require() carga el bytecode "<x>.luac" (luaL_loadfile acepta ficheros binarios)
        std::string compiled;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find(';', start);
            if (end == std::string::npos) end = path.size();
            std::string entry = path.substr(start, end - start);
            if (entry.size() > 4 && entry.compare(entry.size() - 4, 4, ".lua") == 0) entry += "c";
            if (!entry.empty()) compiled += (compiled.empty() ? "" : ";") + entry;
            start = end + 1;
        }
        path = compiled;
    }
    lua["package"]["path"] = path;
}

void ComponentScripting::InitLUATypes()
{
    LOG_MESSAGE("[Scripting] Init LUA Global types");

    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::table, sol::lib::string, sol::lib::package, sol::lib::io, sol::lib::coroutine);
#if defined(SOL_LUAJIT)
    // LuaJIT: jit.* (opt, profile: muestreo de scripts), ffi y bit
    lua.open_libraries(sol::lib::jit, sol::lib::ffi, sol::lib::bit32);
    // Con los limites por defecto (maxtrace=1000, maxmcode=512 KB) el codigo de las IAs llena la cache de trazas, LuaJIT la
    // vacia y vuelve a compilar una y otra vez: medido en la batalla 100v100, ~11 % del frame compilando; con estos limites 4 %
    // y el frame baja de ~46 a ~40 ms (2026-10-14).
    lua.script("jit.opt.start('maxtrace=4000', 'maxrecord=8000', 'maxmcode=8192', 'sizemcode=128', 'maxside=400', 'maxsnap=2000')");
#else
    // Lua 5.2 (builds sin LuaJIT, p. ej. Linux con la Lua del sistema): no hay setfenv/getfenv. Se emulan con el upvalue _ENV
    // para los scripts que cambian el entorno de sus funciones. Cada función recibe su propia celda _ENV la primera vez, para
    // que cambiar el entorno de una no cambie el de las demás del mismo fichero.
    lua.open_libraries(sol::lib::debug);
    lua.script(R"LUA(
local dbg = debug
local function envIndex(fn)
    local i = 1
    while true do
        local name = dbg.getupvalue(fn, i)
        if name == "_ENV" then return i end
        if name == nil then return nil end
        i = i + 1
    end
end
local function target(f, level)
    if type(f) == "function" then return f end
    local info = dbg.getinfo((f or 1) + level, "f")
    return info and info.func
end
local own = setmetatable({}, { __mode = "k" })
function setfenv(f, env)
    local fn = target(f, 2)
    if fn == nil then return nil end
    local i = envIndex(fn)
    if i == nil then return fn end
    if not own[fn] then
        local cell = env
        dbg.upvaluejoin(fn, i, function() return cell end, 1)
        own[fn] = true
    end
    dbg.setupvalue(fn, i, env)
    return fn
end
function getfenv(f)
    local fn = target(f, 2)
    if fn == nil then return _G end
    local i = envIndex(fn)
    if i == nil then return _G end
    local _, v = dbg.getupvalue(fn, i)
    return v
end
)LUA");
#endif
    UpdateScriptSearchPath();

    // Assets de proyecto (AssetPaths): io.open resuelve la ruta (la carpeta de assets del proyecto primero, el core de respaldo) y los scripts
    // tienen Assets.resolve(ruta) / Assets.projectRoot(). Sin proyecto con assets propios todo se comporta como siempre.
    {
        auto assets = lua.create_named_table("Assets");
        assets.set_function("resolve", [](const std::string &p) { return AssetPaths::Resolve(p); });
        assets.set_function("projectRoot", []() { return AssetPaths::GetProjectRoot(); });
        lua.script("do local open, resolve = io.open, Assets.resolve; io.open = function(path, mode) return open(resolve(path), mode) end end");
    }

    LUAIntegration(lua);

    lua["Brakeza"] = Brakeza::get();
    lua["Components"] = Components::get();
    lua.set_function("print", static_cast<void(*)(const char*, ...)>(&Logging::Message));
}

void ComponentScripting::rebuildScriptIndex()
{
    scriptsByName.clear();
    for (auto &s : sceneScripts) {
        scriptsByName[s->getName()] = s;
    }
    // project scripts take priority over scene scripts on same name
    for (auto &s : projectScripts) {
        scriptsByName[s->getName()] = s;
    }
}

sol::object ComponentScripting::getGlobalScriptVar(const std::string& scriptName, const char *varName)
{
    auto it = scriptsByName.find(scriptName);
    if (it != scriptsByName.end()) {
        return it->second->getGlobalEnvironment()[varName];
    }
    return sol::nil;
}

void ComponentScripting::setGlobalScriptVar(const std::string& scriptName, const char *varName, sol::object value)
{
    auto it = scriptsByName.find(scriptName);
    if (it != scriptsByName.end()) {
        it->second->getGlobalEnvironment()[varName] = value;
    }
}

void ComponentScripting::callGlobalScriptFunction(const std::string& scriptName, const char *funcName, sol::variadic_args args)
{
    auto it = scriptsByName.find(scriptName);
    if (it == scriptsByName.end()) return;
    sol::object fn = it->second->getGlobalEnvironment()[funcName];
    if (!fn.valid() || fn.get_type() != sol::type::function) return;
    sol::protected_function pf = fn;
    std::vector<sol::object> argVec(args.begin(), args.end());
    auto result = pf(sol::as_args(argVec));
    if (!result.valid()) {
        sol::error err = result;
        LOG_ERROR("[Scripting] callGlobalScriptFunction %s::%s — %s", scriptName.c_str(), funcName, err.what());
    }
}

void ComponentScripting::CreateScriptLUAFile(const FilePath::ScriptFile& path, ScriptType scriptType)
{
    LOG_MESSAGE("[Scripting] Creating new Script in '%s'...", path.c_str());

    FilePath::ScriptFile codeFile(path.str() + ".lua");
    FilePath::TypesFile typesFile(path.str() + ".json");
    auto name = Tools::getFilenameWithoutExtension(codeFile);

    auto content = Tools::ReadFile(Config::get()->TEMPLATE_SCRIPT);
    Tools::WriteToFile(codeFile, content);

    auto typesFileJson = CreateEmptyTypesFileJSON(name, codeFile, typesFile, scriptType);
    char* typesStr = cJSON_Print(typesFileJson);
    Tools::WriteToFile(typesFile, typesStr);
    free(typesStr);

    free(content);
}

static sol::table cjsonToLua(sol::state &lua, cJSON *node)
{
    sol::table t = lua.create_table();
    cJSON *child = node->child;
    int arrayIdx = 1;
    while (child) {
        sol::object val;
        if (cJSON_IsObject(child) || cJSON_IsArray(child)) {
            val = cjsonToLua(lua, child);
        } else if (cJSON_IsString(child)) {
            val = sol::make_object(lua, std::string(child->valuestring));
        } else if (cJSON_IsBool(child)) {
            val = sol::make_object(lua, (bool)child->valueint);
        } else if (cJSON_IsNumber(child)) {
            val = sol::make_object(lua, child->valuedouble);
        } else {
            val = sol::make_object(lua, sol::nil);
        }

        if (cJSON_IsArray(node)) {
            t[arrayIdx++] = val;
        } else {
            t[child->string] = val;
        }
        child = child->next;
    }
    return t;
}

static cJSON* luaTableToJSON(const sol::table& t) {
    cJSON* obj = cJSON_CreateObject();
    for (auto& pair : t) {
        sol::object key = pair.first;
        sol::object val = pair.second;
        if (key.get_type() != sol::type::string) continue;
        std::string k = key.as<std::string>();
        switch (val.get_type()) {
            case sol::type::boolean:
                cJSON_AddBoolToObject(obj, k.c_str(), val.as<bool>());
                break;
            case sol::type::number:
                cJSON_AddNumberToObject(obj, k.c_str(), val.as<double>());
                break;
            case sol::type::string:
                cJSON_AddStringToObject(obj, k.c_str(), val.as<std::string>().c_str());
                break;
            case sol::type::table:
                cJSON_AddItemToObject(obj, k.c_str(), luaTableToJSON(val.as<sol::table>()));
                break;
            default:
                break;
        }
    }
    return obj;
}

void ComponentScripting::saveJSON(const std::string& path, sol::table data) {
    // loadJSON lee con Tools::ReadFile, que resuelve la ruta (assets del proyecto primero, core de respaldo); el guardado tiene que
    // escribir en ESE mismo fichero. Con la ruta literal, un fichero que existe en la carpeta del proyecto (config_data.json...) se leia
    // de alli pero se guardaba en la copia del core, y los cambios guardados no volvian a verse al reiniciar.
    const std::string target = AssetPaths::Resolve(path);
    cJSON* root = luaTableToJSON(data);
    char* str = cJSON_Print(root);
    if (str) {
        Tools::WriteToFile(target, str);
        free(str);
    }
    cJSON_Delete(root);
    LOG_MESSAGE("[ComponentScripting] saveJSON: wrote %s", target.c_str());
}

sol::table ComponentScripting::loadJSON(const std::string &path)
{
    auto *raw = Tools::ReadFile(path.c_str());
    if (!raw) {
        LOG_ERROR("[ComponentScripting] loadJSON: cannot read %s",  path.c_str());
        return lua.create_table();
    }
    cJSON *root = cJSON_Parse(raw);
    free(raw);
    if (!root) {
        LOG_ERROR("[ComponentScripting] loadJSON: parse error in ", path.c_str());
        return lua.create_table();
    }
    sol::table result = cjsonToLua(lua, root);
    cJSON_Delete(root);
    return result;
}

cJSON* ComponentScripting::CreateEmptyTypesFileJSON(const std::string &name, const FilePath::ScriptFile &codeFile, const FilePath::TypesFile &typesFile, ScriptType scriptType)
{
    cJSON* root = cJSON_CreateObject();

    cJSON_AddStringToObject(root, "codeFile", codeFile.c_str());
    cJSON_AddStringToObject(root, "typesFile", typesFile.c_str());
    cJSON_AddStringToObject(root, "name", name.c_str());
    cJSON_AddStringToObject(root, "type", scriptType == SCRIPT_GLOBAL ? "Global" : "Object");

    cJSON_AddArrayToObject(root, "types");

    return root;
}

void ComponentScripting::RemoveScriptLUAFile(const FilePath::ScriptFile& path)
{
    auto meta = ScriptLuaGUI::ExtractScriptMetainfo(path);

    Tools::RemoveFile(meta.codeFile);
    Tools::RemoveFile(meta.typesFile);
}

void ComponentScripting::MoveSceneScriptUp(ScriptLUA* script)
{
    if (!script || sceneScripts.size() < 2) return;
    auto it = std::find(sceneScripts.begin(), sceneScripts.end(), script);
    if (it == sceneScripts.end() || it == sceneScripts.begin()) return;     // No encontrado o ya está arrib
    std::iter_swap(it, it - 1);                                         // Intercambia con el anterior
}

void ComponentScripting::MoveSceneScriptDown(ScriptLUA* script)
{
    if (!script || sceneScripts.size() < 2) return;
    auto it = std::find(sceneScripts.begin(), sceneScripts.end(), script);
    if (it == sceneScripts.end() || it == sceneScripts.end() - 1) return;   // No encontrado o ya está abajo
    std::iter_swap(it, it + 1);                                         // Intercambia con el siguiente
}

void ComponentScripting::MoveProjectScriptUp(ScriptLUA* script)
{
    if (!script || projectScripts.size() < 2) return;
    auto it = std::find(projectScripts.begin(), projectScripts.end(), script);
    if (it == projectScripts.end() || it == projectScripts.begin()) return;     // No encontrado o ya está arrib
    std::iter_swap(it, it - 1);                                         // Intercambia con el anterior
}

void ComponentScripting::MoveProjectScriptDown(ScriptLUA* script)
{
    if (!script || projectScripts.size() < 2) return;
    auto it = std::find(projectScripts.begin(), projectScripts.end(), script);
    if (it == projectScripts.end() || it == projectScripts.end() - 1) return;   // No encontrado o ya está abajo
    std::iter_swap(it, it + 1);                                         // Intercambia con el siguiente
}

bool ComponentScripting::hasProjectScene(const std::string& filePath)
{
    return std::find(projectScenes.begin(), projectScenes.end(), filePath) != projectScenes.end();
}

void ComponentScripting::setCurrentScene(Scene *value)
{
    for (auto *s : loadedScenes) retireScene(s);
    loadedScenes.clear();
    if (value != nullptr)
        loadedScenes.push_back(value);
}

void ComponentScripting::addScene(Scene *scene)
{
    loadedScenes.push_back(scene);
}

void ComponentScripting::removeScene(const std::string &name)
{
    for (auto it = loadedScenes.begin(); it != loadedScenes.end(); ++it) {
        if ((*it)->getName() == name) {
            retireScene(*it);
            loadedScenes.erase(it);
            return;
        }
    }
}

Scene *ComponentScripting::getSceneByName(const std::string &name) const
{
    for (auto *s : loadedScenes) {
        if (s->getName() == name) return s;
    }
    return nullptr;
}

void ComponentScripting::setCurrentProject(Project *value)
{
    delete currentProject;
    currentProject = value;
}