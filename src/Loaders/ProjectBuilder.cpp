/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#include "../../include/Loaders/ProjectBuilder.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <thread>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <psapi.h>
#endif

#include "../../sol/sol.hpp"
#include "../../include/Config.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Misc/cJSON.h"
#include "../../include/Misc/Logging.h"

namespace fs = std::filesystem;

std::atomic<bool> ProjectBuilder::running{false};
std::atomic<bool> ProjectBuilder::cancel{false};
std::atomic<bool> ProjectBuilder::succeeded{false};
std::atomic<bool> ProjectBuilder::finished{false};
std::atomic<float> ProjectBuilder::progress{0.0f};
std::mutex ProjectBuilder::logMutex;
std::vector<std::string> ProjectBuilder::log;

namespace {

    // Todo lo que el hilo necesita, resuelto en el hilo principal (el hilo de la build no toca Config, AssetPaths ni componentes)
    struct BuildJob {
        ProjectBuildSettings settings;
        fs::path rootDir;            // carpeta que contiene assets/, GLSL/ y config/ (".." respecto al ejecutable)
        fs::path exePath;
        fs::path projectFile;        // JSON del proyecto
        fs::path projectAssetsDir;   // vacío si el proyecto no tiene assets propios
        fs::path destination;
        std::vector<fs::path> dlls;  // DLLs que el proceso tiene cargadas (fuera de la carpeta del sistema)
    };

    struct BuildContext {
        const BuildJob &job;
        std::function<void(const std::string &)> log;
        std::function<bool()> cancelled;
    };

    bool IsLua(const fs::path &p)  { return p.extension() == ".lua"; }
    bool IsLuac(const fs::path &p) { return p.extension() == ".luac"; }

    fs::path ExecutablePath()
    {
#ifdef _WIN32
        wchar_t buf[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD) (sizeof(buf) / sizeof(buf[0])));
        return n > 0 ? fs::path(std::wstring(buf, n)) : fs::path();
#else
        std::error_code ec;
        return fs::read_symlink("/proc/self/exe", ec);
#endif
    }

    // DLLs de las que depende el motor en ejecución: las que el proceso tiene cargadas, vengan de donde vengan (carpeta del exe, PATH,
    // MinGW...), salvo las de Windows. Es la lista exacta que el juego construido necesita junto al ejecutable.
    std::vector<fs::path> LoadedThirdPartyDlls()
    {
        std::vector<fs::path> result;
#ifdef _WIN32
        wchar_t sysDir[MAX_PATH];
        GetWindowsDirectoryW(sysDir, MAX_PATH);
        const fs::path windowsDir(sysDir);

        std::vector<HMODULE> modules(1024);
        DWORD needed = 0;
        if (!K32EnumProcessModules(GetCurrentProcess(), modules.data(), (DWORD) (modules.size() * sizeof(HMODULE)), &needed)) return result;
        const size_t count = std::min<size_t>(needed / sizeof(HMODULE), modules.size());

        for (size_t i = 0; i < count; i++) {
            wchar_t buf[MAX_PATH * 4];
            const DWORD n = GetModuleFileNameW(modules[i], buf, (DWORD) (sizeof(buf) / sizeof(buf[0])));
            if (n == 0) continue;
            fs::path p{std::wstring(buf, n)};
            std::string ext = p.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char) std::tolower(c); });
            if (ext != ".dll") continue;

            std::wstring lower = p.wstring();
            std::wstring win = windowsDir.wstring();
            std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
            std::transform(win.begin(), win.end(), win.begin(), ::towlower);
            if (lower.compare(0, win.size(), win) == 0) continue;   // C:\Windows\... (system32, WinSxS)

            result.push_back(p);
        }
#else
        // Linux: librerías .so mapeadas por el proceso (/proc/self/maps), salvo las del sistema base (glibc, drivers gráficos, X11/Wayland),
        // que deben ser las de la máquina donde se ejecute el juego.
        static const char *systemPrefixes[] = {
            "ld-linux", "ld-", "libc.", "libm.", "libdl.", "libpthread.", "librt.", "libutil.", "libresolv.", "libnsl.", "libnss_",
            "libGL", "libEGL", "libOpenGL", "libdrm", "libnvidia", "libgbm", "libX", "libxcb", "libwayland", "libxkbcommon", "libvulkan",
            "linux-vdso"
        };
        std::ifstream maps("/proc/self/maps");
        std::string line;
        std::vector<std::string> seen;
        while (std::getline(maps, line)) {
            const size_t slash = line.find('/');
            if (slash == std::string::npos) continue;
            std::string path = line.substr(slash);
            const size_t del = path.find(" (deleted)");
            if (del != std::string::npos) path.erase(del);
            const fs::path p(path);
            const std::string name = p.filename().string();
            if (name.find(".so") == std::string::npos) continue;
            if (std::find(seen.begin(), seen.end(), path) != seen.end()) continue;
            seen.push_back(path);

            bool system = false;
            for (const char *prefix : systemPrefixes) if (name.rfind(prefix, 0) == 0) { system = true; break; }
            if (!system) result.push_back(p);
        }
