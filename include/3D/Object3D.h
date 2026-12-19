/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef SDL2_3D_ENGINE_OBJECT3D_H
#define SDL2_3D_ENGINE_OBJECT3D_H

//#define SOL_ALL_SAFETIES_ON 1
#define SOL_SAFE_USERTYPE 1
#define SOL_SAFE_REFERENCES  0
#define SOL_SAFE_NUMERICS 1
#define SOL_SAFE_GETTER 0
#define SOL_SAFE_FUNCTION_CALLS 0

#include <cstdint>
#include <string>
#include <vector>
#include <glm/detail/type_mat4x4.hpp>
#include "Vertex3D.h"
#include "../SceneObjectTypes.h"
#include "../Render/M3.h"
#include "../Misc/ScriptLUA.h"
#include "../../sol/sol.hpp"
#include "../GUI/GUITypes.h"
#include "../Render/Collider.h"
#include "../Render/Color.h"

class Object3DGUI;
class Scene;

struct RenderSettings {
    GLenum mode_src = GL_SRC_ALPHA;
    GLenum mode_dst = GL_ONE_MINUS_SRC_ALPHA;
    bool blend = true;
    bool culling = true;
    bool depthTest = true;
    bool writeDepth = true;
    bool shadowMap = true;
    bool frustumCulling = true;
};

class Object3D: public Collider
{
protected:
    unsigned int id = 0;
    Vertex3D scale3D = Vertex3D(1.f, 1.f, 1.f);
    float alpha = 1.f;
    float distanceToCamera = 0.f;
    float boundingRadius = 2.0f;
    bool enabled = true;
    bool removed = false;
    bool belongToScene = false;
    bool visibleInFrustum = true;
    // Oculto solo para el render (p. ej. bajo la niebla de guerra): se trata como fuera de cámara
    // (onUpdateCulled, sin G-Buffer/transparencias/sombras) pero sus scripts y colisiones siguen.
    bool renderHidden = false;
    // Índice espacial (ver SpatialIndex): máscara de la lógica de juego (0 = fuera del índice) y
    // posición en su lista de miembros (-1 = no está). Solo los toca SpatialIndex.
    uint32_t spatialMask = 0;
    int spatialSlot = -1;
    // Resolución de solapes (ver CrowdSolver): posición en su lista de agentes (-1 = no es agente). Solo la toca CrowdSolver.
    int crowdSlot = -1;
    // Simulacion de masas en GPU (ver UnitSimGPU): hueco en sus buffers (-1 = no es agente). Solo lo toca UnitSimGPU.
    int unitSimSlot = -1;
    // LOD por densidad (ver CrowdLOD.h): vecinas contadas en el último step, sectores ocupados (máscara de 8) y si está dentro de un grupo
    int crowdNeighbors = 0;
    uint8_t crowdSectors = 0;
    bool crowdInterior = false;
    // Carpeta organizativa de su escena (Scene::folders, solo editor). 0 = sin carpeta.
    int folderId = 0;
    bool multiScene = false;
    bool alphaEnabled = false;
    Scene *scene = nullptr;
    bool enableLights = true;
    bool selectable = true;
    // false: no se dibuja en el pase de picking (seleccion con el raton, hover, clic sobre submallas). Para geometria que
    // nunca se clica (decoracion, farolas, ventanas): con MOUSE_CLICK_SELECT_OBJECT3D activo todo lo visible se pintaba
    // dos veces por frame
    bool pickable = true;
    bool highlighted = false;
    Color highlightColor;
    // Flash: tinte translúcido de TODO el objeto (como el de los edificios seleccionados), pensado para confirmar órdenes (parpadeo rojo).
    // Lo dibujan Mesh3D::onUpdate y Mesh3DAnimation::onUpdate (con la pose horneada) sobre la capa foreground; lo enciende/apaga Lua.
    bool flashed = false;
    Color flashColor;
    float flashAlpha = 0.0f;

    Vertex3D position = Vertex3D(1, 1, 1);
    Vertex3D drawOffset = Vertex3D::zero();

    Object3D *parent = nullptr;

    IconGUI::ObjectGUIFeatures featuresGUI;

    std::string name;

    std::vector<ScriptLUA*> scripts;
    std::vector<ScriptLUA*> pendingScripts;
    std::vector<Object3D*> attachedObjects;
    sol::environment luaEnvironment;
    ScriptCallbackSlot cbUpdate, cbPostUpdate;   // onUpdate / postUpdate ya resueltos (ver ScriptCallbackSlot)
    void invalidateScriptCallbacks() { cbUpdate.invalidate(); cbPostUpdate.invalidate(); }   // llamar cuando cambian las funciones de luaEnvironment

    Color pickingColor;
    M3 rotation = M3::getMatrixIdentity();
    ObjectType type;
    RenderSettings renderSettings;
public:
    bool showAvatar = true;

