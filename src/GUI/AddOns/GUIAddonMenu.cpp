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
// Created by Eduardo on 01/12/2025.
//

#include "../../../include/GUI/AddOns/GUIAddonMenu.h"

#include "crude_json.h"
#include "../../../include/Cache/ImageCache.h"
#include "../../../include/Cache/ModelDataCache.h"
#include "../../../include/Cache/AnimationDataCache.h"
#include "../../../include/Cache/ScriptDataCache.h"
#include "../../../include/Components/Components.h"
#include "../../../include/Brakeza.h"
#include "../../../include/Misc/Logging.h"
#include "../../../include/GUI/Widgets/GUIHelpers.h"
#include "../../../include/GUI/AddOns/GUIAddonProjectSetup.h"
#include "../../../include/GUI/Widgets/GUIFields.h"
#include <cfloat>
#include <functional>
#include "../../../include/Misc/ToolsMaths.h"
#include "../../../include/Serializers/Object3DSerializer.h"
#include "../../../include/Serializers/LightPointSerializer.h"
#include "../../../include/Serializers/LightSpotSerializer.h"
#include "../../../include/Serializers/ParticleEmmitterSerializer.h"
#include "../../../include/Serializers/Image3DAnimation360Serializer.h"
#include "../../../include/Serializers/Mesh3DAnimationSerializer.h"
#include "../../../include/Serializers/Mesh3DSerializer.h"
#include "../../../include/Serializers/Image3DSerializer.h"
#include "../../../include/Serializers/Image2DSerializer.h"
#include "../../../include/Serializers/Image2DAnimationSerializer.h"
#include "../../../include/Serializers/Image3DAnimationSerializer.h"
#include "../../../include/Serializers/SwarmSerializer.h"
#include "../../../include/Serializers/Sound3DSerializer.h"
#include "../../../include/GUI/Windows/FileSystemGUI.h"
#include "../../../include/GUI/Windows/ScriptLuaGUI.h"
#include "../../../include/GUI/Windows/ShadersGUI.h"
#include "../../../include/GUI/Windows/UIManagerGUI.h"
#include "../../../include/Render/Drawable.h"
#include "../../../include/Render/UndoManager.h"
#include "../../../include/Render/Profiler.h"
#include "../../../include/Loaders/ProjectLoader.h"
#include "../../../include/Loaders/SceneLoader.h"
#include "../../../include/Loaders/FBXLightLoader.h"
#include "../../../include/GUI/Inspectors/Mesh3DAnimationGUI.h"
#include "../../../include/GUI/Inspectors/Mesh3DGUI.h"

namespace
{
    // Los menús se autodimensionan: la columna del control necesita un ancho fijo
    constexpr float kMenuLabelW = 190.0f;
    constexpr float kMenuValueW = 200.0f;

    // Icono de menú delante de la etiqueta de la próxima fila de GUIFields
    void MenuFieldIcon(GUIType::Sheet icon)
    {
        GUIFields::NextRowIcon(FileSystemGUI::Icon(icon), GUIType::Sizes::ICON_SIZE_MENUS);
    }

    // Fila Float3 con botón de reset (icono) a la izquierda del control
    bool MenuVec3Row(const char* label, GUIType::Sheet icon, const char* id, const char* tooltip, float* v,
                     float speed, float vmin, float vmax, const std::function<void()>& onReset)
    {
        MenuFieldIcon(icon);
        GUIFields::Row(label);
        ImGui::PushID(id);
        GUI::DrawButton(tooltip, IconGUI::RESET, GUIType::Sizes::ICON_SIZE_SMALL, true, onReset);
        ImGui::PopID();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        return ImGui::DragFloat3("##v", v, speed, vmin, vmax);
    }
}

void GUIAddonMenu::Draw(GUIManager *gui)
{
    if (ImGui::BeginMainMenuBar()) {
        const bool projectLoaded = Components::get()->Scripting()->getCurrentProject() != nullptr;
        for (const auto & menu : gui->menus) {
            if (menu.label == "Project" && !projectLoaded) continue;   // solo con un proyecto cargado
            if (ImGui::BeginMenu(menu.label.c_str())) {
                menu.cb();
                ImGui::EndMenu();
            }
        }
        ImGui::EndMainMenuBar();
    }
    AboutMeModal();
    ProjectConfirmModal();
}

namespace { int g_projectConfirm = 0; }   // 1 = guardar, 2 = cerrar (pendiente de confirmar)

