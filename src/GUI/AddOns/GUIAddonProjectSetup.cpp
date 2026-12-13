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

#include <algorithm>
#include <cctype>
#include <filesystem>
#include "../include/Brakeza.h"
#include "../../../include/Misc/AssetPaths.h"
#include "../../../include/Misc/Tools.h"
#include "../../../include/Loaders/SceneLoader.h"
#include "../../../include/GUI/Windows/UIManagerGUI.h"
#include "../../../include/Components/Components.h"
#include "../../../include/GUI/AddOns/GUIAddonProjectSetup.h"
#include "../../../include/Loaders/ProjectBuilder.h"
#include "../../../include/GUI/AddOns/CustomTreeNode.h"
#include "../../../include/GUI/Windows/FileSystemGUI.h"
#include "../../../include/GUI/Windows/ScriptLuaGUI.h"
#include "../../../include/GUI/Windows/ShadersGUI.h"
#include "../../../include/Render/Drawable.h"
#include "../../../include/GUI/Widgets/GUIHelpers.h"
#include "../../../include/GUI/Widgets/GUIFields.h"

// Static member definitions
bool GUIAddonProjectSetup::openPopupEditProject = false;
float GUIAddonProjectSetup::editGravity[3] = {0, 0, 0};
int GUIAddonProjectSetup::editResWidth = 0;
int GUIAddonProjectSetup::editResHeight = 0;
bool GUIAddonProjectSetup::editResLocked = false;
float GUIAddonProjectSetup::editVolumeFX = 0;
float GUIAddonProjectSetup::editVolumeMusic = 0;
bool GUIAddonProjectSetup::openPopupAdditiveScene = false;
bool GUIAddonProjectSetup::additiveLoadScripts = false;
bool GUIAddonProjectSetup::additiveLoadShaders = false;
bool GUIAddonProjectSetup::additiveLoadCamera = false;
bool GUIAddonProjectSetup::additiveLoadRenderSettings = false;
static std::string s_additiveScenePath;
bool GUIAddonProjectSetup::openPopupSpecialSave = false;
SceneLoader::SaveParts GUIAddonProjectSetup::specialSaveParts;
static std::string s_specialSavePath;
char GUIAddonProjectSetup::projectScriptsFilter[128] = "";
char GUIAddonProjectSetup::sceneScriptsFilter[128] = "";
char GUIAddonProjectSetup::sceneShadersFilter[128] = "";
char GUIAddonProjectSetup::projectAssetsFilter[128] = "";

void GUIAddonProjectSetup::DrawFilterBar(const char *id, char *buffer, size_t size)
{
    ImGui::PushID(id);
    float buttonWidth = GUIType::Sizes::ICON_SIZE_MENUS.x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputTextWithHint("##filter", "Search...", buffer, size);
    ImGui::SameLine();
    GUI::DrawButton("Clear search", IconGUI::OBJECTS_VIEWER_CLEAR_FILTER, GUIType::Sizes::ICON_SIZE_MENUS,
        false, [buffer] { buffer[0] = '\0'; }, buffer[0] == '\0');
    ImGui::PopID();
}

bool GUIAddonProjectSetup::MatchesFilter(const std::string &text, const char *filter)
{
    if (filter == nullptr || filter[0] == '\0') return true;
    auto lower = [](unsigned char c) { return (char) std::tolower(c); };
    std::string t(text), f(filter);
    std::transform(t.begin(), t.end(), t.begin(), lower);
    std::transform(f.begin(), f.end(), f.begin(), lower);
    return t.find(f) != std::string::npos;
}

