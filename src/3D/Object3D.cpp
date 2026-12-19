/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#include <iostream>
#include <algorithm>
#include <thread>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>
#include "../../include/3D/Object3D.h"
#include "../../include/Misc/Tools.h"
#include "../../include/Components/Components.h"
#include "../../include/Brakeza.h"
#include "../../include/Render/Drawable.h"
#include "../../include/GUI/Inspectors/Object3DGUI.h"
#include "../../include/Render/Profiler.h"

Object3D::Object3D()
:
    id(Brakeza::getNextUniqueObjectId()),
    pickingColor(Color::idToColor(id)),
    type(ObjectType::Object3D)
{
    Brakeza::get()->registerLiveObject(this);
}

Vertex3D Object3D::up() const
{
    Vertex3D v = getRotation() * Config::get()->up;
    return v.getNormalize();
}

Vertex3D Object3D::down() const
{
    Vertex3D v = getRotation() * Config::get()->down;
    return v.getNormalize();
}

Vertex3D Object3D::forward() const
{
    Vertex3D v = getRotation() * Config::get()->forward;
    return v.getNormalize();
}

Vertex3D Object3D::backwards() const
{
    Vertex3D v = getRotation() * Config::get()->backward;

    return v.getNormalize();
}

Vertex3D Object3D::right() const
{
    Vertex3D v = getRotation() * Config::get()->right;

    return v.getNormalize();
}

Vertex3D Object3D::left() const
{
    Vertex3D v = getRotation() * Config::get()->left;

    return v.getNormalize();
}

void Object3D::onUpdateScripts()
{
    if (isRemoved() || !isEnabled()) return;

    distanceToCamera = Components::get()->Camera()->getCamera()->getPosition().distance(getPosition());

    for (auto &a : attachedObjects) {
        if (!a->isEnabled()) continue;
        a->onUpdateScripts();
    }

    if (!pendingScripts.empty()) {
        for (auto *s : pendingScripts) {
            scripts.push_back(s);
            s->ReloadEnvironment(luaEnvironment);
            invalidateScriptCallbacks();
            s->RunEnvironment(luaEnvironment, "onStart");
        }
        pendingScripts.clear();
    }

    if (Components::get()->Scripting()->isExecuting()) {
        RunScripts();
    }
}

void Object3D::onUpdate()
{
    if (isRemoved() || !isEnabled()) return;

    for (auto &a: attachedObjects) {
        if (!a->isEnabled()) continue;
        a->onUpdate();
    }
}

void Object3D::onUpdateCulled()
{
    if (isRemoved() || !isEnabled()) return;

    for (auto &a: attachedObjects) {
        if (!a->isEnabled()) continue;
        a->onUpdateCulled();
    }
}

void Object3D::RunScripts()
{
    // Sin scripts no hay nada que hacer -- y antes se construía igualmente la cadena del profiler
    // para CADA objeto habilitado de la escena, cada frame. Las claves "[O] objeto/script_update"
    // solo se construyen con el detalle de scripts del profiler activo (2026-10-09).
    if (scripts.empty()) return;
    auto* profiler  = Profiler::get();
    const bool profileOn = profiler->isScriptDetailEnabled();

    for (auto &script: scripts) {
        if (script->isExternalTick()) {
            // ritmo externo: no se ejecuta aquí; si le toca, lo recoge su sistema central (ScriptTicks.take)
            float dt = 0.0f;
            if (script->PollExternalTick(dt)) ScriptLUA::pushExternalTick(script->getName(), this, dt);
            continue;
        }
        if (profileOn) {
            const std::string key = "[O] " + getName() + "/" + script->getName() + "_update";
            auto& sm = profiler->getScriptMeasures();
            Profiler::StartMeasure(sm, key);
            script->RunEnvironment(luaEnvironment, "onUpdate", std::nullopt, &cbUpdate);
            Profiler::EndMeasure(sm, key);
            Profiler::CountTick(sm, key, script->getTicksPerSecond(), script->didTickThisFrame());
        } else {
            script->RunEnvironment(luaEnvironment, "onUpdate", std::nullopt, &cbUpdate);
        }
        if (isGUISelected()) {
            //script->RunEnvironment(luaEnvironment, "onClick");
        }
    }
}

