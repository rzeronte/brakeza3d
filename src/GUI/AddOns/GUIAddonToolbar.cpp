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
// Created by Eduardo on 03/12/2025.
//

#include "../../../include/GUI/AddOns/GUIAddonToolbar.h"
#include "../../../include/GUI/GUI.h"
#include "../../../include/Brakeza.h"
#include "../../../include/Config.h"
#include "../../../include/Components/Components.h"

void GUIAddonToolbar::Draw()
{
    if (!Config::get()->ENABLE_IMGUI_TOOLBAR) return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float toolbar_height = Config::get()->TOOL_BAR_HEIGHT;
    const float menu_bar_height = ImGui::GetFrameHeight();

    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + menu_bar_height));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, toolbar_height));
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoDocking;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(4, 4));

    auto scripting = Components::get()->Scripting();
    bool isScriptsRunning = scripting->getStateLUAScripts() == Config::LuaStateScripts::LUA_PLAY;
    
    if (isScriptsRunning) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.12f, 0.30f, 1.0f)); // Azul oscuro - play mode
    } else {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.1f, 0.1f, 0.1f, 1.0f)); // Color normal
    }

    if (ImGui::Begin("MainToolBar", nullptr, flags)) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 6));
        ImGui::Dummy(ImVec2(14.0f, 0.0f));
        ImGui::SameLine();
        LUAStatusIcons();
        VerticalSeparator();
        LayoutIcons();
        VerticalSeparator();
        MouseOptionsIcons();
        VerticalSeparator();
        StepSimulationOptionsIcons();
        VerticalSeparator();
        TransformationsToolsIcons();
        VerticalSeparator();
        LightsOptions();
        VerticalSeparator();
        Helpers();
        ImGui::PopStyleVar();
        DrawBaseLine();
    }
    ImGui::End();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
}

void GUIAddonToolbar::LayoutIcons()
{
    auto *window = Components::get()->Window();

    GUI::DrawButton("Enable/Disable UI (F5)", IconGUI::TOOLBAR_ENABLE_GUI, GUIType::Sizes::ICONS_TOOLBAR, false,[]() {
        GUI::Toggle(Config::get()->ENABLE_IMGUI);
    });
    ImGui::SameLine();
    GUI::DrawButton("Default Layout (F6)", IconGUI::TOOLBAR_LAYOUT_DEFAULT, GUIType::Sizes::ICONS_TOOLBAR, window->getImGuiConfig() == Config::ImGUIConfigs::DEFAULT, [&]() {
        window->setImGuiConfig(Config::ImGUIConfigs::DEFAULT);
    });
    ImGui::SameLine();
    GUI::DrawButton("Developer Layout (F7)", IconGUI::TOOLBAR_LAYOUT_CODING, GUIType::Sizes::ICONS_TOOLBAR, window->getImGuiConfig() == Config::ImGUIConfigs::CODING, [&]() {
        window->setImGuiConfig(Config::ImGUIConfigs::CODING);
    });
    ImGui::SameLine();
    GUI::DrawButton("Design Layout (F8)", IconGUI::TOOLBAR_LAYOUT_DESIGN, GUIType::Sizes::ICONS_TOOLBAR, window->getImGuiConfig() == Config::ImGUIConfigs::DESIGN,[&]() {
        window->setImGuiConfig(Config::ImGUIConfigs::DESIGN);
    });
}

void GUIAddonToolbar::TransformationsToolsIcons()
{
    auto window = Components::get()->Window();
    auto operation = window->getGuiZmoOperation();

    GUI::DrawButton("Translate (T)", IconGUI::TOOLBAR_TRANSLATE, GUIType::Sizes::ICONS_TOOLBAR, operation == ImGuizmo::OPERATION::TRANSLATE, [&]() {
        window->setGuiZmoOperation(ImGuizmo::OPERATION::TRANSLATE);
    });
    ImGui::SameLine();
    GUI::DrawButton("Rotate (R)", IconGUI::TOOLBAR_ROTATE, GUIType::Sizes::ICONS_TOOLBAR, operation == ImGuizmo::OPERATION::ROTATE, [&]() {
        window->setGuiZmoOperation(ImGuizmo::OPERATION::ROTATE);
    });
    ImGui::SameLine();
    GUI::DrawButton("Scale (S)", IconGUI::TOOLBAR_SCALE, GUIType::Sizes::ICONS_TOOLBAR, operation == ImGuizmo::OPERATION::SCALE, [&]() {
        window->setGuiZmoOperation(ImGuizmo::OPERATION::SCALE);
    } );
}