void GUIAddonMenu::MenuProject()
{
    auto project = Components::get()->Scripting()->getCurrentProject();
    if (project == nullptr) return;

    ImGui::Image(FileSystemGUI::Icon(IconGUI::PROJECT_INFO), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Project info")) {
        Brakeza::get()->GUI()->getProjectChecker().LoadProjectInfoDialog(project->getFilePath());
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::SCRIPT_EDIT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Edit project...")) {
        project->resetEditBuffers();
        GUIAddonProjectSetup::openPopupEditProject = true;
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::PROJECT_FILE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Build...")) {
        project->resetEditBuffers();
        Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::PROJECT_BUILD)->isOpen = true;
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::PROJECT_SAVE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Save project")) g_projectConfirm = 1;
    ImGui::Image(FileSystemGUI::Icon(IconGUI::PROJECT_CLOSE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Close project")) g_projectConfirm = 2;
}

void GUIAddonMenu::ProjectConfirmModal()
{
    static int shown = 0;
    if (g_projectConfirm != 0) {
        shown = g_projectConfirm;
        g_projectConfirm = 0;
        ImGui::OpenPopup("Project confirm");
    }
    GUIHelpers::CenterNextWindow();
    if (ImGui::BeginPopupModal("Project confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        auto project = Components::get()->Scripting()->getCurrentProject();
        ImGui::TextUnformatted(shown == 1 ? "This will overwrite the saved project file. Are you sure?"
                                          : "Any unsaved changes will be lost. Are you sure?");
        ImGui::Spacing();
        if (ImGui::Button(shown == 1 ? "Save" : "Close", ImVec2(100, 0))) {
            if (project != nullptr) {
                if (shown == 1) ProjectLoader::SaveProject(project->getFilePath());
                else            ProjectLoader::CloseCurrentProject();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void GUIAddonMenu::MenuBrakeza3D()
{
    ImGui::Image(FileSystemGUI::Icon(IconGUI::BRAKEZA_ABOUT_ME), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("About Brakeza3D")) {
        Config::get()->SHOW_ABOUT_ME_MODAL = true;
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::WIN_DOCUMENTATION), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Documentation")) {
        auto window = Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::DOCUMENTATION);
        window->isOpen = true;
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::BRAKEZA_EXIT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Exit")) Config::get()->EXIT = true;
}

void GUIAddonMenu::MenuEdit()
{
    auto &undo = UndoManager::get();
    const std::string undoText = undo.canUndo() ? "Undo " + undo.undoLabel() : "Undo";
    const std::string redoText = undo.canRedo() ? "Redo " + undo.redoLabel() : "Redo";
    if (ImGui::MenuItem(undoText.c_str(), "CTRL + Z", false, undo.canUndo())) undo.undo();
    if (ImGui::MenuItem(redoText.c_str(), "CTRL + Y", false, undo.canRedo())) undo.redo();
    ImGui::Separator();
    GUIFields::Section history("History", kMenuLabelW, kMenuValueW);
    if (history) {
        if (GUIFields::Int("History steps", &Config::get()->UNDO_MAX_STEPS, 1.0f, 1, 1000, "%d",
                           "How many undo steps are remembered (1-1000). Not saved between sessions.")) undo.trim();
    }
}

void GUIAddonMenu::MenuScriptControls()
{
    auto scripting = Components::get()->Scripting();
    auto state = scripting->getStateLUAScripts();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LUA_PLAY), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Play scripts", "F1", false,  state != Config::LuaStateScripts::LUA_PLAY)) {
        scripting->PlayLUAScripts();
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LUA_STOP), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Stop scripts", "CTRL + F1", false, state != Config::LuaStateScripts::LUA_STOP)) {
        scripting->StopLUAScripts();
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LUA_RELOAD), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Reload scripts")) {
        scripting->ReloadLUAScripts();
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::CLEAR_SCENE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Clear (all objects)")) {
        SceneLoader::ClearWorld();
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::CLEAN_SCENE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Clean (not scene objects)")) {
        SceneLoader::CleanWorld();
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::TOOLBAR_CLEAR_CACHE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Clear engine cache")) {
        imageCache.resetStats();
        modelDataCache.resetStats();
        animationDataCache.resetStats();
        scriptDataCache.resetStats();
        imageCache.clear();
        modelDataCache.clear();
        animationDataCache.clear();
        scriptDataCache.clear();
    }
}

void GUIAddonMenu::MenuAddObject()
{
    auto setup = Config::get();

    ImGui::Image(FileSystemGUI::Icon(IconObject::OBJECT_3D), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Object3D (Empty)")) {
        UndoManager::get().expectCreation(); Object3DSerializer().MenuLoad("");
    }
    ImGui::SeparatorText("2D Objects");
    ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_2D), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Image2D")) {
        DrawItemsToLoad(setup->IMAGES_FOLDER, Config::get()->IMAGES_EXT, IconObject::IMAGE_2D, [](const std::string& path) { UndoManager::get().expectCreation(); Image2DSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_2D_ANIMATION), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Image2D Animation")) {
        DrawItemsToLoad(setup->SPRITES_FOLDER, Config::get()->IMAGES_EXT, IconObject::IMAGE_2D_ANIMATION, [](const std::string& path) { UndoManager::get().expectCreation(); Image2DAnimationSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::SeparatorText("3D Objects");
    ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Image3D")) {
        DrawItemsToLoad(setup->IMAGES_FOLDER, Config::get()->IMAGES_EXT, IconObject::IMAGE_3D ,[](const std::string& path) { UndoManager::get().expectCreation(); Image3DSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D_ANIMATION), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Image3D Animation")) {
        DrawItemsToLoad(setup->SPRITES_FOLDER, Config::get()->IMAGES_EXT, IconObject::IMAGE_3D_ANIMATION, [](const std::string& path) { UndoManager::get().expectCreation(); Image3DAnimationSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D_ANIMATION_360), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Image3D Animation 360")) {
        UndoManager::get().expectCreation(); Image3DAnimation360Serializer().MenuLoad("");
        ImGui::EndMenu();
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::MESH_3D), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Mesh3D")) {
        DrawItemsToLoad(setup->MODELS_FOLDER, Config::get()->MESH3D_EXT, IconObject::MESH_3D, [](const std::string& path) { UndoManager::get().expectCreation(); Mesh3DSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::MESH_3D_ANIMATION), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Mesh3DAnimation")) {
        DrawItemsToLoad(setup->ANIMATIONS_FOLDER, Config::get()->MESH3D_EXT, IconObject::MESH_3D_ANIMATION, [](const std::string& path) { UndoManager::get().expectCreation(); Mesh3DAnimationSerializer().MenuLoad(path); });
        ImGui::EndMenu();
    }
    ImGui::SeparatorText("Lights");
    ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_POINT), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("PointLight")) {
        UndoManager::get().expectCreation(); LightPointSerializer().MenuLoad("");
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_SPOT), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("SpotLight")) {
        UndoManager::get().expectCreation(); LightSpotSerializer().MenuLoad("");
    }
    ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_POINT), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("From FBX file")) {
        DrawItemsToLoad(setup->LIGHTS_FOLDER, Config::get()->MESH3D_EXT, IconObject::LIGHT_POINT, [](const std::string& path) {
            auto lights = FBXLightLoader::LoadLightsFromFile(path);
            for (auto* light : lights) {
                Brakeza::get()->AddObject3D(light, light->getName());
            }
        });
        ImGui::EndMenu();
    }
    ImGui::SeparatorText("Emitters");
    ImGui::Image(FileSystemGUI::Icon(IconObject::PARTICLE_EMITTER), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("ParticleEmitter")) {
        UndoManager::get().expectCreation(); ParticleEmmitterSerializer().MenuLoad("");
        ImGui::EndMenu();
    }

    ImGui::SeparatorText("Swarm");
    ImGui::Image(FileSystemGUI::Icon(IconObject::SWARM), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::MenuItem("Swarm")) {
        UndoManager::get().expectCreation(); SwarmSerializer().MenuLoad("");
        ImGui::EndMenu();
    }

    ImGui::SeparatorText("Sound");
    ImGui::Image(FileSystemGUI::Icon(IconObject::SOUND_3D), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Sound3D")) {
        if (ImGui::MenuItem("Default (radio_beep.wav)")) {
            UndoManager::get().expectCreation(); Sound3DSerializer().MenuLoad("");
        }
        ImGui::Separator();
        DrawItemsToLoad(setup->SOUNDS_FOLDER, Config::get()->SOUNDS_EXT, IconObject::SOUND_3D, [](const std::string& path) {
            UndoManager::get().expectCreation(); Sound3DSerializer().MenuLoad(path);
        });
        ImGui::EndMenu();
    }
}

