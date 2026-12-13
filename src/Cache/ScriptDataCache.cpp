/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include <fstream>
#include <iterator>
#include "../../include/Cache/ScriptDataCache.h"
#include "../../include/Config.h"
#include "../../include/Misc/AssetPaths.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Misc/Logging.h"

ScriptDataCache scriptDataCache;

std::string ScriptDataCache::CodePath(const std::string &path)
{
    if (!Config::get()->PRECOMPILED_SCRIPTS) return path;
    constexpr size_t extLen = 4;   // ".lua"
    if (path.size() > extLen && path.compare(path.size() - extLen, extLen, ".lua") == 0) return path + "c";
    return path;
}

std::string ScriptDataCache::getOrLoad(const FilePath::ScriptFile& path)
{
    auto normalized = normalizePath(path);
    auto cached = std::static_pointer_cast<std::string>(
        getOrLoadInternal(normalized, [&normalized]() -> std::shared_ptr<void> {
            LOG_MESSAGE("[ScriptDataCache] Loading '%s'", normalized.c_str());
            const std::string codePath = CodePath(normalized);
            if (codePath != normalized) {
                // Bytecode: puede contener NULs, así que se lee binario a std::string (ReadFile + C-string lo truncaría)
                std::ifstream in(AssetPaths::Resolve(codePath), std::ios::binary);
                if (!in) LOG_ERROR("[ScriptDataCache] Precompiled script not found: '%s'", codePath.c_str());
                std::string bytecode((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                return std::make_shared<std::string>(std::move(bytecode));
            }
            char* raw = Tools::ReadFile(normalized);
            std::string content(raw ? raw : "");
            if (raw) free(raw);
            return std::make_shared<std::string>(std::move(content));
        })
    );
    return *cached;
}

void ScriptDataCache::release(const FilePath::ScriptFile& path)
{
    removeInternal(normalizePath(path));
}

void ScriptDataCache::visit(
    std::function<void(const FilePath::ScriptFile&, const std::string&)> visitor) const
{
    forEach([&visitor](const std::string& key, std::shared_ptr<void> ptr) {
        auto* data = static_cast<std::string*>(ptr.get());
        if (data) {
            visitor(key, *data);
        }
    });
}
