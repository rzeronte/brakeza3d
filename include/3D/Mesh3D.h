/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#ifndef SDL2_3D_ENGINE_MESH_H
#define SDL2_3D_ENGINE_MESH_H

#include <mutex>
#include "../Cache/ModelData.h"
#include <atomic>
#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <assimp/scene.h>
#include <glm/vec3.hpp>
#include <glm/vec2.hpp>
#include "Vertex3D.h"
#include "MeshInstances.h"
#include "../Render/Triangle3D.h"
#include "../Misc/Tools.h"
#include "../Misc/FilePaths.h"
#include "../Render/Octree.h"
#include "../Render/Grid3D.h"
#include "../Render/Collider.h"
#include "../OpenGL/Code/ShaderBaseCustomOGLCode.h"
#include "../Render/Mesh3DShaderChain.h"
#include "../Render/GeometryLOD.h"
#include <BulletCollision/CollisionShapes/btBvhTriangleMeshShape.h>
#include <BulletCollision/CollisionShapes/btConvexHullShape.h>
#include <BulletCollision/CollisionShapes/btCompoundShape.h>

struct MaterialEntryData;
struct ModelData;

struct Mesh3DData {
    std::vector<Triangle *> modelTriangles;
    std::vector<Vertex3D *> modelVertices;

    std::vector<glm::vec4> vertices;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec2> uvs;

    GLuint vertexBuffer = 0;
    GLuint feedbackBuffer = 0;
    GLuint feedbackNormalBuffer = 0;
    GLuint uvBuffer = 0;
    GLuint normalBuffer = 0;
    GLuint vertexBoneDataBuffer = 0;

    // Fase 2.2: EBO para el pipeline estatico (Mesh3D sin transform feedback). indexBuffer==0
    // significa "sin EBO" -- se sigue dibujando con glDrawArrays (mallas animadas, o instancias
    // sin ModelData compartido que no hayan pasado por el nuevo camino de FillOGLBuffers).
    GLuint indexBuffer = 0;
    GLsizei indexCount = 0;

    int materialIndex;

    std::string name;
    unsigned int submeshPickingId = 0;
    Color submeshPickingColor;

    AABB3D localAabb;
    bool visibleInFrustum = true;
    bool hidden = false;          // oculto por script (Mesh3D::setSubmeshHidden): no se dibuja nunca; respeta el culling por submesh
};

class Mesh3D : public Object3D
{
    std::mutex mtx;

protected:
    FilePath::ModelFile sourceFile;
    Vertex3D drawOffset = Vertex3D::zero();

    std::vector<Image *> modelTextures;
    std::vector<Image *> modelSpecularTextures;
    std::vector<ShaderBaseCustom*> customShaders;
    std::vector<Mesh3DData> meshes;
    Mesh3DShaderChain* shaderChain = nullptr;
    mutable GLuint chainTempTexture = 0;

    // Mantiene vivo el ModelData cacheado (y sus buffers de GPU compartidos, Fase 2.1 del
    // plan de rendimiento) mientras esta instancia exista, independientemente de si
    // ModelDataCache sigue reteniendolo o no (p.ej. tras pulsar "Clear Meshes" con la
    // escena cargada). Vacio si la carga fallo o la instancia no vino de un fichero cacheado.
    std::shared_ptr<ModelData> sharedModel;

    // true cuando vertexBuffer/uvBuffer/normalBuffer (y, en Mesh3DAnimation, tambien
    // vertexBoneDataBuffer) son propiedad de un recurso compartido (ModelData o
    // AnimationData) y NO deben liberarse en ~Mesh3D() -- lo hace el destructor de ese
    // recurso compartido cuando desaparece la ultima instancia que lo usa. Mesh3D la pone
    // a true junto con sharedModel; Mesh3DAnimation la pone a true junto con su propio
    // sharedAnimModel (Mesh3D no necesita conocer el tipo AnimationData).
    bool sharedStaticGeometry = false;
    std::string pickRedirectObject;
    std::string pickRedirectSuffix;

    AABB3D aabb;
    Octree *octree = nullptr;
    Grid3D *grid = nullptr;
    std::atomic<bool> loaded = false;
    std::atomic<bool> loadFailed = false;

    bool sharedTextures = false;