void GUIAddonMenu::MenuVideo()
{
    auto setup = Config::get();

    ImGui::SeparatorText("Display");
    ImGui::MenuItem("Fullscreen", "Alt+Enter", &setup->FULLSCREEN);
    if (ImGui::IsItemEdited()) {
        Components::get()->Window()->ToggleFullScreen();
    }
    ImGui::MenuItem("Exclusive fullscreen (bypass DWM)", nullptr, &setup->EXCLUSIVE_FULLSCREEN, setup->FULLSCREEN);
    if (ImGui::IsItemEdited() && setup->FULLSCREEN) {
        Components::get()->Window()->ToggleFullScreen();
    }

    ImGui::SeparatorText("Framerate");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_VSYNC), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("V-Sync", nullptr, &setup->V_SYNC);
    if (ImGui::IsItemEdited()) {
        Components::get()->Window()->ApplyVSync(setup->V_SYNC);
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_LIMIT_FRAMERATE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Limit frame rate", nullptr,  &setup->LIMIT_FRAMERATE);
    if (setup->LIMIT_FRAMERATE) {
        GUIFields::Section limit("Frame rate limit", kMenuLabelW, kMenuValueW);
        if (limit) {
            GUIFields::Int("Max FPS", &setup->FRAMERATE, 1.0f, GUIType::Levels::DRAG_FRAMERATE_MIN, GUIType::Levels::DRAG_FRAMERATE_MAX);
        }
    }
    ImGui::SeparatorText("Render modes");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::RENDER_PIXELS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Vertex", nullptr, &setup->TRIANGLE_MODE_PIXELS);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::RENDER_WIRE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("WireFrame",nullptr,  &setup->TRIANGLE_MODE_WIREFRAME);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::RENDER_TEXTURE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Textures",nullptr, &setup->TRIANGLE_MODE_TEXTURIZED);

    ImGui::SeparatorText("Post-processing");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_DOF), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Enable Post-Processing Chain", "Ctrl+P", &Config::get()->ENABLE_POST_PROCESSING_CHAIN);

    ImGui::MenuItem("Enable Frustum Culling", nullptr, &Config::get()->ENABLE_FRUSTUM_CULLING);

    // LOD (animación y geometría) en su propio submenú: el menú de vídeo ya es largo
    if (ImGui::BeginMenu("LOD")) {
        Mesh3DAnimationDrawerGUI::DrawAnimationLODSettings(kMenuLabelW, kMenuValueW);
        Mesh3DGUI::DrawGeometryLODSettings(kMenuLabelW, kMenuValueW);
        Mesh3DGUI::DrawCrowdLODSettings(kMenuLabelW, kMenuValueW);
        ImGui::EndMenu();
    }

    {
        GUIFields::Section sorting("Sorting", kMenuLabelW, kMenuValueW);
        if (sorting) {
            GUIFields::Float("Sort objects interval", &Config::get()->SORT_OBJECTS_INTERVAL_MS, 5.0f, 0.0f, 1000.0f, "%.0f ms");
        }
    }

    {
        GUIFields::Section clear("Clear color", kMenuLabelW, kMenuValueW);
        if (clear) {
            auto win = Components::get()->Window();
            float col[4] = { win->getClearColorR(), win->getClearColorG(), win->getClearColorB(), win->getClearColorA() };
            GUIFields::Row("Color");
            if (ImGui::ColorEdit4("##v", col, ImGuiColorEditFlags_AlphaBar)) {
                win->setClearColor(col[0], col[1], col[2], col[3]);
            }
        }
    }

    ImGui::SeparatorText("Tools");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_TAKE_SCREENSHOT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Screenshot", nullptr, false)) {
        ComponentRender::MakeScreenShot();
    }
}