    Object3D();
    virtual ~Object3D();

    void AddToPosition(const Vertex3D &p);
    void LookAt(Object3D *o);
    void LookAt(const Vertex3D &target);
    void AttachScript(ScriptLUA *script);
    void AttachAndInitScript(ScriptLUA *script);
    void RunScripts();
    void onUpdateScripts();
    void ReloadScriptsEnvironment();
    void ReloadScriptsCode() const;
    void ReloadScriptEnvironment(ScriptLUA *script);
    void RemoveScript(const ScriptLUA *script);
    void RunStartScripts();
    void setParent(Object3D *object);
    void setName(const std::string& value);
    void setPosition(const Vertex3D &p);
    void setRotation(const M3 &r);
    void setScale(float value);
    void setScaleV(const Vertex3D& v);
    void setRemoved(bool value);
    void setDrawOffset(const Vertex3D &v);
    void setAlpha(float alpha);
    void setAlphaEnabled(bool value);
    void setEnableLights(bool value);
    void setBelongToScene(bool belongToScene);
    void setMultiScene(bool multiScene);
    void AttachObject(Object3D *o);
    void MakeSimpleRigidBody(float mass, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask) override;
    btRigidBody* BuildSimpleRigidBodyOnly(float mass);
    void MakeKineticBody(float x, float y, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask) override;
    void Integrate() override;
    void UpdateFromBullet();
    void ResolveCollision(CollisionInfo with) override;
    void RunResolveCollisionScripts(CollisionInfo with);
    void SetupGhostCollider(CollisionShape mode) override;