void GUIAddonToolbar::StepSimulationOptionsIcons()
{
    bool isPhysicWorld = Components::get()->Collisions()->isEnabled();
    GUI::DrawButton("Enable/Disable physic world", IconGUI::TOOLBAR_ENABLE_STEP_SIMULATION, GUIType::Sizes::ICONS_TOOLBAR, isPhysicWorld, [&]() {
        Components::get()->Collisions()->setEnabled(!isPhysicWorld);
    } );
    ImGui::SameLine();
    GUI::DrawButton( "Draw collider AABB", IconGUI::TOOLBAR_DRAW_COLLIDERS, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->BULLET_DEBUG_MODE, [&]() {
        GUI::Toggle(Config::get()->BULLET_DEBUG_MODE);
        Components::get()->Collisions()->setEnableDebugMode(Config::get()->BULLET_DEBUG_MODE);
    });
}

void GUIAddonToolbar::MouseOptionsIcons()
{
    GUI::DrawButton("Enable/Disable item click selection", IconGUI::TOOLBAR_CLICK_OBJECTS, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->MOUSE_CLICK_SELECT_OBJECT3D, [&]() {
        GUI::Toggle(Config::get()->MOUSE_CLICK_SELECT_OBJECT3D);
    });
    ImGui::SameLine();
    auto &selection = Components::get()->Render()->getSelectionManager();
    GUI::DrawButton("Enable/Disable drag selection (box)", IconGUI::TOOLBAR_DRAG_SELECT, GUIType::Sizes::ICONS_TOOLBAR, selection.isRectSelectEnabled(), [&]() {
        selection.setRectSelectEnabled(!selection.isRectSelectEnabled());
    });
}

void GUIAddonToolbar::LightsOptions()
{
    GUI::DrawButton("Enable/Disable lights system", IconGUI::TOOLBAR_ENABLE_LIGHT_SYSTEM, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->ENABLE_LIGHTS,
       [&]() { GUI::Toggle(Config::get()->ENABLE_LIGHTS); }
    );

    if (Config::get()->ENABLE_LIGHTS) {
        ImGui::SameLine();
        GUI::DrawButton("Enable/Disable shadow mapping", IconGUI::TOOLBAR_ENABLE_SHADOW_MAPPING, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->ENABLE_SHADOW_MAPPING,[&]() {
            GUI::Toggle(Config::get()->ENABLE_SHADOW_MAPPING);
        });
    }
}

void GUIAddonToolbar::LUAStatusIcons()
{
    auto scripting = Components::get()->Scripting();
    bool isStop = scripting->getStateLUAScripts() == Config::LuaStateScripts::LUA_STOP;
    bool isScriptsRunning = !isStop;
    auto icon = isStop ? IconGUI::LUA_PLAY : IconGUI::LUA_STOP;
    auto label = isStop ? "Play (F1)" : "Stop (CTRL+F1)";
    auto callbackStop = [&]() { scripting->StopLUAScripts(); };
    auto callbackPlay = [&]() { scripting->PlayLUAScripts(); };

    GUI::DrawButton(label, icon, GUIType::Sizes::ICONS_TOOLBAR, isStop, [&]() {
        isStop ? callbackPlay() : callbackStop();
    });
    ImGui::SameLine();
    GUI::DrawButton("Reload scripts (F2)", IconGUI::LUA_RELOAD, GUIType::Sizes::ICONS_TOOLBAR, false, [&]() {
        scripting->ReloadLUAScripts();
    }, isScriptsRunning);
    VerticalSeparator();
    ImGui::SameLine();
    GUI::DrawButton("Clear scene (F3)", IconGUI::CLEAR_SCENE, GUIType::Sizes::ICONS_TOOLBAR, false, [&]() {
        SceneLoader::ClearWorld();
    }, isScriptsRunning);
    ImGui::SameLine();
    GUI::DrawButton("Clean scene (F4)", IconGUI::CLEAN_SCENE, GUIType::Sizes::ICONS_TOOLBAR, false, [&]() {
        SceneLoader::CleanWorld();
    }, isScriptsRunning);

}