void GUIAddonMenu::MenuColliders()
{
    auto setup = Config::get();

    int minSubsteps = 0;
    int maxSubsteps = 10;
    int minFixedTime = 1;
    int maxFixedTime = 60;

    bool enabled = Components::get()->Collisions()->isEnabled();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::COLLIDERS_COLLISION_SYSTEM), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Enable Collisions System", nullptr, enabled)) {
        Components::get()->Collisions()->setEnabled(!enabled);
    }
    if (!Components::get()->Collisions()->isEnabled()) return;
    ImGui::Separator();

    ImGui::Image(FileSystemGUI::Icon(IconGUI::COLLIDERS_HANDLE_OBJECTS_COLLISIONS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Handle object collisions", nullptr, &setup->BULLET_CHECK_ALL_PAIRS);
    GUIFields::Section step("Step simulation setup", kMenuLabelW, kMenuValueW);
    if (!step) return;

    MenuFieldIcon(IconGUI::COLLIDERS_MAX_SUBSTEPS);
    GUIFields::Int("Max sub-steps", &setup->BULLET_MAX_SUBSTEPS, 1.0f, minSubsteps, maxSubsteps);
    MenuFieldIcon(IconGUI::COLLIDERS_FIXED_TIMESTEP);
    GUIFields::Int("Fixed time step (1/x)", &setup->BULLET_FIXED_TIME_STEPS, 1.0f, minFixedTime, maxFixedTime);

    MenuFieldIcon(IconGUI::COLLIDERS_GRAVITY);
    float vec3f[3];
    setup->gravity.toFloat(vec3f);
    if (GUIFields::Float3("Gravity", vec3f, 0.01f, -1000.0f, 1000.0f, "%.3f")) {
        setup->gravity.x = vec3f[0];
        setup->gravity.y = vec3f[1];
        setup->gravity.z = vec3f[2];
        Components::get()->Collisions()->setGravity(setup->gravity);
    }
}

void GUIAddonMenu::MenuIllumination()
{
    auto setup = Config::get();

    ImGui::Image(FileSystemGUI::Icon(IconGUI::ILLUMINATION_ENABLE_SYSTEM), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Enable Lights System", nullptr, &setup->ENABLE_LIGHTS);

    if (!setup->ENABLE_LIGHTS) return;

    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Enable Shadow Mapping", nullptr, &setup->ENABLE_SHADOW_MAPPING);
    if (setup->ENABLE_SHADOW_MAPPING) {
        GUIFields::Section shadows("Shadow Mapping setup", kMenuLabelW, kMenuValueW);
        if (shadows) {
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            GUIFields::Float("Shadows Intensity", &setup->SHADOW_MAPPING_INTENSITY, 0.1f, -5.0f, 5.0f, "%.3f");
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            GUIFields::Float("DepthMaps Near plane", &setup->SHADOW_MAPPING_DEPTH_NEAR_PLANE, 0.1f, 1.0f, 500.0f, "%.3f");
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            GUIFields::Float("DepthMaps Far plane", &setup->SHADOW_MAPPING_DEPTH_FAR_PLANE, 0.1f, 1.0f, 500.0f, "%.3f");
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            GUIFields::FloatFree("DepthMaps Frustum Size", &setup->SHADOW_MAPPING_FRUSTUM_SIZE, 0.1f);
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            GUIFields::Int("PCF Kernel Size", &setup->SHADOW_MAPPING_PCF_KERNEL_SIZE, 1.0f, 0, 5);

            static const int resOptions[] = { 512, 1024, 2048, 4096 };
            static const char* resLabels[] = { "512", "1024", "2048", "4096" };
            int currentRes = 0;
            for (int i = 0; i < 4; i++) {
                if (resOptions[i] == setup->SHADOW_MAP_RESOLUTION) { currentRes = i; break; }
            }
            MenuFieldIcon(IconGUI::ILLUMINATION_ENABLE_SHADOW_MAPPING);
            if (GUIFields::Combo("Shadow Map Resolution", &currentRes, resLabels, 4)) {
                setup->SHADOW_MAP_RESOLUTION = resOptions[currentRes];
                Components::get()->Render()->getShaders()->shaderShadowPass->ResetFramebuffers();
            }
        }
    }
    auto& dirLight = Components::get()->Render()->getShaders()->shaderOGLRender->getDirectionalLight();
    {
        GUIFields::Section sun("Sun light setup", kMenuLabelW, kMenuValueW);
        if (sun) {
            MenuFieldIcon(IconGUI::ILLUMINATION_SUN_DIRECTION);
            GUIFields::Float3("Sun direction", &dirLight.direction[0], 0.01f, -1.0f, 1.0f, "%.3f");

            // Tres selectores de color compactos en una fila: solo el swatch (sin etiqueta); el nombre sale en el tooltip
            MenuFieldIcon(IconGUI::ILLUMINATION_COLORS);
            GUIFields::Row("Amb / Spec / Diff");
            const ImGuiColorEditFlags colorFlags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoAlpha;
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, ImGui::GetStyle().ItemSpacing.y));

            ImVec4 colorAmbient = {dirLight.ambient.x, dirLight.ambient.y, dirLight.ambient.z, 1};
            if (ImGui::ColorEdit4("##sunAmbient", reinterpret_cast<float *>(&colorAmbient), colorFlags)) {
                dirLight.ambient = {colorAmbient.x, colorAmbient.y, colorAmbient.z};
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ambient");

            ImGui::SameLine();
            ImVec4 colorSpecular = {dirLight.specular.x, dirLight.specular.y, dirLight.specular.z, 1};
            if (ImGui::ColorEdit4("##sunSpecular", reinterpret_cast<float *>(&colorSpecular), colorFlags)) {
                dirLight.specular = {colorSpecular.x, colorSpecular.y, colorSpecular.z};
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Specular");

            ImGui::SameLine();
            ImVec4 colorDiffuse = {dirLight.diffuse.x, dirLight.diffuse.y, dirLight.diffuse.z, 1};
            if (ImGui::ColorEdit4("##sunDiffuse", reinterpret_cast<float *>(&colorDiffuse), colorFlags)) {
                dirLight.diffuse = {colorDiffuse.x, colorDiffuse.y, colorDiffuse.z};
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Diffuse");

            ImGui::PopStyleVar();
        }
    }
    if (setup->ENABLE_SHADOW_MAPPING) {
        ImGui::Separator();
        ImGui::Image(FileSystemGUI::Icon(IconGUI::ILLUMINATION_ENABLE_SUN_SHADOWS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Enable Sun shadows", nullptr, &setup->SHADOW_MAPPING_ENABLE_DIRECTIONAL_LIGHT);
    }

    ImGui::SeparatorText("Scene lights file (FBX)");
    ImGui::Text("Current: %s", SceneLoader::currentLightsFile.empty() ? "(none)" : SceneLoader::currentLightsFile.c_str());

    ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_POINT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::BeginMenu("Assign from file...")) {
        // MODELS_FOLDER (no LIGHTS_FOLDER) a propósito: los FBX de interiores llevan malla+luces
        // en el MISMO fichero (assets/models/RTS/INTERIORS/<nombre>/), no una copia separada en
        // assets/models/lights/ -- DrawItemsToLoad ya baja por subcarpetas, así que desde aquí se
        // llega a cualquier FBX bajo assets/models/ sin duplicar ficheros.
        DrawItemsToLoad(setup->MODELS_FOLDER, Config::get()->MESH3D_EXT, IconObject::LIGHT_POINT, [](const std::string& path) {
            SceneLoader::ReimportLightsFile(path);
        });
        ImGui::EndMenu();
    }

    if (!SceneLoader::currentLightsFile.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Reimport")) SceneLoader::ReimportLightsFile(SceneLoader::currentLightsFile);
        ImGui::SameLine();
        if (ImGui::Button("Clear association")) SceneLoader::ReimportLightsFile("");
    }
}

void GUIAddonMenu::MenuCamera()
{
    auto setup = Config::get();
    auto camera = Components::get()->Camera()->getCamera();

    {
    GUIFields::Section cameraSection("Camera setup", kMenuLabelW, kMenuValueW + 40.0f);
    if (cameraSection) {
    MenuFieldIcon(IconGUI::CAMERA_FOV);
    GUIFields::Float("FOV", &setup->HORIZONTAL_FOV, 1.0f, static_cast<float>(GUIType::Levels::DRAG_FOV_MIN), static_cast<float>(GUIType::Levels::DRAG_FOV_MAX), "%f");
    GUIFields::Float("Frustum Far Plane Distance", &setup->FRUSTUM_FARPLANE_DISTANCE, 50.0f, GUIType::Levels::DRAG_FAR_PLANE_MIN, GUIType::Levels::DRAG_FAR_PLANE_MAX, "%.0f");
    // position
    float vec3f[3];
    camera->getPosition().toFloat(vec3f);
    if (MenuVec3Row("Position", IconGUI::CAMERA_POSITION, "reset_camera_position", "Reset position", vec3f, 0.1f, -10000.0f, 10000.0f, [&] {
        camera->setPosition(Vertex3D(0, 0, 0));
    })) {
        camera->positionPointer().x = vec3f[0];
        camera->positionPointer().y = vec3f[1];
        camera->positionPointer().z = vec3f[2];
    }

    float oldPitch = camera->getRotation().getPitchDegree();
    float oldYaw = camera->getRotation().getYawDegree();
    float oldRoll = camera->getRotation().getRollDegree();
    float pitch = oldPitch;
    float yaw = oldYaw;
    float roll = oldRoll;

    vec3f[0] = pitch;
    vec3f[1] = yaw;
    vec3f[2] = roll;
    if (MenuVec3Row("Rotation", IconGUI::CAMERA_ROTATION, "reset_camera_rotation", "Reset rotation", vec3f, 0.01f, -999999.0f, 999999.0f, [&] {
        camera->setRotationFromEulerAngles(0, 0, 0);
    })) {
        const float factor = 0.0025f;
        pitch = vec3f[0];
        yaw = vec3f[1];
        roll = vec3f[2];
        if (abs(pitch - oldPitch) > 0) {
            auto partialRotX = M3::arbitraryAxis(camera->getRotation().X(), ToolsMaths::RadiansToDegrees(pitch - oldPitch) * factor);
            camera->setRotation(camera->getRotation() * partialRotX);
            M3::normalize(camera->rotationPointer());
        }

        if (abs(yaw - oldYaw) > 0) {
            auto partialRotY = M3::arbitraryAxis(camera->getRotation().Y(), ToolsMaths::RadiansToDegrees(yaw - oldYaw) * factor);
            camera->setRotation(camera->getRotation() * partialRotY);
            M3::normalize(camera->rotationPointer());
        }

        if (abs(roll - oldRoll) > 0) {
            auto partialRotZ = M3::arbitraryAxis(camera->getRotation().Z(), ToolsMaths::RadiansToDegrees(roll - oldRoll) * factor);
            camera->setRotation(camera->getRotation() * partialRotZ);
            M3::normalize(camera->rotationPointer());
        }
    }
    }   // if (cameraSection)
    }   // Camera setup
    {
        GUIFields::Section keyboard("Keyboard controls setup", kMenuLabelW, kMenuValueW + 40.0f);
        if (keyboard) {
            MenuFieldIcon(IconGUI::CAMERA_CURSOR_SPEED_WALKING);
            GUIFields::Float("Cursors speed walking", &Config::get()->WALKING_SPEED, 0.01f, 0.0f, 500.0f, "%.3f");
            MenuFieldIcon(IconGUI::CAMERA_CURSOR_SPEED_STRAFE);
            GUIFields::Float("Cursors speed strafe", &Config::get()->STRAFE_SPEED, 0.01f, 0.0f, 500.0f, "%.3f");
            MenuFieldIcon(IconGUI::CAMERA_CURSOR_SPEED_WALKING);
            GUIFields::Float("Cursors speed vertical (Shift)", &Config::get()->VERTICAL_SPEED, 0.01f, 0.0f, 500.0f, "%.3f",
                             "Shift + up/down. Saved in the project");
        }
    }
    ImGui::SeparatorText("Camera GUI features");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::CAMERA_CLICK_OBJECTS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Enable click objects", nullptr, &setup->MOUSE_CLICK_SELECT_OBJECT3D);

    ImGui::Image(FileSystemGUI::Icon(IconGUI::TOOLBAR_DRAG_SELECT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    {
        auto &selection = Components::get()->Render()->getSelectionManager();
        bool dragSelect = selection.isRectSelectEnabled();
        if (ImGui::MenuItem("Enable drag selection (box)", nullptr, &dragSelect)) {
            selection.setRectSelectEnabled(dragSelect);
        }
    }

    {
        {
            GUIFields::Section mouse("Mouse", kMenuLabelW, kMenuValueW + 40.0f);
            if (mouse) {
                MenuFieldIcon(IconGUI::CAMERA_MOUSE_LOOK);
                GUIFields::Float("Sensibility", &Config::get()->MOUSE_SENSITIVITY, 0.001f, 0.0f, 1.0f, "%.3f");
                MenuFieldIcon(IconGUI::CAMERA_MOUSE_LOOK);
                GUIFields::Float("Vertical ratio (look)", &Config::get()->MOUSE_PITCH_RATIO, 0.01f, 0.05f, 3.0f, "%.2f",
                                 "Vertical (pitch) sensibility relative to the horizontal one. 1.0 = same");
                MenuFieldIcon(IconGUI::CAMERA_MOUSE_LOOK);
                GUIFields::Float("Vertical ratio (pan)", &Config::get()->MOUSE_PAN_VERTICAL_RATIO, 0.01f, 0.05f, 3.0f, "%.2f",
                                 "Vertical pan (Shift + middle button) relative to the horizontal one. 1.0 = same");
                MenuFieldIcon(IconGUI::CAMERA_MOUSE_LOOK);
                GUIFields::Float("Pan sensibility (Shift)", &Config::get()->MOUSE_PAN_SENSITIVITY, 0.01f, 0.05f, 5.0f, "%.2f",
                                 "Shift + middle button. 1.0 = the scene follows the cursor pixel by pixel (like Blender)");
            }
        }
        ImGui::Image(FileSystemGUI::Icon(IconGUI::CAMERA_MOUSE_LOOK), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Zoom towards cursor (wheel)", nullptr, &Config::get()->ZOOM_TO_CURSOR);
    }

    {
        GUIFields::Section snap("Snap camera to selected object", kMenuLabelW, kMenuValueW + 40.0f);
        if (snap) {
            GUIFields::Float("Radius", &GUIAddonMenu::snapRadius, 0.5f, 0.1f, 10000.0f, "%.1f");
        }
    }

    auto *selected = Components::get()->Render()->getSelectedObject();
    bool hasSelected = selected != nullptr;

    if (!hasSelected) ImGui::BeginDisabled();

    if (ImGui::Button("Front [Ins]")) {
        auto pos = selected->getPosition();
        camera->setPosition(Vertex3D(pos.x, pos.y, pos.z + GUIAddonMenu::snapRadius));
        camera->setRotationFromEulerAngles(0.f, 0.f, 0.f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Top [Inicio]")) {
        auto pos = selected->getPosition();
        camera->setPosition(Vertex3D(pos.x, pos.y + GUIAddonMenu::snapRadius, pos.z));
        camera->setRotationFromEulerAngles(89.f, 0.f, 0.f);
    }
    ImGui::SameLine();
    if (ImGui::Button("Side [Re Pag]")) {
        auto pos = selected->getPosition();
        camera->setPosition(Vertex3D(pos.x + GUIAddonMenu::snapRadius, pos.y, pos.z));
        camera->setRotationFromEulerAngles(0.f, -90.f, 0.f);
    }

    if (!hasSelected) {
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("(no object selected)");
    }
}

void GUIAddonMenu::MenuSound()
{
    auto setup = Config::get();

    const float range_sensibility_volume = 1;
    ImGui::Image(FileSystemGUI::Icon(IconGUI::SOUND_ENABLE_SYSTEM), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Global Sound System", nullptr, &setup->ENABLE_SOUND)) {
        if (!setup->ENABLE_SOUND) {
            Components::get()->Sound()->setSoundsVolume(0);
            Components::get()->Sound()->setMusicVolume(0);
        } else {
            Components::get()->Sound()->setSoundsVolume(static_cast<int>(setup->SOUND_VOLUME_FX));
            Components::get()->Sound()->setMusicVolume(static_cast<int>(setup->SOUND_VOLUME_MUSIC));
        }
    }
    ImGui::Separator();

    GUIFields::Section volume("Volume", kMenuLabelW, kMenuValueW);
    if (!volume) return;

    MenuFieldIcon(IconGUI::SOUND_MUSIC_VOLUME);
    if (GUIFields::Float("Music volume", &setup->SOUND_VOLUME_MUSIC, range_sensibility_volume, GUIType::Levels::DRAG_VOLUME_MIN, GUIType::Levels::DRAG_VOLUME_MAX, "%f")) {
        Components::get()->Sound()->setMusicVolume(static_cast<int>(setup->SOUND_VOLUME_MUSIC));
    }

    MenuFieldIcon(IconGUI::SOUND_GLOBAL_CHANNEL_VOLUME);
    if (GUIFields::Float("Global Channel volume", &setup->SOUND_VOLUME_FX, range_sensibility_volume, GUIType::Levels::DRAG_VOLUME_MIN, GUIType::Levels::DRAG_VOLUME_MAX, "%f")) {
        Components::get()->Sound()->setSoundsVolume(static_cast<int>(setup->SOUND_VOLUME_FX));
    }
}

void GUIAddonMenu::MenuLogging()
{
    auto setup = Config::get();

    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_OUTPUT_CONSOLE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Output to Console", nullptr, &setup->ENABLE_LOGGING_CONSOLE);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_OUTPUT_STD), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Output to STD", nullptr, &setup->ENABLE_LOGGING_STD);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_OUTPUT_STD), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Verbose (per-object)", nullptr, &setup->ENABLE_LOGGING_VERBOSE);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_OUTPUT_STD), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Observer AI", nullptr, &setup->OBSERVER_AI_ENABLED);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_OUTPUT_STD), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    bool profilerOn = Profiler::isMeasuring();
    if (ImGui::MenuItem("Profiler measurements", nullptr, &profilerOn)) {
        Profiler::setMeasuring(profilerOn);
        if (!profilerOn) {   // sin medidas base tampoco tiene sentido el detalle por script ni los tiempos de GPU
            Profiler::get()->setScriptDetailEnabled(false);
            Profiler::get()->setGpuTimingEnabled(false);
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off = no time measurements (frame, components, loop sections, scripts, GPU). Same as --no-profiler.");
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LOGGING_COLLIDER), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Log collider collisions", nullptr, &setup->LOG_COLLISION_OBJECTS);
}

void GUIAddonMenu::MenuLayout()
{
    auto setup = Config::get();

    ImGui::SeparatorText("Layout modes");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_LAYOUT_DEFAULT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Default", "F6")) {
        auto window = Components::get()->Window();
        if (window->getImGuiConfig() == Config::ImGUIConfigs::DEFAULT) {
            window->forceReloadLayout();   // already in Default: setImGuiConfig would be a no-op, windows would stay floating
        } else {
            window->setImGuiConfig(Config::ImGUIConfigs::DEFAULT);
        }
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_LAYOUT_DEVS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Coding", "F7")) {
        Components::get()->Window()->setImGuiConfig(Config::ImGUIConfigs::CODING);
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_LAYOUT_DESIGNERS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Design", "F8")) {
        Components::get()->Window()->setImGuiConfig(Config::ImGUIConfigs::DESIGN);
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_RESET_CURRENT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Reset to default")) {
        // reloads the layout .ini (ImGui re-applies the saved DockId of every window) and then resets which windows are open
        Components::get()->Window()->forceReloadLayout();
    }
    ImGui::Separator();
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_SAVE_LAYOUT), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Save current layout")) {
        Components::get()->Window()->SaveImGuiCurrentLayout();
    }
}

void GUIAddonMenu::MenuWindow(GUIManager *gui)
{
    auto setup = Config::get();

    ImGui::Image(FileSystemGUI::Icon(IconGUI::WINDOW_FULLSCREEN), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("FullScreen (ALT+ENTER)", nullptr, &setup->FULLSCREEN);
    if (ImGui::IsItemEdited()) {
        Components::get()->Window()->ToggleFullScreen();
    }

    // render Size
    ImGui::Image(FileSystemGUI::Icon(IconGUI::WIN_RESOLUTION), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Render size")) {
        for (const auto& res : RENDER_RESOLUTIONS) {
            if (ImGui::MenuItem(res.label)) {
                Components::get()->Window()->setRendererSize(res.width, res.height);
            }
        }
        ImGui::EndMenu();
    }

    ImGui::SeparatorText("Windows/Widgets");
    for (auto &w : gui->windows) {
        if (w.isInternal) continue;
        ImGui::Image(FileSystemGUI::Icon(w.icon), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem(w.label.c_str(), !w.shortCut.empty() ? w.shortCut.c_str() : nullptr, &w.isOpen);
    }
}

void GUIAddonMenu::AboutMeModal()
{
    // Own copy of the splash, created each time the window opens: the GUI's one is created at startup and, after loading
    // some projects (the tutorials one), its texture came out black in this window
    static Image *aboutImage = nullptr;

    if (Config::get()->SHOW_ABOUT_ME_MODAL) {
        ImGui::OpenPopup("About Brakeza3D");
        Config::get()->SHOW_ABOUT_ME_MODAL = false;
        // never delete it while its load job is still pending (the job holds the pointer)
        if (aboutImage == nullptr || aboutImage->isLoaded()) {
            delete aboutImage;
            aboutImage = new Image(Config::get()->IMAGES_FOLDER + Config::get()->SPLASH_FILENAME);
        }
    }

    if (ImGui::BeginPopupModal("About Brakeza3D", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        auto setup = Config::get();
        auto splashImage = aboutImage;

        // Show splash image (it loads asynchronously: a few frames after opening)
        if (splashImage != nullptr && splashImage->isLoaded()) {
            float maxWidth = 400.0f;
            float scale = maxWidth / (float)splashImage->width();
            ImVec2 imageSize((float)splashImage->width() * scale, (float)splashImage->height() * scale);
            ImGui::Image(splashImage->getOGLImTexture(), imageSize);
            ImGui::Spacing();
        }

        ImGui::Text("Welcome to Brakeza3D!");
        ImGui::Separator();
        ImGui::Text("%s", setup->ENGINE_VERSION.c_str());
        ImGui::Text("%s", setup->ABOUT_ME.c_str());
        ImGui::Separator();
        Drawable::WarningMessage("This project has been made possible thanks to the");
        Drawable::WarningMessage("emotional support, coffee, and patient wife... DreA");
        ImGui::Separator();
        Drawable::ImGuiLink(setup->ENGINE_WEBSITE.c_str(), setup->ENGINE_WEBSITE.c_str());
        Drawable::ImGuiLink(setup->URL_ASSETS_HUB_URL.c_str(), setup->URL_ASSETS_HUB_URL.c_str());
        Drawable::ImGuiLink("GitHub", setup->ENGINE_SOURCE_WEBSITE.c_str());
        GUIHelpers::PopupSeparator();
        GUI::ImageButtonNormal(IconGUI::CANCEL, "Close", [&] {
            ImGui::CloseCurrentPopup();
            Config::get()->SHOW_ABOUT_ME_MODAL = false;
        });
        ImGui::EndPopup();
    }
}

void GUIAddonMenu::DrawItemsToLoad(
    std::string& folder,
    std::string& ext,
    GUIType::Sheet icon,
    const std::function<void(const std::string&)>& cb)
{
    auto files = Tools::getFolderFiles(folder, ext);
    auto folders = Tools::getFolderFolders(folder);

    // Procesar subcarpetas
    for (const auto& folderName : folders) {
        auto fullPath = folder + "/" + folderName;
        ImGui::Image(FileSystemGUI::Icon(IconGUI::FOLDER), GUIType::Sizes::ICON_SIZE_MENUS);
        ImGui::SameLine();
        if (ImGui::BeginMenu(folderName.c_str())) {
            DrawItemsToLoad(fullPath, ext, icon, cb);
            ImGui::EndMenu();
        }
    }

    // Procesar archivos
    for (const auto& file : files) {
        auto fullPath = folder + "/" + file;
        ImGui::Image(FileSystemGUI::Icon(icon), GUIType::Sizes::ICON_SIZE_MENUS);
        ImGui::SameLine();
        if (ImGui::MenuItem(file.c_str())) {
            cb(fullPath);
        }
    }
}

void GUIAddonMenu::MenuInterface()
{
    auto setup = Config::get();

    ImGui::SeparatorText("Editor UI");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_ENABLE_GUI), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Enable/Disable GUI (F5)", nullptr, &setup->ENABLE_IMGUI);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_ENABLE_TOOLBAR), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Show Toolbar", nullptr, &setup->ENABLE_IMGUI_TOOLBAR);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::LAYOUTS_ENABLE_STATUSBAR), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Show StatusBar", nullptr, &setup->ENABLE_IMGUI_STATUSBAR);

    ImGui::SeparatorText("Scene Helpers");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_SHADER_GRID), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw Grid", nullptr, &setup->ENABLE_GRID_BACKGROUND);
    if (setup->ENABLE_GRID_BACKGROUND) {
        auto shaderGrid = Components::get()->Render()->getShaders()->shaderOGLGrid;
        {
            GUIFields::Section grid("Grid", kMenuLabelW, kMenuValueW);
            if (grid) {
                GUIFields::Float("Size grid", &shaderGrid->gridSize, 0.1f, 0.0f, 100.0f, "%f");
                GUIFields::Float("Alpha grid", &shaderGrid->opacity, 0.01f, 0.0f, 1.0f, "%f");
                auto p = shaderGrid->color;
                float rgb[3] = {p.r, p.g, p.b};
                if (GUIFields::Color3("Grid Color", rgb)) {
                    shaderGrid->color = {rgb[0], rgb[1], rgb[2]};
                }
                GUIFields::Float("Fade start", &shaderGrid->fadeStart, 1.0f, 0.0f, 500.0f, "%.0f");
                GUIFields::Float("Fade end",   &shaderGrid->fadeEnd,   1.0f, 0.0f, 500.0f, "%.0f");
            }
        }
        ImGui::Separator();
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_OBJECT_AXIS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw axis objects", nullptr, &setup->RENDER_OBJECTS_AXIS);
    if (setup->RENDER_OBJECTS_AXIS) {
        GUIFields::Section axis("Axis", kMenuLabelW, kMenuValueW);
        if (axis) {
            GUIFields::Float("Size Axis", &setup->OBJECT_AXIS_SIZE, 0.01f, 0.0f, 1.0f, "%f");
        }
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_FPS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Show FPS", nullptr, &setup->DRAW_FPS_RENDER);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_PICKING_COLORS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Picking colors", nullptr, &setup->TRIANGLE_MODE_PICKING_COLORS);

    ImGui::SeparatorText("Mesh Debug");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_AABB), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw Mesh3D AABB", nullptr, &setup->DRAW_MESH3D_AABB);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_OCTREE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw Mesh3D Octree", nullptr, &setup->DRAW_MESH3D_OCTREE);
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_GRID), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw Mesh3D Grid", nullptr, &setup->DRAW_MESH3D_GRID);
    if (setup->DRAW_MESH3D_GRID) {
        ImGui::Separator();
        ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_GRID), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Draw Test Passed Cells", nullptr, &setup->DRAW_MESH3D_TEST_PASSED);
        ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_GRID), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Draw Not Test Passed Cells", nullptr, &setup->DRAW_MESH3D_TEST_NOT_PASSED);
        ImGui::Separator();
        ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_GRID), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Draw A* Travel", nullptr, &setup->DRAW_MESH3D_GRID_ASTAR);
    }
    ImGui::Image(FileSystemGUI::Icon(IconGUI::VIDEO_SHOW_BONES), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Draw Animation Bones", nullptr, &setup->DRAW_ANIMATION_BONES);

    ImGui::SeparatorText("Physics Debug");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::COLLIDERS_DEBUG_MODE), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    if (ImGui::MenuItem("Draw Physics Colliders", nullptr, &setup->BULLET_DEBUG_MODE)) {
        Components::get()->Collisions()->setEnableDebugMode(setup->BULLET_DEBUG_MODE);
    }

    ImGui::SeparatorText("Shading Debug");
    ImGui::Image(FileSystemGUI::Icon(IconGUI::ILLUMINATION_SHADOW_MAPPING_DEBUG), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
    ImGui::MenuItem("Shadow Mapping debug mode", nullptr, &setup->SHADOW_MAPPING_DEBUG);
    if (setup->ENABLE_LIGHTS && setup->TRIANGLE_MODE_TEXTURIZED) {
        ImGui::Image(FileSystemGUI::Icon(IconGUI::WIN_DEPTH_LIGHTS_MAPS), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Show Depth Map", nullptr, &setup->ENABLE_TRIANGLE_MODE_DEPTHMAP);
    }
    if (setup->ENABLE_TRIANGLE_MODE_DEPTHMAP) {
        auto s = Components::get()->Render()->getShaderOGLDepthMap();
        {
            GUIFields::Section depth("Depth map", kMenuLabelW, kMenuValueW);
            if (depth) {
                MenuFieldIcon(IconGUI::WIN_DEPTH_LIGHTS_MAPS);
                GUIFields::Float("Intensity DepthMap", &s->intensity, 0.01f, 0.0f, 10.0f, "%.3f");
                MenuFieldIcon(IconGUI::WIN_DEPTH_LIGHTS_MAPS);
                GUIFields::Float("Far Plane", &s->farPlane, 0.01f, 0.0f, 100.0f, "%.3f");
                MenuFieldIcon(IconGUI::WIN_DEPTH_LIGHTS_MAPS);
                GUIFields::Float("Near Plane", &s->nearPlane, 0.01f, 0.0f, 100.0f, "%.3f");
            }
        }
        ImGui::Separator();
    }

    ImGui::SeparatorText("Avatars");
    ImGui::MenuItem("Show Avatars", nullptr, &setup->SHOW_AVATARS);
    if (setup->SHOW_AVATARS && ImGui::BeginMenu("Avatar Types...")) {
        ImGui::Image(FileSystemGUI::Icon(IconObject::OBJECT_3D),              GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Object3D",             nullptr, &setup->SHOW_AVATAR_OBJECT3D);
        ImGui::Image(FileSystemGUI::Icon(IconObject::MESH_3D),                GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Mesh3D",               nullptr, &setup->SHOW_AVATAR_MESH3D);
        ImGui::Image(FileSystemGUI::Icon(IconObject::MESH_3D_ANIMATION),      GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Mesh3D Animation",     nullptr, &setup->SHOW_AVATAR_MESH3D_ANIMATION);
        ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_POINT),            GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Light Point",          nullptr, &setup->SHOW_AVATAR_LIGHT_POINT);
        ImGui::Image(FileSystemGUI::Icon(IconObject::LIGHT_SPOT),             GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Light Spot",           nullptr, &setup->SHOW_AVATAR_LIGHT_SPOT);
        ImGui::Image(FileSystemGUI::Icon(IconObject::PARTICLE_EMITTER),       GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Particle Emitter",     nullptr, &setup->SHOW_AVATAR_PARTICLE_EMITTER);
        ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D),               GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Image3D",              nullptr, &setup->SHOW_AVATAR_IMAGE3D);
        ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D_ANIMATION),     GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Image3D Animation",    nullptr, &setup->SHOW_AVATAR_IMAGE3D_ANIMATION);
        ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_3D_ANIMATION_360), GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Image3D Anim 360",     nullptr, &setup->SHOW_AVATAR_IMAGE3D_ANIMATION360);
        ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_2D),               GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Image2D",              nullptr, &setup->SHOW_AVATAR_IMAGE2D);
        ImGui::Image(FileSystemGUI::Icon(IconObject::IMAGE_2D_ANIMATION),     GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Image2D Animation",    nullptr, &setup->SHOW_AVATAR_IMAGE2D_ANIMATION);
        ImGui::Image(FileSystemGUI::Icon(IconObject::SWARM),                  GUIType::Sizes::ICON_SIZE_MENUS); ImGui::SameLine();
        ImGui::MenuItem("Swarm",                nullptr, &setup->SHOW_AVATAR_SWARM);
        ImGui::EndMenu();
    }
}

void GUIAddonMenu::DrawFileMenuTree(
    std::string& folder,
    std::string& ext,
    GUIType::Sheet fileIcon,
    const std::vector<FileMenuAction>& actions)
{
    auto files   = Tools::getFolderFiles(folder, ext);
    auto folders = Tools::getFolderFolders(folder);

    for (const auto& folderName : folders) {
        auto fullPath = folder + "/" + folderName;
        ImGui::Image(FileSystemGUI::Icon(IconGUI::FOLDER), GUIType::Sizes::ICON_SIZE_MENUS);
        ImGui::SameLine();
        if (ImGui::BeginMenu(folderName.c_str())) {
            DrawFileMenuTree(fullPath, ext, fileIcon, actions);
            ImGui::EndMenu();
        }
    }

    for (const auto& file : files) {
        auto fullPath = folder + "/" + file;
        ImGui::Image(FileSystemGUI::Icon(fileIcon), GUIType::Sizes::ICON_SIZE_MENUS);
        ImGui::SameLine();
        if (actions.size() == 1) {
            if (ImGui::MenuItem(file.c_str())) {
                actions[0].callback(fullPath);
            }
        } else {
            if (ImGui::BeginMenu(file.c_str())) {
                for (const auto& action : actions) {
                    ImGui::Image(FileSystemGUI::Icon(action.icon), GUIType::Sizes::ICON_SIZE_MENUS);
                    ImGui::SameLine();
                    if (ImGui::MenuItem(action.label)) {
                        action.callback(fullPath);
                    }
                }
                ImGui::EndMenu();
            }
        }
    }

    if (files.empty() && folders.empty()) {
        ImGui::TextDisabled("(empty)");
    }
}

void GUIAddonMenu::MenuFile(GUIManager *gui)
{
    auto setup = Config::get();

    // Projects
    ImGui::Image(FileSystemGUI::Icon(IconGUI::PROJECT_FILE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Projects")) {
        DrawFileMenuTree(
            setup->PROJECTS_FOLDER,
            setup->PROJECTS_EXT,
            IconGUI::PROJECT_FILE,
            {
                { IconGUI::PROJECT_INFO, "Project info",   [](const std::string& p) { Brakeza::get()->GUI()->getProjectChecker().LoadProjectInfoDialog(p); } },
                { IconGUI::PROJECT_OPEN, "Open project",   [](const std::string& p) { ProjectLoader::LoadProject(p); } },
            }
        );
        ImGui::EndMenu();
    }

    // Scenes
    ImGui::Image(FileSystemGUI::Icon(IconGUI::SCENE_FILE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Scenes")) {
        DrawFileMenuTree(
            setup->SCENES_FOLDER,
            setup->SCENES_EXT,
            IconGUI::SCENE_FILE,
            {
                { IconGUI::SCENE_INFO, "Scene info",   [](const std::string& p) { Brakeza::get()->GUI()->getSceneChecker().LoadSceneInfoDialog(p); } },
                { IconGUI::SCENE_LOAD, "Load scene",   [](const std::string& p) { SceneLoader::ClearWorld(); SceneLoader::LoadScene(p); } },
            }
        );
        ImGui::EndMenu();
    }

    // Scripts
    ImGui::Image(FileSystemGUI::Icon(IconGUI::SCRIPT_FILE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Scripts")) {
        DrawFileMenuTree(
            setup->SCRIPTS_FOLDER,
            setup->SCRIPTS_EXT,
            IconGUI::SCRIPT_FILE,
            {
                { IconGUI::SCRIPT_LOAD, "Attach to scene", [](const std::string& p) {
                    auto meta = ScriptLuaGUI::ExtractScriptMetainfo(p);
                    auto* script = new ScriptLUA(meta.name, meta.codeFile, meta.typesFile);
                    if (script->getType() != SCRIPT_GLOBAL) {
                        LOG_ERROR("[Scene] Error: Cannot attach Object script to Scene. Only Global scripts are allowed.");
                        delete script;
                        return;
                    }
                    Components::get()->Scripting()->AddSceneLUAScript(script);
                    FileSystemGUI::autoExpandScene = true;
                }},
                { IconGUI::SCRIPT_EDIT, "Edit script",     [](const std::string& p) { ScriptLuaGUI::LoadScriptDialog(p); } },
            }
        );
        ImGui::EndMenu();
    }

    // Shaders
    ImGui::Image(FileSystemGUI::Icon(IconGUI::SHADER_FILE), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("Shaders")) {
        DrawFileMenuTree(
            setup->CUSTOM_SHADERS_FOLDER,
            setup->SHADERS_EXT,
            IconGUI::SHADER_FILE,
            {
                { IconGUI::SHADER_LOAD, "Attach to scene", [](const std::string& p) {
                    Components::get()->Render()->LoadShaderIntoScene(p);
                    FileSystemGUI::autoExpandScene = true;
                }},
                { IconGUI::SHADER_EDIT, "Edit shader",     [](const std::string& p) { ShadersGUI::LoadDialogShader(p); } },
            }
        );
        ImGui::EndMenu();
    }

    // UI Widgets
    ImGui::Image(FileSystemGUI::Icon(IconGUI::WIN_UI_MANAGER), GUIType::Sizes::ICON_SIZE_MENUS);
    ImGui::SameLine();
    if (ImGui::BeginMenu("UI Widgets")) {
        std::string widgetFolder = setup->UI_WIDGETS_FOLDER;
        std::string widgetExt   = "json";
        DrawFileMenuTree(
            widgetFolder,
            widgetExt,
            IconGUI::WIN_UI_MANAGER,
            {
                { IconGUI::SHADER_EDIT, "Edit widget", [](const std::string& p) {
                    std::string widgetName = Tools::getFilenameWithoutExtension(p);
                    auto* render = Components::get()->Render();
                    auto* ui     = render->getUIManager();
                    if (ui && !ui->getWidgets().count(widgetName))
                        ui->loadWidgetFromFile(p);
                    Brakeza::get()->GUI()->getWindowStatus(GUIType::UI_MANAGER)->isOpen = true;
                    UIManagerGUI::setSelectedWidget(widgetName);
                }},
            }
        );
        ImGui::EndMenu();
    }
}

void GUIAddonMenu::MenuResourcesHub()
{
        auto hub = Brakeza::get()->GUI()->getResourcesHub();

        if (!hub->isAuthenticated()) {
            ImGui::Image(FileSystemGUI::Icon(IconGUI::SESSION_OPEN), GUIType::Sizes::ICON_SIZE_MENUS);
            ImGui::SameLine();
            if (ImGui::MenuItem("Login")) {
                hub->showLogin();
            }
        } else {
            ImGui::Image(FileSystemGUI::Icon(IconGUI::MNU_RESOURCESHUB), GUIType::Sizes::ICON_SIZE_MENUS);
            ImGui::SameLine();
            if (ImGui::MenuItem("Browse Assets")) {
                hub->showBrowser();
            }
            ImGui::Image(FileSystemGUI::Icon(IconGUI::SESSION_CLOSE), GUIType::Sizes::ICON_SIZE_MENUS);
            ImGui::SameLine();
            if (ImGui::MenuItem("Logout")) {
                hub->performLogout();
            }
        }

        ImGui::Separator();
        ImGui::Image(FileSystemGUI::Icon(IconGUI::HUB_URL_LINK), GUIType::Sizes::ICON_SIZE_MENUS);
        ImGui::SameLine();
        Drawable::ImGuiLink("Assets Online Hub", Config::get()->URL_ASSETS_HUB_URL.c_str());

}