void GUIAddonProjectSetup::DrawWinProjectSettings()
{
    auto windowStatus = Brakeza::get()->GUI()->getWindowStatus(GUIType::PROJECT_SETTINGS);
    if (!windowStatus->isOpen) return;

    auto scripting = Components::get()->Scripting();
    auto project = scripting->getCurrentProject();
    auto scene = scripting->getCurrentScene();

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 4.0f));

    // ============================================
    // NODO 1: PROJECT
    // ============================================
    {
        std::string projectLabel = project != nullptr
            ? "Project: " + project->getChecker().getStatus().name
            : "Project: Unknown";

        CustomImGui::CustomTreeNodeConfig projectConfig(projectLabel.c_str());

        projectConfig.leftIcon = FileSystemGUI::Icon(project != nullptr ? IconGUI::PROJECT_FILE : IconGUI::PROJECT_FILE_UNNAMED);
        projectConfig.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
        projectConfig.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
        projectConfig.defaultOpen = false;
        projectConfig.forceOpenPtr = &FileSystemGUI::autoExpandProject;

        // Color según estado
        if (project != nullptr) {
            projectConfig.selectedColor = ImVec4(0.26f, 0.59f, 0.98f, 0.31f);
            projectConfig.hoveredColor = ImVec4(0.26f, 0.59f, 0.98f, 0.20f);
        } else {
            projectConfig.selectedColor = ImVec4(0.3f, 0.3f, 0.3f, 0.2f);
            projectConfig.hoveredColor = ImVec4(0.3f, 0.3f, 0.3f, 0.1f);
        }

        // Botones de acción
        if (project != nullptr) {
            projectConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::PROJECT_INFO),
                "Project info",
                [&]() {
                    Brakeza::get()->GUI()->getProjectChecker().LoadProjectInfoDialog(project->getFilePath());
                }
            );
            projectConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCRIPT_EDIT),
                "Edit project",
                [project]() {
                    project->resetEditBuffers();
                    openPopupEditProject = true;
                }
            );
            projectConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::PROJECT_SAVE),
                "Save project",
                [&]() {
                    ProjectLoader::SaveProject(project->getFilePath());
                },
                "Save Project",
                "This will overwrite the saved project file. Are you sure?"
            );
            projectConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::PROJECT_CLOSE),
                "Close project",
                [&]() {
                    ProjectLoader::CloseCurrentProject();
                },
                "Close Project",
                "Any unsaved changes will be lost. Are you sure?"
            );
        } else {
            projectConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::CREATE_FILE),
                "New project",
                []() {
                    FileSystemGUI::type = GUIType::BROWSE_PROJECTS;
                    FileSystemGUI::openPopUpCreateProject = true;
                }
            );
        }

        bool isProjectOpen = CustomImGui::CustomTreeNode(projectConfig, nullptr);

        if (isProjectOpen) {
            ImGui::Spacing();
            if (project != nullptr) {
                DrawProjectSettingsNode();
                ImGui::Spacing();
                DrawProjectScriptsNode();
                ImGui::Spacing();
                DrawProjectScenesNode();
                ImGui::Spacing();
                DrawProjectAssetsNode();
            } else {
                Drawable::WarningMessage("No project loaded");
            }
            CustomImGui::CustomTreePop();
        }
        ImGui::Spacing();
    }

    ImGui::Separator();
    ImGui::Spacing();

    // ============================================
    // NODO 2: ESCENAS CARGADAS
    // ============================================
    auto &loadedScenes = scripting->getLoadedScenes();

    if (loadedScenes.empty()) {
        CustomImGui::CustomTreeNodeConfig sceneConfig("Scene: Unknown");
        sceneConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCENE_FILE_UNNAMED);
        sceneConfig.isLeaf = true;
        CustomImGui::CustomTreeNode(sceneConfig, nullptr);
    }

    for (int si = 0; si < (int)loadedScenes.size(); si++) {
        auto *loadedScene = loadedScenes[si];
        ImGui::PushID(si);

        std::string sceneLabel = Tools::removeSubstring(loadedScene->getFilePath(), Config::get()->ASSETS_FOLDER);
        if (!loadedScene->isActive()) sceneLabel += "  [inactive]";
        if (loadedScene->isHidden())  sceneLabel += "  [hidden]";

        CustomImGui::CustomTreeNodeConfig sceneConfig(sceneLabel.c_str());
        sceneConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCENE_FILE);
        sceneConfig.isLeaf = true;
        sceneConfig.defaultOpen = false;

        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_INFO),
            "Scene detail",
            [loadedScene]() {
                Brakeza::get()->GUI()->getSceneChecker().LoadSceneInfoDialog(loadedScene->getFilePath());
            }
        );
        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_SAVE),
            "Save scene",
            [loadedScene]() {
                SceneLoader::SaveScene(loadedScene->getFilePath());
            },
            "Save Scene",
            "This will overwrite the saved scene file. Are you sure?"
        );
        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_SAVE_OBJECTS),
            "Special save (choose which parts of the scene file to overwrite)",
            [loadedScene]() {
                s_specialSavePath = loadedScene->getFilePath();
                openPopupSpecialSave = true;
            }
        );
        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_LOAD),
            "Reload scene",
            [loadedScene]() {
                SceneLoader::ReloadScene(loadedScene->getName());
            }
        );

        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(loadedScene->isHidden() ? IconGUI::WIN_OBJECT_AUTOHIDE_OFF : IconGUI::WIN_OBJECT_AUTOHIDE_ON),
            loadedScene->isHidden() ? "Show scene" : "Hide scene",
            [loadedScene]() {
                loadedScene->setHidden(!loadedScene->isHidden());
            }
        );
        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_UNLOAD),
            "Unload scene",
            [loadedScene]() {
                SceneLoader::UnloadScene(loadedScene->getName());
            },
            "Unload Scene",
            "This will remove all objects belonging to this scene. Are you sure?"
        );

        bool isTemporary = !scripting->hasProjectScene(loadedScene->getFilePath());
        if (isTemporary && project != nullptr) {
            sceneConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCENE_ATTACH_PROJECT),
                "Attach scene to Project",
                [loadedScene]() {
                    Components::get()->Scripting()->AddProjectScene(loadedScene->getFilePath());
                }
            );
        }

        CustomImGui::CustomTreeNode(sceneConfig, nullptr);

        ImGui::PopID();
    }

    ImGui::Separator();
    ImGui::Spacing();

    DrawSceneScriptsNode();
    ImGui::Spacing();

    DrawSceneShadersNode();
    ImGui::Spacing();

    ImGui::PopStyleVar();

    // Draw edit popup if open
    DrawProjectEditPopup();
    DrawAdditiveScenePopup();
    DrawSpecialSavePopup();
}

// ============================================
// SUB-NODOS DE PROJECT
// ============================================

void GUIAddonProjectSetup::DrawProjectSettingsNode()
{
    auto scripting = Components::get()->Scripting();
    auto project = scripting->getCurrentProject();

    if (project == nullptr) return;

    CustomImGui::CustomTreeNodeConfig config("Project settings");
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::WIN_PROJECT_SETTINGS);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = false;

    bool isOpen = CustomImGui::CustomTreeNode(config, nullptr);

    if (isOpen) {
        ImGui::Spacing();
        DrawProjectSettings();
        CustomImGui::CustomTreePop();
    }
}

void GUIAddonProjectSetup::DrawProjectScriptsNode()
{
    static bool shouldOpen = false;

    auto scripting = Components::get()->Scripting();
    auto scripts = scripting->getProjectScripts();

    std::string label = "Project scripts";

    CustomImGui::CustomTreeNodeConfig config(label.c_str());
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::PROJECT_SETUP_GLOBAL_SCRIPTS);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = shouldOpen;
    config.showChildCount = true;
    config.childCount = (int) scripts.size();

    config.dragDrop = CustomImGui::TreeDragDropConfig(
        GUIType::DragDropTarget::SCRIPT_ITEM,
        [&](void* data) {
            LOG_MESSAGE("Dropping script (%s) in project space", (char*)data);
            auto meta = ScriptLuaGUI::ExtractScriptMetainfo(std::string((char*)data));
            auto script = new ScriptLUA(meta.name, meta.codeFile, meta.typesFile);
            if (script->getType() != SCRIPT_GLOBAL) {
                LOG_ERROR("[Project] Error: Cannot attach Object script to Project. Only Global scripts are allowed.");
                delete script;
                return;
            }
            scripting->AddProjectLUAScript(script);
            shouldOpen = true;
        }
    );

    bool isOpen = CustomImGui::CustomTreeNode(config, nullptr);

    if (isOpen) {
        if (shouldOpen) shouldOpen = false;

        if (scripts.empty()) {
            ImGui::Spacing();
            Drawable::WarningMessage("There are not scripts attached to project");
        } else {
            DrawFilterBar("projectScripts", projectScriptsFilter, sizeof(projectScriptsFilter));
            DrawProjectScripts();
        }
        CustomImGui::CustomTreePop();
    }
}

// ============================================
// PROJECT ASSETS BROWSER
// ============================================

