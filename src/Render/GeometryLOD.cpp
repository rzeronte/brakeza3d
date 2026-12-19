/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Render/GeometryLOD.h"
#include "../../include/Render/CrowdLOD.h"
#include "../../include/3D/Mesh3D.h"
#include "../../include/3D/Mesh3DAnimation.h"
#include "../../include/Components/ComponentRender.h"
#include "../../include/Misc/Logging.h"
#include "../../third_party/meshoptimizer/meshoptimizer.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

GeometryLODSettings GeometryLOD::settings;
GeometryLODFrameStats GeometryLOD::stats;
GeometryLODFrameStats GeometryLOD::statsCur;
int GeometryLOD::generation = 0;
int GeometryLOD::levelsBuilt = 0;
double GeometryLOD::buildSecondsTotal = 0.0;

namespace {
    double frameBuildMs = 0.0;   // tiempo ya gastado generando niveles en este frame

    double NowMs()
    {
        using namespace std::chrono;
        return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
    }

    // Atributos que se conservan al simplificar (además de la posición): normal, uv y, en animados, los pesos de hueso
    constexpr int kAttrBase = 5;   // nx ny nz u v

    GLuint UploadBuffer(GLenum target, const void *data, size_t bytes)
    {
        GLuint id = 0;
        glGenBuffers(1, &id);
        glBindBuffer(target, id);
        glBufferData(target, static_cast<GLsizeiptr>(bytes), data, GL_STATIC_DRAW);
        return id;
    }
}

void GeometryLOD::BeginFrame()
{
    stats = statsCur;
    statsCur = {};
    frameBuildMs = 0.0;
}

bool GeometryLOD::HasBudget()
{
    return frameBuildMs < static_cast<double>(settings.buildBudgetMs);
}

void GeometryLOD::Sanitize()
{
    auto &c = settings;
    c.levels = std::clamp(c.levels, 1, GEOMETRY_LOD_MAX_LEVELS);
    for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS; i++) {
        c.ratio[i] = std::clamp(c.ratio[i], 0.02f, 0.95f);
        c.px[i] = std::max(c.px[i], 1.0f);
    }
    // ratios decrecientes y umbrales decrecientes: nivel k+1 nunca más detallado ni más lejano que el k
    for (int i = 1; i < GEOMETRY_LOD_MAX_LEVELS; i++) {
        c.ratio[i] = std::min(c.ratio[i], c.ratio[i - 1]);
        c.px[i] = std::min(c.px[i], c.px[i - 1]);
    }
    c.maxError = std::clamp(c.maxError, 0.001f, 0.5f);
    c.minTriangles = std::max(c.minTriangles, 4);
    c.hysteresis = std::clamp(c.hysteresis, 0.0f, 0.9f);
    c.buildBudgetMs = std::clamp(c.buildBudgetMs, 0.5f, 100.0f);
}

float GeometryLOD::ProjectedPixels(const Mesh3D *o)
{
    // Esfera envolvente del objeto en el mundo: centro y radio salen de su caja (AABB), no de su posición. Muchos meshes grandes (la ciudad,
    // los edificios) tienen el origen en (0,0,0) con la geometría ya colocada en el mundo: medir desde ahí daba una profundidad negativa,
    // clavada al mínimo, y un tamaño enorme que nunca cambiaba con la cámara.
    const AABB3D &box = o->getAABB();
    Vertex3D center = o->getPosition();
    float radius = o->getBoundingRadius();
    {
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        for (const auto &v : box.vertices) { cx += v.x; cy += v.y; cz += v.z; }
        cx /= 8.0f; cy /= 8.0f; cz /= 8.0f;
        float r2 = 0.0f;
        for (const auto &v : box.vertices) {
            const float dx = v.x - cx, dy = v.y - cy, dz = v.z - cz;
            r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
        }
        if (r2 > 1e-8f) { center = Vertex3D(cx, cy, cz); radius = sqrtf(r2); }
    }

    float px;
    if (ComponentRender::lodProjOrtho) {
        px = radius * ComponentRender::lodProjScale;
    } else {
        const FrustumPlane &np = ComponentRender::frustumPlanes[4];
        const float depth = std::max(np.nx * center.x + np.ny * center.y + np.nz * center.z + np.d, 0.05f);
        px = radius * ComponentRender::lodProjScale / depth;
    }
    return std::min(px, 99999.0f);   // un objeto que rodea la cámara: "enorme", sin cifras absurdas
}

