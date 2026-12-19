/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
//
// Created by Eduardo on 06/12/2025.
//

#include "../../../include/Components/Components.h"
#include "../../../include/GUI/Inspectors/Mesh3DAnimationGUI.h"
#include "../../../include/GUI/Widgets/GUIFields.h"
#include <algorithm>
#include <vector>
#include <string>


void Mesh3DAnimationDrawerGUI::DrawPropertiesGUI(Mesh3DAnimation *o)
{
    constexpr float range_min = 0.0f;
    constexpr float range_max = 1.0f;

    if (ImGui::CollapsingHeader("Mesh3D Animation")) {

        static char animFilter[128] = "";
        {
            GUIFields::Section animations("ANIMATIONS");
            if (animations) {
                GUIFields::String("Filter", animFilter, IM_ARRAYSIZE(animFilter), "Filter animations by name.");
            }
        }

        std::string filterStr = animFilter;
        std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(), ::tolower);

        std::vector<int> filtered;
        for (unsigned int i = 0; i < o->animationsScene()->mNumAnimations; i++) {
            std::string name = o->animationsScene()->mAnimations[i]->mName.C_Str();
            std::transform(name.begin(), name.end(), name.begin(), ::tolower);
            if (filterStr.empty() || name.find(filterStr) != std::string::npos)
                filtered.push_back((int)i);
        }

        std::vector<const char*> filteredNames;
        int selectedInFiltered = -1;
        for (int fi = 0; fi < (int)filtered.size(); fi++) {
            filteredNames.push_back(o->animationsScene()->mAnimations[filtered[fi]]->mName.C_Str());
            if (filtered[fi] == o->indexCurrentAnimation) selectedInFiltered = fi;
        }

        ImGui::SetNextItemWidth(-1);
        if (ImGui::ListBox(("##animlist" + o->getName()).c_str(), &selectedInFiltered, filteredNames.data(), (int)filteredNames.size(), 8)) {
            if (selectedInFiltered >= 0 && selectedInFiltered < (int)filtered.size())
                o->setIndexCurrentAnimation(filtered[selectedInFiltered]);
        }

        {
            GUIFields::Section playback("PLAYBACK");
            if (playback) {
                GUIFields::Float("Speed", &o->animation_speed, 0.01f, range_min, range_max, "%.2f", "Animation playback speed multiplier.");
                GUIFields::Check("Loop", &o->loop);
                GUIFields::Check("Bones Colliders", &o->boneColliderEnabled, "Per-bone colliders defined in the bone mappings.");
            }
        }

        if (o->boneColliderEnabled) {
            if (ImGui::Button(std::string("Manage Bone Mappings##" + o->getName()).c_str())) {
                Brakeza::get()->GUI()->OpenBoneInfoDialog();
            }
        }

        {
            GUIFields::Section lod("ANIMATION LOD");
            if (lod) {
                static const char *modeNames[] = { "Auto (global settings)", "Always full rate" };
                int mode = static_cast<int>(o->getAnimLODMode());
                if (GUIFields::Combo("Mode", &mode, modeNames, IM_ARRAYSIZE(modeNames),
                        "Auto: this object follows Animation LOD (Render menu). Always full rate: its pose is recalculated every frame (hero, cutscene characters).")) {
                    o->setAnimLODMode(mode == 1 ? AnimLODMode::Off : AnimLODMode::Auto);
                }
                GUIFields::Check("LOD while selected", &Mesh3DAnimation::lodPreviewSelected,
                    "On: the selected object follows the LOD like any other, so you can see the pose rate change as the camera moves away. "
                    "Off: selecting an object forces it to animate every frame. Editor session only, not saved.");
                if (!Mesh3DAnimation::lodSettings.enabled) {
                    GUIFields::Text("State", "%s", "Animation LOD is off (Render menu)");
                } else {
                    static const char *tierNames[] = { "Full rate", "Mid rate", "Far rate", "Full rate (forced)" };
                    const int t = static_cast<int>(o->getAnimLODTier());
                    const auto &cfg = Mesh3DAnimation::lodSettings;
                    const float px = o->getAnimLODPixels();
                    if (t == static_cast<int>(AnimLODTier::Disabled)) {
                        // Forzado a pleno ritmo: decir por qué y qué tramo le tocaría por tamaño (seleccionarlo en el editor lo fuerza)
                        static const char *why[] = { "", "mode: always full rate", "selected in the editor", "active bone colliders" };
                        const int f = o->getAnimLODForcedBy();
                        const char *would = px >= cfg.fullDetailPx ? "full" : (px >= cfg.farPx ? "mid" : "far");
                        GUIFields::Text("Tier", "Full rate (forced: %s; by size: %s)", (f > 0 && f < 4) ? why[f] : "first pose", would);
                    } else {
                        GUIFields::Text("Tier", "%s", tierNames[t >= 0 && t < 4 ? t : 3]);
                    }
                    GUIFields::Text("Screen size", "%.0f px", px);
                    if (o->getAnimLODHz() > 0.0f) GUIFields::Text("Pose rate", "%.0f Hz%s", o->getAnimLODHz(), o->isPoseHeld() ? "  (held this frame)" : "");
                    else GUIFields::Text("Pose rate", "%s", "every frame");
                }
            }
        }
    }
}

