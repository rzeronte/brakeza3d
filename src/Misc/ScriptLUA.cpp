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
// Created by eduardo on 3/10/23.
//

#include <fstream>
#include "../../include/Misc/ScriptLUA.h"
#include "../../include/Cache/ScriptTypeCache.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Brakeza.h"
#include "../../include/Components/Components.h"
#include "../../include/GUI/Windows/ScriptLuaGUI.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Misc/ToolsJSON.h"
#include "../../include/Cache/ScriptDataCache.h"
#include "../../include/Render/Profiler.h"

std::map<std::string, LUATypeInfo> LUADataTypesMapping = {
    {"int", {LUADataType::INT, "int" }},
    {"float", {LUADataType::FLOAT, "float" }},
    {"string", {LUADataType::STRING, "string" }},
    {"Vertex3D", {LUADataType::VERTEX3D, "vec3" }},
};

std::mutex LUADataTypesMappingMutex;

LUATypeInfo GetLUATypeInfo(const std::string& key)
{
    std::lock_guard<std::mutex> lock(LUADataTypesMappingMutex);
    return LUADataTypesMapping[key];
}

ScriptLUA::ScriptLUA(const std::string& name, const std::string &codeScript, const std::string &typesFile)
:
    scriptFilename(codeScript),
    fileTypes(typesFile),
    name(name)
{
    LOG_MESSAGE("Loading LUA Script (%s, %s)", codeScript.c_str(), fileTypes.c_str());
    if (!Tools::FileExists(ScriptDataCache::CodePath(scriptFilename).c_str()) || !Tools::FileExists(fileTypes.c_str())) {
        LOG_ERROR("[ScriptLUA] The script cannot be loaded. Files are missing.");
        LOG_ERROR("[ScriptLUA] Trying to load '%s' and '%s'", scriptFilename.c_str(), fileTypes.c_str());
        scriptFilename.clear(); fileTypes.clear();
        return;
    }
    getCode(scriptFilename);
    ProcessFileTypes();
}

ScriptLUA::ScriptLUA(const std::string& name, const std::string &codeFile, const std::string &typesFile, const cJSON *types)
:
    scriptFilename(codeFile),
    fileTypes(typesFile),
    name(name)
{
    LOG_MESSAGE("Loading LUA Script (%s, %s)", codeFile.c_str(), fileTypes.c_str());
    if (!Tools::FileExists(ScriptDataCache::CodePath(codeFile).c_str()) || !Tools::FileExists(fileTypes.c_str())) {
        LOG_ERROR("[ScriptLUA] The script cannot be loaded. Files are missing.");
        LOG_ERROR("[ScriptLUA] Trying to load '%s' and '%s'", codeFile.c_str(), fileTypes.c_str());
        this->scriptFilename.clear(); fileTypes.clear();
        return;
    }
    getCode(scriptFilename);
    setDataTypesFromJSON(types);
    ProcessFileTypes();
}

// Como lua.script(content, env) pero con el nombre del fichero como nombre del chunk ("@ruta"): los errores de Lua y el
// muestreador de LuaJIT (jit.profile) muestran "fichero:linea" en vez de "[string]". Mismo contrato: lanza sol::error.
static void RunScriptChunk(sol::state &lua, const std::string &content, const sol::environment &env, const std::string &filename)
{
    sol::load_result lr = lua.load(content, "@" + filename);
    if (!lr.valid()) {
        sol::error err = lr;
        throw err;
    }
    sol::protected_function fn = lr;
    sol::set_environment(env, fn);
    sol::protected_function_result res = fn();
    if (!res.valid()) {
        sol::error err = res;
        throw err;
    }
}

void ScriptLUA::getCode(const std::string &script)
{
    content = scriptDataCache.getOrLoad(script);
}