int GeometryLOD::SelectLevel(Mesh3D *o)
{
    const auto &cfg = settings;

    const float px = ProjectedPixels(o);

    if (!cfg.enabled || o->getGeometryLODMode() == GeometryLODMode::Off) {
        ++statsCur.forced;
        o->setGeometryLODCrowdDrop(0);
        o->setGeometryLODState(0, px);
        return 0;
    }

    // Nivel que toca por tamaño
    int raw = 0;
    for (int k = 0; k < cfg.levels; k++) if (px < cfg.px[k]) raw = k + 1;

    // Histéresis: para volver a un nivel más detallado hay que pasarse del umbral un margen. Se aplica al nivel POR TAMAÑO (sin lo
    // que añadió el LOD por densidad), así al salir del grupo vuelve en el acto a su nivel normal.
    int level = o->getGeometryLODLevel() - o->getGeometryLODCrowdDrop();
    level = std::clamp(level, 0, cfg.levels);
    if (raw > level) level = raw;
    else if (raw < level && px > cfg.px[level - 1] * (1.0f + cfg.hysteresis)) level = raw;

    // LOD por densidad (ver CrowdLOD.h): dentro de un grupo apiñado, geoDrop niveles más (nunca en primer plano)
    int drop = 0;
    const CrowdLODSettings &crowd = CrowdLOD::settings;
    if (crowd.enabled && crowd.geoDrop > 0 && o->isCrowdInterior() && px < crowd.keepPx) {
        drop = std::min(crowd.geoDrop, cfg.levels - level);
        if (drop > 0) ++CrowdLOD::statsCur.geoDropped;
    }
    o->setGeometryLODCrowdDrop(drop);
    level += drop;

    o->setGeometryLODState(level, px);
    ++statsCur.objects[level];
    return level;
}

void GeometryLOD::Release(GeometryLODSet &set)
{
    for (auto &l : set.levels) {
        for (GLuint *b : {&l.vertexBuffer, &l.uvBuffer, &l.normalBuffer, &l.vertexBoneDataBuffer, &l.indexBuffer}) {
            if (*b != 0 && glIsBuffer(*b)) glDeleteBuffers(1, b);
            *b = 0;
        }
    }
    set.levels.clear();
    set.built = false;
    set.generation = -1;
}