    // Geometría de sombra combinada propia, solo si esta instancia no comparte ModelData (ver
    // ShadowMergedGeometry y getShadowMerged)
    ShadowMergedGeometry shadowMergedOwn;
    bool renderDefaultPipeline = true;
    bool frustumCullSubmeshes = false;

    // Instancing: lista opcional de instancias (ver MeshInstances). Con lista, el Mesh3D se dibuja una vez por instancia visible
    // (un draw instanciado por submesh) en vez de una sola vez; no es seleccionable por picking ni proyecta sombras.
    std::unique_ptr<MeshInstances> instances;
    std::string instancesFile;
    float instanceMaxDistance = 0.0f;     // 0 = sin limite
    std::atomic<bool> hasInstancesFlag = false;
    mutable std::mutex instancesMtx;

    // Emisión sobre el diffuse (desactivada por defecto): el objeto se ve con el color de su
    // textura sin depender de las luces. intensity 0..1 = mezcla entre iluminado y diffuse puro.
    // Mipmaps + trilineal + anisotropico en las texturas de este modelo (quita el granulado a distancia).
    // Las texturas se comparten por ruta entre meshes: activarlo en uno las activa para todos los que las usen.
    bool mipmaps = false;
    bool emissionEnabled = false;
    float emissionIntensity = 1.0f;
    // Etiqueta de superficie 0..1 (0 = sin etiqueta). Si es > 0, un pase posterior al G-Buffer la escribe en GBuffer.surfaceMask (R8) en los
    // pixeles donde este mesh es lo que se ve, y los shaders de pantalla la leen con el tipo de dato "gsurface". Solo meshes estaticos y
    // sin instancias; el significado de cada valor lo decide el shader que la lee, el motor solo la transporta.
    float surfaceMask = 0.0f;
    // Materiales (indices de modelTextures) que emiten. Vacio = emite todo el mesh (comportamiento clasico);
    // con alguno marcado, solo las submeshes de esos materiales van a la cola emisiva. Es un set de indices
    // y no un vector de bool para poder cargarlo de la escena antes de que termine la carga asincrona.
    std::set<int> emissiveMaterials;

    // LOD de geometría (ver GeometryLOD.h): modo del objeto y último nivel/tamaño con el que se dibujó
    GeometryLODMode geoLodMode = GeometryLODMode::Auto;
    int geoLodLevel = 0;
    int geoLodCrowdDrop = 0;   // niveles añadidos por el LOD por densidad al último nivel elegido (ver CrowdLOD.h)
    float geoLodPx = 0.0f;
public:


    Mesh3D();
    Mesh3D(const FilePath::ModelFile& modelFile);
    ~Mesh3D() override;

    void AssimpLoadGeometryFromFile(const FilePath::ModelFile &fileName);
    void AssimpInitMaterials(const aiScene *pScene, std::vector<MaterialEntryData>* outMaterialEntries = nullptr);
    void ProcessNodes(const aiScene *scene, const aiNode *node);
    void LoadMesh(int meshId, const aiMesh *mesh, const std::string &nodeName = "");
    void RegisterSubmeshPicking();
    void UnregisterSubmeshPicking();
    void onUpdate() override;
    void RunObjectShaders() const;
    // true si la emision de este mesh la escribe su ultimo shader de objeto de nodos (gEmission desde el propio shader) en vez de la cola emisiva
    // (que dibujaria la difusa estatica por encima del resultado del shader). Ver ComponentRender::EnqueueOpaque / BeginEmission.
    [[nodiscard]] bool emissionViaObjectShader() const;
    void postUpdate() override;
    void BuildOctree(int depth);
    void DrawPropertiesGUI() override;
    void makeRigidBodyFromTriangleMesh(float mass, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask);
    void makeRigidBodyFromTriangleMeshFromConvexHull(float mass, btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask);
    btRigidBody* BuildRigidBodyFromTriangleMeshOnly(float mass);
    btRigidBody* BuildRigidBodyFromConvexHullOnly(float mass);
    void makeGhostBody(btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMask) override;
    void SetupGhostCollider(CollisionShape modeShape) override;
    void SetupRigidBodyCollider(CollisionShape modeShape) override;
    void DrawImGuiCollisionShapeSelector() override;
    void BuildGrid3D(int sizeX, int sizeY, int sizeZ);
    void FillGrid3DFromGeometry();
    void AddCustomShader(ShaderBaseCustom *);
    void LoadShader(const FilePath::ShaderConfigFile &jsonFilename);
    void RemoveShader(int i);
    void MoveShaderUp(ShaderBaseCustom* shader);
    void MoveShaderDown(ShaderBaseCustom* shader);
    virtual void FillOGLBuffers();
    virtual void ShadowMappingPass();
    virtual void UpdateBoundingBox();
    // Triángulos de CPU (modelTriangles) bajo demanda: las instancias animadas que comparten AnimationData no los crean al
    // cargar (son ~1500 objetos Triangle por civil); física, rejilla y cálculos de submesh llaman aquí antes de leerlos.
    virtual void EnsureModelTriangles() {}
    void updateSubmeshFrustumVisibility();
    [[nodiscard]] btBvhTriangleMeshShape *getTriangleMeshFromMesh3D(btVector3 inertia) const;
    [[nodiscard]] btConvexHullShape *getConvexHullShapeFromMesh(btVector3 inertia);