void Object3D::setScriptTickRate(int ticksPerSecond, const std::string &scriptName)
{
    for (auto *script : scripts) {
        if (script == nullptr) continue;
        if (!scriptName.empty() && script->getName() != scriptName) continue;
        script->setTickRate(ticksPerSecond);
    }
}

void Object3D::setScriptTickPeriod(float seconds, const std::string &scriptName)
{
    for (auto *script : scripts) {
        if (script == nullptr) continue;
        if (!scriptName.empty() && script->getName() != scriptName) continue;
        script->setTickPeriod(seconds);
    }
}

void Object3D::setScriptExternalTick(const std::string &scriptName, bool v)
{
    for (auto *script : scripts) {
        if (script == nullptr) continue;
        if (!scriptName.empty() && script->getName() != scriptName) continue;
        script->setExternalTick(v);
    }
}

int Object3D::getScriptTickRate(const std::string &scriptName) const
{
    for (auto *script : scripts) {
        if (script == nullptr) continue;
        if (!scriptName.empty() && script->getName() != scriptName) continue;
        return script->getTicksPerSecond();
    }
    return 0;
}

void Object3D::postUpdate()
{
    if (!isEnabled()) return;

    for (auto a: attachedObjects) {
        if (a->isEnabled()) a->postUpdate();
    }

    if (Config::get()->RENDER_OBJECTS_AXIS) {
        Drawable::drawObject3DAxis(this,true,true,true);
    }

    if (!scripts.empty()) {
        // Claves del profiler solo con el detalle de scripts activo (ver RunScripts)
        auto* profiler  = Profiler::get();
        const bool profileOn = profiler->isScriptDetailEnabled();

        for (auto &script: scripts) {
            if (profileOn) {
                const std::string key = "[O] " + getName() + "/" + script->getName() + "_post";
                auto& sm = profiler->getScriptMeasures();
                Profiler::StartMeasure(sm, key);
                script->RunEnvironment(luaEnvironment, "postUpdate", std::nullopt, &cbPostUpdate);
                Profiler::EndMeasure(sm, key);
            } else {
                script->RunEnvironment(luaEnvironment, "postUpdate", std::nullopt, &cbPostUpdate);
            }
        }
    }
}

void Object3D::DrawPropertiesGUI()
{
    Object3DGUI::DrawPropertiesGUI(this);
}

void Object3D::AddToPosition(const Vertex3D &v)
{
    this->position = this->position + v;
}

void Object3D::setEnableLights(bool value)
{
    enableLights = value;
}

void Object3D::LookAt(Object3D *o)
{
    LookAt(o->getPosition());
}

void Object3D::LookAt(const Vertex3D &target)
{
    Vertex3D direction = (target - position).getInverse().getNormalize();

    // Primary world-up: (0,1,0) -- matches the engine's own Y-up convention (Config::up,
    // Camera3D::getGLMMat4ViewMatrix's worldUp/fallback pair). Using (0,0,1) here used to
    // make billboards (Image3D::LookAtBillboard) lose track of camera yaw specifically in
    // near-top-down views: the RTS camera's cenital mode (CameraRTS.lua, pitch ~89 deg) still
    // allows free yaw, and with Z as the reference axis the resulting "up" stopped depending
    // on yaw entirely at steep pitch, so sprites stayed glued to a fixed world rotation while
    // everything else on screen rotated with the camera. Fallback (0,0,1) only for the true
    // singularity: direction nearly parallel to world Y (looking straight up/down), which
    // would otherwise zero out the cross product and produce a NaN rotation.
    Vertex3D worldUp(0, 1, 0);
    Vertex3D rightVector = worldUp % direction;
    if (rightVector.getModule() < 0.001f) {
        worldUp = Vertex3D(0, 0, 1);
        rightVector = worldUp % direction;
    }

    Vertex3D correctedUpVector = direction % rightVector.getNormalize();
    setRotation(M3::getFromVectors(direction, correctedUpVector));
}