bool GeometryLOD::EnsureBuilt(GeometryLODSet &set,
                              const std::vector<glm::vec4> &vertices, const std::vector<glm::vec3> &normals,
                              const std::vector<glm::vec2> &uvs, const std::vector<VertexBoneData> *bones)
{
    if (set.built && set.generation == generation) return !set.levels.empty();
    if (!HasBudget()) return false;   // sin presupuesto este frame: dibuja el original y lo intenta el siguiente

    const double t0 = NowMs();
    if (set.built) Release(set);
    set.built = true;
    set.generation = generation;

    const auto &cfg = settings;
    const size_t n = vertices.size();
    const bool animated = bones != nullptr;
    set.originalTriangles = static_cast<int>(n / 3);
    if (n < static_cast<size_t>(cfg.minTriangles) * 3 || n % 3 != 0 || normals.size() != n || uvs.size() != n ||
        (animated && bones->size() != n)) {
        frameBuildMs += NowMs() - t0;
        return false;
    }

    // 1. Deduplicar el stream expandido (posición + normal + uv [+ huesos]) para que el simplificador vea la topología real
    meshopt_Stream streams[4];
    size_t streamCount = 0;
    streams[streamCount++] = {vertices.data(), sizeof(glm::vec4), sizeof(glm::vec4)};
    streams[streamCount++] = {normals.data(), sizeof(glm::vec3), sizeof(glm::vec3)};
    streams[streamCount++] = {uvs.data(), sizeof(glm::vec2), sizeof(glm::vec2)};
    if (animated) streams[streamCount++] = {bones->data(), sizeof(VertexBoneData), sizeof(VertexBoneData)};

    std::vector<unsigned int> remap(n);
    const size_t uniq = meshopt_generateVertexRemapMulti(remap.data(), nullptr, n, n, streams, streamCount);
    std::vector<unsigned int> indices(n);
    meshopt_remapIndexBuffer(indices.data(), nullptr, n, remap.data());

    std::vector<glm::vec4> uV(uniq);
    std::vector<glm::vec3> uN(uniq);
    std::vector<glm::vec2> uT(uniq);
    std::vector<VertexBoneData> uB(animated ? uniq : 0);
    meshopt_remapVertexBuffer(uV.data(), vertices.data(), n, sizeof(glm::vec4), remap.data());
    meshopt_remapVertexBuffer(uN.data(), normals.data(), n, sizeof(glm::vec3), remap.data());
    meshopt_remapVertexBuffer(uT.data(), uvs.data(), n, sizeof(glm::vec2), remap.data());
    if (animated) meshopt_remapVertexBuffer(uB.data(), bones->data(), n, sizeof(VertexBoneData), remap.data());

    // 2. Atributos a conservar al colapsar aristas: normal, uv y pesos de hueso (los IDs de hueso viajan con el vértice superviviente)
    const int attrCount = kAttrBase + (animated ? NUM_BONES_PER_VERTEX : 0);
    std::vector<float> attr(uniq * static_cast<size_t>(attrCount));
    for (size_t i = 0; i < uniq; i++) {
        float *a = &attr[i * attrCount];
        a[0] = uN[i].x; a[1] = uN[i].y; a[2] = uN[i].z;
        a[3] = uT[i].x; a[4] = uT[i].y;
        if (animated) for (int w = 0; w < NUM_BONES_PER_VERTEX; w++) a[kAttrBase + w] = uB[i].Weights[w];
    }
    float attrWeights[kAttrBase + NUM_BONES_PER_VERTEX];
    attrWeights[0] = attrWeights[1] = attrWeights[2] = 0.6f;
    attrWeights[3] = attrWeights[4] = 0.8f;
    for (int w = 0; w < NUM_BONES_PER_VERTEX; w++) attrWeights[kAttrBase + w] = 0.4f;

    // 3. Un nivel por ratio, siempre desde el original (no acumula error). Un nivel que casi no reduce se descarta.
    size_t prevCount = indices.size();
    std::vector<unsigned int> dst(indices.size());
    for (int k = 0; k < cfg.levels; k++) {
        size_t target = static_cast<size_t>(static_cast<double>(n) * cfg.ratio[k]) / 3 * 3;
        target = std::max<size_t>(target, 12);
        float err = 0.0f;
        // El error permitido crece con el nivel (x1, x2.5, x6.25): con el mismo tope para todos los niveles chocarían con el mismo
        // techo y LOD2/LOD3 no quitarían más triángulos que LOD1
        // LOD1 (aún cerca de la cámara): bordes bloqueados para no abrir grietas entre piezas. LOD2/LOD3 (pequeños, lejos): sin bloqueo, colapsos
        // a través de costuras de UV/atributos y descarte de piezas sueltas minúsculas; así los modelos hechos de muchas piezas también bajan.
        const unsigned int options = k == 0 ? meshopt_SimplifyLockBorder : (meshopt_SimplifyPermissive | meshopt_SimplifyPrune);
        float levelError = cfg.maxError;
        for (int j = 0; j < k; j++) levelError *= 2.5f;
        levelError = std::min(levelError, 0.9f);
        const size_t cnt = meshopt_simplifyWithAttributes(
            dst.data(), indices.data(), indices.size(), &uV[0].x, uniq, sizeof(glm::vec4),
            attr.data(), static_cast<size_t>(attrCount) * sizeof(float), attrWeights, static_cast<size_t>(attrCount),
            nullptr, target, levelError, options, &err);
        if (cnt < 3 || cnt * 10 > prevCount * 9) continue;   // sin reducción útil: ese nivel no existe
        prevCount = cnt;
        meshopt_optimizeVertexCache(dst.data(), dst.data(), cnt, uniq);

        GeometryLODLevel lv;
        lv.triangles = static_cast<int>(cnt / 3);
        lv.error = err;
        if (animated) {
            // Stream expandido como el original (sin índices) + sus pesos de hueso
            std::vector<glm::vec4> v(cnt);
            std::vector<glm::vec3> nn(cnt);
            std::vector<glm::vec2> tt(cnt);
            std::vector<VertexBoneData> bb(cnt);
            for (size_t i = 0; i < cnt; i++) { const unsigned int s = dst[i]; v[i] = uV[s]; nn[i] = uN[s]; tt[i] = uT[s]; bb[i] = uB[s]; }
            lv.vertexBuffer = UploadBuffer(GL_ARRAY_BUFFER, v.data(), cnt * sizeof(glm::vec4));
            lv.uvBuffer = UploadBuffer(GL_ARRAY_BUFFER, tt.data(), cnt * sizeof(glm::vec2));
            lv.normalBuffer = UploadBuffer(GL_ARRAY_BUFFER, nn.data(), cnt * sizeof(glm::vec3));
            lv.vertexBoneDataBuffer = UploadBuffer(GL_ARRAY_BUFFER, bb.data(), cnt * sizeof(VertexBoneData));
            lv.vertexCount = static_cast<GLsizei>(cnt);
            lv.indexCount = 0;
        } else {
            // Vértices compactos (solo los que sobreviven) + EBO
            std::vector<unsigned int> toNew(uniq, 0xFFFFFFFFu);
            std::vector<glm::vec4> v;
            std::vector<glm::vec3> nn;
            std::vector<glm::vec2> tt;
            std::vector<GLuint> idx(cnt);
            for (size_t i = 0; i < cnt; i++) {
                const unsigned int s = dst[i];
                if (toNew[s] == 0xFFFFFFFFu) {
                    toNew[s] = static_cast<unsigned int>(v.size());
                    v.push_back(uV[s]); nn.push_back(uN[s]); tt.push_back(uT[s]);
                }
                idx[i] = toNew[s];
            }
            lv.vertexBuffer = UploadBuffer(GL_ARRAY_BUFFER, v.data(), v.size() * sizeof(glm::vec4));
            lv.uvBuffer = UploadBuffer(GL_ARRAY_BUFFER, tt.data(), tt.size() * sizeof(glm::vec2));
            lv.normalBuffer = UploadBuffer(GL_ARRAY_BUFFER, nn.data(), nn.size() * sizeof(glm::vec3));
            lv.indexBuffer = UploadBuffer(GL_ELEMENT_ARRAY_BUFFER, idx.data(), idx.size() * sizeof(GLuint));
            lv.vertexCount = static_cast<GLsizei>(v.size());
            lv.indexCount = static_cast<GLsizei>(cnt);
        }
        set.levels.push_back(lv);
        ++levelsBuilt;
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    const double ms = NowMs() - t0;
    frameBuildMs += ms;
    buildSecondsTotal += ms / 1000.0;
    if (!set.levels.empty()) {
        std::string tris;
        for (const auto &l : set.levels) tris += " " + std::to_string(l.triangles);
        LOG_MESSAGE("[GeometryLOD] %s submesh %d tris -> %d levels (%s ) in %.1f ms",
                    animated ? "animated" : "static", set.originalTriangles, static_cast<int>(set.levels.size()), tris.c_str(), ms);
    }
    return !set.levels.empty();
}