    virtual GUIType::Sheet getIcon()                                    { return IconObject::OBJECT_3D; }
    bool& enabledPointer()                                              { return enabled; }
    M3& rotationPointer()                                               { return rotation; }
    Vertex3D& positionPointer()                                         { return position; }
    Vertex3D &getPosition()                                             { return position; }
    [[nodiscard]] const Vertex3D &getPosition() const                   { return position; }
    sol::object getLocalScriptVar(const char *varName)                  { if (!luaEnvironment.valid()) return sol::lua_nil; return luaEnvironment[varName]; }
    void setLocalScriptVar(const char *varName, sol::object value)      { if (luaEnvironment.valid()) luaEnvironment[varName] = value; }
    // Variables del script con tipo: leen/escriben directamente en el entorno con la API de Lua, sin crear un sol::object ni una
    // referencia del registro por llamada, y devuelven nil si no existe o no es de ese tipo.
    //   Number: acepta números y cadenas numéricas (igual que tonumber). String: cadenas y números ("12"); true -> "true"; false/nil -> nil.
    sol::optional<double>      getScriptNumber(const char *varName) const;
    sol::optional<std::string> getScriptString(const char *varName) const;
    sol::optional<bool>        getScriptBool(const char *varName) const;
    void setScriptNumber(const char *varName, double value);
    void setScriptString(const char *varName, const std::string &value);
    void setScriptBool(const char *varName, bool value);
    [[nodiscard]] virtual ObjectType getTypeObject() const              { return ObjectType::Object3D; }
    [[nodiscard]] unsigned int getId() const                            { return id; }
    [[nodiscard]] float &getAlpha()                                     { return alpha; }
    [[nodiscard]] float getScale() const                                { return (scale3D.x + scale3D.y + scale3D.z) / 3.f; }
    [[nodiscard]] Vertex3D getScaleV() const                           { return scale3D; }
    [[nodiscard]] float getDistanceToCamera() const                     { return distanceToCamera; }
    [[nodiscard]] float getBoundingRadius() const                       { return boundingRadius; }
    void setBoundingRadius(float r)                                     { boundingRadius = r; }
    [[nodiscard]] bool &isAlphaEnabled()                                { return alphaEnabled; }
    [[nodiscard]] bool isRemoved() const                                { return removed;}
    [[nodiscard]] bool isVisibleInFrustum() const                       { return visibleInFrustum; }
    void setVisibleInFrustum(bool value)                                { visibleInFrustum = value; }
    [[nodiscard]] bool isRenderHidden() const                           { return renderHidden; }
    [[nodiscard]] bool isCrowdInterior() const                          { return crowdInterior; }
    [[nodiscard]] int getCrowdNeighbors() const                         { return crowdNeighbors; }
    [[nodiscard]] int getCrowdSectorCount() const                       { int c = 0; for (int i = 0; i < 8; ++i) c += (crowdSectors >> i) & 1; return c; }
    void setRenderHidden(bool value)                                    { renderHidden = value; }
    // Ritmo de onUpdate/postUpdate de los scripts de este objeto (veces por segundo; 0 = cada frame). scriptName vacio = todos los scripts.
    // Solo afecta a los scripts ya enganchados (no a los pendientes de carga asincrona): quien lo use debe reaplicarlo de vez en cuando.
    void setScriptTickRate(int ticksPerSecond, const std::string &scriptName = "");
    // Igual, con el intervalo en segundos (ritmos por debajo de 1 Hz). seconds <= 0 = cada frame.
    void setScriptTickPeriod(float seconds, const std::string &scriptName = "");
    [[nodiscard]] int getScriptTickRate(const std::string &scriptName = "") const;
    // Ritmo externo (ScriptLUA::setExternalTick): el script no corre onUpdate por objeto; lo ejecuta un sistema central desde la cola
    void setScriptExternalTick(const std::string &scriptName, bool v);
    [[nodiscard]] uint32_t getSpatialMask() const                       { return spatialMask; }
    [[nodiscard]] int getFolderId() const                               { return folderId; }
    void setFolderId(int id)                                            { folderId = id; }
    [[nodiscard]] bool &isEnabled()                                     { return enabled; }
    [[nodiscard]] bool isSelectable() const                             { return selectable; }
    void setSelectable(bool value)                                      { selectable = value; }
    [[nodiscard]] bool isPickable() const                               { return pickable; }
    void setPickable(bool value)                                        { pickable = value; }
    [[nodiscard]] bool isHighlighted() const                            { return highlighted; }
    [[nodiscard]] Color getHighlightColor() const                       { return highlightColor; }
    void setHighlight(float r, float g, float b, float a)               { highlighted = true; highlightColor = Color(r, g, b, a); }
    void clearHighlight()                                               { highlighted = false; }
    void setFlash(float r, float g, float b, float a)                   { flashed = true; flashColor = Color(r, g, b, 1.0f); flashAlpha = a; }
    void clearFlash()                                                   { flashed = false; }
    [[nodiscard]] bool isFlashed() const                                { return flashed; }
    [[nodiscard]] bool isEnableLights() const                           { return enableLights; }
    [[nodiscard]] bool isBelongToScene() const                          { return belongToScene; }
    [[nodiscard]] bool isMultiScene() const                             { return multiScene; }
    [[nodiscard]] Scene *getScene() const                               { return scene; }
    void setScene(Scene *s)                                             { scene = s; }
    [[nodiscard]] const std::vector<Object3D *> &getAttached() const    { return attachedObjects; }
    [[nodiscard]] const sol::environment &getLuaEnvironment() const     { return luaEnvironment; }
    [[nodiscard]] const std::vector<ScriptLUA *> &getScripts() const    { return scripts; }
    [[nodiscard]] M3 getM3ModelMatrix() const                           { return M3::fromMat3GLM(getModelMatrix()); }
    [[nodiscard]] M3 getRotation() const                                { return rotation; }
    [[nodiscard]] Color getPickingColor() const                         { return pickingColor; }
    [[nodiscard]] const std::string& getName() const                    { return name; }
    [[nodiscard]] Object3D *getParent() const                           { return parent; }
    [[nodiscard]] Vertex3D &getDrawOffset()                             { return this->drawOffset; }
    [[nodiscard]] RenderSettings &getRenderSettings()                         { return renderSettings; }
    [[nodiscard]] const RenderSettings &getRenderSettings() const             { return renderSettings; }
    [[nodiscard]] bool isTransparent() const                            { return alpha < 1.0f; }
    [[nodiscard]] glm::mat4 getModelMatrix() const;
    [[nodiscard]] bool isGUISelected() const;
    [[nodiscard]] Vertex3D up() const;
    [[nodiscard]] Vertex3D down() const;
    [[nodiscard]] Vertex3D forward() const;
    [[nodiscard]] Vertex3D backwards() const;
    [[nodiscard]] Vertex3D right() const;
    [[nodiscard]] Vertex3D left() const;

    virtual void setEnabled(bool value);
    virtual void onUpdate();
    // Sustituye a onUpdate() cuando el objeto está fuera del frustum: solo debe avanzar estado
    // dependiente del tiempo (relojes de animación...), nunca dibujar.
    virtual void onUpdateCulled();
    virtual void postUpdate();
    virtual void DrawPropertiesGUI();

    friend class Object3DSerializer;
    friend class SpatialIndex;
    friend class CrowdSolver;
    friend class UnitSimGPU;
public:
    // Diagnostico de saltos de posicion (ProfilerLua.setJumpTrace): si setPosition() mueve a un objeto cuyo nombre contiene
    // debugJumpFilter mas de debugJumpThreshold unidades (XZ) de golpe, escribe en stdout quien lo hizo (traceback de Lua, o
    // "engine" si no hay script en marcha). Umbral 0 = apagado. Solo hilo principal.
    static inline float debugJumpThreshold = 0.0f;
    static inline std::string debugJumpFilter;
private:
    void reportPositionJump(const Vertex3D &p) const;
    friend class Object3DGUI;
    friend class UndoManager;

};

#endif //SDL2_3D_ENGINE_OBJECT3D_H