void ScriptLUA::InitEnvironment(sol::environment &environment)
{
    sol::state &lua = Components::get()->Scripting()->getLua();

    try {

        RunScriptChunk(lua, content, environment, scriptFilename);

        for (const auto& type : dataTypes) {
            switch (GetLUATypeInfo(type.type).type) {
                case LUADataType::INT:
                    environment[type.name] = std::get<int>(type.value);
                    break;
                case LUADataType::FLOAT:
                    environment[type.name] = std::get<float>(type.value);
                    break;
                case LUADataType::STRING:
                    environment[type.name] = std::get<std::string>(type.value);
                    break;
                case LUADataType::VERTEX3D:
                    environment[type.name] = std::get<Vertex3D>(type.value);
                    break;
                default:
                    LOG_ERROR("[ScriptLUA] Unknown data type for '%s'", type.name.c_str());
                    break;
            }
        }

        LOG_MESSAGE("[ScriptLUA] Environment initialized for '%s'", name.c_str());
    } catch (const sol::error& e) {
        LOG_ERROR("[ScriptLUA] Error initializing environment: %s", e.what());
        throw;
    }
}

// ticks_per_second > 0: el script no se ejecuta cada frame sino ~N veces por segundo (2026-10-09).
//   · Solo onUpdate decide y acumula tiempo; postUpdate se ejecuta si y solo si onUpdate se ejecutó
//     ese frame (antes las dos llamadas sumaban al mismo acumulador: el tiempo contaba doble).
//   · onStart, onEnd y los eventos (onCollision...) se ejecutan SIEMPRE (antes también se los
//     saltaba: se perdían colisiones y el onEnd).
//   · Al ejecutarse, el script ve en Brakeza:getDeltaTime() el tiempo transcurrido desde su
//     ejecución anterior (tickDelta), no el del frame: si no, lo que integra con dt iba más lento.
namespace {
    std::unordered_map<std::string, std::vector<std::pair<Object3D *, float>>> &externalTickQueues()
    {
        static std::unordered_map<std::string, std::vector<std::pair<Object3D *, float>>> q;
        return q;
    }
}

bool ScriptLUA::PollExternalTick(float &dt) const
{
    if (paused) return false;
    if (ticksPerSecond <= 0) { dt = Brakeza::get()->getDeltaTime(); tickedThisFrame = true; return true; }
    if (!ShouldTick("onUpdate")) return false;
    dt = tickDelta;
    return true;
}

namespace {
    // Se reserva y no se libera: un sol::protected_function destruido tras cerrar el estado Lua (al salir) rompe el proceso.
    // Se vacía al parar los scripts (ClearExternalHandlers), con el estado Lua aún vivo.
    std::map<std::string, sol::protected_function> &externalHandlers()
    {
        static auto *h = new std::map<std::string, sol::protected_function>();
        return *h;
    }
}

void ScriptLUA::setExternalHandler(const std::string &scriptName, const sol::protected_function &fn)
{
    if (fn.valid()) externalHandlers()[scriptName] = fn; else externalHandlers().erase(scriptName);
}

void ScriptLUA::ClearExternalHandlers()
{
    externalHandlers().clear();
}

void ScriptLUA::RunExternalHandlers()
{
    // En el perfil sale como "[G] <script> (central)": los "[O] objeto/<script>" de cada unidad ya no existen
    auto *profiler = Profiler::get();
    const bool profileOn = profiler->isScriptDetailEnabled();
    auto &sm = profiler->getScriptMeasures();
    for (auto &h : externalHandlers()) {
        if (!h.second.valid()) continue;
        const std::string key = "[G] " + h.first + " (central)_update";
        if (profileOn) Profiler::StartMeasure(sm, key);
        auto r = h.second();
        if (profileOn) Profiler::EndMeasure(sm, key);
        if (!r.valid()) { sol::error err = r; LOG_ERROR("[ScriptLUA] external tick handler '%s': %s", h.first.c_str(), err.what()); }
    }
}

void ScriptLUA::pushExternalTick(const std::string &scriptName, Object3D *obj, float dt)
{
    externalTickQueues()[scriptName].emplace_back(obj, dt);
}

std::vector<std::pair<Object3D *, float>> ScriptLUA::takeExternalTicks(const std::string &scriptName)
{
    std::vector<std::pair<Object3D *, float>> out;
    auto &q = externalTickQueues();
    auto it = q.find(scriptName);
    if (it != q.end()) out.swap(it->second);
    return out;
}

bool ScriptLUA::ShouldTick(const std::string& func) const
{
    if (ticksPerSecond <= 0) return true;
    if (func == "onUpdate") {
        tickAccumulator += Brakeza::get()->getDeltaTime();
        const float interval = tickPeriod > 0.0f ? tickPeriod : 1.0f / static_cast<float>(ticksPerSecond);
        tickedThisFrame = tickAccumulator >= interval;
        if (tickedThisFrame) {
            tickDelta       = tickAccumulator;
            tickAccumulator = 0.0f;
        }
        return tickedThisFrame;
    }
    if (func == "postUpdate") return tickedThisFrame;
    return true;
}