namespace {
    GUIType::BrowserCache projectAssetsBrowser;
    std::string projectAssetsBrowserRoot;          // root the cache was built for (rebuilt when the project changes)

    // First folder under the project root ("scenes", "scripts", "shaders", "ui"...) decides what a file is
    std::string TopFolder(const std::string &root, const std::string &currentFolder)
    {
        if (currentFolder.size() <= root.size()) return "";
        const std::string rel = currentFolder.substr(root.size());
        return rel.substr(0, rel.find('/'));
    }

    // Only these project folders are browsable: scenes, scripts, shaders and widgets (all of them .json files)
    bool IsBrowsableTopFolder(const std::string &name)
    {
        return name == "scenes" || name == "scripts" || name == "shaders" || name == "ui";
    }

    void RefreshProjectAssetsBrowser()
    {
        auto &cache = projectAssetsBrowser;
        cache.folderFolders.clear();
        cache.folderFiles.clear();

        const std::string top = TopFolder(projectAssetsBrowserRoot, cache.currentFolder);
        const bool atRoot = cache.currentFolder.size() <= projectAssetsBrowserRoot.size();

        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator(cache.currentFolder, ec)) {
            const std::string name = entry.path().filename().string();
            if (entry.is_directory(ec)) {
                if (!atRoot || IsBrowsableTopFolder(name)) cache.folderFolders.push_back(name);
            } else if (entry.is_regular_file(ec)) {
                if (IsBrowsableTopFolder(top) && Tools::getExtensionFromFilename(name) == "json") {
                    cache.folderFiles.push_back(name);
                }
            }
        }
        std::sort(cache.folderFolders.begin(), cache.folderFolders.end());
        std::sort(cache.folderFiles.begin(), cache.folderFiles.end());
    }
}

void GUIAddonProjectSetup::DrawProjectAssetsNode()
{
    const std::string root = AssetPaths::GetProjectRoot();

    CustomImGui::CustomTreeNodeConfig config("Project assets");
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::FOLDER);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = false;

    if (CustomImGui::CustomTreeNode(config, nullptr)) {
        if (root.empty()) {
            ImGui::Spacing();
            Drawable::WarningMessage("This project has no own assets folder (\"assetsFolder\")");
        } else {
            DrawProjectAssetsFiles(root);
        }
        CustomImGui::CustomTreePop();
    }
}

void GUIAddonProjectSetup::DrawProjectAssetsFiles(const std::string &root)
{
    auto &browser = projectAssetsBrowser;

    // (Re)build when the project root changes
    if (projectAssetsBrowserRoot != root) {
        projectAssetsBrowserRoot = root;
        browser = GUI::CreateBrowserCache(root, "", RefreshProjectAssetsBrowser);
        RefreshProjectAssetsBrowser();
    }

    // The listing is refreshed on demand (folder change or this button), not every frame
    ImGui::Spacing();
    GUI::ImageButtonNormal(IconGUI::SCENE_LOAD, "Refresh", [] { RefreshProjectAssetsBrowser(); });

    FileSystemGUI::DrawBrowserFolders(root, browser);
    ImGui::Separator();

    if (browser.folderFiles.empty()) {
        ImGui::Spacing();
        Drawable::WarningMessage("No scenes, scripts, shaders or widgets in this folder");
        return;
    }

    DrawFilterBar("projectAssets", projectAssetsFilter, sizeof(projectAssetsFilter));

    const std::string top = TopFolder(root, browser.currentFolder);

    for (int i = 0; i < (int) browser.folderFiles.size(); i++) {
        const std::string &file = browser.folderFiles[i];
        if (!MatchesFilter(file, projectAssetsFilter)) continue;

        const std::string fullPath = browser.currentFolder + file;
        const bool isJson = Tools::getExtensionFromFilename(file.c_str()) == "json";

        ImGui::PushID(i);

        CustomImGui::CustomTreeNodeConfig fileConfig(file.c_str());
        fileConfig.iconSize = GUIType::Sizes::ICONS_BROWSERS;
        fileConfig.isLeaf = true;
        fileConfig.itemPadding = 1.5f;
        fileConfig.itemMargin = 6.0f;
        fileConfig.leftIcon = FileSystemGUI::Icon(IconGUI::FOLDER_CURRENT);

        const char *dragType = nullptr;

        if (isJson && top == "scenes") {
            fileConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCENE_FILE);
            dragType = GUIType::DragDropTarget::SCENE_ITEM;
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCENE_INFO), "Scene information",
                [fullPath]() { Brakeza::get()->GUI()->getSceneChecker().LoadSceneInfoDialog(fullPath); }
            );
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCENE_LOAD), "Load Scene file",
                [fullPath]() {
                    SceneLoader::ClearWorld();
                    SceneLoader::LoadScene(fullPath);
                }
            );
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCENE_SAVE_OBJECTS),
                "Special save (choose which parts of the scene file to overwrite)",
                [fullPath]() {
                    s_specialSavePath = fullPath;
                    openPopupSpecialSave = true;
                }
            );
        } else if (isJson && top == "scripts") {
            fileConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCRIPT_FILE);
            dragType = GUIType::DragDropTarget::SCRIPT_ITEM;
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCRIPT_LOAD), "Attach script to current scene",
                [fullPath]() {
                    auto meta = ScriptLuaGUI::ExtractScriptMetainfo(fullPath);
                    auto script = new ScriptLUA(meta.name, meta.codeFile, meta.typesFile);
                    if (script->getType() != SCRIPT_GLOBAL) {
                        LOG_ERROR("[Scene] Error: Cannot attach Object script to Scene. Only Global scripts are allowed.");
                        delete script;
                        return;
                    }
                    Components::get()->Scripting()->AddSceneLUAScript(script);
                    FileSystemGUI::autoExpandScene = true;
                }
            );
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SCRIPT_EDIT), "Edit script",
                [fullPath]() { ScriptLuaGUI::LoadScriptDialog(fullPath); }
            );
        } else if (isJson && top == "shaders") {
            fileConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SHADER_FILE);
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SHADER_LOAD), "Attach shader to current scene",
                [fullPath]() {
                    Components::get()->Render()->LoadShaderIntoScene(fullPath);
                    FileSystemGUI::autoExpandScene = true;
                }
            );
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SHADER_EDIT), "Edit Shader",
                [fullPath]() { ShadersGUI::LoadDialogShader(fullPath); }
            );
        } else if (isJson && top == "ui") {
            fileConfig.leftIcon = FileSystemGUI::Icon(IconGUI::WIN_UI_MANAGER);
            const std::string widgetName = Tools::getFilenameWithoutExtension(file);
            fileConfig.actionItems.emplace_back(
                FileSystemGUI::Icon(IconGUI::SHADER_EDIT), "Edit Widget",
                [widgetName, fullPath]() {
                    auto *ui = Components::get()->Render()->getUIManager();
                    if (ui && !ui->getWidgets().count(widgetName)) ui->loadWidgetFromFile(fullPath);
                    Brakeza::get()->GUI()->getWindowStatus(GUIType::UI_MANAGER)->isOpen = true;
                    UIManagerGUI::setSelectedWidget(widgetName);
                }
            );
        }

        CustomImGui::CustomTreeNode(fileConfig, nullptr);

        if (dragType != nullptr && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
            ImGui::SetDragDropPayload(dragType, fullPath.c_str(), fullPath.size() + 1);
            ImGui::Text("%s", fullPath.c_str());
            ImGui::EndDragDropSource();
        }

        ImGui::PopID();
    }
}