void Mesh3DAnimationDrawerGUI::DrawAnimationLODSettings(float labelWidth, float valueWidth)
{
    auto &c = Mesh3DAnimation::lodSettings;
    GUIFields::Section lod("Animation LOD", labelWidth, valueWidth);
    if (!lod) return;

    GUIFields::Check("Enabled", &c.enabled,
        "Animated meshes that are small on screen recalculate their pose less often (the animation clock is not affected). "
        "Saved with the project (animationLOD). Per object: Mesh3D Animation inspector > ANIMATION LOD.");
    if (!c.enabled) ImGui::BeginDisabled();
    bool changed = false;
    changed |= GUIFields::Float("Full rate above", &c.fullDetailPx, 1.0f, 1.0f, 4000.0f, "%.0f px",
        "On-screen height (render resolution) from which an object animates every frame.");
    changed |= GUIFields::Float("Far below", &c.farPx, 1.0f, 0.0f, 4000.0f, "%.0f px",
        "Below this on-screen height the object uses the far rate. Between both values it uses the mid rate.");
    changed |= GUIFields::Float("Mid rate", &c.midHz, 0.5f, 1.0f, 240.0f, "%.0f Hz", "Pose updates per second between the two sizes.");
    changed |= GUIFields::Float("Far rate", &c.farHz, 0.5f, 1.0f, 240.0f, "%.0f Hz", "Pose updates per second for small objects.");
    if (changed) Mesh3DAnimation::LodSanitizeSettings();
    if (!c.enabled) ImGui::EndDisabled();

    const auto &st = Mesh3DAnimation::lodFrameStats;
    const int visible = st.evaluated + st.held;
    GUIFields::Text("Last frame", "%d full | %d mid | %d far | %d forced", st.tierFull, st.tierMid, st.tierFar, st.disabled);
    GUIFields::Text("Poses", "%d computed, %d reused%s", st.evaluated, st.held,
        visible > 0 ? (std::string("  (") + std::to_string(100 * st.held / visible) + "% saved)").c_str() : "");
}
void Mesh3DAnimationDrawerGUI::DrawEditBonesMappingWindow(GUIManager *gui)
{
    if (!gui->showBoneMappingsEditorWindow) return;

    auto o = Components::get()->Render()->getSelectedObject();
    if ( o == nullptr) return;

    auto a = dynamic_cast<Mesh3DAnimation*>(o);
    if (a == nullptr) return;

    auto bc = a->getBoneMappingColliders();
    int numMappings = (int) bc->size();

    GUIManager::SetNextWindowSize(700, 700);
    ImGui::SetNextWindowBgAlpha(GUIType::Levels::WINDOW_ALPHA);
    auto dialogTitle = std::string("Bones Mapping Editor: " + a->getName());
    if (ImGui::Begin(dialogTitle.c_str(), &gui->showBoneMappingsEditorWindow, ImGuiWindowFlags_NoDocking)) {
        static char localVarName[256] = "";
        {
            GUIFields::Section create("CREATE NEW BONES MAPPING");
            if (create) {
                GUIFields::String("Mapping name", localVarName, IM_ARRAYSIZE(localVarName), nullptr, ImGuiInputTextFlags_AutoSelectAll);
            }
        }

        if (ImGui::Button(std::string("Add mapping").c_str())) {
            if (localVarName[0] != '\0') {
                a->createBonesMappingColliders(localVarName);
                localVarName[0] = '\0';
            }
        }

        if (numMappings <= 0) {
            ImGui::End();
            return;
        }

        std::vector<const char*> items;
        items.reserve(bc->size());
        for (const auto& m : *bc) {
            items.push_back(m.nameMapping.c_str());
        }

        {
            GUIFields::Section created("BONE MAPPINGS CREATED");
            if (created) {
                GUIFields::ComboItems("Bone Mappings", &a->BoneColliderIndexPointer(), items);
            }
        }

        if (a->BoneColliderIndexPointer() >= 0) {
            if (ImGui::Button(std::string("Delete mapping").c_str())) {
                a->removeBonesColliderMapping(bc->at(a->BoneColliderIndexPointer()).nameMapping);
                ImGui::End();
                return;
            }
        }

        if (a->BoneColliderIndexPointer() != -1) {
            ImGui::SeparatorText(std::string("List bones for mapping: " + bc->at(a->BoneColliderIndexPointer()).nameMapping).c_str());

            auto nameMapping = bc->at(a->BoneColliderIndexPointer()).nameMapping;
            if (ImGui::BeginTable("BoneMappingTable", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Index");
                ImGui::TableSetupColumn("Bone Name");
                ImGui::TableSetupColumn("Bone ID");
                ImGui::TableSetupColumn("Enabled");
                ImGui::TableHeadersRow();

                for (int i = 0; i < (int)bc->at(a->BoneColliderIndexPointer()).boneColliderInfo.size(); i++) {
                    auto& b = bc->at(a->BoneColliderIndexPointer()).boneColliderInfo[i];

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%d", i + 1);

                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%s", b.name.c_str());

                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("%d", b.boneId);

                    ImGui::TableSetColumnIndex(3);

                    GUI::DrawButton(
                        std::string((b.enabled ? "lock##" : "unlock##")) + std::to_string(i),
                        b.enabled ? IconGUI::BONE_LOCK : IconGUI::BONE_UNLOCK,
                        GUIType::Sizes::ICON_LOCKS,
                        true,
                        [&] {
                        a->SetMappingBoneColliderInfo(nameMapping, b.boneId, !b.enabled, b.shape);
                    });
                }
                ImGui::EndTable();
            }
        }
    }

    ImGui::End();
}