namespace {
    // Mientras corre onUpdate/postUpdate de un script con ticks, Lua ve su delta acumulado
    // (Brakeza::getScriptDeltaTime). Guarda y restaura el anterior (llamadas anidadas entre scripts).
    struct ScriptDeltaScope {
        float prev;
        bool  active;
        ScriptDeltaScope(bool on, float delta) : prev(Brakeza::get()->getScriptDeltaOverride()), active(on) {
            if (active) Brakeza::get()->setScriptDeltaOverride(delta);
        }
        ~ScriptDeltaScope() { if (active) Brakeza::get()->setScriptDeltaOverride(prev); }
    };
}

void ScriptLUA::RunEnvironment(sol::environment &environment, const std::string& func, std::optional<sol::object> arg, ScriptCallbackSlot *slot) const
{
    if (paused) return;
    if (!ShouldTick(func)) return;
    ScriptDeltaScope deltaScope(ticksPerSecond > 0 && (func == "onUpdate" || func == "postUpdate"), tickDelta);

    if (!environment.valid()) {
        LOG_ERROR("[ScriptLUA] Environment is INVALID for script '%s'", scriptFilename.c_str());
        return;
    }

    try {
        if (slot != nullptr) {
            // Camino con caché (onUpdate / postUpdate de objeto): la función se resuelve una vez por entorno y se llama
            // directamente con la API de Lua (sin crear referencias ni objetos de sol en cada llamada)
            lua_State *L = environment.lua_state();
            if (!slot->resolved) {
                sol::object obj = environment[func];
                if (obj.is<sol::function>()) {
                    obj.push();
                    slot->ref = luaL_ref(L, LUA_REGISTRYINDEX);
                    slot->L = L;
                }
                slot->resolved = true;
            }
            if (slot->ref == LUA_NOREF) return;

            lua_rawgeti(L, LUA_REGISTRYINDEX, slot->ref);   // la función queda en la pila: sobrevive aunque se invalide el slot dentro de la llamada
            int nargs = 0;
            if (arg) { arg->push(); nargs = 1; }
            if (lua_pcall(L, nargs, 0, 0) != LUA_OK) {
                const char *msg = lua_tostring(L, -1);
                LOG_ERROR("[ScriptLUA] Error in function %s: %s", func.c_str(), msg ? msg : "(sin mensaje)");
                lua_pop(L, 1);
                Components::get()->Scripting()->StopLUAScripts();
            }
            return;
        }

        sol::protected_function_result result;
        {
            sol::object obj = environment[func];
            if (!obj.is<sol::function>()) {
                return;
            }
            sol::protected_function f = obj.as<sol::protected_function>();
            result = arg ? f(*arg) : f();
        }

        if (!result.valid()) {
            sol::error err = result;
            LOG_ERROR("[ScriptLUA] Error in function %s: %s", func.c_str(), err.what());
            Components::get()->Scripting()->StopLUAScripts();
        }
    } catch (const std::exception& e) {
        LOG_ERROR("[ScriptLUA] Exception accessing environment: %s", e.what());
    }
}

void ScriptLUA::ensureGlobalEnvironment()
{
    if (globalEnvironment.valid()) return;

    sol::state &lua = Components::get()->Scripting()->getLua();
    globalEnvironment = sol::environment(lua, sol::create, lua.globals());

    for (const auto& type : dataTypes) {
        switch (GetLUATypeInfo(type.type).type) {
            case LUADataType::INT:     globalEnvironment[type.name] = std::get<int>(type.value);         break;
            case LUADataType::FLOAT:   globalEnvironment[type.name] = std::get<float>(type.value);       break;
            case LUADataType::STRING:  globalEnvironment[type.name] = std::get<std::string>(type.value); break;
            case LUADataType::VERTEX3D:globalEnvironment[type.name] = std::get<Vertex3D>(type.value);    break;
            default: break;
        }
    }
}