#endif
        return result;
    }

    bool IsInside(const fs::path &child, const fs::path &parent)
    {
        auto c = child.lexically_normal();
        auto p = parent.lexically_normal();
        auto ci = c.begin();
        for (auto pi = p.begin(); pi != p.end(); ++pi, ++ci) {
            if (pi->empty()) continue;   // separador final
            if (ci == c.end() || *ci != *pi) return false;
        }
        return true;
    }

    bool ValidExecutableName(const std::string &name)
    {
        if (name.empty() || name == "." || name == "..") return false;
        return std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == ' ';
        });
    }

    // ---- Precompilación --------------------------------------------------------------------------------------------------------

    int LuaWriter(lua_State *, const void *p, size_t sz, void *ud)
    {
        static_cast<std::string *>(ud)->append(static_cast<const char *>(p), sz);
        return 0;
    }

    // Compila `source` a bytecode. `chunkName` es el que el motor usará en ejecución ("@../assets/scripts/X.lua"): los mensajes de error
    // conservan "fichero:línea" (el bytecode se genera con información de depuración).
    bool CompileLua(lua_State *L, const std::string &source, const std::string &chunkName, std::string &bytecode, std::string &error)
    {
        if (luaL_loadbuffer(L, source.data(), source.size(), chunkName.c_str()) != 0) {
            const char *msg = lua_tostring(L, -1);
            error = msg ? msg : "(sin mensaje)";
            lua_pop(L, 1);
            return false;
        }
        bytecode.clear();
        lua_dump(L, LuaWriter, &bytecode, 0);   // strip = 0: conserva nombres de fichero y líneas
        lua_pop(L, 1);
        return true;
    }

    // Precompila todos los .lua de `scriptsDir` a "<x>.luac" (junto al original). `runtimePrefix` es la ruta con la que el motor referencia esa
    // carpeta ("../assets/scripts/" o "<assetsFolder>scripts/"). Devuelve el número de errores.
    int PrecompileDir(BuildContext &ctx, lua_State *L, const fs::path &scriptsDir, const std::string &runtimePrefix,
                      const fs::file_time_type &exeTime, int &compiled, int &upToDate)
    {
        int errors = 0;
        std::error_code ec;
        if (!fs::exists(scriptsDir, ec)) return 0;

        for (fs::recursive_directory_iterator it(scriptsDir, ec), end; it != end && !ec; it.increment(ec)) {
            if (ctx.cancelled()) return errors;
            if (!it->is_regular_file(ec) || !IsLua(it->path())) continue;

            fs::path out = it->path();
            out += "c";   // x.lua -> x.luac

            // Incremental: no recompilar si el .luac es más reciente que el .lua y que el ejecutable (el formato del bytecode depende del motor)
            std::error_code tec;
            if (fs::exists(out, tec) && fs::last_write_time(out, tec) >= fs::last_write_time(it->path(), tec) && fs::last_write_time(out, tec) >= exeTime) {
                upToDate++;
                continue;
            }

            std::ifstream in(it->path(), std::ios::binary);
            std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const std::string rel = fs::relative(it->path(), scriptsDir, ec).generic_string();

            std::string bytecode, error;
            if (!CompileLua(L, source, "@" + runtimePrefix + rel, bytecode, error)) {
                ctx.log("ERROR  " + runtimePrefix + rel + ": " + error);
                errors++;
                continue;
            }

            std::ofstream o(out, std::ios::binary | std::ios::trunc);
            o.write(bytecode.data(), (std::streamsize) bytecode.size());
            if (!o) {
                ctx.log("ERROR  cannot write " + out.string());
                errors++;
                continue;
            }
            compiled++;
        }
        return errors;
    }

    // ---- Copia -----------------------------------------------------------------------------------------------------------------

    struct CopyFilter {
        bool includeSource = true;
        std::vector<std::string> skipTopFolders;   // carpetas de primer nivel que no se copian (p. ej. "projects" dentro de assets/)

        bool Accept(const fs::path &rel, bool isDir) const
        {
            if (!rel.empty() && !skipTopFolders.empty()) {
                const std::string top = rel.begin()->string();
                for (const auto &s : skipTopFolders) if (top == s) return false;
            }
            if (isDir) return true;
            if (IsLua(rel))  return includeSource;
            if (IsLuac(rel)) return !includeSource;
            return true;
        }
    };

    size_t CountFiles(const fs::path &src, const CopyFilter &filter)
    {
        size_t n = 0;
        std::error_code ec;
        if (!fs::exists(src, ec)) return 0;
        for (fs::recursive_directory_iterator it(src, ec), end; it != end && !ec; it.increment(ec)) {
            const fs::path rel = fs::relative(it->path(), src, ec);
            const bool isDir = it->is_directory(ec);
            if (!filter.Accept(rel, isDir)) {
                if (isDir) it.disable_recursion_pending();
                continue;
            }
            if (!isDir) n++;
        }
        return n;
    }

    bool CopyOne(const fs::path &from, const fs::path &to, std::string &error)
    {
        std::error_code ec;
        // Incremental: mismo tamaño y destino no más antiguo -> ya está
        if (fs::exists(to, ec)
            && fs::file_size(to, ec) == fs::file_size(from, ec)
            && fs::last_write_time(to, ec) >= fs::last_write_time(from, ec)) {
            return true;
        }
        fs::create_directories(to.parent_path(), ec);
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        if (ec) { error = from.string() + " -> " + to.string() + ": " + ec.message(); return false; }
        return true;
    }

    // Copia `src` en `dst` aplicando el filtro. Devuelve el número de errores.
    int CopyTree(BuildContext &ctx, const fs::path &src, const fs::path &dst, const CopyFilter &filter,
                 size_t &done, size_t total, std::atomic<float> &progress)
    {
        int errors = 0;
        std::error_code ec;
        if (!fs::exists(src, ec)) {
            ctx.log("WARNING  folder not found, skipped: " + src.string());
            return 0;
        }
        fs::create_directories(dst, ec);

        for (fs::recursive_directory_iterator it(src, ec), end; it != end && !ec; it.increment(ec)) {
            if (ctx.cancelled()) return errors;
            const fs::path rel = fs::relative(it->path(), src, ec);
            const bool isDir = it->is_directory(ec);
            if (!filter.Accept(rel, isDir)) {
                if (isDir) it.disable_recursion_pending();
                continue;
            }
            if (isDir) {
                fs::create_directories(dst / rel, ec);
                continue;
            }
            std::string error;
            if (!CopyOne(it->path(), dst / rel, error)) {
                ctx.log("ERROR  " + error);
                errors++;
            }
            done++;
            if (total > 0) progress = 0.15f + 0.8f * (float) done / (float) total;
        }
        return errors;
    }

    // JSON del proyecto del destino: con "precompiledScripts" si no hay código fuente, sin la clave "build" (rutas de la máquina del autor)
    bool WriteProjectJson(const BuildJob &job, const fs::path &dst, std::string &error)
    {
        std::ifstream in(job.projectFile, std::ios::binary);
        if (!in) { error = "cannot read project file " + job.projectFile.string(); return false; }
        std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        cJSON *root = cJSON_Parse(raw.c_str());
        if (root == nullptr) { error = "project file is not valid JSON: " + job.projectFile.string(); return false; }

        cJSON_DeleteItemFromObjectCaseSensitive(root, "build");
        cJSON_DeleteItemFromObjectCaseSensitive(root, "precompiledScripts");
        if (!job.settings.includeSource) cJSON_AddBoolToObject(root, "precompiledScripts", true);

        char *printed = cJSON_Print(root);
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        std::ofstream out(dst, std::ios::binary | std::ios::trunc);
        out << printed;
        free(printed);
        cJSON_Delete(root);
        if (!out) { error = "cannot write " + dst.string(); return false; }
        return true;
    }

    bool WriteRuntimeJson(const fs::path &dst, const std::string &projectFileName, std::string &error)
    {
        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "project", projectFileName.c_str());
        char *printed = cJSON_Print(root);
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        std::ofstream out(dst, std::ios::binary | std::ios::trunc);
        out << printed;
        free(printed);
        cJSON_Delete(root);
        if (!out) { error = "cannot write " + dst.string(); return false; }
        return true;
    }

    bool RunBuild(BuildContext &ctx, std::atomic<float> &progress)
    {
        const BuildJob &job = ctx.job;
        const auto &s = job.settings;
        std::error_code ec;

        // ---- Validación
        if (!ValidExecutableName(s.executableName)) { ctx.log("ERROR  invalid executable name (letters, digits, space, '_', '-', '.')"); return false; }
        if (s.destination.empty())                  { ctx.log("ERROR  destination folder is empty"); return false; }
        if (job.exePath.empty())                    { ctx.log("ERROR  cannot locate the running executable"); return false; }
        if (!fs::exists(job.projectFile, ec))       { ctx.log("ERROR  project file not found: " + job.projectFile.string()); return false; }
        // El destino no puede estar dentro de lo que se copia (recursión) ni contenerlo. Dentro del repo (p. ej. "build/") sí vale.
        std::vector<fs::path> sourceDirs = {job.rootDir / "GLSL", job.rootDir / "config", job.rootDir / "assets"};
        if (!job.projectAssetsDir.empty()) sourceDirs.push_back(job.projectAssetsDir);
        for (const auto &dir : sourceDirs) {
            if (IsInside(job.destination, dir) || IsInside(dir, job.destination)) {
                ctx.log("ERROR  destination overlaps with a source folder (" + dir.string() + "): choose another folder");
                return false;
            }
        }

        // ---- 1. Scripts precompilados
        if (!s.includeSource) {
            ctx.log("Precompiling Lua scripts...");
            lua_State *L = luaL_newstate();
            if (L == nullptr) { ctx.log("ERROR  cannot create a Lua state"); return false; }

            const auto exeTime = fs::last_write_time(job.exePath, ec);
            int compiled = 0, upToDate = 0, errors = 0;
            errors += PrecompileDir(ctx, L, job.rootDir / "assets" / "scripts", Config::get()->SCRIPTS_FOLDER, exeTime, compiled, upToDate);
            progress = 0.08f;
            if (!job.projectAssetsDir.empty()) {
                std::string prefix = AssetPaths::GetProjectRoot();
                if (!prefix.empty() && prefix.back() != '/') prefix += '/';
                errors += PrecompileDir(ctx, L, job.projectAssetsDir / "scripts", prefix + "scripts/", exeTime, compiled, upToDate);
            }
            lua_close(L);

            ctx.log("  " + std::to_string(compiled) + " compiled, " + std::to_string(upToDate) + " up to date, " + std::to_string(errors) + " errors");
            if (ctx.cancelled()) return false;
            if (errors > 0) { ctx.log("ERROR  build aborted: fix the scripts above (or build with source code included)"); return false; }
        }
        progress = 0.12f;

        // ---- 2. Copia
        struct Source { fs::path from; fs::path to; CopyFilter filter; };
        std::vector<Source> sources;
        CopyFilter plain;      plain.includeSource = s.includeSource;
        CopyFilter assets;     assets.includeSource = s.includeSource; assets.skipTopFolders = {"projects", "screenshots", "downloads"};
        CopyFilter configOnly; configOnly.includeSource = s.includeSource; configOnly.skipTopFolders = {"runtime.json"};

        sources.push_back({job.rootDir / "GLSL",   job.destination / "GLSL",   plain});
        sources.push_back({job.rootDir / "config", job.destination / "config", configOnly});
        sources.push_back({job.rootDir / "assets", job.destination / "assets", assets});
        if (!job.projectAssetsDir.empty()) {
            const fs::path rel = fs::relative(job.projectAssetsDir, job.rootDir, ec);
            sources.push_back({job.projectAssetsDir, job.destination / rel, plain});
        }

        size_t total = 0;
        for (auto &src : sources) total += CountFiles(src.from, src.filter);
        ctx.log("Copying " + std::to_string(total) + " files to " + job.destination.string() + " ...");

        size_t done = 0;
        int errors = 0;
        for (auto &src : sources) {
            if (ctx.cancelled()) return false;
            errors += CopyTree(ctx, src.from, src.to, src.filter, done, total, progress);
        }
        if (ctx.cancelled()) return false;
        if (errors > 0) { ctx.log("ERROR  " + std::to_string(errors) + " files could not be copied"); return false; }

        // ---- 3. Proyecto + arranque automático
        std::string error;
        const std::string projectName = job.projectFile.filename().string();
        if (!WriteProjectJson(job, job.destination / "assets" / "projects" / projectName, error)) { ctx.log("ERROR  " + error); return false; }
        if (!WriteRuntimeJson(job.destination / "config" / "runtime.json", projectName, error))     { ctx.log("ERROR  " + error); return false; }
        progress = 0.96f;

        // ---- 4. Ejecutable y DLLs
        const fs::path bin = job.destination / "bin";
        fs::create_directories(bin, ec);
        const fs::path exeDest = bin / (s.executableName + job.exePath.extension().string());
        if (!CopyOne(job.exePath, exeDest, error)) { ctx.log("ERROR  " + error); return false; }

        auto copyDlls = [&](const fs::path &dir) {
            std::error_code e;
            if (!fs::exists(dir, e)) return;
            for (const auto &entry : fs::directory_iterator(dir, e)) {
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char) std::tolower(c); });
                if (ext != ".dll") continue;
                std::string err;
                if (!CopyOne(entry.path(), bin / entry.path().filename(), err)) ctx.log("WARNING  " + err);
            }
        };
        // 1) las librerías realmente cargadas por el motor (incluye las del PATH: SDL2, ffmpeg, assimp, curl, runtime de MinGW...)
