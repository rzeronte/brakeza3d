/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Cache/ModelData.h"
#include "../../include/3D/Mesh3D.h"
#include "../../include/Brakeza.h"
#include "../../include/Cache/ImageCache.h"
#include "../../include/Misc/Logging.h"

ModelData::~ModelData()
{
    for (auto& m : meshes) {
        if (glIsBuffer(m.vertexBuffer))
            glDeleteBuffers(1, &m.vertexBuffer);

        if (glIsBuffer(m.uvBuffer))
            glDeleteBuffers(1, &m.uvBuffer);

        if (glIsBuffer(m.normalBuffer))
            glDeleteBuffers(1, &m.normalBuffer);

        if (glIsBuffer(m.indexBuffer))
            glDeleteBuffers(1, &m.indexBuffer);

        GeometryLOD::Release(m.lod);
    }
    if (shadowMerged.buffer != 0 && glIsBuffer(shadowMerged.buffer))
        glDeleteBuffers(1, &shadowMerged.buffer);
}

void ModelData::cloneInto(Mesh3D& target) const
{
    LOG_MESSAGE("[ModelData] Cloning '%s' into Mesh3D '%s'", sourceFile.c_str(), target.getName().c_str());

    target.getMeshData().resize(meshes.size());

    for (size_t i = 0; i < meshes.size(); i++) {
        const auto& src = meshes[i];
        auto& dst = target.getMeshData()[i];

        dst.vertices = src.vertices;
        dst.uvs = src.uvs;
        dst.normals = src.normals;
        dst.materialIndex = src.materialIndex;
        dst.name = src.name;

        for (size_t f = 0; f < src.triangleVertices.size() / 3; f++) {
            const Vertex3D& V1 = src.triangleVertices[f * 3 + 0];
            const Vertex3D& V2 = src.triangleVertices[f * 3 + 1];
            const Vertex3D& V3 = src.triangleVertices[f * 3 + 2];
            dst.modelTriangles.push_back(new Triangle(V3, V2, V1, &target));
        }

        unsigned int sid = Brakeza::getNextUniqueObjectId();
        dst.submeshPickingId = sid;
        dst.submeshPickingColor = Color::idToColor(sid);

        float maxX = -FLT_MAX, minX = FLT_MAX, maxY = -FLT_MAX, minY = FLT_MAX, maxZ = -FLT_MAX, minZ = FLT_MAX;
        for (const auto& v : dst.vertices) {
            maxX = std::max(maxX, v.x); minX = std::min(minX, v.x);
            maxY = std::max(maxY, v.y); minY = std::min(minY, v.y);
            maxZ = std::max(maxZ, v.z); minZ = std::min(minZ, v.z);
        }
        dst.localAabb.max = Vertex3D(maxX, maxY, maxZ);
        dst.localAabb.min = Vertex3D(minX, minY, minZ);
        dst.localAabb.updateVertices();

        dst.visibleInFrustum = true;
    }

    target.setSourceFile(sourceFile);

    const std::string chessboardPath = Config::get()->TEXTURES_FOLDER + "chessboard.png";
    for (const auto& mat : materials) {
        if (mat.hasDiffuseTexture) {
            target.getModelTextures().push_back(imageCache.getOrLoadMaterial(mat.diffuseTexturePath));
        } else {
            target.getModelTextures().push_back(imageCache.getOrLoadMaterial(chessboardPath));
        }

        if (mat.hasSpecularTexture) {
            target.getModelSpecularTextures().push_back(imageCache.getOrLoadMaterial(mat.specularTexturePath));
        } else {
            target.getModelSpecularTextures().push_back(imageCache.getOrLoadMaterial(chessboardPath));
        }
    }

    target.setSharedTextures(true);
}
