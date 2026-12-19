/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/LUA/BrakezaLuaBridge.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

void LUAIntegrationBrakeza(sol::state &lua)
{
    lua.new_usertype<Brakeza>("Brakeza3D",
        // Delta que ve el script: el del frame, o el acumulado desde su última ejecución si el
        // script tiene ticks_per_second > 0 (Brakeza::getScriptDeltaTime)
        "getDeltaTime", &Brakeza::getScriptDeltaTime,
        "getDeltaTimeMicro",  &Brakeza::getScriptDeltaTimeMicro,
        "getDeltaTimeMS",  &Brakeza::getScriptDeltaTimeMS,
        "getExecutionTime", &Brakeza::getExecutionTime,
        // Escala de tiempo global (1 = normal): ralentiza o congela fisica, animaciones y los deltas de los scripts. Hit-stop, camara lenta
        "getTimeScale", &Brakeza::getTimeScale,
        "getRealDeltaTime", &Brakeza::getRealDeltaTime,
        "setTimeScale", &Brakeza::setTimeScale,
        // Función estática: vale Brakeza.uniqueObjectLabel("x") y también Brakeza:uniqueObjectLabel("x"). Con los dos
        // puntos Lua pasa 'Brakeza' como primer argumento y el const char* quedaba NULL (strlen(NULL), crash)
        "uniqueObjectLabel", [](sol::variadic_args va) -> std::string {
            for (std::size_t i = 0; i < va.size(); ++i) {
                sol::object o = va.get<sol::object>(i);
                if (o.is<std::string>()) return Brakeza::UniqueObjectLabel(o.as<std::string>().c_str());
            }
            return Brakeza::UniqueObjectLabel("Object");
        },
        "Shutdown", &Brakeza::Shutdown,
        "requestExit", [](Brakeza& b, sol::object codeArg) {
            int code = (codeArg.valid() && codeArg.get_type() == sol::type::number) ? codeArg.as<int>() : 0;
            b.requestExit(code);
        },
        // Lee un parámetro declarado por el proyecto en su sección "cli_params" (assets/projects/*.json),
        // resuelto contra --set key=value. El motor no sabe qué significa 'key' -- solo tipo/default.
        // setCliParam(key, value): cambia en caliente un parámetro declarado (bool, número o texto). Lo verán getCliParam y, tras
        // Components:Scripting():applyScriptConditions(), los scripts de proyecto con onlyWithCliParam / skipWithCliParam.
        "setCliParam", [](Brakeza& b, const std::string& key, sol::object value) -> bool {
            std::string v;
            if (value.is<bool>()) v = value.as<bool>() ? "true" : "false";
            else if (value.get_type() == sol::type::number) {
                char buf[64]; snprintf(buf, sizeof(buf), "%.17g", value.as<double>()); v = buf;
            } else if (value.is<std::string>()) v = value.as<std::string>();
            return b.setCliParam(key, v);
        },
        "getCliParam", [](Brakeza& b, const std::string& key) -> sol::object {
            auto it = Config::get()->cliParams.find(key);
            if (it == Config::get()->cliParams.end()) return sol::nil;
            auto &lua = Components::get()->Scripting()->getLua();
            switch (it->second.type) {
                case Config::CliParamValue::Type::Bool:   return sol::make_object(lua, it->second.b);
                case Config::CliParamValue::Type::Number: return sol::make_object(lua, it->second.n);
                default:                                  return sol::make_object(lua, it->second.s);
            }
        },
        "AddObject3D",  &Brakeza::AddObject3D,
        "getObjectByName",    &Brakeza::getObjectByName,
        // getLightByName(name): la luz con su tipo real (SpotLight3D / LightPoint3D) para poder cambiar su color desde Lua; nil si no es una luz
        "getLightByName", [](Brakeza* b, const std::string& name, sol::this_state st) -> sol::object {
            sol::state_view lua(st);
            Object3D* o = b->getObjectByName(name);
            if (o == nullptr) return sol::nil;
            if (o->getTypeObject() == ObjectType::LightSpot) return sol::make_object(lua, static_cast<LightSpot*>(o));
            if (o->getTypeObject() == ObjectType::LightPoint) return sol::make_object(lua, static_cast<LightPoint*>(o));
            return sol::nil;
        },
        // Mallas de escena cuyo nombre empieza por alguno de los prefijos dados, como tablas {obj (con su tipo real),
        // id, name, model (fichero), animated, look (fichero + texturas de sus materiales, separado por '|'), loaded}.
        // Sin las borradas. Pensado para recorrer de vez en cuando (p. ej. qué replicar en red), no cada frame.
        "findMeshesByPrefix", [](Brakeza* b, const sol::table& prefixes, sol::this_state st) -> sol::table {
            sol::state_view lua(st);
            std::vector<std::string> list;
            for (size_t i = 1; i <= prefixes.size(); i++) {
                sol::optional<std::string> p = prefixes[i];
                if (p && !p->empty()) list.push_back(*p);
            }
            sol::table out = lua.create_table();
            int n = 1;
            for (auto *o : b->copySceneObjects()) {
                if (o == nullptr || o->isRemoved()) continue;
                const ObjectType type = o->getTypeObject();
                if (type != ObjectType::Mesh3D && type != ObjectType::Mesh3DAnimation) continue;
                const std::string &name = o->getName();
                bool match = false;
                for (const auto &p : list) if (name.compare(0, p.size(), p) == 0) { match = true; break; }
                if (!match) continue;
                auto *mesh = static_cast<Mesh3D *>(o);
                sol::table t = lua.create_table();
                if (type == ObjectType::Mesh3DAnimation) t["obj"] = static_cast<Mesh3DAnimation *>(o);
                else t["obj"] = mesh;
                t["id"] = o->getId();
                t["name"] = name;
                t["animated"] = type == ObjectType::Mesh3DAnimation;
                std::string model = mesh->getModelFile();
                std::string look = model;
                const auto &textures = mesh->getModelTextures();
                for (auto *img : textures) {
                    look += '|';
                    if (img != nullptr) look += img->getFileName().c_str();
                }
                t["model"] = model;
                t["look"] = look;
                t["loaded"] = !textures.empty();
                out[n++] = t;
            }
            return out;
        },
        // Diagnóstico: todos los objetos de escena como tablas {name, type (ObjectType),
        // x, y, z, scripts (nº de scripts enganchados), removed, enabled}
        "getSceneObjectsInfo", [](Brakeza* b, sol::this_state st) -> sol::table {
            sol::state_view lua(st);
            sol::table out = lua.create_table();
            int i = 1;
            for (auto *o : b->copySceneObjects()) {
                if (o == nullptr) continue;
                sol::table t = lua.create_table();
                t["name"]    = o->getName();
                t["type"]    = static_cast<int>(o->getTypeObject());
                const Vertex3D p = o->getPosition();
                t["x"] = p.x; t["y"] = p.y; t["z"] = p.z;
                t["scripts"] = static_cast<int>(o->getScripts().size());
                t["removed"] = o->isRemoved();
                t["enabled"] = o->isEnabled();
                out[i++] = t;
            }
            return out;
        },
        "getObjectById",      &Brakeza::getObjectById,
        "getObjectAtScreen",  &Brakeza::getObjectAtScreen,
        "removeAllObjects",      &Brakeza::removeAllObjects,
        "getPendingJobsCount",   &Brakeza::getPendingJobsCount,
        "cancelPendingJobs",     &Brakeza::cancelPendingJobs,
        // Mesh3D por nombre (nil si no existe o no es una malla): permite setDiffuseTexture sobre objetos de una escena
        "getMesh3DByName", [](Brakeza* b, const std::string& name) -> Mesh3D* {
            return dynamic_cast<Mesh3D*>(b->getObjectByName(name));
        },
        "getMesh3DAnimationByName", [](Brakeza* b, const std::string& name) -> Mesh3DAnimation* {
            return dynamic_cast<Mesh3DAnimation*>(b->getObjectByName(name));
        },
        // "this" en un script de objeto se guarda con tipo estático Object3D* (ver
        // Object3D::ReloadScriptsEnvironment) -- Lua lo expone siempre con el usertype base, sin
        // los métodos propios de la subclase real (p.ej. Image3DAnimation::setSize), aunque el
        // objeto en memoria SÍ sea de ese tipo. Mismo patrón que getMesh3DAnimationByName: el
        // dynamic_cast explícito aquí da a sol2 el tipo estático correcto para exponer la API
        // completa de Image3DAnimation.
        "getImage3DAnimationByName", [](Brakeza* b, const std::string& name) -> Image3DAnimation* {
            return dynamic_cast<Image3DAnimation*>(b->getObjectByName(name));
        },
        "getProjectileByName", [](Brakeza* b, const std::string& name) -> Projectile* {
            return dynamic_cast<Projectile*>(b->getObjectByName(name));
        },
        // Emisor de partículas por nombre (nil si no existe o no es un ParticleEmitter): permite
        // setStopAdd/setContext sobre emisores cargados desde una escena
        "getParticleEmitterByName", [](Brakeza* b, const std::string& name) -> ParticleEmitter* {
            return dynamic_cast<ParticleEmitter*>(b->getObjectByName(name));
        },
        "loadLightsFromFBX", [](Brakeza* b, const std::string& path,
                                   float posX, float posY, float posZ,
                                   float rotX, float rotY, float rotZ,
                                   float scale,
                                   sol::optional<bool> enabledByDefault,
                                   sol::this_state s) -> sol::table {
            bool enabled = enabledByDefault.value_or(true);
            auto lights = FBXLightLoader::LoadLightsFromFile(path, posX, posY, posZ, rotX, rotY, rotZ, scale, enabled);
            sol::state_view lua(s);
            sol::table result = lua.create_table();
            int idx = 1;
            for (auto* light : lights) {
                b->AddObject3D(light, light->getName());
                if (light->getTypeObject() == ObjectType::LightSpot)
                    result[idx++] = static_cast<LightSpot*>(light);
                else
                    result[idx++] = static_cast<LightPoint*>(light);
            }
            return result;
        }
    );

    lua.new_usertype<Camera3D>("Camera3D",
       sol::base_classes, sol::bases<Object3D>(),
        "getM3ViewMatrix", &Camera3D::getM3ViewMatrix,
       "setFOV", &Camera3D::setFOV,
       "getFOV", [](Camera3D*) { return Config::get()->HORIZONTAL_FOV; },
       "getM3ProjectionMatrix", &Camera3D::getM3ProjectionMatrix,
       "setRotationFromEulerAngles", &Camera3D::setRotationFromEulerAngles,
       "getNearPlane", [](Camera3D*) { return Config::get()->FRUSTUM_NEARPLANE_DISTANCE; },
       "setNearPlane", [](Camera3D*, float v) { Config::get()->FRUSTUM_NEARPLANE_DISTANCE = v; },
       "getFarPlane",  [](Camera3D*) { return Config::get()->FRUSTUM_FARPLANE_DISTANCE; },
       "setFarPlane",  [](Camera3D*, float v) { Config::get()->FRUSTUM_FARPLANE_DISTANCE = v; }
    );

    lua.new_usertype<AABB3D>("AABB3D",
    sol::constructors<AABB3D()>(),
        "min", &AABB3D::min,
        "max", &AABB3D::max,
        "vertices", &AABB3D::vertices,
        "size", &AABB3D::size,
        "isColliding", &AABB3D::isColliding,
        "setScale", &AABB3D::setScale,
        "updateVertices", &AABB3D::updateVertices,
        "getPlanes", &AABB3D::getPlanes,
        "getCenter", &AABB3D::getCenter,
        "isPointInside", &AABB3D::isPointInside
    );

    lua.new_usertype<OctreeNode>("OctreeNode",
    "leaf", &OctreeNode::leaf,
        "bounds", &OctreeNode::bounds,
        "children", &OctreeNode::children, // Exponer el vector directamente
        "isLeaf", &OctreeNode::isLeaf
    );

    lua.new_usertype<Octree>("Octree",
    sol::constructors<Octree(AABB3D, int)>(),
        "BuildOctree", &Octree::BuildOctree,
        "FindNode", &Octree::FindNode,
        "isTriangleInsideAABB", &Octree::isTriangleInsideAABB,
        "root", &Octree::root
    );

    lua.new_usertype<CubeGrid3D>("CubeGrid3D",
        sol::constructors<CubeGrid3D()>(),
        "box", &CubeGrid3D::box,
        "posX", &CubeGrid3D::posX,
        "posY", &CubeGrid3D::posY,
        "posZ", &CubeGrid3D::posZ,
        "passed", &CubeGrid3D::passed
    );

    lua.new_usertype<Grid3D>("Grid3D",
        sol::constructors<Grid3D(AABB3D, int, int, int)>(),
        "isEmpty", &Grid3D::isEmpty,
        "getCubeFromPosition", &Grid3D::getCubeFromPosition,
        "getNumberCubesX", &Grid3D::getNumberCubesX,
        "getNumberCubesY", &Grid3D::getNumberCubesY,
        "getNumberCubesZ", &Grid3D::getNumberCubesZ,
        "getBoxes", &Grid3D::getBoxes,
        "setTravel", &Grid3D::setTravel,
        "MakeTravelCubesGrid", &Grid3D::MakeTravelCubesGrid,
        "computePath", sol::overload(
            [](Grid3D& g, int x1, int z1, int x2, int z2)              { return g.computePath(x1, z1, x2, z2); },
            [](Grid3D& g, int x1, int z1, int x2, int z2, bool ignore) { return g.computePath(x1, z1, x2, z2, ignore); }
        ),
        "fillGrid3DFromImage", sol::overload(
            [](Grid3D& g, const std::string& path, int threshold)                   { g.fillGrid3DFromImage(path, threshold); },
            [](Grid3D& g, const std::string& path, int threshold, bool fz, bool fx) { g.fillGrid3DFromImage(path, threshold, fz, fx); }
        ),
        "addWallProximityCost", &Grid3D::addWallProximityCost,
        "fillCostFromImage", sol::overload(
            [](Grid3D& g, const std::string& path, int threshold, float cost)                   { g.fillCostFromImage(path, threshold, cost); },
            [](Grid3D& g, const std::string& path, int threshold, float cost, bool fz, bool fx) { g.fillCostFromImage(path, threshold, cost, fz, fx); }
        ),
        // cells: tabla plana {x1, z1, x2, z2, ...} -- un único vector nuevo por llamada (copy-on-write).
        "setCellsCost", [](Grid3D& g, const sol::table& cells, float cost) {
            std::vector<std::pair<int,int>> list;
            const size_t n = cells.size();
            list.reserve(n / 2);
            for (size_t i = 1; i + 1 <= n; i += 2) {
                list.emplace_back(cells.get<int>(i), cells.get<int>(i + 1));
            }
            g.setCellsCost(list, cost);
        },
        "getCellCost", &Grid3D::getCellCost,
        "drawDebug", sol::overload(
            [](Grid3D& g)              { g.drawDebug(); },
            [](Grid3D& g, Color color) { g.drawDebug(color); }
        ),
        "isCellWalkable", &Grid3D::isCellWalkable,
        // String-pulling de una ruta ya calculada (antes en Lua, Movement.smoothPath: unos 4 ms por ruta larga en batalla).
        // smoothPath(waypoints {{x=,z=},...}, minX, minZ, worldSize, gridSize, useCost) -> subconjunto de los mismos waypoints.
        // Desde un ancla avanza al waypoint más lejano con el segmento directo transitable (salto exponencial + bisección);
        // con useCost, el atajo tampoco puede pisar más calzada (coste > 1) que el tramo original + 3,5 m. Mismo criterio que
        // la versión Lua: celdas < 1,5 m con recorrido DDA (y las dos vecinas en las esquinas exactas); si no, muestreo cada ~3,5 m.
        "smoothPath", [](Grid3D& g, sol::table wps, double minX, double minZ, double size, int gs, bool useCost, sol::this_state ts) {
            sol::state_view lua(ts);
            const int n = static_cast<int>(wps.size());
            if (n <= 2 || gs <= 0 || size <= 0.0) return wps;
            std::vector<double> px(n), pz(n);
            for (int i = 0; i < n; i++) {
                sol::table w = wps[i + 1];
                px[i] = w.get_or("x", 0.0);
                pz[i] = w.get_or("z", 0.0);
            }
            const double cell = size / static_cast<double>(gs);
            auto toGrid = [&](double w, double mn) {
                return std::max(0, std::min(gs - 1, static_cast<int>(std::floor((w - mn) / size * static_cast<double>(gs)))));
            };
            auto clampC = [&](int c) { return std::max(0, std::min(gs - 1, c)); };
            auto clearCells = [&](double x1, double z1, double x2, double z2) {
                const double fx1 = (x1 - minX) / cell, fz1 = (z1 - minZ) / cell;
                const double fx2 = (x2 - minX) / cell, fz2 = (z2 - minZ) / cell;
                int cx = static_cast<int>(std::floor(fx1)), cz = static_cast<int>(std::floor(fz1));
                const int ex = static_cast<int>(std::floor(fx2)), ez = static_cast<int>(std::floor(fz2));
                const double dx = fx2 - fx1, dz = fz2 - fz1;
                const int sx = dx > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
                const double inf = std::numeric_limits<double>::infinity();
                const double tDx = dx != 0 ? std::abs(1.0 / dx) : inf;
                const double tDz = dz != 0 ? std::abs(1.0 / dz) : inf;
                double tMx = dx != 0 ? ((dx > 0 ? (cx + 1 - fx1) : (fx1 - cx)) * tDx) : inf;
                double tMz = dz != 0 ? ((dz > 0 ? (cz + 1 - fz1) : (fz1 - cz)) * tDz) : inf;
                const int iters = std::abs(ex - cx) + std::abs(ez - cz) + 2;
                for (int k = 0; k < iters; k++) {
                    if (!g.isCellWalkable(clampC(cx), clampC(cz))) return false;
                    if (cx == ex && cz == ez) return true;
                    if (tMx < tMz) { cx += sx; tMx += tDx; }
                    else if (tMz < tMx) { cz += sz; tMz += tDz; }
                    else {
                        if (!g.isCellWalkable(clampC(cx + sx), clampC(cz))) return false;
                        if (!g.isCellWalkable(clampC(cx), clampC(cz + sz))) return false;
                        cx += sx; cz += sz; tMx += tDx; tMz += tDz;
                    }
                }
                return true;
            };
            auto segmentClear = [&](double x1, double z1, double x2, double z2) {
                if (cell < 1.5) return clearCells(x1, z1, x2, z2);
                const double dist = std::sqrt((x2 - x1) * (x2 - x1) + (z2 - z1) * (z2 - z1));
                if (dist < 0.001) return true;
                const int steps = std::max(1, static_cast<int>(std::ceil(dist / 3.5)));
                for (int i = 0; i <= steps; i++) {
                    const double t = static_cast<double>(i) / static_cast<double>(steps);
                    if (!g.isCellWalkable(toGrid(x1 + (x2 - x1) * t, minX), toGrid(z1 + (z2 - z1) * t, minZ))) return false;
                }
                return true;
            };
            auto roadLen = [&](double x1, double z1, double x2, double z2) {
                const double dist = std::sqrt((x2 - x1) * (x2 - x1) + (z2 - z1) * (z2 - z1));
                if (dist < 0.001) return 0.0;
                const int steps = std::max(1, static_cast<int>(std::ceil(dist / 3.5)));
                const double stepLen = dist / static_cast<double>(steps);
                double road = 0.0;
                for (int i = 0; i <= steps; i++) {
                    const double t = static_cast<double>(i) / static_cast<double>(steps);
                    if (g.getCellCost(toGrid(x1 + (x2 - x1) * t, minX), toGrid(z1 + (z2 - z1) * t, minZ)) > 1.0) road += stepLen;
                }
                return road;
            };
            std::vector<double> roadCum;
            if (useCost) {
                roadCum.assign(n, 0.0);
                for (int k = 1; k < n; k++) roadCum[k] = roadCum[k - 1] + roadLen(px[k - 1], pz[k - 1], px[k], pz[k]);
            }
            auto reachable = [&](int a, int j) {
                bool ok = segmentClear(px[a], pz[a], px[j], pz[j]);
                if (ok && useCost) ok = roadLen(px[a], pz[a], px[j], pz[j]) <= (roadCum[j] - roadCum[a]) + 3.5;
                return ok;
            };
            sol::table out = lua.create_table(n, 0);
            int outN = 0;
            out[++outN] = wps[1];
            int anchor = 0;
            const int last = n - 1;
            while (anchor < last) {
                int lo = anchor + 1, step = 1, hi = -1;
                while (lo < last) {
                    const int j = std::min(lo + step, last);
                    if (reachable(anchor, j)) { lo = j; step *= 2; }
                    else { hi = j; break; }
                }
                if (hi >= 0) {
                    int a = lo + 1, b = hi - 1;
                    while (a <= b) {
                        const int m = (a + b) / 2;
                        if (reachable(anchor, m)) { lo = m; a = m + 1; } else { b = m - 1; }
                    }
                }
                out[++outN] = wps[lo + 1];
                anchor = lo;
            }
            return out;
        },
        "snapToWalkable", &Grid3D::snapToWalkable,
        "snapToWalkableToward", &Grid3D::snapToWalkableToward,
        // 7º argumento opcional (ignoreCosts): A* sin costes de calzada/muros, para rutas de combate.
        "requestPath", [](Grid3D& g, const std::string& unitName, int gx1, int gz1, int gx2, int gz2, int requestGen, sol::optional<bool> ignoreCosts) {
            Brakeza::get()->PoolCompute().enqueueWithMainThreadCallback(
                std::make_shared<ThreadJobPathfinding>(&g, unitName, gx1, gz1, gx2, gz2, requestGen, ignoreCosts.value_or(false))
            );
        }
    );

}
