/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/LUA/PluginManager.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "../../include/LUA/BrakezaPlugin.h"
#include "../../include/Misc/Logging.h"
#include "../../include/Misc/cJSON.h"

#if defined(__GNUC__)
#include <cxxabi.h>
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

std::vector<PluginManager::Plugin> PluginManager::plugins;
std::vector<std::string> PluginManager::disabled;
std::string PluginManager::folder;
sol::state *PluginManager::luaState = nullptr;

namespace {
    static_assert(PluginManager::API_VERSION == BZ_PLUGIN_API_VERSION, "PluginManager::API_VERSION y BZ_PLUGIN_API_VERSION deben coincidir");

    using RegisterFn      = void (*)(sol::state *);
    using VersionFn       = int (*)();
    using InfoFn          = const BzPluginInfo *(*)();
    using CountersFn      = int (*)(BzPluginCounter *, int);
    using CounterEnableFn = int (*)(const char *, int);
    using CountersResetFn = void (*)();

    // Handles por ruta: cada DLL se carga una vez aunque se recree el interprete (reinicio de escena).
    std::map<std::string, void *> handles;

    void *Symbol(void *handle, const char *name)
    {
        if (handle == nullptr) return nullptr;
#if defined(_WIN32)
        return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(handle), name));
#else
        return dlsym(handle, name);
#endif
    }

    const char *Extension()
    {
#if defined(_WIN32)
        return ".dll";
#elif defined(__APPLE__)
        return ".dylib";
#else
        return ".so";
#endif
    }

    std::string LastLoadError()
    {
#if defined(_WIN32)
        DWORD code = GetLastError();
        char *msg = nullptr;
        const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
        // En ingles si el sistema lo tiene (la fuente del editor no lleva tildes de la pagina de codigos local)
        if (FormatMessageA(flags, nullptr, code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), reinterpret_cast<LPSTR>(&msg), 0, nullptr) == 0) {
            FormatMessageA(flags, nullptr, code, 0, reinterpret_cast<LPSTR>(&msg), 0, nullptr);
        }
        std::string text = msg != nullptr ? msg : "";
        if (msg != nullptr) LocalFree(msg);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == '.')) text.pop_back();
        return "error " + std::to_string(code) + (text.empty() ? "" : ": " + text);
#else
        const char *e = dlerror();
        return e != nullptr ? e : "unknown error";
#endif
    }

    std::time_t ToTimeT(fs::file_time_type t)
    {
        auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        return std::chrono::system_clock::to_time_t(sys);
    }

    std::string Demangle(const std::string &name)
    {
#if defined(__GNUC__)
        if (name.rfind("_Z", 0) == 0) {
            int status = 0;
            char *d = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
            if (status == 0 && d != nullptr) {
                std::string out = d;
                free(d);
                return out;
            }
        }
#endif
        return name;
    }

    double MsSince(std::chrono::steady_clock::time_point t0)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
}

const char *PluginManager::StatusName(Status s)
{
    switch (s) {
        case Status::Loaded:        return "Loaded";
        case Status::Disabled:      return "Disabled";
        case Status::NotLoaded:     return "Not loaded";
        case Status::LoadFailed:    return "Load failed";
        case Status::NotAPlugin:    return "Not a plugin";
        case Status::ApiMismatch:   return "API mismatch";
        case Status::RegisterError: return "Register error";
    }
    return "?";
}

void *PluginManager::LoadOnce(const std::string &path, std::string &error)
{
    auto it = handles.find(path);
    if (it != handles.end() && it->second != nullptr) {
        return it->second;
    }

#if defined(_WIN32)
    void *h = reinterpret_cast<void *>(LoadLibraryA(path.c_str()));
#else
    void *h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    if (h == nullptr) {
        error = LastLoadError();
        return nullptr;
    }
    handles[path] = h;
    return h;
}

// Solo para DLL que no llegaron a registrar nada: libera el fichero (se puede recompilar sin cerrar el motor)
void PluginManager::ReleaseHandle(const std::string &path)
{
    auto it = handles.find(path);
    if (it == handles.end() || it->second == nullptr) return;
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(it->second));
#else
    dlclose(it->second);
#endif
    handles.erase(it);
}

PluginManager::Plugin *PluginManager::Find(const std::string &file)
{
    for (auto &p : plugins) {
        if (p.file == file) return &p;
    }
    return nullptr;
}

std::string PluginManager::SettingsPath()
{
    return folder.empty() ? std::string() : (fs::path(folder).parent_path() / "plugins.json").generic_string();
}