void Object3D::AttachScript(ScriptLUA *script)
{
    if (!script) {
        LOG_ERROR("[Object3D] AttachScript: null script pointer");
        return;
    }
    if (script->getType() != SCRIPT_OBJECT) {
        LOG_ERROR("[Object3D] Error: Cannot attach Global script to Object3D. Only Object scripts are allowed.");
        delete script;
        return;
    }

    if (luaEnvironment.valid()) {
        // El objeto ya está en escena: el script se inicializará al inicio del siguiente
        // onUpdateScripts(), fuera de cualquier iteración Lua activa.
        pendingScripts.push_back(script);
    } else {
        // Todavía no en escena: AddObject3D lo inicializará vía ReloadScriptsEnvironment().
        scripts.push_back(script);
    }
}

void Object3D::AttachAndInitScript(ScriptLUA *script)
{
    if (!script || script->getScriptFilename().empty()) {
        LOG_ERROR("[Object3D] AttachAndInitScript: script is null or failed to load.");
        delete script;
        return;
    }
    if (script->getType() != SCRIPT_OBJECT) {
        LOG_ERROR("[Object3D] AttachAndInitScript: only Object scripts allowed.");
        delete script;
        return;
    }
    scripts.push_back(script);
    if (luaEnvironment.valid()) {
        script->ReloadEnvironment(luaEnvironment);
        invalidateScriptCallbacks();
        script->RunEnvironment(luaEnvironment, "onStart");
    }
    LOG_MESSAGE("[Object3D] AttachAndInitScript: '%s' attached to '%s'", script->getName().c_str(), getName().c_str());
}

void Object3D::ReloadScriptsEnvironment()
{
    if (!luaEnvironment.valid()) {
        auto &lua = Components::get()->Scripting()->getLua();
        luaEnvironment = sol::environment(lua, sol::create, lua.globals());
        luaEnvironment["this"] = this;
    }
    for (auto &script : scripts) {
        script->ReloadEnvironment(luaEnvironment);
    }
    invalidateScriptCallbacks();
}

void Object3D::ReloadScriptsCode() const
{
    for (auto &script : scripts) {
        script->ReloadScriptCode();
    }
}

void Object3D::ReloadScriptEnvironment(ScriptLUA *script)
{
    if (!luaEnvironment.valid()) return;

    script->RunEnvironment(luaEnvironment, "onEnd", std::nullopt);
    script->ReloadScriptCode();
    script->ReloadEnvironment(luaEnvironment);
    invalidateScriptCallbacks();
    script->RunEnvironment(luaEnvironment, "onStart", std::nullopt);
}

void Object3D::RemoveScript(const ScriptLUA *script)
{
    LOG_MESSAGE("Removing object script %s", script->scriptFilename.c_str());

    for (auto it = scripts.begin(); it != scripts.end(); ++it) {
        if ((*it)->scriptFilename == script->scriptFilename) {
            delete *it;
            scripts.erase(it);
            invalidateScriptCallbacks();
            return;
        }
    }
}

void Object3D::RunStartScripts()
{
    for (auto &script : scripts) {
        script->RunEnvironment(luaEnvironment, "onStart");
    }
}

// ── Variables del script con tipo (ver Object3D.h) ────────────────────────────────────────────────────────────────
// Lee env[varName] dejando el valor en la cima de la pila (el entorno hereda de _G por metatabla: lua_getfield la respeta).
// Devuelve el lua_State* o nullptr si el entorno no es válido; el llamador DEBE hacer lua_pop(L, 2) después.
static lua_State *pushScriptVar(const sol::environment &env, const char *varName)
{
    if (!env.valid()) return nullptr;
    lua_State *L = env.lua_state();
    env.push();
    lua_getfield(L, -1, varName);
    return L;
}

sol::optional<double> Object3D::getScriptNumber(const char *varName) const
{
    lua_State *L = pushScriptVar(luaEnvironment, varName);
    if (L == nullptr) return sol::nullopt;
    sol::optional<double> result;
    if (lua_isnumber(L, -1)) result = static_cast<double>(lua_tonumber(L, -1));
    lua_pop(L, 2);
    return result;
}