void ScriptLUA::RunGlobal(const std::string& func)
{
    if (paused) return;
    if (!ShouldTick(func)) return;
    ScriptDeltaScope deltaScope(ticksPerSecond > 0 && (func == "onUpdate" || func == "postUpdate"), tickDelta);
    sol::state &lua = Components::get()->Scripting()->getLua();

    ensureGlobalEnvironment();

    try {
        if (!globalLoaded) {
            RunScriptChunk(lua, content, globalEnvironment, scriptFilename);
            globalLoaded = true;
            globalFuncCache.clear();
        }

        auto cacheIt = globalFuncCache.find(func);
        if (cacheIt == globalFuncCache.end()) {
            sol::object obj = globalEnvironment[func];
            sol::protected_function pf = obj.is<sol::function>()
                ? obj.as<sol::protected_function>()
                : sol::protected_function{};
            cacheIt = globalFuncCache.emplace(func, std::move(pf)).first;
        }

        if (!cacheIt->second.valid()) return;

        sol::protected_function_result result = cacheIt->second();

        if (!result.valid()) {
            sol::error err = result;
            LOG_ERROR("[ScriptLUA] Error in LUA Script %s", scriptFilename.c_str());
            LOG_ERROR("[ScriptLUA] %s", err.what());
            Components::get()->Scripting()->StopLUAScripts();
        }
    } catch (const sol::error& e) {
        LOG_ERROR("[ScriptLUA] Error in LUA Script %s", scriptFilename.c_str());
        LOG_ERROR("[ScriptLUA] %s", e.what());
        Components::get()->Scripting()->StopLUAScripts();
    }
}

void ScriptLUA::AddDataTypeEmpty(const char *name, const char *type)
{
    LUADataValue LUAValue;

    switch (GetLUATypeInfo(type).type) {
        case LUADataType::INT: {
            LUAValue = 0;
            break;
        }
        case LUADataType::FLOAT: {
            LUAValue = 0.0f;
            break;
        }
        case LUADataType::STRING: {
            LUAValue = std::string("");
            break;
        }
        case LUADataType::VERTEX3D: {
            LUAValue = Vertex3D();
            break;
        }
        default:
            break;
    }

    dataTypes.emplace_back(name, type, LUAValue);
    dataTypesDefaultValues.emplace_back(name, type, LUAValue);
}

void ScriptLUA::AddDataType(const char *name, const char *type, cJSON *value)
{
    LUADataValue LUAValue;

    switch (GetLUATypeInfo(type).type) {
        case LUADataType::INT: {
            LUAValue = cJSON_IsNumber(value) ? value->valueint
                     : (value->valuestring   ? atoi(value->valuestring) : 0);
            break;
        }
        case LUADataType::FLOAT: {
            LUAValue = cJSON_IsNumber(value) ? static_cast<float>(value->valuedouble)
                     : (value->valuestring   ? static_cast<float>(atof(value->valuestring)) : 0.0f);
            break;
        }
        case LUADataType::STRING: {
            LUAValue = std::string(value->valuestring ? value->valuestring : "");
            break;
        }
        case LUADataType::VERTEX3D: {
            LUAValue = ToolsJSON::getVertex3DByJSON(value);
            break;
        }
        default:
            break;
    }

    dataTypes.emplace_back(name, type, LUAValue);
    dataTypesDefaultValues.emplace_back(name, type, LUAValue);
}

bool ScriptLUA::hasDataType(const char *name, const char *type) const
{
    for (const auto& t: dataTypes) {
        if (t.name == name && t.type == type) {
            return true;
        }
    }

    return false;
}

void ScriptLUA::ReloadGlobals()
{
    LOG_MESSAGE("[ScriptLUA] Reloading LUA Global Environment (%s)", this->fileTypes.c_str());

    ensureGlobalEnvironment();

    for (const auto& type : dataTypes) {
        LOG_MESSAGE("[ScriptLUA] Setting variable => Script: '%s', Name: '%s'", this->getName().c_str(), type.name.c_str());
        switch (GetLUATypeInfo(type.type).type) {
            case LUADataType::INT:     globalEnvironment[type.name] = std::get<int>(type.value);         break;
            case LUADataType::FLOAT:   globalEnvironment[type.name] = std::get<float>(type.value);       break;
            case LUADataType::STRING:  globalEnvironment[type.name] = std::get<std::string>(type.value); break;
            case LUADataType::VERTEX3D:globalEnvironment[type.name] = std::get<Vertex3D>(type.value);    break;
            default: break;
        }
    }
}