void PluginManager::LoadSettings()
{
    disabled.clear();
    const std::string path = SettingsPath();
    std::ifstream in(path);
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    cJSON *root = cJSON_Parse(ss.str().c_str());
    if (root == nullptr) {
        Logging::Error("[Plugin] %s no es un JSON valido: se ignora", path.c_str());
        return;
    }
    cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "disabled");
    cJSON *item = nullptr;
    cJSON_ArrayForEach(item, list) {
        if (cJSON_IsString(item)) disabled.emplace_back(item->valuestring);
    }
    cJSON_Delete(root);
}

void PluginManager::SaveSettings()
{
    const std::string path = SettingsPath();
    if (path.empty()) return;
    cJSON *root = cJSON_CreateObject();
    cJSON *list = cJSON_AddArrayToObject(root, "disabled");
    for (const auto &d : disabled) cJSON_AddItemToArray(list, cJSON_CreateString(d.c_str()));
    char *text = cJSON_Print(root);
    std::ofstream out(path, std::ios::trunc);
    if (out) out << text << "\n";
    else Logging::Error("[Plugin] No se pudo guardar %s", path.c_str());
    free(text);
    cJSON_Delete(root);
}

void PluginManager::ReadDiskInfo(Plugin &p)
{
    std::error_code ec;
    p.missingOnDisk = !fs::exists(p.file, ec);
    if (p.missingOnDisk) return;
    p.fileSize = fs::file_size(p.file, ec);
    const auto stamp = fs::last_write_time(p.file, ec);
    p.fileStampNow = static_cast<int64_t>(stamp.time_since_epoch().count());
    p.fileTimeNow = ToTimeT(stamp);
    if (!p.isLoaded()) {
        p.fileTime = p.fileTimeNow;
        p.fileStamp = p.fileStampNow;
    }
    p.absolutePath = fs::absolute(p.file, ec).generic_string();
}

// Cabecera PE del modulo ya mapeado: tamano, fecha de enlazado, exportaciones y dependencias
void PluginManager::ReadModuleInfo(Plugin &p)
{
    p.exports.clear();
    p.imports.clear();
    if (p.handle == nullptr) return;
#if defined(_WIN32)
    auto *base = reinterpret_cast<const uint8_t *>(p.handle);
    auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    p.imageBase = reinterpret_cast<uintptr_t>(base);
    p.imageSize = nt->OptionalHeader.SizeOfImage;
    p.linkTime = static_cast<std::time_t>(nt->FileHeader.TimeDateStamp);

    const auto &expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (expDir.VirtualAddress != 0 && expDir.Size != 0) {
        auto *exp = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY *>(base + expDir.VirtualAddress);
        auto *names = reinterpret_cast<const DWORD *>(base + exp->AddressOfNames);
        for (DWORD i = 0; i < exp->NumberOfNames; i++) {
            p.exports.emplace_back(Demangle(reinterpret_cast<const char *>(base + names[i])));
        }
    }

    const auto &impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (impDir.VirtualAddress != 0 && impDir.Size != 0) {
        for (auto *imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR *>(base + impDir.VirtualAddress); imp->Name != 0; imp++) {
            p.imports.emplace_back(reinterpret_cast<const char *>(base + imp->Name));
        }
    }
#else
    Dl_info info{};
    if (void *sym = Symbol(p.handle, "bz_plugin_register"); sym != nullptr && dladdr(sym, &info) != 0) {
        p.imageBase = reinterpret_cast<uintptr_t>(info.dli_fbase);
    }
    for (const char *name : {"bz_plugin_api_version", "bz_plugin_register", "bz_plugin_info",
                             "bz_plugin_counters", "bz_plugin_counter_enable", "bz_plugin_counters_reset"}) {
        if (Symbol(p.handle, name) != nullptr) p.exports.emplace_back(name);
    }
#endif
    std::sort(p.exports.begin(), p.exports.end());
}