sol::optional<std::string> Object3D::getScriptString(const char *varName) const
{
    lua_State *L = pushScriptVar(luaEnvironment, varName);
    if (L == nullptr) return sol::nullopt;
    sol::optional<std::string> result;
    const int t = lua_type(L, -1);
    if (t == LUA_TSTRING || t == LUA_TNUMBER) {
        size_t len = 0;
        const char *str = lua_tolstring(L, -1, &len);   // un número se convierte como lo haría tostring
        if (str != nullptr) result = std::string(str, len);
    } else if (t == LUA_TBOOLEAN && lua_toboolean(L, -1)) {
        result = std::string("true");
    }
    lua_pop(L, 2);
    return result;
}

sol::optional<bool> Object3D::getScriptBool(const char *varName) const
{
    lua_State *L = pushScriptVar(luaEnvironment, varName);
    if (L == nullptr) return sol::nullopt;
    sol::optional<bool> result;
    if (lua_type(L, -1) == LUA_TBOOLEAN) result = lua_toboolean(L, -1) != 0;
    lua_pop(L, 2);
    return result;
}

void Object3D::setScriptNumber(const char *varName, double value)
{
    if (!luaEnvironment.valid()) return;
    lua_State *L = luaEnvironment.lua_state();
    luaEnvironment.push();
    lua_pushnumber(L, value);
    lua_setfield(L, -2, varName);
    lua_pop(L, 1);
}

void Object3D::setScriptString(const char *varName, const std::string &value)
{
    if (!luaEnvironment.valid()) return;
    lua_State *L = luaEnvironment.lua_state();
    luaEnvironment.push();
    lua_pushlstring(L, value.data(), value.size());
    lua_setfield(L, -2, varName);
    lua_pop(L, 1);
}

void Object3D::setScriptBool(const char *varName, bool value)
{
    if (!luaEnvironment.valid()) return;
    lua_State *L = luaEnvironment.lua_state();
    luaEnvironment.push();
    lua_pushboolean(L, value ? 1 : 0);
    lua_setfield(L, -2, varName);
    lua_pop(L, 1);
}

void Object3D::setBelongToScene(bool belongToScene)
{
    Object3D::belongToScene = belongToScene;
}

glm::mat4 Object3D::getModelMatrix() const
{
    glm::vec3 scaled(scale3D.x, scale3D.y, scale3D.z);
    glm::vec3 translated = position.toGLM();
    glm::mat4 translationMatrix = glm::translate(glm::mat4(1.0f), translated);
    glm::mat4 rotationMatrix = glm::mat4(getRotation().toGLMMat3());
    glm::mat4 scaleMatrix = glm::scale(glm::mat4(1.0f), scaled);

    return translationMatrix * rotationMatrix * scaleMatrix;
}

void Object3D::MakeKineticBody(float x, float y, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask)
{
    LOG_MESSAGE("[Object3D] makeKineticBody for %s", getName().c_str());

    btTransform t;
    t.setIdentity();
    t.setOrigin(getPosition().toBullet());

    kinematicBody = new btPairCachingGhostObject();
    kinematicBody->setWorldTransform(t);

    auto capsule = new btCapsuleShape(kinematicCapsuleSize.x, kinematicCapsuleSize.y);
    capsule->setMargin(shapeMargin);

    btVector3 inertia(0, 0, 0);
    if (mass > 0) {
        capsule->calculateLocalInertia(mass, inertia);
    }
    kinematicBody->setCollisionShape(capsule);
    kinematicBody->setUserPointer(this);
    kinematicBody->setUserIndex(Config::CollisionSource::OBJECT_COLLIDER);
    kinematicBody->setCollisionFlags(btCollisionObject::CF_CHARACTER_OBJECT);

    characterController = new btKinematicCharacterController(
        kinematicBody,
        dynamic_cast<btConvexShape *>(kinematicBody->getCollisionShape()),
        0.1f
    );

    characterController->setGravity(Config::get()->gravity.toBullet());
    characterController->setUseGhostSweepTest(false);
    characterController->setMaxSlope(btRadians(45)); // Max slope

    world->addCollisionObject(
            kinematicBody,
        Config::collisionGroups::AllFilter,
        Config::collisionGroups::AllFilter
    );

    world->addAction(characterController);
}