void ScriptLUA::ReloadEnvironment(sol::environment &environment)
{
    LOG_MESSAGE("[ScriptLUA] Reloading LUA Environment (%s)", this->fileTypes.c_str());

    ProcessFileTypes();
    sol::state &lua = Components::get()->Scripting()->getLua();

    try {
        RunScriptChunk(lua, content, environment, scriptFilename);
    } catch (const sol::error& e) {
        LOG_ERROR("[ScriptLUA] Error loading script: %s", e.what());
        return;
    }

    for (const auto& type : dataTypes) {
        switch (GetLUATypeInfo(type.type).type) {
            case LUADataType::INT:
                environment[type.name] = std::get<int>(type.value);
                break;
            case LUADataType::FLOAT:
                environment[type.name] = std::get<float>(type.value);
                break;
            case LUADataType::STRING:
                environment[type.name] = std::get<std::string>(type.value);
                break;
            case LUADataType::VERTEX3D:
                environment[type.name] = std::get<Vertex3D>(type.value);
                break;
        }
    }
}

void ScriptLUA::applyTypeToEnvironment(const ScriptLUATypeData& type)
{
    switch (GetLUATypeInfo(type.type).type) {
        case LUADataType::INT:    globalEnvironment[type.name] = std::get<int>(type.value);      break;
        case LUADataType::FLOAT:  globalEnvironment[type.name] = std::get<float>(type.value);    break;
        case LUADataType::STRING: globalEnvironment[type.name] = std::get<std::string>(type.value); break;
        case LUADataType::VERTEX3D: globalEnvironment[type.name] = std::get<Vertex3D>(type.value); break;
        default: break;
    }
}

void ScriptLUA::ProcessFileTypes()
{
    if (!Tools::FileExists(fileTypes.c_str())) {
        LOG_ERROR("[ScriptLUA] The script cannot be loaded. Files are missing.");
        LOG_ERROR("[ScriptLUA] Trying to load '%s'", fileTypes.c_str());
        return;
    }

    const std::string& contentFile = scriptTypeCache.getOrLoad(fileTypes);
    LOG_MESSAGE("[ScriptLUA] Parsing attributes from: '%s'", fileTypes.c_str());

    cJSON *root = cJSON_Parse(contentFile.c_str());
    if (!root) {
        LOG_ERROR("[ScriptLUA] Failed to parse JSON: '%s'", fileTypes.c_str());
        return;
    }

    setName(cJSON_GetObjectItemCaseSensitive(root, "name")->valuestring);
    setDataTypesFromJSON(cJSON_GetObjectItemCaseSensitive(root, "types"));

    cJSON *typeJSON = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (typeJSON && typeJSON->valuestring) {
        type = (strcmp(typeJSON->valuestring, "Global") == 0) ? SCRIPT_GLOBAL : SCRIPT_OBJECT;
    }

    cJSON *tpsJSON = cJSON_GetObjectItemCaseSensitive(root, "ticks_per_second");
    if (tpsJSON && cJSON_IsNumber(tpsJSON)) {
        setTicksPerSecond(tpsJSON->valueint);
    }

    cJSON_Delete(root);
}

void ScriptLUA::setDataTypesFromJSON(const cJSON *typesJSON)
{
    cJSON *currentType;
    cJSON_ArrayForEach(currentType, typesJSON) {
        auto name = cJSON_GetObjectItemCaseSensitive(currentType, "name")->valuestring;
        auto type = cJSON_GetObjectItemCaseSensitive(currentType, "type")->valuestring;
        auto value = cJSON_GetObjectItemCaseSensitive(currentType, "value");

        if (!hasDataType(name, type)){
            AddDataType(name, type, value);
            LOG_MESSAGE("[ScriptLUA] Loading script variable: '%s': %s => %s", getName().c_str(), name, type);
        } else {
            LOG_MESSAGE("[ScriptLUA] Keeping script variable: '%s': %s => %s", getName().c_str(), name, type);
        }
    }
}


std::string ScriptLUA::dataTypesFileFor(std::string basicString)
{
    return RemoveFilenameExtension(basicString) + ".json";
}