// Carga la DLL de p y la registra en lua. Deja p con su estado, tiempos y ficha.
bool PluginManager::Register(Plugin &p, sol::state &lua)
{
    p.error.clear();
    const auto t0 = std::chrono::steady_clock::now();
    void *h = LoadOnce(p.file, p.error);
    p.loadMs = MsSince(t0);
    p.handle = h;
    if (h == nullptr) {
        p.status = Status::LoadFailed;
        Logging::Error("[Plugin] No se pudo cargar %s (%s)", p.file.c_str(), p.error.c_str());
        return false;
    }

    auto version = reinterpret_cast<VersionFn>(Symbol(h, "bz_plugin_api_version"));
    auto reg     = reinterpret_cast<RegisterFn>(Symbol(h, "bz_plugin_register"));
    if (version == nullptr || reg == nullptr) {
        p.status = Status::NotAPlugin;
        p.error = "does not export BZ_PLUGIN (bz_plugin_register / bz_plugin_api_version)";
        Logging::Error("[Plugin] %s no exporta BZ_PLUGIN (bz_plugin_register)", p.file.c_str());
        ReadModuleInfo(p);
        ReleaseHandle(p.file);
        p.handle = nullptr;
        return false;
    }
    p.apiVersion = version();
    if (p.apiVersion != API_VERSION) {
        p.status = Status::ApiMismatch;
        p.error = "built with plugin API " + std::to_string(p.apiVersion) + ", engine expects " + std::to_string(API_VERSION) + ": rebuild it";
        Logging::Error("[Plugin] %s compilado con otra version de la API (%d, esperada %d): recompilalo",
                         p.file.c_str(), p.apiVersion, API_VERSION);
        ReadModuleInfo(p);
        ReleaseHandle(p.file);
        p.handle = nullptr;
        return false;
    }

    ReadModuleInfo(p);

    if (auto info = reinterpret_cast<InfoFn>(Symbol(h, "bz_plugin_info"))) {
        if (const BzPluginInfo *i = info()) {
            p.hasInfo = true;
            p.displayName = i->name != nullptr ? i->name : "";
            p.version     = i->version != nullptr ? i->version : "";
            p.author      = i->author != nullptr ? i->author : "";
            p.description = i->description != nullptr ? i->description : "";
        }
    }
    p.hasCounters       = Symbol(h, "bz_plugin_counters") != nullptr;
    p.canToggleCounters = Symbol(h, "bz_plugin_counter_enable") != nullptr;
    p.canResetCounters  = Symbol(h, "bz_plugin_counters_reset") != nullptr;

    // Globales que habia antes: lo nuevo tras registrar es lo que aporta el plugin
    std::set<std::string> before;
    for (const auto &kv : lua.globals()) {
        if (kv.first.get_type() == sol::type::string) before.insert(kv.first.as<std::string>());
    }

    const auto t1 = std::chrono::steady_clock::now();
    try {
        reg(&lua);
    } catch (const std::exception &e) {
        p.registerMs = MsSince(t1);
        p.status = Status::RegisterError;
        p.error = e.what();
        Logging::Error("[Plugin] Error registrando %s: %s", p.file.c_str(), e.what());
        return false;   // puede haber registrado algo a medias: la DLL se queda cargada
    }
    p.registerMs = MsSince(t1);

    p.luaGlobals.clear();
    for (const auto &kv : lua.globals()) {
        if (kv.first.get_type() != sol::type::string) continue;
        auto key = kv.first.as<std::string>();
        if (before.count(key) != 0) continue;
        p.luaGlobals.push_back({key, sol::type_name(lua.lua_state(), kv.second.get_type())});
    }
    std::sort(p.luaGlobals.begin(), p.luaGlobals.end(), [](const LuaGlobal &a, const LuaGlobal &b) { return a.name < b.name; });

    p.status = Status::Loaded;
    p.loadedAt = std::time(nullptr);
    ReadDiskInfo(p);
    p.fileTime = p.fileTimeNow;
    p.fileStamp = p.fileStampNow;
    Logging::Message("[Plugin] Cargado %s", p.file.c_str());
    return true;
}

void PluginManager::RegisterAll(sol::state &lua)
{
    luaState = &lua;

    // Mismo criterio que ../assets: el motor se ejecuta desde la raiz del repo o desde una subcarpeta (carpeta de build)
    std::error_code ec;
    folder.clear();
    for (const char *candidate : {PLUGINS_DIR, "../plugins/bin"}) {
        if (fs::is_directory(candidate, ec)) {
            folder = candidate;
            break;
        }
    }
    plugins.clear();
    if (folder.empty()) {
        return;     // sin carpeta de plugins no hay nada que hacer
    }
    LoadSettings();

    std::vector<std::string> files;
    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == Extension()) {
            files.push_back(entry.path().generic_string());
        }
    }
    std::sort(files.begin(), files.end());   // orden estable entre ejecuciones

    for (const auto &file : files) {
        Plugin p;
        p.file = file;
        p.name = fs::path(file).stem().string();
        const std::string fileName = fs::path(file).filename().string();
        p.enabledAtStartup = std::find(disabled.begin(), disabled.end(), fileName) == disabled.end();
        ReadDiskInfo(p);
        if (!p.enabledAtStartup) {
            p.status = Status::Disabled;
            Logging::Message("[Plugin] %s apagado en %s", file.c_str(), SettingsPath().c_str());
        } else {
            Register(p, lua);
        }
        plugins.push_back(std::move(p));
    }
}