void Object3D::MakeSimpleRigidBody(float mass, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask)
{
    LOG_MESSAGE("[Object3D] makeSimpleRigidBody for %s", getName().c_str());

    setMass(mass);

    btTransform transformation;
    transformation.setIdentity();
    transformation.setOrigin(getPosition().toBullet());

    btMatrix3x3 brakezaRotation = rotation.toBulletMat3();
    btQuaternion qRotation;
    brakezaRotation.getRotation(qRotation);

    transformation.setRotation(qRotation);
    btCollisionShape *collisionShape = nullptr;

    if (getCollisionShape() == SIMPLE_SHAPE) {
        collisionShape = new btBoxShape(simpleShapeSize.toBullet());
    }

    if (getCollisionShape() == CAPSULE_SHAPE) {
        collisionShape = new btCapsuleShape(kinematicCapsuleSize.x, kinematicCapsuleSize.y);
    }

    if (collisionShape == nullptr) {
        LOG_ERROR("Collider Shape not valid!!. Exiting...");
        exit(-1);
    }

    collisionShape->setMargin(shapeMargin);

    btVector3 inertia(0, 0, 0);
    if (mass > 0) {
        collisionShape->calculateLocalInertia(mass, inertia);
    }

    btRigidBody::btRigidBodyConstructionInfo cInfo(
        mass,
        new btDefaultMotionState(transformation),
        collisionShape,
        inertia
    );

    body = new btRigidBody(cInfo);
    body->activate(true);
    body->setUserPointer(this);
    body->setUserIndex(Config::CollisionSource::OBJECT_COLLIDER);
    body->setRestitution(restitution);
    body->setAngularFactor(angularFactor.toBullet());
    body->setLinearFactor(linearFactor.toBullet());
    body->setFriction(friction);
    body->setDamping(linearDamping, angularDamping);
    body->setCcdMotionThreshold(ccdMotionThreshold);
    body->setCcdSweptSphereRadius(ccdSweptSphereRadius);

    world->addRigidBody(body, collisionGroup, collisionMask);
}

btRigidBody* Object3D::BuildSimpleRigidBodyOnly(float mass)
{
    setMass(mass);

    btTransform transformation;
    transformation.setIdentity();
    transformation.setOrigin(getPosition().toBullet());

    btMatrix3x3 brakezaRotation = rotation.toBulletMat3();
    btQuaternion qRotation;
    brakezaRotation.getRotation(qRotation);
    transformation.setRotation(qRotation);

    btCollisionShape *collisionShape = nullptr;

    if (getCollisionShape() == SIMPLE_SHAPE) {
        collisionShape = new btBoxShape(simpleShapeSize.toBullet());
    }

    if (getCollisionShape() == CAPSULE_SHAPE) {
        collisionShape = new btCapsuleShape(kinematicCapsuleSize.x, kinematicCapsuleSize.y);
    }

    if (collisionShape == nullptr) {
        LOG_ERROR("Collider Shape not valid!!. Exiting...");
        return nullptr;
    }

    collisionShape->setMargin(shapeMargin);

    btVector3 inertia(0, 0, 0);
    if (mass > 0) {
        collisionShape->calculateLocalInertia(mass, inertia);
    }

    btRigidBody::btRigidBodyConstructionInfo cInfo(
        mass,
        new btDefaultMotionState(transformation),
        collisionShape,
        inertia
    );

    auto* b = new btRigidBody(cInfo);
    b->activate(true);
    b->setUserPointer(this);
    b->setUserIndex(Config::CollisionSource::OBJECT_COLLIDER);
    b->setRestitution(restitution);
    b->setAngularFactor(angularFactor.toBullet());
    b->setLinearFactor(linearFactor.toBullet());
    b->setFriction(friction);
    b->setDamping(linearDamping, angularDamping);
    b->setCcdMotionThreshold(ccdMotionThreshold);
    b->setCcdSweptSphereRadius(ccdSweptSphereRadius);

    return b;
}