std::string ScriptLUA::RemoveFilenameExtension(std::string& filename)
{
    size_t dotPosition = filename.find_last_of('.');

    if (dotPosition != std::string::npos) {
        return filename.substr(0, dotPosition);
    }

    return filename;
}

void ScriptLUA::setName(const std::string &value)
{
    name = value;
}

void ScriptLUA::RemoveDataType(const ScriptLUATypeData& data)
{
    for (auto it = dataTypes.begin(); it != dataTypes.end(); ++it) {
        if (it->name == data.name) {
            dataTypes.erase(it);
            return;
        }
    }
}

void ScriptLUA::UpdateFileTypes() const
{
    LOG_MESSAGE("Updating types file (%s)", this->fileTypes.c_str());
    char *output_string = cJSON_Print(getTypesJSON());

    Tools::WriteToFile(this->fileTypes, output_string);

    free(output_string);
}

void ScriptLUA::UpdateScriptCodeWith(const std::string& content) const
{
    LOG_MESSAGE("Writing content in file (%s)", scriptFilename.c_str());

    std::ofstream file(this->scriptFilename, std::ios::trunc);

    if (!file.is_open()) {
        std::cerr << "ScriptLUA: Error opening file " << scriptFilename << std::endl;
        exit(-1);
    }

    file << content;
    file.close();

    if (file.fail()) {
        LOG_MESSAGE("ScriptLUA: Error writing to file %s", fileTypes.c_str());
        exit(-1);
    }

    LOG_MESSAGE("Done!");
}

void ScriptLUA::ReloadScriptCode()
{
    getCode(scriptFilename);
}

void ScriptLUA::setPaused(bool value)
{
    LOG_MESSAGE("Script %s has been paused to %d", scriptFilename.c_str(), value);
    paused = value;
}

void ScriptLUA::setGlobalLoaded(bool value)
{
    globalLoaded = value;
    if (!value) globalFuncCache.clear();
}

void ScriptLUA::DrawImGuiProperties()
{
    ScriptLuaGUI::DrawPropertiesGUI(this);
}

cJSON *ScriptLUA::getTypesJSON() const
{
    cJSON *scriptJSON = cJSON_CreateObject();

    cJSON_AddStringToObject(scriptJSON, "codeFile", scriptFilename.c_str());
    cJSON_AddStringToObject(scriptJSON, "typesFile", fileTypes.c_str());
    cJSON_AddStringToObject(scriptJSON, "name", getName().c_str());
    cJSON_AddStringToObject(scriptJSON, "type", type == SCRIPT_GLOBAL ? "Global" : "Object");
    cJSON_AddNumberToObject(scriptJSON, "ticks_per_second", ticksPerSecond);
    if (!information.empty())
        cJSON_AddStringToObject(scriptJSON, "information", information.c_str());

    cJSON *typesArray = cJSON_CreateArray();
    for (auto dataType : getDataTypes()) {
        cJSON *typeJSON = cJSON_CreateObject();
        cJSON_AddStringToObject(typeJSON, "name", dataType.name.c_str());
        cJSON_AddStringToObject(typeJSON, "type", dataType.type.c_str());

        std::string name = dataType.name + "("+ dataType.type +")";
        switch (GetLUATypeInfo(dataType.type).type) {
            case LUADataType::INT: {
                int valueInt = std::get<int>(dataType.value);
                cJSON_AddNumberToObject(typeJSON, "value", valueInt);
                break;
            }
            case LUADataType::STRING: {
                std::string valueString = std::get<std::string>(dataType.value);
                cJSON_AddStringToObject(typeJSON, "value", valueString.c_str());
                break;
            }
            case LUADataType::FLOAT: {
                float valueFloat = std::get<float>(dataType.value);
                cJSON_AddNumberToObject(typeJSON, "value", valueFloat);
                break;
            }
            case LUADataType::VERTEX3D: {
                auto valueVertex = std::get<Vertex3D>(dataType.value);
                cJSON_AddItemToObject(typeJSON, "value", ToolsJSON::Vertex3DToJSON(valueVertex));

                break;
            }
            default:
                std::cerr << "Unknown data typeJSON." << std::endl;
        }
        cJSON_AddItemToArray(typesArray, typeJSON);
    }

    cJSON_AddItemToObject(scriptJSON, "types", typesArray);

    return scriptJSON;
}

void ScriptLUA::setType(ScriptType value)
{
    this->type = value;
}