void PluginManager::Rescan()
{
    if (folder.empty()) return;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != Extension()) continue;
        const std::string file = entry.path().generic_string();
        if (Find(file) != nullptr) continue;
        Plugin p;
        p.file = file;
        p.name = entry.path().stem().string();
        const std::string fileName = entry.path().filename().string();
        p.enabledAtStartup = std::find(disabled.begin(), disabled.end(), fileName) == disabled.end();
        p.status = p.enabledAtStartup ? Status::NotLoaded : Status::Disabled;
        plugins.push_back(std::move(p));
    }
    for (auto &p : plugins) ReadDiskInfo(p);
    std::stable_sort(plugins.begin(), plugins.end(), [](const Plugin &a, const Plugin &b) { return a.file < b.file; });
}

bool PluginManager::LoadNow(Plugin &p)
{
    if (p.isLoaded() || luaState == nullptr) return p.isLoaded();
    return Register(p, *luaState);
}

void PluginManager::SetEnabledAtStartup(Plugin &p, bool on)
{
    const std::string fileName = fs::path(p.file).filename().string();
    disabled.erase(std::remove(disabled.begin(), disabled.end(), fileName), disabled.end());
    if (!on) disabled.push_back(fileName);
    std::sort(disabled.begin(), disabled.end());
    p.enabledAtStartup = on;
    if (!on && p.status == Status::NotLoaded) p.status = Status::Disabled;
    if (on && p.status == Status::Disabled) p.status = Status::NotLoaded;
    SaveSettings();
}

std::vector<PluginManager::Counter> PluginManager::ReadCounters(const Plugin &p)
{
    std::vector<Counter> out;
    if (!p.isLoaded() || !p.hasCounters) return out;
    auto fn = reinterpret_cast<CountersFn>(Symbol(p.handle, "bz_plugin_counters"));
    if (fn == nullptr) return out;
    std::vector<BzPluginCounter> buf(64);
    int n = fn(buf.data(), static_cast<int>(buf.size()));
    if (n > static_cast<int>(buf.size())) {
        buf.resize(n);
        n = fn(buf.data(), n);
    }
    n = std::min<int>(std::max(n, 0), static_cast<int>(buf.size()));
    out.reserve(n);
    for (int i = 0; i < n; i++) {
        out.push_back({buf[i].name != nullptr ? buf[i].name : "?", buf[i].calls, buf[i].ms, buf[i].enabled});
    }
    return out;
}

bool PluginManager::SetCounterEnabled(const Plugin &p, const std::string &counter, bool on)
{
    if (!p.isLoaded()) return false;
    auto fn = reinterpret_cast<CounterEnableFn>(Symbol(p.handle, "bz_plugin_counter_enable"));
    return fn != nullptr && fn(counter.c_str(), on ? 1 : 0) != 0;
}

void PluginManager::ResetCounters(const Plugin &p)
{
    if (!p.isLoaded()) return;
    if (auto fn = reinterpret_cast<CountersResetFn>(Symbol(p.handle, "bz_plugin_counters_reset"))) fn();
}

void PluginManager::ShowInFolder(const Plugin &p)
{
#if defined(_WIN32)
    std::string path = p.absolutePath.empty() ? p.file : p.absolutePath;
    std::replace(path.begin(), path.end(), '/', '\\');
    const std::string args = "/select,\"" + path + "\"";
    ShellExecuteA(nullptr, "open", "explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#else
    (void) p;
    OpenFolder();
#endif
}

void PluginManager::OpenFolder()
{
    if (folder.empty()) return;
    std::error_code ec;
    std::string path = fs::absolute(folder, ec).generic_string();
#if defined(_WIN32)
    std::replace(path.begin(), path.end(), '/', '\\');
    ShellExecuteA(nullptr, "open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    system(("open \"" + path + "\"").c_str());
#else
    system(("xdg-open \"" + path + "\" &").c_str());
#endif
}