void GUIAddonProjectSetup::DrawProjectScenesNode()
{
    static bool shouldOpen = false;

    auto scripting = Components::get()->Scripting();
    auto scenes = scripting->getProjectScenes();

    std::string label = "Project scenes";

    CustomImGui::CustomTreeNodeConfig config(label.c_str());
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::SCENE_FILE);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = shouldOpen;
    config.showChildCount = true;
    config.childCount = (int)scenes.size();

    config.dragDrop = CustomImGui::TreeDragDropConfig(
        GUIType::DragDropTarget::SCENE_ITEM,
        [&](void* data) {
            const char* scenePath = (const char*)data;
            LOG_MESSAGE("Dropping scene '%s' in project space", scenePath);
            scripting->AddProjectScene(scenePath);
            shouldOpen = true;
        }
    );

    bool isOpen = CustomImGui::CustomTreeNode(config, nullptr);

    if (isOpen) {
        if (shouldOpen) shouldOpen = false;

        ImGui::Spacing();
        if (scenes.empty()) {
            Drawable::WarningMessage("There are not scenes attached");
        } else {
            DrawProjectScenes();
        }
        CustomImGui::CustomTreePop();
    }
}

// ============================================
// SUB-NODOS DE SCENE ACTUAL
// ============================================

void GUIAddonProjectSetup::DrawSceneScriptsNode()
{
    static bool shouldOpen = false;

    auto scripting = Components::get()->Scripting();
    auto scripts = scripting->getSceneScripts();

    std::string label = "Scene Scripts loaded";

    CustomImGui::CustomTreeNodeConfig config(label.c_str());
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::PROJECT_SETUP_SCENE_SCRIPTS);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = shouldOpen;
    config.showChildCount = true;
    config.childCount = (int)scripts.size();

    config.dragDrop = CustomImGui::TreeDragDropConfig(
        GUIType::DragDropTarget::SCRIPT_ITEM,
        [&](void* data) {
            LOG_MESSAGE("Dropping script (%s) in scene space", (char*)data);
            auto meta = ScriptLuaGUI::ExtractScriptMetainfo(std::string((char*)data));
            auto script = new ScriptLUA(meta.name, meta.codeFile, meta.typesFile);
            if (script->getType() != SCRIPT_GLOBAL) {
                LOG_ERROR("[Scene] Error: Cannot attach Object script to Scene. Only Global scripts are allowed.");
                delete script;
                return;
            }
            scripting->AddSceneLUAScript(script);
            shouldOpen = true;
        }
    );

    bool isOpen = CustomImGui::CustomTreeNode(config, nullptr);

    if (isOpen) {
        if (shouldOpen) shouldOpen = false;
        ImGui::Spacing();

        if (scripts.empty()) {
            Drawable::WarningMessage("There are not scenes attached");
        } else {
            DrawFilterBar("sceneScripts", sceneScriptsFilter, sizeof(sceneScriptsFilter));
            DrawSceneScripts();
        }
        CustomImGui::CustomTreePop();
    }
}

void GUIAddonProjectSetup::DrawSceneShadersNode()
{
    static bool shouldOpen = false;

    auto render = Components::get()->Render();
    auto shaders = render->getSceneShaders();

    std::string label = "Scene Shaders loaded";

    CustomImGui::CustomTreeNodeConfig config(label.c_str());
    config.iconSize = ImVec2(18, 18);
    config.leftIcon = FileSystemGUI::Icon(IconGUI::PROJECT_SETUP_SCENE_SHADERS);
    config.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
    config.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
    config.defaultOpen = shouldOpen;
    config.showChildCount = true;
    config.childCount = (int)shaders.size();

    config.dragDrop = CustomImGui::TreeDragDropConfig(
        GUIType::DragDropTarget::SHADER_ITEM,
        [&](void* data) {
            auto receivedData = (Config::DragDropCustomShaderData*)data;
            auto fullPath = std::string(receivedData->folder) + receivedData->file;
            LOG_MESSAGE("Dropping shader file '%s' in scene space...", fullPath.c_str());
            render->LoadShaderIntoScene(fullPath);
            shouldOpen = true;
        }
    );

    bool postProcessEnabled = Config::get()->ENABLE_POST_PROCESSING_CHAIN;
    config.actionItems.emplace_back(
        FileSystemGUI::Icon(postProcessEnabled ? IconGUI::SHADER_UNLOCK : IconGUI::SHADER_LOCK),
        postProcessEnabled ? "Disable Post-Processing Chain" : "Enable Post-Processing Chain",
        []() {
            Config::get()->ENABLE_POST_PROCESSING_CHAIN = !Config::get()->ENABLE_POST_PROCESSING_CHAIN;
        }
    );

    config.actionItems.emplace_back(
        FileSystemGUI::Icon(IconGUI::SHADER_RELOAD),
        "Reload all scene shaders",
        []() {
            auto render = Components::get()->Render();
            for (auto& s : render->getSceneShaders()) {
                s->Reload();
            }
            auto* pm = Components::get()->Window()->getPostProcessingManager();
            pm->rebuildFBOs();
            LOG_MESSAGE("[ProjectSetup] All scene shaders reloaded, FBOs rebuilt");
        }
    );

    bool isOpen = CustomImGui::CustomTreeNode(config, nullptr);

    if (isOpen) {
        if (shouldOpen) shouldOpen = false;
        ImGui::Spacing();

        if (shaders.empty()) {
            Drawable::WarningMessage("There are not shaders attached");
        } else {
            DrawFilterBar("sceneShaders", sceneShadersFilter, sizeof(sceneShadersFilter));
            DrawSceneCustomShaders();
        }
        CustomImGui::CustomTreePop();
    }
}

