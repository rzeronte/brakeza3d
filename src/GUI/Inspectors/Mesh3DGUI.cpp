/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#include "../../../include/GUI/Inspectors/Mesh3DGUI.h"
#include "../../../include/GUI/Inspectors/Object3DGUI.h"
#include "../../../include/GUI/GUIManager.h"
#include "../../../include/GUI/Windows/FileSystemGUI.h"
#include "../../../include/GUI/Widgets/GUIFields.h"
#include "../../../include/Components/ComponentRender.h"
#include "../../../include/Config.h"
#include "../../../include/Render/CrowdLOD.h"

void Mesh3DGUI::DrawGeometryLODSettings(float labelWidth, float valueWidth)
{
    auto &c = GeometryLOD::settings;
    GUIFields::Section lod("Geometry LOD", labelWidth, valueWidth);
    if (!lod) return;

    GUIFields::Check("Enabled", &c.enabled,
        "Meshes and animated meshes that are small on screen are drawn with a simplified version of their geometry (generated automatically "
        "the first time they are needed and shared by every instance of the same model). Only the main color pass is affected: picking, "
        "shadows and object shader chains keep the original mesh. Saved with the project (geometryLOD). Per object: Mesh3D inspector > GEOMETRY LOD.");
    if (!c.enabled) ImGui::BeginDisabled();

    bool settingsChanged = false;   // cambia la malla generada: hay que regenerar
    bool thresholdsChanged = false;
    settingsChanged |= GUIFields::Int("Levels", &c.levels, 0.1f, 1, GEOMETRY_LOD_MAX_LEVELS, "%d",
        "Simplified levels above the original mesh (LOD 1..N).");
    for (int i = 0; i < GEOMETRY_LOD_MAX_LEVELS; i++) {
        if (i >= c.levels) break;
        const std::string n = std::to_string(i + 1);
        // Una sola fila por nivel: "below" (px) y "keeps" (% de triángulos)
        GUIFields::Row(("LOD " + n).c_str(),
            "below: on-screen size (render resolution) under which this level is used.\n"
            "keeps: share of the original triangles this level keeps (changing it regenerates the levels).");
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        ImGui::SetNextItemWidth(w);
        thresholdsChanged |= ImGui::DragFloat("##below", &c.px[i], 1.0f, 1.0f, 4000.0f, "below %.0f px");
        UndoManager::get().onFieldItem();
        ImGui::SameLine();
        float pct = c.ratio[i] * 100.0f;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::DragFloat("##keeps", &pct, 0.5f, 2.0f, 95.0f, "keeps %.0f %%")) {
            c.ratio[i] = pct / 100.0f;
            settingsChanged = true;
        }
    }
    float errPct = c.maxError * 100.0f;
    if (GUIFields::Float("Max error", &errPct, 0.1f, 0.1f, 50.0f, "%.1f %%",
            "Largest geometric deviation allowed for LOD1, relative to the submesh size (LOD2 allows x2.5 and LOD3 x6.25). Lower = the levels keep more triangles to stay faithful.")) {
        c.maxError = errPct / 100.0f;
        settingsChanged = true;
    }
    settingsChanged |= GUIFields::Int("Min triangles", &c.minTriangles, 1.0f, 4, 100000, "%d",
        "Submeshes with fewer triangles than this are never simplified.");
    float hys = c.hysteresis * 100.0f;
    if (GUIFields::Float("Hysteresis", &hys, 0.5f, 0.0f, 90.0f, "%.0f %%", "Margin to go back to a more detailed level, so objects do not flicker between two levels.")) {
        c.hysteresis = hys / 100.0f;
        thresholdsChanged = true;
    }
    GUIFields::Float("Build budget", &c.buildBudgetMs, 0.5f, 0.5f, 100.0f, "%.1f ms",
        "Maximum time per frame spent generating levels. Until a model is ready it is drawn with its original mesh.");
    if (settingsChanged) { GeometryLOD::Sanitize(); GeometryLOD::Invalidate(); }
    else if (thresholdsChanged) GeometryLOD::Sanitize();
    if (ImGui::Button("Regenerate levels")) GeometryLOD::Invalidate();
    if (!c.enabled) ImGui::EndDisabled();

    const auto &st = GeometryLOD::stats;
    GUIFields::Text("Last frame", "%d original | %d LOD1 | %d LOD2 | %d LOD3 | %d LOD4 | %d forced", st.objects[0], st.objects[1], st.objects[2], st.objects[3], st.objects[4], st.forced);
    if (st.trianglesFull > 0) {
        GUIFields::Text("Triangles", "%lld drawn of %lld  (%lld%% saved)", st.trianglesDrawn, st.trianglesFull,
            100 - 100 * st.trianglesDrawn / st.trianglesFull);
    }
    GUIFields::Text("Generated", "%d levels in %.2f s", GeometryLOD::levelsBuilt, GeometryLOD::buildSecondsTotal);
}