void Object3D::Integrate()
{
    if (!isCollisionsEnabled()) return;

    if (getCollisionMode() == GHOST) {
        bool simpleShape = getCollisionShape() == SIMPLE_SHAPE || getCollisionShape() == CAPSULE_SHAPE;
        auto tf = simpleShape
            ? Tools::GLMMatrixToBulletTransformNoScale(getModelMatrix())
            : Tools::GLMMatrixToBulletTransform(getModelMatrix());
        getGhostObject()->setWorldTransform(tf);
    }

    if (getCollisionMode() == BODY) {
        UpdateFromBullet();
    }

    if (getCollisionMode() == KINEMATIC) {
        btTransform t = kinematicBody->getWorldTransform();
        setPosition(Vertex3D::fromBullet(t.getOrigin()));
    }
}

void Object3D::UpdateFromBullet()
{
    if (body == nullptr || mass <= 0) {
        return;
    }

    btTransform t;
    body->getMotionState()->getWorldTransform(t);

    setPosition(Vertex3D::fromBullet(t.getOrigin()));

    btMatrix3x3 matrixRotation;
    matrixRotation.setRotation(t.getRotation());

    setRotation(M3::fromMat3Bullet(matrixRotation));
}

void Object3D::ResolveCollision(CollisionInfo with)
{
    if (Config::get()->LOG_COLLISION_OBJECTS) {
        auto *object = static_cast<Object3D *>(with.with);
        LOG_MESSAGE("Object3D: Collision %s with %s",  getName().c_str(), object->getName().c_str());
    }

    if (Components::get()->Scripting()->isExecuting()) {
        RunResolveCollisionScripts(with);
    }
}

void Object3D::RunResolveCollisionScripts(CollisionInfo with)
{
    //auto *object = static_cast<Object3D *>(with.with);
    const sol::state &lua = Components::get()->Scripting()->getLua();

    sol::object luaValue = sol::make_object(lua, with);

    // Un onCollision puede quitar (RemoveScript -> delete) o añadir scripts (AttachAndInitScript ->
    // realoja el vector) o eliminar el objeto: recorrer una copia y comprobar antes de cada llamada
    // que el script sigue enganchado. Crash 0xC0000005 en ScriptLUA::RunEnvironment (this nulo)
    // llamado desde aquí, 2026-10-12.
    const std::vector<ScriptLUA *> snapshot = scripts;
    for (auto *script : snapshot) {
        if (isRemoved()) break;
        if (script == nullptr || std::find(scripts.begin(), scripts.end(), script) == scripts.end()) continue;
        script->RunEnvironment(luaEnvironment, "onCollision", luaValue);
    }
}

void Object3D::SetupGhostCollider(CollisionShape mode)
{
    LOG_MESSAGE("[Collider] setupGhostCollider");
    RemoveCollisionObject();

    setCollisionMode(GHOST);
    setCollisionShape(mode);

    if (getCollisionShape() == SIMPLE_SHAPE || getCollisionShape() == CAPSULE_SHAPE) {
        makeSimpleGhostBody(
            getPosition(),
            getModelMatrix(),
            simpleShapeSize,
            Brakeza::get()->getComponentsManager()->Collisions()->getDynamicsWorld(),
            collisionGroup,
            collisionMask
        );
    }
}

bool Object3D::isGUISelected() const
{
    return Components::get()->Render()->isObjectInSelection(this);
}

void Object3D::setMultiScene(bool value)
{
    multiScene = value;
}

void Object3D::AttachObject(Object3D* o)
{
    attachedObjects.push_back(o);
}

void Object3D::setAlpha(float alpha)
{
    Object3D::alpha = alpha;
}

void Object3D::setAlphaEnabled(bool value)
{
    alphaEnabled = value;
}

