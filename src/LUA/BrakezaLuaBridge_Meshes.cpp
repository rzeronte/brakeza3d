/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Render/CrowdLOD.h"
#include "../../include/LUA/BrakezaLuaBridge.h"
#include "../../include/Misc/AssetPaths.h"

void LUAIntegrationMeshes(sol::state &lua)
{
    lua.new_usertype<Mesh3D>("Mesh3D",
    sol::base_classes, sol::bases<Object3D>(),
        "AssimpLoadGeometryFromFile", &Mesh3D::AssimpLoadGeometryFromFile,
        "setGeometryLODMode", [](Mesh3D* m, int mode) { m->setGeometryLODMode(mode == 1 ? GeometryLODMode::Off : GeometryLODMode::Auto); },   // 0 = Auto, 1 = siempre la malla original
        "getGeometryLODMode", [](Mesh3D* m) { return static_cast<int>(m->getGeometryLODMode()); },
        "getGeometryLODLevel", &Mesh3D::getGeometryLODLevel,
        "getGeometryLODPixels", &Mesh3D::getGeometryLODPixels,
        "BuildGrid3D", &Mesh3D::BuildGrid3D,
        "BuildOctree", &Mesh3D::BuildOctree,
        "FillGrid3DFromGeometry", &Mesh3D::FillGrid3DFromGeometry,
        "getOctree", &Mesh3D::getOctree,
        "getGrid3D", &Mesh3D::getGrid3D,
        "isRenderPipelineDefault", &Mesh3D::isRenderPipelineDefault,
        "setRenderPipelineDefault", &Mesh3D::setRenderPipelineDefault,
        // Ruta del .fbx con el que se creó el objeto (válida nada más crearlo, antes de que termine
        // la carga asíncrona) -- p.ej. RiderAttachment.lua clona el modelo de una unidad montada.
        "getModelFile", [](Mesh3D& m) -> std::string { return m.getModelFile(); },
        // Shaders de objeto (de codigo o de nodos) desde Lua. loadShader(json) anade el shader a la cadena del mesh
        // (la primera vez reserva los FBOs de la cadena); getShaderByLabel(nombre) devuelve un ShaderCustom
        // (setEnabled/isEnabled) o nil. Un shader desactivado no cuesta nada: cargar una vez y alternar con setEnabled.
        "loadShader", [](Mesh3D& m, const std::string& json) { m.LoadShader(json); },
        "getShaderByLabel", [](Mesh3D& m, const std::string& label, sol::this_state ts) -> sol::object {
            for (ShaderBaseCustom* s : m.getCustomShaders()) {
                if (s != nullptr && s->getLabel() == label) return sol::make_object(ts, s);
            }
            return sol::make_object(ts, sol::lua_nil);
        },
        "getShadersCount", [](Mesh3D& m) { return static_cast<int>(m.getCustomShaders().size()); },
        // Distancia maxima de dibujo de las instancias (scatter de arboles/rocas): 0 = sin limite.
        "getInstanceMaxDistance", &Mesh3D::getInstanceMaxDistance,
        "setInstanceMaxDistance", &Mesh3D::setInstanceMaxDistance,
        "isMipmaps", &Mesh3D::isMipmaps,
        "setMipmaps", &Mesh3D::setMipmaps,
        "isEmissionEnabled", &Mesh3D::isEmissionEnabled,
        "setEmissionEnabled", &Mesh3D::setEmissionEnabled,
        "getEmissionIntensity", &Mesh3D::getEmissionIntensity,
        "setEmissionIntensity", &Mesh3D::setEmissionIntensity,
        "getSurfaceMask", &Mesh3D::getSurfaceMask,
        "setSurfaceMask", &Mesh3D::setSurfaceMask,
        // Emision por material: con alguno marcado, solo las submeshes de esos materiales emiten (si la emision del mesh esta activa).
        "setMaterialEmissive", &Mesh3D::setMaterialEmissive,
        "isMaterialEmissive", [](Mesh3D& m, int idx) -> bool { return m.getEmissiveMaterials().count(idx) > 0; },
        "setEmissiveByTexture", &Mesh3D::setMaterialsEmissiveByTexture,     // (patron, bool) -> n materiales marcados
        "clearEmissiveMaterials", [](Mesh3D& m) { for (int i : std::set<int>(m.getEmissiveMaterials())) m.setMaterialEmissive(i, false); },
        "getMeshCount", [](Mesh3D& m) -> int {
            return (int)m.getModelTextures().size();
        },
        "setDiffuseTexture", [](Mesh3D& m, int meshIdx, const std::string& path) {
            auto& textures = m.getModelTextures();
            if (meshIdx < 0 || meshIdx >= (int)textures.size()) return;
            Image *img = imageCache.getOrLoad(FilePath::ImageFile(path));
            textures[meshIdx] = img;
            // La textura nueva nace sin mipmaps: si el modelo los tiene activados hay que aplicarlos a ella (antes el checkbox seguia en ON pero la
            // textura cambiada con setDiffuseTexture -CityStyle, uniformes, banderas- quedaba sin mipmaps hasta apagarlo y encenderlo).
            // Lua corre en el hilo principal, asi que setMipmaps toca GL directamente.
            if (img && m.isMipmaps() && !img->isMipmaps()) img->setMipmaps(true);
        },
        // setPickRedirect(objeto, sufijo): los clics sobre submeshes de esta malla cuentan como clics sobre el mismo submesh (sin el sufijo) del objeto dado
        "setPickRedirect", &Mesh3D::setPickRedirect,
        // setSubmeshHidden(nombre, oculto) / setAllSubmeshesHidden(oculto): oculta submeshes concretos (solo con frustumCullSubmeshes activo en el objeto)
        "setSubmeshHidden", [](Mesh3D& m, const std::string& submeshName, bool hidden) {
            for (auto& md : m.getMeshData()) {
                if (md.name == submeshName) md.hidden = hidden;
            }
        },
        "setAllSubmeshesHidden", [](Mesh3D& m, bool hidden) {
            for (auto& md : m.getMeshData()) md.hidden = hidden;
        },
        // Indice de material (el que usa setDiffuseTexture) del submesh de nombre dado; -1 si no existe. Con un material por submesh
        // (p. ej. las tapas de CITY_ROOFS) permite retexturizar un submesh concreto.
        "getSubmeshMaterialIndex", [](Mesh3D& m, const std::string& submeshName) -> int {
            for (const auto& md : m.getMeshData()) {
                if (md.name == submeshName) return md.materialIndex;
            }
            return -1;
        },
        "getDiffuseTextureFile", [](Mesh3D& m, int meshIdx) -> std::string {
            auto& textures = m.getModelTextures();
            if (meshIdx < 0 || meshIdx >= (int)textures.size() || textures[meshIdx] == nullptr) return "";
            return std::string(textures[meshIdx]->getFileName().c_str());
        }
    );

    lua.new_usertype<Mesh3DAnimation>("Mesh3DAnimation",
    sol::base_classes, sol::bases<Mesh3D, Object3D>(),
        "setIndexCurrentAnimation", &Mesh3DAnimation::setIndexCurrentAnimation,
        "setAnimationByName", &Mesh3DAnimation::setAnimationByName,
        "setAnimationSpeed", &Mesh3DAnimation::setAnimationSpeed,
        "getAnimationSpeed", &Mesh3DAnimation::getAnimationSpeed,
        "getIndexCurrentAnimation", &Mesh3DAnimation::getIndexCurrentAnimation,
        "isAnimationEnds", &Mesh3DAnimation::isAnimationEnds,
        "restartAnimation", &Mesh3DAnimation::restartAnimation,
        "getAnimationDuration", &Mesh3DAnimation::getAnimationDuration,
        "setLoop", &Mesh3DAnimation::setLoop,
        "isLoop", &Mesh3DAnimation::isLoop,
        "getNumAnimations", &Mesh3DAnimation::getNumAnimations,
        "getAnimationName", &Mesh3DAnimation::getAnimationName,
        "getBoneWorldPosition", &Mesh3DAnimation::getBoneWorldPosition,
        "getBoneWorldRotation", &Mesh3DAnimation::getBoneWorldRotation,
        "getBoneNames", &Mesh3DAnimation::getBoneNames,
        // LOD de animación por objeto: 0 = Auto (ajustes globales), 1 = siempre a pleno ritmo. Tramo del último frame: 0 full, 1 mid, 2 far, 3 forzado/apagado
        "setAnimLODMode", [](Mesh3DAnimation* m, int mode) { m->setAnimLODMode(mode == 1 ? AnimLODMode::Off : AnimLODMode::Auto); },
        "getAnimLODMode", [](Mesh3DAnimation* m) { return static_cast<int>(m->getAnimLODMode()); },
        "getAnimLODTier", [](Mesh3DAnimation* m) { return static_cast<int>(m->getAnimLODTier()); },
        "getAnimLODPixels", &Mesh3DAnimation::getAnimLODPixels,
        // Dibuja el esqueleto (líneas amarillas entre huesos) de todas las mallas animadas; es el mismo interruptor
        // que el menú "Draw Animation Bones"
        "setDrawBones", [](Mesh3DAnimation*, bool v) { Config::get()->DRAW_ANIMATION_BONES = v; },
        "isDrawBones",  [](Mesh3DAnimation*) { return Config::get()->DRAW_ANIMATION_BONES; }
    );

    // LOD de animación global (ver AnimationLOD.h): AnimationLOD.configure{enabled=true, fullDetailPx=140, farPx=50, midHz=30, farHz=12}; stats() del último frame
    {
        sol::table lod = lua.create_table();
        lod["isEnabled"] = []() { return Mesh3DAnimation::lodSettings.enabled; };
        lod["setEnabled"] = [](bool on) { Mesh3DAnimation::lodSettings.enabled = on; };
        lod["configure"] = [](sol::table t) {
            auto &c = Mesh3DAnimation::lodSettings;
            if (auto v = t.get<sol::optional<bool>>("enabled")) c.enabled = *v;
            if (auto v = t.get<sol::optional<float>>("fullDetailPx")) c.fullDetailPx = *v;
            if (auto v = t.get<sol::optional<float>>("farPx")) c.farPx = *v;
            if (auto v = t.get<sol::optional<float>>("midHz")) c.midHz = *v;
            if (auto v = t.get<sol::optional<float>>("farHz")) c.farHz = *v;
            Mesh3DAnimation::LodSanitizeSettings();
        };
        lod["stats"] = [](sol::this_state ts) {
            sol::state_view sv(ts);
            const auto &st = Mesh3DAnimation::lodFrameStats;
            sol::table r = sv.create_table();
            r["full"] = st.tierFull; r["mid"] = st.tierMid; r["far"] = st.tierFar; r["forced"] = st.disabled;
            r["evaluated"] = st.evaluated; r["held"] = st.held;
            return r;
        };
        // Poses en paralelo (Mesh3DAnimation::FlushDeferredPoses): para comparar con y sin
        lod["isParallel"] = []() { return Mesh3DAnimation::parallelPoses; };
        lod["setParallel"] = [](bool on) { Mesh3DAnimation::parallelPoses = on; };
        lua["AnimationLOD"] = lod;
    }

    // LOD por densidad (ver CrowdLOD.h): CrowdLOD.configure{enabled=true, range=3, enterNeighbors=6, exitNeighbors=4, interiorSectors=7,
    // animDrop=1, crowdHz=8, geoDrop=1, keepPx=160}; stats() del último frame; CrowdLOD.info(obj) -> interior, vecinas, sectores
    {
        sol::table c = lua.create_table();
        c["isEnabled"] = []() { return CrowdLOD::settings.enabled; };
        c["setEnabled"] = [](bool on) { CrowdLOD::settings.enabled = on; };
        c["configure"] = [](sol::table t) {
            auto &s = CrowdLOD::settings;
            if (auto v = t.get<sol::optional<bool>>("enabled")) s.enabled = *v;
            if (auto v = t.get<sol::optional<float>>("range")) s.range = *v;
            if (auto v = t.get<sol::optional<int>>("enterNeighbors")) s.enterNeighbors = *v;
            if (auto v = t.get<sol::optional<int>>("exitNeighbors")) s.exitNeighbors = *v;
            if (auto v = t.get<sol::optional<int>>("interiorSectors")) s.interiorSectors = *v;
            if (auto v = t.get<sol::optional<int>>("animDrop")) s.animDrop = *v;
            if (auto v = t.get<sol::optional<float>>("crowdHz")) s.crowdHz = *v;
            if (auto v = t.get<sol::optional<int>>("geoDrop")) s.geoDrop = *v;
            if (auto v = t.get<sol::optional<float>>("keepPx")) s.keepPx = *v;
            CrowdLOD::Sanitize();
        };
        c["stats"] = [](sol::this_state ts) {
            sol::state_view sv(ts);
            const auto &st = CrowdLOD::stats;
            sol::table r = sv.create_table();
            r["agents"] = st.agents; r["interior"] = st.interior; r["animDropped"] = st.animDropped; r["geoDropped"] = st.geoDropped;
            return r;
        };
        c["info"] = [](Object3D *o) -> std::tuple<bool, int, int> {
            if (o == nullptr) return {false, 0, 0};
            return {o->isCrowdInterior(), o->getCrowdNeighbors(), o->getCrowdSectorCount()};
        };
        lua["CrowdLOD"] = c;
    }

    // LOD de geometría global (ver GeometryLOD.h): GeometryLOD.configure{enabled=true, levels=4, px={220,110,50,25}, ratio={0.5,0.25,0.12,0.06}, maxError=0.05, minTriangles=300}
    {
        sol::table glod = lua.create_table();
        glod["isEnabled"] = []() { return GeometryLOD::settings.enabled; };
        glod["setEnabled"] = [](bool on) { GeometryLOD::settings.enabled = on; };
        glod["regenerate"] = []() { GeometryLOD::Invalidate(); };
        glod["configure"] = [](sol::table t) {
            auto &c = GeometryLOD::settings;
            bool rebuild = false;
            if (auto v = t.get<sol::optional<bool>>("enabled")) c.enabled = *v;
            if (auto v = t.get<sol::optional<int>>("levels")) { c.levels = *v; rebuild = true; }
            if (auto v = t.get<sol::optional<float>>("maxError")) { c.maxError = *v; rebuild = true; }
            if (auto v = t.get<sol::optional<int>>("minTriangles")) { c.minTriangles = *v; rebuild = true; }
            if (auto v = t.get<sol::optional<float>>("hysteresis")) c.hysteresis = *v;
            if (auto v = t.get<sol::optional<float>>("buildBudgetMs")) c.buildBudgetMs = *v;
            if (auto a = t.get<sol::optional<sol::table>>("px")) for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS; i++) if (auto x = a->get<sol::optional<float>>(i + 1)) c.px[i] = *x;
            if (auto a = t.get<sol::optional<sol::table>>("ratio")) for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS; i++) if (auto x = a->get<sol::optional<float>>(i + 1)) { c.ratio[i] = *x; rebuild = true; }
            GeometryLOD::Sanitize();
            if (rebuild) GeometryLOD::Invalidate();
        };
        glod["stats"] = [](sol::this_state ts) {
            sol::state_view sv(ts);
            const auto &st = GeometryLOD::stats;
            sol::table r = sv.create_table();
            r["original"] = st.objects[0]; r["lod1"] = st.objects[1]; r["lod2"] = st.objects[2]; r["lod3"] = st.objects[3]; r["lod4"] = st.objects[4]; r["forced"] = st.forced;
            r["trianglesDrawn"] = st.trianglesDrawn; r["trianglesFull"] = st.trianglesFull;
            r["levelsBuilt"] = GeometryLOD::levelsBuilt;
            return r;
        };
        lua["GeometryLOD"] = glod;
    }

    lua.new_usertype<Projectile>("Projectile",
    sol::base_classes, sol::bases<Mesh3D, Object3D>(),
        "fire", [](Projectile* p, const Vertex3D& dir, float impulse, float accuracy, float shapeRadius, int collisionGroup, int collisionMask) {
            p->setCollisionsEnabled(true);
            float r = (shapeRadius > 0.001f) ? shapeRadius : 0.1f;
            p->setSimpleShapeSize(Vertex3D(r, r, r));
            p->setCollisionShape(SIMPLE_SHAPE);
            p->setCollisionMode(CollisionMode::BODY);
            p->setLinearDamping(0.0f);
            p->setAngularDamping(0.0f);
            p->setCcdMotionThreshold(0.05f);
            p->setCcdSweptSphereRadius(r);
            p->makeProjectileRigidBody(
                1.0f,
                dir,
                impulse,
                accuracy,
                Components::get()->Collisions()->getDynamicsWorld(),
                SIMPLE_SHAPE,
                collisionGroup,
                collisionMask
            );
        },
        "getDirection", &Projectile::getDirection,
        "setDirection", &Projectile::setDirection
    );

    lua.new_usertype<Image3DAnimation>("BillboardAnimation",
    sol::base_classes, sol::bases<Object3D>(),
        "CreateAnimation", &Image3DAnimation::CreateAnimation,
        "setAnimation", &Image3DAnimation::setAnimation,
        // pausa la animación y fija el frame (sincronizar un sprite con otra magnitud, p.ej. el giro de la baliza)
        "setFrame", &Image3DAnimation::setFrame,
        "UpdateBillboardSize", &Image3DAnimation::UpdateBillboardSize,
        "setTowardsCamera", &Image3DAnimation::setTowardsCamera,
        "setSize", &Image3DAnimation::setSize,
        "setRenderFB", &Image3DAnimation::setRenderFB,
        // true: el objeto se elimina solo al terminar UNA pasada de la animación (WeaponFX, sprites de un solo uso)
        "setAutoRemoveAfterAnimation", &Image3DAnimation::setAutoRemoveAfterAnimation
    );

    lua.new_usertype<Image3DAnimation360>("BillboardAnimation8Directions",
        sol::base_classes, sol::bases<Object3D>()
    );

    lua.new_usertype<ScriptLUATypeData>("ScriptLUATypeData",
    "name", &ScriptLUATypeData::name,
        "value", &ScriptLUATypeData::value
    );

    lua.new_usertype<Scene>("Scene",
        "getName",    &Scene::getName,
        "getFilePath",&Scene::getFilePath,
        "isActive",   &Scene::isActive,
        "setActive",  &Scene::setActive,
        "getObjects", [](Scene* s, sol::this_state st) -> sol::table {
            sol::state_view lua(st);
            sol::table result = lua.create_table();
            int i = 1;
            for (auto *obj : s->getObjects()) result[i++] = obj;
            return result;
        }
    );

    lua.new_usertype<SceneLoader>("SceneLoader",
        "clearWorld", &SceneLoader::ClearWorld,
        "cleanWorld", &SceneLoader::CleanWorld,
        "setSceneActive", [](SceneLoader*, std::string name, bool active) {
            SceneLoader::setSceneActive(name, active);
        },
        "setSceneHidden", [](SceneLoader*, std::string name, bool hidden) {
            SceneLoader::setSceneHidden(name, hidden);
        },
        "unloadScene", [](SceneLoader*, std::string name) {
            SceneLoader::UnloadScene(name);
        },
        "reloadScene", [](SceneLoader*, std::string name) {
            SceneLoader::ReloadScene(name);
        },
        "SaveScene", [](SceneLoader*, std::string path) {
            SceneLoader::SaveScene(FilePath::SceneFile(path));
        },
        "LoadScene", [](SceneLoader*, std::string path) {
            SceneLoader::LoadScene(FilePath::SceneFile(path));
        },
        "loadSceneAdditive", [](SceneLoader*, std::string path,
                                sol::optional<bool> scripts,
                                sol::optional<bool> shaders,
                                sol::optional<bool> camera,
                                sol::optional<bool> renderSettings,
                                sol::optional<bool> startScripts) {
            SceneLoader::LoadSceneAdditive(
                FilePath::SceneFile(path),
                scripts.value_or(false),
                shaders.value_or(false),
                camera.value_or(false),
                renderSettings.value_or(false),
                startScripts.value_or(false)
            );
        },
        "loadSceneADS", [](SceneLoader*, std::string name) {
            auto *scene = Components::get()->Scripting()->getSceneByName(name);
            if (!scene) return;
            const std::string &path = scene->getFilePath();
            FILE *f = fopen(AssetPaths::Resolve(path).c_str(), "rb");
            if (!f) return;
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            rewind(f);
            std::string buf(sz, '\0');
            fread(buf.data(), 1, sz, f);
            fclose(f);
            cJSON *root = cJSON_Parse(buf.c_str());
            if (!root) return;
            SceneLoader::LoadADSSettings(root);
            cJSON_Delete(root);
        }
    );

    lua.new_usertype<Image2D>("Image2D",
    sol::base_classes, sol::bases<Object3D>(),
        "setScreenPosition",    &Image2D::setScreenPosition,
        "setWindowPosition",    &Image2D::setWindowPosition,
        "setSize",              &Image2D::setSize,
        "setFilePath",          &Image2D::setFilePath,
        "loadVideo",            &Image2D::loadVideo,
        "stopVideo",            &Image2D::stopVideo,
        "isVideoFinished",      &Image2D::isVideoFinished,
        "hasVideo",             &Image2D::hasVideo,
        "setDrawInBackground",  &Image2D::setDrawInBackground,
        "isDrawInBackground",   &Image2D::isDrawInBackground
    );

    lua.new_usertype<Image2DAnimation>("Image2DAnimation",
    sol::base_classes, sol::bases<Object3D>(),
        "updatePosition", &Image2DAnimation::updatePosition
    );

    lua.new_usertype<Image3D>("Image3D",
       sol::base_classes, sol::bases<Object3D>(),
       "getImage", &Image3D::getImage         // para activar mipmaps en fondos y planos grandes: img:setMipmaps(true)
    );

    lua.new_usertype<LightPoint>("LightPoint3D",
    sol::base_classes, sol::bases<Object3D>(),
        "setConstant", &LightPoint::setConstant,
        "setLinear", &LightPoint::setLinear,
        "setCuadratic", &LightPoint::setCuadratic,
        "setColor", &LightPoint::setColor,
        "setColorSpecular", &LightPoint::setColorSpecular,
        "setAmbient", &LightPoint::setAmbient,
        "setFrustumCullingEnabled", &LightPoint::setFrustumCullingEnabled,
        "setFrustumCullingOffset",  &LightPoint::setFrustumCullingOffset,
        "getFrustumCullingEnabled", &LightPoint::getFrustumCullingEnabled,
        "getFrustumCullingOffset",  &LightPoint::getFrustumCullingOffset
    );

    lua.new_usertype<LightSpot>("SpotLight3D",
    sol::base_classes, sol::bases<LightPoint, Object3D>(),
        "setCutOff", &LightSpot::setCutOff,
        "setOuterCutOff", &LightSpot::setOuterCutOff,
        "setCastsShadow", &LightSpot::setCastsShadow,
        "getCastsShadow", &LightSpot::getCastsShadow
    );

}