    void setSourceFile(const FilePath::ModelFile &sourceFile);

    void setRenderPipelineDefault(bool value);
    
    void InitializeShaderChain(int screenWidth, int screenHeight);
    void ProcessShaderChain(GLuint finalFBO);
    void CleanupShaderChain();

    [[nodiscard]] Mesh3DShaderChain* GetShaderChain() const { return shaderChain; }
    
    void SetChainTempTexture(GLuint texture) const { chainTempTexture = texture; }
    GLuint GetChainTempTexture() const { return chainTempTexture; }

    [[nodiscard]] bool isLoaded() const                                           { return loaded; }
    // Geometría combinada para el shadow pass (ver ShadowMergedGeometry), del modelo compartido o
    // propia; nullptr si no aplica (animada, un solo submesh, aún sin cargar). Hilo principal.
    const ShadowMergedGeometry* getShadowMerged();
    [[nodiscard]] bool isLoadFailed() const                                       { return loadFailed; }
    [[nodiscard]] ObjectType getTypeObject() const override                       { return ObjectType::Mesh3D; }
    GUIType::Sheet getIcon() override                                             { return IconObject::MESH_3D; }
    std::vector<Mesh3DData> &getMeshData()                                        { return meshes; }
    const std::vector<Mesh3DData> &getMeshData() const                             { return meshes; }
    AABB3D &getAABB()                                                             { return aabb; }
    [[nodiscard]] const AABB3D &getAABB() const                                   { return aabb; }
    [[nodiscard]] const std::vector<ShaderBaseCustom *> &getCustomShaders() const { return customShaders; }
    [[nodiscard]] const std::vector<Image *> &getModelSpecularTextures() const    { return modelSpecularTextures; }
    std::vector<Image *> &getModelSpecularTextures()                              { return modelSpecularTextures; }
    void setSharedTextures(bool v)                                                { sharedTextures = v; }
    [[nodiscard]] bool isSharedTextures() const                                   { return sharedTextures; }
    [[nodiscard]] Grid3D *getGrid3D() const                                       { return grid; }
    [[nodiscard]] Octree *getOctree() const                                       { return octree; }
    [[nodiscard]] std::vector<Triangle *> &getModelTriangles(int i)               { return meshes[i].modelTriangles; }
    [[nodiscard]] std::vector<Image *> &getModelTextures()                        { return modelTextures; }
    [[nodiscard]] const std::vector<Image *> &getModelTextures() const             { return modelTextures; }
    [[nodiscard]] std::vector<Vertex3D *> &getModelVertices(int i)                { return meshes[i].modelVertices; }
    [[nodiscard]] bool isRenderPipelineDefault() const                            { return renderDefaultPipeline; }
    [[nodiscard]] bool isFrustumCullSubmeshes() const                             { return frustumCullSubmeshes; }
    void setFrustumCullSubmeshes(bool value)                                      { frustumCullSubmeshes = value; }