// ============================================
// DRAW FUNCTIONS
// ============================================

void GUIAddonProjectSetup::DrawProjectScenes()
{
    auto scripting = Components::get()->Scripting();
    auto scenes = scripting->getProjectScenes();
    std::sort(scenes.begin(), scenes.end());

    for (unsigned int i = 0; i < scenes.size(); i++) {
        auto currentScene = scenes[i];
        ImGui::PushID(i);
        auto label = Tools::removeSubstring(currentScene, Config::get()->ASSETS_FOLDER);

        CustomImGui::CustomTreeNodeConfig sceneConfig(label.c_str());
        sceneConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCENE_FILE);
        sceneConfig.iconSize = ImVec2(18, 18);
        sceneConfig.textColor = ImVec4(0.7f, 0.7f, 0.7f, 1.0f);

        // BUTTONS
        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_LOAD),
            "Load Scene",
            [currentScene]() {
                SceneLoader::ClearWorld();
                SceneLoader::LoadScene(currentScene);
            }
        );

        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCENE_ATTACH_PROJECT),
            "Load additive",
            [currentScene]() {
                s_additiveScenePath = currentScene;
                GUIAddonProjectSetup::additiveLoadScripts = false;
                GUIAddonProjectSetup::additiveLoadShaders = false;
                GUIAddonProjectSetup::additiveLoadCamera = false;
                GUIAddonProjectSetup::additiveLoadRenderSettings = false;
                GUIAddonProjectSetup::openPopupAdditiveScene = true;
            }
        );

        sceneConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::LUA_REMOVE),
            "Remove scene from project",
            [scripting, currentScene]() {
                scripting->RemoveProjectScene(currentScene);
            },
            "Remove Scene",
            "This will detach the scene from the project. Are you sure?"
        );

        bool isOpen = CustomImGui::CustomTreeNode(sceneConfig, nullptr);
        if (isOpen) {
            // Las escenas no tienen propiedades que mostrar, así que cerramos inmediatamente
            CustomImGui::CustomTreePop();
        }

        ImGui::PopID();
    }
}

void GUIAddonProjectSetup::DrawProjectSettings()
{
    auto scripting = Components::get()->Scripting();
    auto project = scripting->getCurrentProject();

    if (project == nullptr) {
        Drawable::WarningMessage("There are not a project loaded");
        return;
    }

    auto checker = scripting->getCurrentProject()->getChecker();
    if (!checker.isLoaded()) return;

    std::string projectName = checker.getStatus().name;
    std::string filePath = Tools::removeSubstring(checker.getFilePath(), Config::get()->ASSETS_FOLDER);

    Vertex3D gravity = checker.getStatus().gravity;

    int resolutionW = checker.getStatus().resolution.width;
    int resolutionH = checker.getStatus().resolution.height;

    if (ImGui::BeginTable("ProjectInfoTable", 2)) {
        ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);

        // Project Name
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Image(FileSystemGUI::Icon(IconGUI::BULLET), GUIType::Sizes::ICONS_OBJECTS_ALLOWED);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Project Name:");
        ImGui::TableSetColumnIndex(1);
        ImGui::TextWrapped("%s", projectName.c_str());

        // File Path
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Image(FileSystemGUI::Icon(IconGUI::BULLET), GUIType::Sizes::ICONS_OBJECTS_ALLOWED);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "File Path:");
        ImGui::TableSetColumnIndex(1);
        ImGui::TextWrapped("%s", filePath.c_str());

        // Gravity
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Image(FileSystemGUI::Icon(IconGUI::BULLET), GUIType::Sizes::ICONS_OBJECTS_ALLOWED);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Gravity:");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%.2f, %.2f, %.2f", gravity.x, gravity.y, gravity.z);

        // Resolution
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Image(FileSystemGUI::Icon(IconGUI::BULLET), GUIType::Sizes::ICONS_OBJECTS_ALLOWED);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Resolution:");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%d x %d", resolutionW, resolutionH);
        ImGui::EndTable();
    }
}

void GUIAddonProjectSetup::DrawProjectScripts()
{
    auto scripting = Components::get()->Scripting();
    auto scripts = scripting->getProjectScripts();
    ImGui::Spacing();
    int shown = 0;
    for (unsigned int i = 0; i < scripts.size(); i++) {
        auto currentScript = scripts[i];
        if (!MatchesFilter(currentScript->getName(), projectScriptsFilter) &&
            !MatchesFilter(currentScript->getScriptFilename(), projectScriptsFilter)) continue;
        shown++;
        ImGui::PushID(i);

        // Evaluar estados ANTES de crear el config
        bool isPaused = currentScript->isPaused();
        std::string scriptName = currentScript->getName();

        // Configurar CustomTreeNode para cada script
        CustomImGui::CustomTreeNodeConfig scriptConfig(scriptName.c_str());
        scriptConfig.iconSize = ImVec2(18, 18);
        scriptConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCRIPT_FILE);
        scriptConfig.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
        scriptConfig.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
        scriptConfig.defaultOpen = false;

        // Botones de acción
        scriptConfig.actionItems.emplace_back(
            isPaused ? FileSystemGUI::Icon(IconGUI::LUA_LOCK) : FileSystemGUI::Icon(IconGUI::LUA_UNLOCK),
            isPaused ? "Unlock project script" : "Lock project script",
            [currentScript]() { currentScript->setPaused(!currentScript->isPaused()); }
        );

        // TODO: reload individual deshabilitado — diferir al inicio del frame para evitar crash mid-update
        // scriptConfig.actionItems.emplace_back(
        //     FileSystemGUI::Icon(IconGUI::LUA_RELOAD),
        //     "Reload script environment",
        //     [scripting, currentScript]() { scripting->ReloadScriptEnvironment(currentScript->getName()); }
        // );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::LUA_REMOVE),
            "Remove script",
            [scripting, currentScript]() { scripting->RemoveProjectScript(currentScript); },
            "Remove Script",
            "This will detach the script from the project. Are you sure?"
        );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_UP),
            "Move up",
            [scripting, currentScript]() { scripting->MoveProjectScriptUp(currentScript); }
        );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_DOWN),
            "Move down",
            [scripting, currentScript]() { scripting->MoveProjectScriptDown(currentScript); }
        );

        bool isOpenCurrentScript = CustomImGui::CustomTreeNode(scriptConfig, nullptr);

        if (isOpenCurrentScript) {
            currentScript->DrawImGuiProperties();
            CustomImGui::CustomTreePop();
        }

        ImGui::PopID();
    }
    if (shown == 0) Drawable::WarningMessage("No results for this search");
}