void Mesh3DGUI::DrawCrowdLODSettings(float labelWidth, float valueWidth)
{
    auto &c = CrowdLOD::settings;
    GUIFields::Section lod("Crowd LOD", labelWidth, valueWidth);
    if (!lod) return;

    GUIFields::Check("Enabled", &c.enabled,
        "Crowd agents (Crowd.add) that are INSIDE a packed group (many neighbors around them, on every side) drop one more step of "
        "animation and geometry detail than their on-screen size asks for. Units on the edge of the group, the ones you see, keep their "
        "detail. Never applied to selected objects, objects with LOD Off or objects bigger than 'Keep above'. Saved with the project (crowdLOD).");
    if (!c.enabled) ImGui::BeginDisabled();
    bool changed = false;
    changed |= GUIFields::Float("Range", &c.range, 0.05f, 0.5f, 30.0f, "%.1f u", "Neighbors are counted within this distance.");
    changed |= GUIFields::Int("Enter at", &c.enterNeighbors, 0.1f, 1, 64, "%d neighbors", "Neighbors needed to count as inside a group.");
    changed |= GUIFields::Int("Leave below", &c.exitNeighbors, 0.1f, 0, 64, "%d neighbors", "Hysteresis: it leaves the group under this count.");
    changed |= GUIFields::Int("Surrounded", &c.interiorSectors, 0.05f, 1, 8, "%d / 8 sides",
        "How many of the 8 directions around it (45 degrees each) need a neighbor. 7-8 = only the inner units of the group; lower values include the edge.");
    changed |= GUIFields::Int("Animation drop", &c.animDrop, 0.05f, 0, 3, "%d steps", "Animation steps dropped: full -> mid -> far -> crowd rate.");
    changed |= GUIFields::Float("Crowd rate", &c.crowdHz, 0.5f, 1.0f, 60.0f, "%.0f Hz", "Pose updates per second of the extra step below 'far'.");
    changed |= GUIFields::Int("Geometry drop", &c.geoDrop, 0.05f, 0, 2, "%d levels", "Geometry LOD levels dropped (needs Geometry LOD on).");
    changed |= GUIFields::Float("Keep above", &c.keepPx, 1.0f, 0.0f, 4000.0f, "%.0f px", "Objects at least this big on screen never drop detail (close-ups).");
    if (changed) CrowdLOD::Sanitize();
    if (!c.enabled) ImGui::EndDisabled();

    const auto &st = CrowdLOD::stats;
    GUIFields::Text("Last frame", "%d agents | %d inside | %d anim | %d geo", st.agents, st.interior, st.animDropped, st.geoDropped);
}