    // Instancing (ver MeshInstances). Carga la lista desde un fichero BZIN ("" = quitarla). Acepta llamarse desde cualquier hilo.
    void setInstancesFile(const std::string &path);
    [[nodiscard]] const std::string &getInstancesFile() const                     { return instancesFile; }
    [[nodiscard]] bool hasInstances() const                                       { return hasInstancesFlag.load(); }
    [[nodiscard]] float getInstanceMaxDistance() const                            { return instanceMaxDistance; }
    void setInstanceMaxDistance(float value)                                      { instanceMaxDistance = std::max(0.0f, value); }
    // Matrices de mundo de las instancias visibles este frame (rellenadas en onUpdate, antes de encolar). Hilo principal.
    [[nodiscard]] const std::vector<glm::mat4> &getVisibleInstances() const;
    [[nodiscard]] size_t getInstanceCount() const;
    [[nodiscard]] size_t getVisibleInstanceCount() const;
    [[nodiscard]] size_t getInstanceChunkCount() const;
    [[nodiscard]] size_t getVisibleInstanceChunkCount() const;
    [[nodiscard]] const std::string &getModelFile() const                         { return sourceFile.str(); }
    [[nodiscard]] bool isMipmaps() const                                          { return mipmaps; }
    // Redireccion del clic: un submesh de esta malla se reporta como un submesh de OTRO objeto (p. ej. las tapas de city_roofs cuentan como
    // su edificio en "city": el sufijo se quita del nombre). Vacio = sin redireccion. Lo aplica SelectionManager.
    void setPickRedirect(const std::string &objectName, const std::string &suffix)  { pickRedirectObject = objectName; pickRedirectSuffix = suffix; }
    [[nodiscard]] const std::string &getPickRedirectObject() const                 { return pickRedirectObject; }
    [[nodiscard]] const std::string &getPickRedirectSuffix() const                 { return pickRedirectSuffix; }
    void setMipmaps(bool value);
    void applyMipmapsToTextures();                                                // hilo principal, con las texturas ya asignadas
    [[nodiscard]] bool isEmissionEnabled() const                                  { return emissionEnabled; }
    void setEmissionEnabled(bool value)                                           { emissionEnabled = value; }
    [[nodiscard]] float getEmissionIntensity() const                              { return emissionIntensity; }
    // 0..1 = emision normal; 1..2 = ademas destello hacia blanco de (valor-1) (GBuffer.fs), p. ej. al recibir un golpe
    void setEmissionIntensity(float value)                                        { emissionIntensity = std::clamp(value, 0.0f, 2.0f); }
    [[nodiscard]] float getSurfaceMask() const                                    { return surfaceMask; }
    void setSurfaceMask(float value)                                              { surfaceMask = std::clamp(value, 0.0f, 1.0f); }
    // LOD de geometría. resolveGeometryLOD devuelve el nivel (>= 1) a usar para ese submesh, generándolo si hace falta, o nullptr si hay que
    // dibujar el original (sin modelo compartido, sin niveles, sin presupuesto este frame...). Hilo principal.
    virtual const GeometryLODLevel *resolveGeometryLOD(size_t meshIdx, int level);
    [[nodiscard]] GeometryLODMode getGeometryLODMode() const                      { return geoLodMode; }
    void setGeometryLODMode(GeometryLODMode m)                                    { geoLodMode = m; }
    [[nodiscard]] int getGeometryLODLevel() const                                 { return geoLodLevel; }
    [[nodiscard]] float getGeometryLODPixels() const                              { return geoLodPx; }
    void setGeometryLODState(int level, float px)                                 { geoLodLevel = level; geoLodPx = px; }
    [[nodiscard]] int getGeometryLODCrowdDrop() const                             { return geoLodCrowdDrop; }
    void setGeometryLODCrowdDrop(int d)                                           { geoLodCrowdDrop = d; }
    [[nodiscard]] const std::set<int> &getEmissiveMaterials() const               { return emissiveMaterials; }
    // true si la submesh con ese materialIndex emite (con la emision del mesh activa)
    [[nodiscard]] bool isMaterialEmissive(int materialIndex) const                { return emissiveMaterials.empty() || emissiveMaterials.count(materialIndex) > 0; }
    [[nodiscard]] bool hasEmissiveMaterials() const                               { return !emissiveMaterials.empty(); }
    void setMaterialEmissive(int materialIndex, bool value) {
        if (value) emissiveMaterials.insert(materialIndex); else emissiveMaterials.erase(materialIndex);
    }
    // Marca/desmarca todos los materiales cuya textura contiene `pattern` (sin distinguir mayusculas). Devuelve cuantos.
    int setMaterialsEmissiveByTexture(const std::string &pattern, bool value);

    friend class Mesh3DSerializer;
    friend class Mesh3DGUI;
    friend class UndoManager;
};

#endif //SDL2_3D_ENGINE_MESH_H