void GUIAddonToolbar::Helpers()
{
    GUI::DrawButton("Grid background", IconGUI::TOOLBAR_GRID_BACKGROUND, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->ENABLE_GRID_BACKGROUND,[&]() {
        GUI::Toggle(Config::get()->ENABLE_GRID_BACKGROUND);
    });
    ImGui::SameLine();
    GUI::DrawButton("Show picking colors", IconGUI::TOOLBAR_PICKING_COLORS, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->TRIANGLE_MODE_PICKING_COLORS,[&]() {
        GUI::Toggle(Config::get()->TRIANGLE_MODE_PICKING_COLORS);
    });
    ImGui::SameLine();
    GUI::DrawButton("Screenshot", IconGUI::TOOLBAR_TAKE_SCREENSHOT, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->TRIANGLE_MODE_PICKING_COLORS,[&]() {
        ComponentRender::MakeScreenShot();
    });
    ImGui::SameLine();
    GUI::DrawButton("Enable/Disable sound component", IconGUI::SOUND_ENABLE_SYSTEM, GUIType::Sizes::ICONS_TOOLBAR, Components::get()->Sound()->isEnabled(), [&]() {
        // Con el componente apagado setSoundsVolume/setMusicVolume no hacen nada: se silencia ANTES de apagarlo y se restaura DESPUES de encenderlo
        static int savedFx = 0, savedMusic = 0;
        auto *sound = Components::get()->Sound();
        auto *cfg = Config::get();
        if (sound->isEnabled()) {
            savedFx = static_cast<int>(cfg->SOUND_VOLUME_FX);
            savedMusic = static_cast<int>(cfg->SOUND_VOLUME_MUSIC);
            sound->setSoundsVolume(0);
            sound->setMusicVolume(0);
            sound->setEnabled(false);
            cfg->ENABLE_SOUND = false;
        } else {
            sound->setEnabled(true);
            cfg->ENABLE_SOUND = true;
            sound->setSoundsVolume(savedFx > 0 ? savedFx : static_cast<int>(cfg->SOUND_VOLUME_FX));
            sound->setMusicVolume(savedMusic > 0 ? savedMusic : static_cast<int>(cfg->SOUND_VOLUME_MUSIC));
        }
    });
    ImGui::SameLine();
    GUI::DrawButton("Show/Hide object avatars", IconGUI::TOOLBAR_SHOW_AVATARS, GUIType::Sizes::ICONS_TOOLBAR, Config::get()->SHOW_AVATARS, [&]() {
        GUI::Toggle(Config::get()->SHOW_AVATARS);
    });
    VerticalSeparator();
    ImGui::SameLine();
    GUI::DrawButton("Media Browser", IconGUI::WIN_IMAGES, GUIType::Sizes::ICONS_TOOLBAR, Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::MEDIA_BROWSER)->isOpen, [&]() {
        Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::MEDIA_BROWSER)->isOpen = !Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::MEDIA_BROWSER)->isOpen;
    });
    ImGui::SameLine();
    GUI::DrawButton("Profiler", IconGUI::WIN_PROFILER, GUIType::Sizes::ICONS_TOOLBAR, Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::PROFILER)->isOpen, [&]() {
        Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::PROFILER)->isOpen = !Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::PROFILER)->isOpen;
    });
    ImGui::SameLine();
    GUI::DrawButton("UI Manager", IconGUI::WIN_UI_MANAGER, GUIType::Sizes::ICONS_TOOLBAR, Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::UI_MANAGER)->isOpen, [&]() {
        auto* ws = Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::UI_MANAGER);
        ws->isOpen = !ws->isOpen;
    });
    ImGui::SameLine();
    GUI::DrawButton("Documentation", IconGUI::WIN_DOCUMENTATION, GUIType::Sizes::ICONS_TOOLBAR, Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::DOCUMENTATION)->isOpen,[&]() {
        Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::DOCUMENTATION)->isOpen = !Brakeza::get()->GUI()->getWindowStatus(GUIType::Window::DOCUMENTATION)->isOpen;
    });
    VerticalSeparator();
    ImGui::SameLine();
    if (!Brakeza::get()->GUI()->getResourcesHub()->isAuthenticated()) {
        GUI::DrawButton("Assets Hub - Login", IconGUI::SESSION_OPEN, GUIType::Sizes::ICONS_TOOLBAR, false,[&]() {
            Brakeza::get()->GUI()->getResourcesHub()->showLogin();
        });
    } else {
        GUI::DrawButton("Assets Hub - Browser", IconGUI::MNU_RESOURCESHUB, GUIType::Sizes::ICONS_TOOLBAR, false,[&]() {
             Brakeza::get()->GUI()->getResourcesHub()->showBrowser();
        });
        ImGui::SameLine();
        GUI::DrawButton("Assets Hub - Logout", IconGUI::SESSION_CLOSE, GUIType::Sizes::ICONS_TOOLBAR, false,[&]() {
            Brakeza::get()->GUI()->getResourcesHub()->performLogout();
       });
    }
    VerticalSeparator();
    ImGui::SameLine();
    GUI::DrawButton("Clear engine cache", IconGUI::TOOLBAR_CLEAR_CACHE, GUIType::Sizes::ICONS_TOOLBAR, false, [&]() {
        Components::get()->Render()->clearEngineCache();
    });
}