void GUIAddonProjectSetup::DrawSceneScripts()
{
    auto scripting = Components::get()->Scripting();
    auto scripts = scripting->getSceneScripts();

    int shown = 0;
    for (unsigned int i = 0; i < scripts.size(); i++) {
        auto currentScript = scripts[i];
        if (!MatchesFilter(currentScript->getName(), sceneScriptsFilter) &&
            !MatchesFilter(currentScript->getScriptFilename(), sceneScriptsFilter)) continue;
        shown++;
        ImGui::PushID(i);

        // Evaluar estados ANTES de crear el config
        bool isPaused = currentScript->isPaused();
        auto *scriptScene = currentScript->getScene();
        std::string scriptName = currentScript->getName();

        // Configurar CustomTreeNode para cada script
        CustomImGui::CustomTreeNodeConfig scriptConfig(scriptName.c_str());
        scriptConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SCRIPT_FILE);
        scriptConfig.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
        scriptConfig.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
        scriptConfig.iconSize = ImVec2(18, 18);
        scriptConfig.defaultOpen = false;
        if (scriptScene) {
            scriptConfig.badgeText = "[" + scriptScene->getName() + "]";
            scriptConfig.badgeColor = ImVec4(0.4f, 0.85f, 0.6f, 1.0f);
        }

        // Botones de acción - captura SOLO el puntero, no evalúes estados dinámicos aquí
        scriptConfig.actionItems.emplace_back(
            isPaused ? FileSystemGUI::Icon(IconGUI::LUA_LOCK) : FileSystemGUI::Icon(IconGUI::LUA_UNLOCK),
            isPaused ? "Unlock scene script" : "Lock scene script",
            [currentScript]() { currentScript->setPaused(!currentScript->isPaused()); }
        );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::SCRIPT_EDIT),
            "Edit script",
            [currentScript]() { ScriptLuaGUI::LoadScriptDialog(currentScript->getTypesFile()); }
        );

        // TODO: reload individual deshabilitado — diferir al inicio del frame para evitar crash mid-update
        // scriptConfig.actionItems.emplace_back(
        //     FileSystemGUI::Icon(IconGUI::LUA_RELOAD),
        //     "Reload script environment",
        //     [scripting, currentScript]() { scripting->ReloadScriptEnvironment(currentScript->getName()); }
        // );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::LUA_REMOVE),
            "Remove scene script",
            [scripting, currentScript]() { scripting->RemoveSceneScript(currentScript); },
            "Remove Script",
            "This will detach the script from the scene. Are you sure?"
        );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_UP),
            "Move up",
            [scripting, currentScript]() { scripting->MoveSceneScriptUp(currentScript); }
        );

        scriptConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_DOWN),
            "Move down",
            [scripting, currentScript]() { scripting->MoveSceneScriptDown(currentScript); }
        );

        bool isOpenCurrentScript = CustomImGui::CustomTreeNode(scriptConfig, nullptr);

        if (isOpenCurrentScript) {
            currentScript->DrawImGuiProperties();
            CustomImGui::CustomTreePop();
        }

        ImGui::PopID();
    }
    if (shown == 0) Drawable::WarningMessage("No results for this search");
}

void GUIAddonProjectSetup::DrawSceneCustomShaders()
{
    auto render = Components::get()->Render();
    auto shaders = render->getSceneShaders();

    int shown = 0;
    for (int i = 0; i < (int)shaders.size(); i++) {
        auto currentShader = shaders[i];
        if (!MatchesFilter(currentShader->getLabel(), sceneShadersFilter)) continue;
        shown++;
        ImGui::PushID(i);

        // Evaluar estados ANTES de crear el config
        bool isEnabled = currentShader->isEnabled();
        auto *shaderScene = currentShader->getScene();
        std::string shaderLabel = currentShader->getLabel();

        // Configurar CustomTreeNode para cada shader
        CustomImGui::CustomTreeNodeConfig shaderConfig(shaderLabel.c_str());
        shaderConfig.leftIcon = FileSystemGUI::Icon(IconGUI::SHADER_FILE);
        shaderConfig.bulletOpen = FileSystemGUI::Icon(IconGUI::TREE_BULLET_ON);
        shaderConfig.bulletClosed = FileSystemGUI::Icon(IconGUI::TREE_BULLET_OFF);
        shaderConfig.iconSize = ImVec2(18, 18);
        shaderConfig.defaultOpen = false;
        if (shaderScene) {
            shaderConfig.badgeText = "[" + shaderScene->getName() + "]";
            shaderConfig.badgeColor = ImVec4(0.4f, 0.85f, 0.6f, 1.0f);
        }

        bool isNodeShader = currentShader->getType() == SHADER_NODE_OBJECT || currentShader->getType() == SHADER_NODE_POSTPROCESSING;

        // Botones de acción
        shaderConfig.actionItems.emplace_back(
            !isEnabled ? FileSystemGUI::Icon(IconGUI::SHADER_LOCK) : FileSystemGUI::Icon(IconGUI::SHADER_UNLOCK),
            !isEnabled ? "Unlock scene shader" : "Lock scene shader",
            [currentShader]() { currentShader->setEnabled(!currentShader->isEnabled()); }
        );

        shaderConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(isNodeShader ? IconGUI::WIN_SHADER_NODES: IconGUI::SHADER_EDIT),
            "Edit shader",
            [currentShader]() { ShadersGUI::LoadDialogShader(currentShader); }
        );

        shaderConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::LUA_RELOAD),
            "Reload shader",
            [currentShader]() { currentShader->Reload(); }
        );

        int index = i;
        shaderConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::LUA_REMOVE),
            "Remove shader from scene",
            [render, index]() { render->RemoveSceneShaderByIndex(index); },
            "Remove Shader",
            "This will detach the shader from the scene. Are you sure?"
        );

        shaderConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_UP),
            "Move up",
            [render, currentShader]() { render->MoveSceneShaderUp(currentShader); }
        );

        shaderConfig.actionItems.emplace_back(
            FileSystemGUI::Icon(IconGUI::ARROW_DOWN),
            "Move down",
            [render, currentShader]() { render->MoveSceneShaderDown(currentShader); }
        );

        bool isOpenCurrentShader = CustomImGui::CustomTreeNode(shaderConfig, nullptr);

        if (isOpenCurrentShader) {
            currentShader->DrawImGuiProperties(nullptr, nullptr);
            CustomImGui::CustomTreePop();
        }

        ImGui::PopID();
    }
    if (shown == 0) Drawable::WarningMessage("No results for this search");
}