void Object3D::setScale(float value)
{
    scale3D = Vertex3D(value, value, value);
}

void Object3D::setScaleV(const Vertex3D& v)
{
    scale3D = v;
}

void Object3D::setRemoved(bool value)
{
    if (value && !removed) {
        LOG_MESSAGE("[Object3D] setRemoved(true) on '%s' (%p)", getName().c_str(), (void*)this);
    }
    removed = value;
}

void Object3D::setDrawOffset(const Vertex3D &value)
{
    drawOffset = value;
}

void Object3D::setParent(Object3D *object)
{
    parent = object;
}

void Object3D::setName(const std::string& value)
{
    name = value;
}

void Object3D::setEnabled(bool value)
{
    // (2026-09-15) Se probo loguear aqui con getName() para el mismo chase -- MAL: getName()
    // lee this->name, y en un caso real de UAF (this apunta a memoria ya liberada/corrupta) esa
    // lectura crasheaba ANTES de imprimir nada, disfrazando un UAF de "puntero null" (0x68 no
    // era this+offset, era el valor basura leido DENTRO del std::string corrupto de name al
    // intentar imprimirlo). El print seguro (solo el puntero, sin desreferenciar) esta en el
    // binding Lua (BrakezaLuaBridge.h), que es donde realmente hace falta para el chase.
    enabled = value;
}

void Object3D::setPosition(const Vertex3D &p)
{
    if (debugJumpThreshold > 0.0f) {
        const float dx = p.x - position.x, dz = p.z - position.z;
        if (dx * dx + dz * dz > debugJumpThreshold * debugJumpThreshold) reportPositionJump(p);
    }
    position = p;
}

void Object3D::reportPositionJump(const Vertex3D &p) const
{
    if (std::this_thread::get_id() != Brakeza::get()->getMainThreadId()) return;
    if (!debugJumpFilter.empty() && getName().find(debugJumpFilter) == std::string::npos) return;
    lua_State *L = Components::get()->Scripting()->getLua().lua_state();
    luaL_traceback(L, L, "", 0);
    const char *tb = lua_tostring(L, -1);
    std::cout << "[JUMPTRACE] " << getName() << " (" << position.x << "," << position.z << ") -> (" << p.x << "," << p.z
              << ")" << (tb != nullptr && tb[0] != '\0' ? tb : "\n\t[engine: sin script en marcha]") << std::endl;
    lua_pop(L, 1);
}

void Object3D::setRotation(const M3 &r)
{
    this->rotation = r;
}

Object3D::~Object3D()
{
    // PRIMERISIMA linea: sacar este puntero del registro de "vivos" antes de tocar nada mas,
    // para que isValidObjectPointer() ya lo vea invalido desde el instante mas temprano
    // posible. Ver Brakeza::livePointers / isValidObjectPointer().
    Brakeza::get()->unregisterLiveObject(this);
    if (spatialSlot >= 0) Brakeza::get()->getSpatialIndex().unregister(this);
    if (crowdSlot >= 0) Brakeza::get()->getCrowd().remove(this);
    if (unitSimSlot >= 0) Brakeza::get()->getUnitSim().remove(this);

    // Log con nombre + puntero: el SEH handler (main.cpp) imprime la direccion de memoria
    // exacta que causo un 0xC0000005 -- cruzarla contra este log identifica que objeto se
    // estaba destruyendo justo antes, sin depender de leer memoria ya corrupta en el momento
    // del crash (asi se identifico el UAF de 'rally_marker' en HUDManager.getNameCached).
    // Solo con Logging > "Verbose (per-object)" activo: con ~1000 objetos por reinicio, este
    // log (+ Mesh3D/Collider) congelaba ~1 s el frame de destrucción.
    LOG_VERBOSE("[Object3D] ~Object3D '%s' (%p)", getName().c_str(), (void*)this);

    for (auto a: attachedObjects) {
        delete a;
    }

    if (isCollisionsEnabled()) {
        RemoveCollisionObject();
    }

    auto *scene = getScene();
    if (scene) scene->removeObject(this);
}