void GUIAddonToolbar::VerticalSeparator()
{
    ImGui::SameLine();
    ImGui::Dummy(ImVec2(10.0f, 0.0f));
    ImGui::SameLine();
}

void GUIAddonToolbar::DrawSeparatorLine()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float line_height = 2.0f;
    const float toolbar_height = Config::get()->TOOL_BAR_HEIGHT;
    const float menu_bar_height = ImGui::GetFrameHeight();

    // Posicionar justo debajo del toolbar
    float y_pos = viewport->Pos.y + menu_bar_height + toolbar_height;

    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, y_pos));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, line_height));
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));

    // Color de fondo de la línea (ajusta según tu gradiente)
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.3f, 0.3f, 0.3f, 1.0f));

    if (ImGui::Begin("ToolbarSeparatorLine", nullptr, flags)) {
        // Aquí puedes dibujar tu gradiente si quieres
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 win_pos = ImGui::GetWindowPos();
        ImVec2 win_size = ImGui::GetWindowSize();

        // Ejemplo de gradiente horizontal
        draw_list->AddRectFilledMultiColor(
            win_pos,
            ImVec2(win_pos.x + win_size.x, win_pos.y + win_size.y),
            IM_COL32(50, 50, 50, 255),   // Izquierda
            IM_COL32(100, 100, 100, 255), // Derecha
            IM_COL32(100, 100, 100, 255), // Abajo derecha
            IM_COL32(50, 50, 50, 255)     // Abajo izquierda
        );
    }
    ImGui::End();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void GUIAddonToolbar::DrawBaseLine() {
    // DEGRADADO LIME → CYAN → LIME
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 win_pos = ImGui::GetWindowPos();
    ImVec2 win_size = ImGui::GetWindowSize();

    const float lineHeight = 2.0f;
    const float yPosition = win_pos.y + win_size.y - lineHeight;

    // Colores lime y cyan
    const ImU32 colorLime = IM_COL32(132, 204, 22, 255);   // lime-500
    const ImU32 colorCyan = IM_COL32(6, 182, 212, 255);    // cyan-500

    const float width = win_size.x;
    const float segment = width / 3.0f;

    // Segmento izquierdo: lime → cyan
    drawList->AddRectFilledMultiColor(
        ImVec2(win_pos.x, yPosition),
        ImVec2(win_pos.x + segment, yPosition + lineHeight),
        colorLime, colorCyan, colorCyan, colorLime
    );

    // Segmento central: cyan puro
    drawList->AddRectFilled(
        ImVec2(win_pos.x + segment, yPosition),
        ImVec2(win_pos.x + segment * 2.0f, yPosition + lineHeight),
        colorCyan
    );

    // Segmento derecho: cyan → lime
    drawList->AddRectFilledMultiColor(
        ImVec2(win_pos.x + segment * 2.0f, yPosition),
        ImVec2(win_pos.x + win_size.x, yPosition + lineHeight),
        colorCyan, colorLime, colorLime, colorCyan
    );
}