void GUIAddonProjectSetup::DrawProjectBuildTab(Project *project)
{
    const bool building = ProjectBuilder::IsRunning();

    ImGui::BeginDisabled(building);
    {
        GUIFields::Section buildFields("BUILD", 120.0f, 360.0f);
        if (buildFields) {
            GUIFields::String("Destination", project->editBuildDestination, sizeof(project->editBuildDestination));
            GUIFields::String("Executable name", project->editBuildExecutable, sizeof(project->editBuildExecutable));
            GUIFields::Check("Include source code", &project->editBuildIncludeSource);
        }
    }
    ImGui::EndDisabled();

    // Ruta final (una ruta relativa cuenta desde la carpeta del ejecutable)
    if (project->editBuildDestination[0] != '\0') {
        ImGui::TextDisabled("Output: %s/bin/%s",
            Project::absolutePath(project->editBuildDestination).c_str(), project->editBuildExecutable);
    }

    if (!project->editBuildIncludeSource) {
        ImGui::TextDisabled("Lua scripts are precompiled (.luac, next to each .lua) and only the .luac files are copied.");
        ImGui::TextDisabled("The built project starts from the precompiled scripts (\"precompiledScripts\" in its JSON).");
    } else {
        ImGui::TextDisabled("Lua source files (.lua) are copied as they are.");
    }
    ImGui::TextDisabled("JSON files and the rest of the assets are copied unchanged.");
    ImGui::Spacing();

    const bool canBuild = !building
        && project->editBuildDestination[0] != '\0'
        && project->editBuildExecutable[0] != '\0';

    ImGui::BeginDisabled(!canBuild);
    if (ImGui::Button("Build", ImVec2(100, 0))) {
        project->applyBuildEditBuffers();
        ProjectLoader::SaveBuildSettings(project->getFilePath(), project->build);
        ProjectBuilder::Start(project->build, project->getFilePath());
    }
    ImGui::EndDisabled();

    if (building) {
        ImGui::SameLine();
        if (ImGui::Button("Stop", ImVec2(100, 0))) ProjectBuilder::RequestCancel();
    }

    if (building || ProjectBuilder::HasFinished()) {
        ImGui::SameLine();
        ImGui::ProgressBar(ProjectBuilder::GetProgress(), ImVec2(-FLT_MIN, 0));
        if (ProjectBuilder::HasFinished() && !building) {
            if (ProjectBuilder::LastSucceeded()) ImGui::TextColored(ImVec4(0.4f, 0.85f, 0.6f, 1.0f), "Build finished");
            else                                 ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1.0f), "Build failed (see log)");
        }
    }

    ImGui::BeginChild("BuildLog", ImVec2(0, 150), true);
    for (const auto &line : ProjectBuilder::GetLog()) {
        const bool isError = line.rfind("ERROR", 0) == 0 || line.find("FAILED") != std::string::npos;
        if (isError) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.4f, 0.4f, 1.0f));
        ImGui::TextWrapped("%s", line.c_str());
        if (isError) ImGui::PopStyleColor();
    }
    if (building) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
}

void GUIAddonProjectSetup::DrawWinProjectBuild()
{
    auto project = Components::get()->Scripting()->getCurrentProject();
    if (project == nullptr) {
        ImGui::TextDisabled("No project loaded");
        return;
    }
    DrawProjectBuildTab(project);
}