#ifdef _WIN32
        const fs::path libDest = bin;                  // Windows: junto al ejecutable
#else
        const fs::path libDest = job.destination / "lib";   // Linux: <destino>/lib, el lanzador .sh la añade a LD_LIBRARY_PATH
#endif
        fs::create_directories(libDest, ec);
        for (const auto &dll : job.dlls) {
            std::string err;
            if (!CopyOne(dll, libDest / dll.filename(), err)) { ctx.log("ERROR  " + err); return false; }
        }
        // 2) por si hay DLLs sueltas junto al ejecutable o en "dlls/" que se carguen más tarde (plugins, carga diferida)
        copyDlls(job.exePath.parent_path());
        copyDlls(job.rootDir / "dlls");
        ctx.log("Shared libraries copied: " + std::to_string(job.dlls.size()) + " loaded by the engine");

#ifndef _WIN32
        {
            // Lanzador: el motor resuelve "../assets" etc. desde la carpeta del ejecutable
            const fs::path launcher = job.destination / (s.executableName + ".sh");
            std::ofstream sh(launcher, std::ios::binary | std::ios::trunc);
            sh << "#!/bin/sh\nHERE=\"$(cd \"$(dirname \"$0\")\" && pwd)\"\n"
               << "cd \"$HERE/bin\" || exit 1\n"
               << "LD_LIBRARY_PATH=\"$HERE/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\" exec \"./" << exeDest.filename().string() << "\" \"$@\"\n";
            sh.close();
            fs::permissions(launcher, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec, ec);
            fs::permissions(exeDest, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec, ec);
            ctx.log("Launcher: " + launcher.string());
        }