void Mesh3DGUI::DrawPropertiesGUI(Mesh3D *o)
{
    if (ImGui::CollapsingHeader("Mesh3D")) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 4));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 2));
        if (ImGui::TreeNodeEx("Mesh render options", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
            if (GUIFields::BeginSection("RENDER")) {
                GUIFields::Check("Default pipeline", &o->renderDefaultPipeline, "Render through the deferred pipeline. Off = only the object shaders draw it.");
                GUIFields::Check("Frustum cull submeshes", &o->frustumCullSubmeshes, "Skip submeshes outside the camera view.");
                if (o->hasInstances()) {
                    GUIFields::Text("Instances file", "%s", o->getInstancesFile().c_str());
                    GUIFields::Text("Instances", "%zu  (drawn %zu)", o->getInstanceCount(), o->getVisibleInstanceCount());
                    GUIFields::Text("Chunks", "%zu  (visible %zu)", o->getInstanceChunkCount(), o->getVisibleInstanceChunkCount());
                    float maxDist = o->getInstanceMaxDistance();
                    if (GUIFields::Float("Max distance", &maxDist, 1.0f, 0.0f, 100000.0f, "%.0f", "Chunks farther than this from the camera are not drawn. 0 = no limit."))
                        o->setInstanceMaxDistance(maxDist);
                }
                bool mip = o->isMipmaps();
                if (GUIFields::Check("Mipmaps", &mip, "Mipmaps + trilinear + anisotropic filtering on this model's textures: removes the grainy look at a distance. Textures are shared by path, so it also affects other meshes using them.")) o->setMipmaps(mip);
                GUIFields::Check("Emission", &o->emissionEnabled);
                if (!o->emissionEnabled) ImGui::BeginDisabled();
                GUIFields::Slider("Emission intensity", &o->emissionIntensity, 0.0f, 1.0f);
                if (!o->emissionEnabled) ImGui::EndDisabled();
                GUIFields::Slider("Surface mask", &o->surfaceMask, 0.0f, 1.0f, "%.2f", "Per-object tag (0 = none) written to the G-Buffer surface mask after the geometry pass, only where this mesh is what is visible. Screen shaders read it with the 'gsurface' data type; what each value means is up to the shader. Static meshes without instances only.");
                GUIFields::EndSection();
            }
            ImGui::TreePop();
        }
        ImGui::Separator();

        {
            GUIFields::Section lod("GEOMETRY LOD");
            if (lod) {
                static const char *modeNames[] = { "Auto (global settings)", "Always original mesh" };
                int mode = static_cast<int>(o->getGeometryLODMode());
                if (GUIFields::Combo("Mode", &mode, modeNames, IM_ARRAYSIZE(modeNames),
                        "Auto: this object follows Geometry LOD (Render menu). Always original mesh: it is never simplified (hero, cutscene characters).")) {
                    o->setGeometryLODMode(mode == 1 ? GeometryLODMode::Off : GeometryLODMode::Auto);
                }
                if (!GeometryLOD::settings.enabled) {
                    GUIFields::Text("State", "%s", "Geometry LOD is off (Render menu)");
                } else if (o->hasInstances()) {
                    GUIFields::Text("State", "%s", "Not applied to instanced meshes");
                } else {
                    // El nivel solo lo decide el pase de color diferido; el tamaño en pantalla se calcula aquí, en vivo
                    const bool viaQueue = Config::get()->ENABLE_LIGHTS && o->isEnableLights() && o->isRenderPipelineDefault()
                                          && Config::get()->TRIANGLE_MODE_TEXTURIZED && !o->isTransparent();
                    GUIFields::Text("Screen size", "%.0f px", GeometryLOD::ProjectedPixels(o));
                    if (!viaQueue) {
                        GUIFields::Text("Level", "%s", "n/a (not drawn through the deferred queue: lights, pipeline or transparency)");
                    } else if (o->getGeometryLODMode() == GeometryLODMode::Off) {
                        GUIFields::Text("Level", "%s", "original mesh (mode Off)");
                    } else {
                        GUIFields::Text("Level", o->getGeometryLODLevel() == 0 ? "original mesh" : "LOD %d", o->getGeometryLODLevel());
                    }
                    int shown = 0, total = 0;
                    for (size_t i = 0; i < o->getMeshData().size(); i++) {
                        total += static_cast<int>(o->getMeshData()[i].vertices.size() / 3);
                        const auto *lv = o->getGeometryLODLevel() > 0 ? o->resolveGeometryLOD(i, o->getGeometryLODLevel()) : nullptr;
                        shown += lv ? lv->triangles : static_cast<int>(o->getMeshData()[i].vertices.size() / 3);
                    }
                    GUIFields::Text("Triangles", "%d of %d", shown, total);
                    // Triángulos de cada nivel (suma de todos los submeshes); un submesh sin ese nivel cuenta con el último que tiene
                    std::string perLevel = "orig " + std::to_string(total);
                    for (int k = 1; k <= GeometryLOD::settings.levels; k++) {
                        int sum = 0;
                        for (size_t i = 0; i < o->getMeshData().size(); i++) {
                            const auto *lv = o->resolveGeometryLOD(i, k);
                            sum += lv ? lv->triangles : static_cast<int>(o->getMeshData()[i].vertices.size() / 3);
                        }
                        perLevel += " | LOD" + std::to_string(k) + " " + std::to_string(sum);
                    }
                    GUIFields::Text("Per level", "%s", perLevel.c_str());
                }
            }
        }
        if (ImGui::TreeNodeEx("Mesh information", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
            ImGui::Spacing();
            ImGui::Image(FileSystemGUI::Icon(IconGUI::FOLDER), GUIType::Sizes::ICONS_BROWSERS);
            ImGui::SameLine();
            ImGui::Text(o->sourceFile.c_str());
            ImGui::Spacing();
            // Filtro de texto sin distinguir mayusculas
            auto containsCI = [](const std::string &hay, const char *needle) {
                if (!needle[0]) return true;
                std::string h = hay, n = needle;
                std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return std::tolower(c); });
                std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return std::tolower(c); });
                return h.find(n) != std::string::npos;
            };
            auto textureName = [&](int materialIndex) -> std::string {
                if (materialIndex < 0 || materialIndex >= (int) o->modelTextures.size() || !o->modelTextures[materialIndex]) return "";
                return std::string(o->modelTextures[materialIndex]->getFileName().c_str());
            };

            // ── Submeshes (colapsada; con buscador y lista virtualizada: una ciudad tiene miles) ──
            if (ImGui::TreeNodeEx("Submeshes", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
                static char subFilter[64] = "";
                static bool subEmissiveOnly = false;
                {
                    GUIFields::Section filter("SUBMESH FILTER");
                    if (filter) {
                        GUIFields::String("Filter", subFilter, sizeof(subFilter), "mesh #, material #, texture...");
                        GUIFields::Check("Emitting only", &subEmissiveOnly);
                    }
                }

                // indices que pasan el filtro
                std::vector<int> rows;
                rows.reserve(o->meshes.size());
                for (int i = 0; i < (int) o->meshes.size(); i++) {
                    const auto &m = o->meshes[i];
                    if (subEmissiveOnly && !(o->emissionEnabled && o->isMaterialEmissive(m.materialIndex))) continue;
                    if (subFilter[0]) {
                        std::string key = "mesh " + std::to_string(i + 1) + " #" + std::to_string(m.materialIndex) + " " + textureName(m.materialIndex);
                        if (!containsCI(key, subFilter)) continue;
                    }
                    rows.push_back(i);
                }
                ImGui::TextDisabled("%d / %d submeshes", (int) rows.size(), (int) o->meshes.size());

                if (ImGui::BeginTable("MeshTable", 9, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_ScrollY, ImVec2(0, 260))) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("Mesh");
                    ImGui::TableSetupColumn("Vertices");
                    ImGui::TableSetupColumn("UVs");
                    ImGui::TableSetupColumn("Normals");
                    ImGui::TableSetupColumn("Textures");
                    ImGui::TableSetupColumn("AABB center");
                    ImGui::TableSetupColumn("Visible");
                    ImGui::TableSetupColumn("Material");
                    ImGui::TableSetupColumn("Emits");
                    ImGui::TableHeadersRow();

                    ImGuiListClipper clipper;
                    clipper.Begin((int) rows.size());
                    while (clipper.Step()) {
                        for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                            const int i = rows[r];
                            const auto &m = o->meshes[i];
                            ImGui::TableNextRow();

                            ImGui::TableNextColumn();
                            ImGui::Text("Mesh %d", i + 1);

                            ImGui::TableNextColumn();
                            ImGui::Text("%d", (int) m.vertices.size());

                            ImGui::TableNextColumn();
                            ImGui::Text("%d", (int) m.uvs.size());

                            ImGui::TableNextColumn();
                            ImGui::Text("%d", (int) m.normals.size());

                            ImGui::TableNextColumn();
                            ImGui::Text("%d", (int) o->modelTextures.size());

                            ImGui::TableNextColumn();
                            ImGui::Text("%.0f %.0f %.0f",
                                (m.localAabb.min.x + m.localAabb.max.x) * 0.5f,
                                (m.localAabb.min.y + m.localAabb.max.y) * 0.5f,
                                (m.localAabb.min.z + m.localAabb.max.z) * 0.5f);

                            ImGui::TableNextColumn();
                            if (o->frustumCullSubmeshes) {
                                if (m.visibleInFrustum) ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "YES");
                                else                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "NO");
                            } else {
                                ImGui::TextDisabled("--");
                            }

                            // Material de la submesh (indice en la lista de materiales) y si emite
                            ImGui::TableNextColumn();
                            ImGui::Text("#%d", m.materialIndex);

                            // Checkbox editable: marca/desmarca el MATERIAL de la submesh (emiten todas las submeshes que lo comparten)
                            ImGui::TableNextColumn();
                            {
                                bool em = o->isMaterialEmissive(m.materialIndex);
                                ImGui::PushID(i);
                                if (ImGui::Checkbox("##subEmits", &em)) {
                                    // Con la lista vacia emite TODO el mesh: antes de desmarcar una, se marcan explicitamente todas las demas
                                    if (o->emissiveMaterials.empty()) {
                                        for (const auto &sm : o->meshes) o->setMaterialEmissive(sm.materialIndex, true);
                                    }
                                    o->setMaterialEmissive(m.materialIndex, em);
                                }
                                if (ImGui::IsItemHovered()) {
                                    ImGui::SetTooltip(o->emissionEnabled
                                        ? "Emissive (affects every submesh sharing material #%d)"
                                        : "Emissive (affects every submesh sharing material #%d)\nEmission is off: enable it in RENDER", m.materialIndex);
                                }
                                ImGui::PopID();
                            }
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::TreePop();
            }

            // ── Materiales (colapsada; buscador, marcado por nombre y miniaturas pequeñas) ──
            if (ImGui::TreeNodeEx("Materials", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
                if (!o->emissionEnabled) {
                    ImGui::TextDisabled("Emission is off: enable it in RENDER to make the marked materials glow.");
                } else if (o->emissiveMaterials.empty()) {
                    ImGui::TextWrapped("None marked -> the WHOLE mesh emits. Tick materials to make only their submeshes emit.");
                } else {
                    ImGui::TextWrapped("%d marked -> only submeshes using them emit.", (int) o->emissiveMaterials.size());
                }

                // El mismo texto filtra la lista y es el patron de Mark/Unmark
                static char matFilter[64] = "";
                static bool matEmissiveOnly = false;
                {
                    GUIFields::Section filter("MATERIAL FILTER");
                    if (filter) {
                        GUIFields::String("Filter", matFilter, sizeof(matFilter), "material #, texture name...");
                        GUIFields::Check("Marked only", &matEmissiveOnly);
                    }
                }
                if (ImGui::Button("Mark")) o->setMaterialsEmissiveByTexture(matFilter, true);
                ImGui::SameLine();
                if (ImGui::Button("Unmark")) o->setMaterialsEmissiveByTexture(matFilter, false);
                ImGui::SameLine();
                if (ImGui::Button("Clear all")) o->emissiveMaterials.clear();

                std::vector<int> mats;
                mats.reserve(o->modelTextures.size());
                for (int i = 0; i < (int) o->modelTextures.size(); i++) {
                    if (!o->modelTextures[i]) continue;
                    if (matEmissiveOnly && !o->emissiveMaterials.count(i)) continue;
                    if (matFilter[0] && !containsCI("#" + std::to_string(i) + " " + textureName(i), matFilter)) continue;
                    mats.push_back(i);
                }
                ImGui::TextDisabled("%d / %d materials", (int) mats.size(), (int) o->modelTextures.size());

                if (ImGui::BeginTable("TexturesTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY, ImVec2(0, 260))) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36.0f);
                    ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                    ImGui::TableSetupColumn("Texture");
                    ImGui::TableSetupColumn("Emissive", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                    ImGui::TableHeadersRow();

                    ImGuiListClipper clipper;
                    clipper.Begin((int) mats.size(), 52.0f);
                    while (clipper.Step()) {
                        for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                            const int i = mats[r];
                            auto *t = o->modelTextures[i];
                            ImGui::TableNextRow(0, 52.0f);

                            ImGui::TableNextColumn();
                            ImGui::Text("%d", i);

                            ImGui::TableNextColumn();
                            ImGui::Image(t->getOGLImTexture(), ImVec2(48, 48));

                            ImGui::TableNextColumn();
                            ImGui::TextWrapped("%s", t->getFileName().c_str());

                            ImGui::TableNextColumn();
                            bool em = o->emissiveMaterials.count(i) > 0;
                            ImGui::PushID(i);
                            if (ImGui::Checkbox("##emissive", &em)) o->setMaterialEmissive(i, em);
                            ImGui::PopID();
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        ImGui::Separator();
        if (ImGui::TreeNodeEx("Grid3D", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
            ImGui::Spacing();
            if (o->grid != nullptr) {
                if (ImGui::Button("Fill from mesh geometry")) {
                    o->FillGrid3DFromGeometry();
                }
                o->grid->DrawImGuiProperties();
                ImGui::SameLine();
                if (ImGui::Button("Delete Grid3D")) {
                    delete o->grid;
                    o->grid = nullptr;
                }
            } else {
                static int sizeX = 1;
                static int sizeY = 1;
                static int sizeZ = 1;
                if (GUIFields::BeginSection("NEW GRID")) {
                    GUIFields::SliderInt("Size X", &sizeX, 1, 10);
                    GUIFields::SliderInt("Size Y", &sizeY, 1, 10);
                    GUIFields::SliderInt("Size Z", &sizeZ, 1, 10);
                    GUIFields::EndSection();
                }

                if (ImGui::Button("Create Grid3D")) {
                    o->BuildGrid3D(sizeX, sizeY, sizeZ);
                }
            }
            ImGui::TreePop();
        }
        ImGui::Separator();
        if (ImGui::TreeNodeEx("Octree", ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_FramePadding)) {
            ImGui::Spacing();
            if (o->octree == nullptr) {
                static int maxDepth = 1;
                if (GUIFields::BeginSection("OCTREE")) {
                    GUIFields::SliderInt("Depth", &maxDepth, 1, 4, "Subdivision levels.");
                    GUIFields::EndSection();
                }
                if (ImGui::Button("Create octree")) {
                    o->BuildOctree(maxDepth);
                }
            }

            if (o->octree != nullptr) {
                static int maxDepth = 1;
                if (GUIFields::BeginSection("OCTREE")) {
                    GUIFields::SliderInt("Depth", &maxDepth, 1, 4, "Subdivision levels.");
                    GUIFields::EndSection();
                }
                if (ImGui::Button("Update octree")) {
                    o->BuildOctree(maxDepth);
                }
                ImGui::SameLine();
                if (ImGui::Button("Delete Octree")) {
                    delete o->octree;
                    o->octree = nullptr;
                }
            }

            ImGui::TreePop();
        }
        ImGui::PopStyleVar(2);
    }
}