void GUIAddonProjectSetup::DrawProjectEditPopup()
{
    if (openPopupEditProject) {
        ImGui::OpenPopup("Edit Project");
        openPopupEditProject = false;

        // Copias de trabajo: nada se aplica hasta pulsar Save
        auto *cfg = Config::get();
        auto *win = Components::get()->Window();
        editGravity[0] = cfg->gravity.x; editGravity[1] = cfg->gravity.y; editGravity[2] = cfg->gravity.z;
        editResWidth = win->getWidthRender();
        editResHeight = win->getHeightRender();
        editResLocked = win->isRenderResolutionLocked();
        editVolumeFX = cfg->SOUND_VOLUME_FX;
        editVolumeMusic = cfg->SOUND_VOLUME_MUSIC;
    }

    GUIHelpers::CenterNextWindow();
    ImGui::SetNextWindowSize(ImVec2(520, 430), ImGuiCond_FirstUseEver);

    if (ImGui::BeginPopupModal("Edit Project", nullptr, ImGuiWindowFlags_None)) {
        auto scripting = Components::get()->Scripting();
        auto project = scripting->getCurrentProject();

        if (project == nullptr) {
            ImGui::Text("No project loaded");
            GUIHelpers::PopupSeparator();
            if (ImGui::Button("Close")) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::Spacing();

        if (ImGui::BeginTabBar("EditProjectTabs")) {
            if (ImGui::BeginTabItem("General")) {
                ImGui::Spacing();
                GUIFields::Section projectFields("PROJECT", 110.0f, 360.0f);
                if (projectFields) {
                    GUIFields::String("Project Name", project->editName, sizeof(project->editName));
                    GUIFields::Row("Description");
                    ImGui::InputTextMultiline("##v", project->editDescription, sizeof(project->editDescription),
                        ImVec2(-FLT_MIN, 100), ImGuiInputTextFlags_AllowTabInput);
                    GUIFields::Row("File");
                    ImGui::TextDisabled("%s", project->getFilePath().c_str());
                    GUIFields::Row("Assets folder");
                    ImGui::TextDisabled("%s", AssetPaths::GetProjectRoot().c_str());
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Physics & Render")) {
                ImGui::Spacing();
                {
                    GUIFields::Section physics("PHYSICS", 110.0f, 360.0f);
                    if (physics) GUIFields::Float3("Gravity", editGravity, 0.01f, -1000.0f, 1000.0f, "%.3f");
                }
                ImGui::Spacing();
                {
                    GUIFields::Section render("RENDER", 110.0f, 360.0f);
                    if (render) {
                        GUIFields::Check("Fixed resolution", &editResLocked,
                            "On: the render resolution stays fixed when the window is resized. Off: it follows the window.");
                        ImGui::BeginDisabled(!editResLocked);
                        GUIFields::Int("Width", &editResWidth, 1.0f, 64, 16384);
                        GUIFields::Int("Height", &editResHeight, 1.0f, 64, 16384);
                        ImGui::EndDisabled();
                    }
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Audio")) {
                ImGui::Spacing();
                GUIFields::Section audio("VOLUME", 110.0f, 360.0f);
                if (audio) {
                    GUIFields::Float("Music", &editVolumeMusic, 1.0f, GUIType::Levels::DRAG_VOLUME_MIN, GUIType::Levels::DRAG_VOLUME_MAX, "%.0f");
                    GUIFields::Float("Effects (FX)", &editVolumeFX, 1.0f, GUIType::Levels::DRAG_VOLUME_MIN, GUIType::Levels::DRAG_VOLUME_MAX, "%.0f");
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Buttons
        float buttonWidth = 100.0f;
        float spacing = 10.0f;
        float totalWidth = buttonWidth * 2 + spacing;
        float startX = (ImGui::GetWindowWidth() - totalWidth) * 0.5f;

        ImGui::SetCursorPosX(startX);

        if (ImGui::Button("Save", ImVec2(buttonWidth, 0))) {
            project->applyEditBuffers();

            // Gravedad, volúmenes y resolución de render: estado vivo del motor que SaveProject serializa
            auto *cfg = Config::get();
            auto *win = Components::get()->Window();
            cfg->gravity = Vertex3D(editGravity[0], editGravity[1], editGravity[2]);
            Components::get()->Collisions()->setGravity(cfg->gravity);
            cfg->SOUND_VOLUME_FX = editVolumeFX;
            cfg->SOUND_VOLUME_MUSIC = editVolumeMusic;
            Components::get()->Sound()->setSoundsVolume(static_cast<int>(editVolumeFX));
            Components::get()->Sound()->setMusicVolume(static_cast<int>(editVolumeMusic));
            if (editResLocked) {
                if (!win->isRenderResolutionLocked() || editResWidth != win->getWidthRender() || editResHeight != win->getHeightRender()) {
                    win->setRendererSize(editResWidth, editResHeight);
                }
            } else if (win->isRenderResolutionLocked()) {
                win->unlockRenderResolution();
            }

            // Update window title
            Config::get()->ENGINE_TITLE = project->getName();
            Components::get()->Window()->setWindowTitle(project->getName().c_str());

            // Save project to disk
            ProjectLoader::SaveProject(project->getFilePath());

            // Reload checker to reflect changes
            project->reloadChecker();

            LOG_MESSAGE("[Project] Project updated: %s", project->getName().c_str());
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine(0, spacing);

        if (GUIHelpers::CancelButton(buttonWidth)) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void GUIAddonProjectSetup::DrawSpecialSavePopup()
{
    if (openPopupSpecialSave) {
        ImGui::OpenPopup("Special Save Scene");
        openPopupSpecialSave = false;
    }

    GUIHelpers::CenterNextWindow();
    ImGui::SetNextWindowSize(ImVec2(300, 0), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Special Save Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Spacing();
        ImGui::TextWrapped("Select what to overwrite in:");
        ImGui::TextDisabled("%s", s_specialSavePath.c_str());
        ImGui::TextWrapped("Everything not selected stays as it is in the file.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        {
            GUIFields::Section saveOptions("SAVE", 150.0f, 40.0f);
            if (saveOptions) {
                GUIFields::Check("Objects",          &specialSaveParts.objects);
                GUIFields::Check("Folders",          &specialSaveParts.folders);
                GUIFields::Check("Lighting (sun, lights file)", &specialSaveParts.lighting);
                GUIFields::Check("Camera",           &specialSaveParts.camera);
                GUIFields::Check("Shaders",          &specialSaveParts.shaders);
                GUIFields::Check("Scripts",          &specialSaveParts.scripts);
            }
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const bool anySelected = specialSaveParts.objects || specialSaveParts.folders || specialSaveParts.lighting
            || specialSaveParts.camera || specialSaveParts.shaders || specialSaveParts.scripts;

        ImGui::BeginDisabled(!anySelected);
        if (ImGui::Button("Save", ImVec2(120, 0))) {
            SceneLoader::SaveSceneParts(FilePath::SceneFile(s_specialSavePath), specialSaveParts);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (GUIHelpers::CancelButton()) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::Spacing();
        ImGui::EndPopup();
    }
}

void GUIAddonProjectSetup::DrawAdditiveScenePopup()
{
    if (openPopupAdditiveScene) {
        ImGui::OpenPopup("Load Additive Scene");
        openPopupAdditiveScene = false;
    }

    GUIHelpers::CenterNextWindow();
    ImGui::SetNextWindowSize(ImVec2(280, 0), ImGuiCond_Always);

    if (ImGui::BeginPopupModal("Load Additive Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Spacing();
        ImGui::TextUnformatted("Select what to load from the scene:");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        {
            GUIFields::Section loadOptions("LOAD", 150.0f, 40.0f);
            if (loadOptions) {
                GUIFields::Check("Scripts",         &additiveLoadScripts);
                GUIFields::Check("Shaders",         &additiveLoadShaders);
                GUIFields::Check("Camera",          &additiveLoadCamera);
                GUIFields::Check("Render settings", &additiveLoadRenderSettings);
            }
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Load", ImVec2(120, 0))) {
            SceneLoader::LoadSceneAdditive(
                FilePath::SceneFile(s_additiveScenePath),
                additiveLoadScripts,
                additiveLoadShaders,
                additiveLoadCamera,
                additiveLoadRenderSettings
            );
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (GUIHelpers::CancelButton()) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::Spacing();
        ImGui::EndPopup();
    }
}