#endif
        progress = 1.0f;
        ctx.log("Done: " + exeDest.string());
        return true;
    }
}

void ProjectBuilder::AddLog(const std::string &line)
{
    std::lock_guard<std::mutex> lock(logMutex);
    log.push_back(line);
}

std::vector<std::string> ProjectBuilder::GetLog()
{
    std::lock_guard<std::mutex> lock(logMutex);
    return log;
}

void ProjectBuilder::RequestCancel()
{
    cancel = true;
}

bool ProjectBuilder::Start(const ProjectBuildSettings &settings, const std::string &projectFile)
{
    if (running.exchange(true)) return false;

    cancel = false;
    succeeded = false;
    finished = false;
    progress = 0.0f;
    {
        std::lock_guard<std::mutex> lock(logMutex);
        log.clear();
    }

    // Resolver aquí, en el hilo principal, todo lo que depende del estado del motor
    BuildJob job;
    job.settings = settings;
    std::error_code ec;
    job.rootDir = fs::weakly_canonical(fs::absolute(Config::get()->ROOT_FOLDER, ec), ec);
    job.exePath = ExecutablePath();
    job.projectFile = fs::absolute(projectFile, ec);
    job.dlls = LoadedThirdPartyDlls();
    job.destination = fs::weakly_canonical(fs::absolute(settings.destination, ec), ec);
    const std::string projectRoot = AssetPaths::GetProjectRoot();
    if (!projectRoot.empty()) job.projectAssetsDir = fs::weakly_canonical(fs::absolute(projectRoot, ec), ec);

    AddLog("Building '" + settings.executableName + "' (" + (settings.includeSource ? "with source code" : "precompiled scripts") + ")");

    std::thread([job]() {
        BuildContext ctx{
            job,
            [](const std::string &line) { ProjectBuilder::AddLog(line); },
            []() { return ProjectBuilder::cancel.load(); }
        };

        bool ok = false;
        try {
            ok = RunBuild(ctx, ProjectBuilder::progress);
        } catch (const std::exception &e) {
            ProjectBuilder::AddLog(std::string("ERROR  exception: ") + e.what());
        }
        if (ProjectBuilder::cancel) ProjectBuilder::AddLog("Build cancelled");
        else if (!ok)               ProjectBuilder::AddLog("Build FAILED");

        ProjectBuilder::succeeded = ok;
        ProjectBuilder::finished = true;
        ProjectBuilder::running = false;
    }).detach();

    return true;
}
