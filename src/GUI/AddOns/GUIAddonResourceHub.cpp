/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../../include/GUI/AddOns/GUIAddonResourceHub.h"
#include "imgui.h"
#include <cstring>
#include <iostream>
#include <thread>
#include <chrono>
#include <filesystem>
#include <map>

#include "../../../include/Brakeza.h"
#include "../../../include/GUI/GUI.h"
#include "../../../include/Config.h"
#include "../../../include/Components/Components.h"
#include "../../../include/Components/ComponentScripting.h"
#include "../../../include/Misc/Logging.h"
#include "../../../include/Misc/Tools.h"
#include "../../../include/HttpClient/ResourceHubClient.h"
#include "../../../include/GUI/Windows/FileSystemGUI.h"
#include "../../../include/GUI/Widgets/GUIHelpers.h"
#include "../../../include/GUI/Widgets/GUIFields.h"
#include "../../../include/Render/Drawable.h"

GUIAddonResourceHub::GUIAddonResourceHub()
{
    client = new ResourceHubClient(Config::get()->URL_ASSETS_HUB_API);
    
    isLoggedIn = false;
    showLoginWindow = false;
    showBrowserWindow = false;
    
    std::memset(username, 0, sizeof(username));
    std::memset(password, 0, sizeof(password));
    loginError = "";
    isLoggingIn = false;
    
    std::memset(searchQuery, 0, sizeof(searchQuery));
    selectedType = 0;
    selectedCategory = 0;
    currentPage = 1;
    totalPages = 1;
    
    selectedResourceIndex = -1;
    isLoadingResources = false;
    selectedResourceDetail = nullptr;
    showResourceDetail = false;
}

GUIAddonResourceHub::~GUIAddonResourceHub() {
    client->cancelDownloads();                      // aborta las transferencias en curso
    for (auto& t : downloadThreads) {
        if (t.joinable()) t.join();
    }
    clearResourceDetail();
    delete client;
}

void GUIAddonResourceHub::showLogin() {
    showLoginWindow = true;
}

void GUIAddonResourceHub::showBrowser() {
    if (isLoggedIn) {
        showBrowserWindow = true;
        if (resources.empty()) {
            loadResources();
        }
    } else {
        showLogin();
    }
}

void GUIAddonResourceHub::render() {
    if (showLoginWindow) {
        renderLoginWindow();
    }
    
    if (showBrowserWindow && isLoggedIn) {
        renderBrowserWindow();
    }
    
    if (showResourceDetail) {
        renderResourceDetail();
    }
}

void GUIAddonResourceHub::renderLoginWindow() {
    ImGui::SetNextWindowSize(ImVec2(400, 300), ImGuiCond_FirstUseEver);
    GUIHelpers::CenterNextWindow(ImGuiCond_FirstUseEver);

    ImGui::SetNextWindowBgAlpha(0.99f);

    if (ImGui::Begin("Assets Hub - Login", &showLoginWindow, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDocking)) {
        {
            GUIFields::Section credentials("CREDENTIALS", 90.0f);
            if (credentials) {
                GUIFields::String("Username", username, sizeof(username));
                GUIFields::String("Password", password, sizeof(password), nullptr, ImGuiInputTextFlags_Password);
            }
        }
        ImGui::Spacing();

        // Error message
        if (!loginError.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "%s", loginError.c_str());
            ImGui::Spacing();
        }

        // Buttons
        if (isLoggingIn) {
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Logging in...");
        } else {
            GUI::ImageButtonNormal(IconGUI::CANCEL, "Close", [&] {
                showLoginWindow = false;
                loginError = "";
            });
            // alineamos dcha
            ImGui::SameLine();
            float buttonWidth = 85.0f; // Ajusta al tamaño de tu botón
            ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x - buttonWidth, 0));
            ImGui::SameLine();
            GUI::ImageButtonNormal(IconGUI::SESSION_OPEN, "Login", [&] {
                performLogin();
            });

        }

        ImGui::Spacing();
        ImGui::Separator();
        Drawable::ImGuiLink("Don't have any account? Register!", Config::get()->URL_ASSETS_HUB_URL.c_str());
        Drawable::ImGuiLink("Forgot your password?", Config::get()->URL_ASSETS_HUB_URL.c_str());
    }
    ImGui::End();
}

void GUIAddonResourceHub::renderBrowserWindow()
{
    ImGui::SetNextWindowSize(ImVec2(900, 600), ImGuiCond_FirstUseEver);

    ImGui::SetNextWindowBgAlpha(0.99f);

    if (ImGui::Begin(Config::get()->URL_ASSETS_HUB_URL.c_str(), &showBrowserWindow, ImGuiWindowFlags_NoDocking)) {
        // Crear un espacio invisible que empuje los botones a la derecha
        ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x - 170.0f, 0));
        ImGui::SameLine();

        GUI::ImageButtonNormal(IconGUI::SESSION_CLOSE, "Logout", [&] {
            performLogout();
        });
        ImGui::SameLine();
        GUI::ImageButtonNormal(IconGUI::CANCEL, "Close", [&] {
            showBrowserWindow = false;
        });
        ImGui::Separator();
        ImGui::Spacing();

        // Search and filters
        renderSearchFilters();
        
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        
        // Resource list
        renderResourceList();
        
        ImGui::Spacing();
        ImGui::Separator();
        
        // Pagination - centrar texto verticalmente con botones
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Page %d of %d", currentPage, totalPages);
        ImGui::SameLine();
        
        if (currentPage > 1) {
            if (ImGui::Button("< Previous")) {
                currentPage--;
                loadResources();
            }
            ImGui::SameLine();
        }
        
        if (currentPage < totalPages) {
            if (ImGui::Button("Next >")) {
                currentPage++;
                loadResources();
            }
        }
    }
    ImGui::End();
}

void GUIAddonResourceHub::renderSearchFilters() {
    // Search box
    ImGui::AlignTextToFramePadding(); // Centrar verticalmente
    ImGui::Text("Search:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    if (ImGui::InputText("##search", searchQuery, sizeof(searchQuery), ImGuiInputTextFlags_EnterReturnsTrue)) {
        currentPage = 1;
        loadResources();
    }
    ImGui::SameLine();

    GUI::ImageButtonNormal(IconGUI::SEARCH, "Search", [&] {
        currentPage = 1;
        loadResources();
    });

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20);

    // Type filter
    ImGui::AlignTextToFramePadding(); // Centrar verticalmente
    ImGui::Text("Type:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    const char* types[] = { "All", "Scripts", "Shaders" };
    if (ImGui::Combo("##type", &selectedType, types, IM_ARRAYSIZE(types))) {
        currentPage = 1;
        loadResources();
    }

    ImGui::SameLine();

    // Refresh button
    GUI::ImageButtonNormal(IconGUI::CLEAR_FILTERS, "Clear filters", [&] {
        loadResources();
    });
}

void GUIAddonResourceHub::renderResourceList() {
    if (isLoadingResources) {
        ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Loading resources...");
        return;
    }
    
    if (resources.empty()) {
        Drawable::WarningMessage("No resources found. Try searching or change filters.");
        return;
    }
    
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f, 8.0f));

    if (ImGui::BeginTable("ResourcesTable", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 350))) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 60);
        ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Author", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Rating", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Created", ImGuiTableColumnFlags_WidthFixed, 90);
        ImGui::TableHeadersRow();

        float rowHeight = 24.0f;
        float textOffsetY = (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
        ImVec2 starSize = ImVec2(12, 12);
        float starOffsetY = (rowHeight - starSize.y) * 0.5f;
        ImVec2 iconSize = GUIType::Sizes::ICON_SIZE_MENUS;
        float iconOffsetY = (rowHeight - iconSize.y) * 0.5f;

        for (size_t i = 0; i < resources.size(); i++) {
            const ResourceInfo& res = resources[i];

            ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);

            // Name (clickable)
            ImGui::TableSetColumnIndex(0);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + textOffsetY);
            if (ImGui::Selectable(res.name.c_str(), selectedResourceIndex == (int)i, ImGuiSelectableFlags_SpanAllColumns)) {
                selectedResourceIndex = i;
                loadResourceDetail(res.id);
            }

            // Type
            ImGui::TableSetColumnIndex(1);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + textOffsetY);
            if (res.type == "script") {
                ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Script");
            } else {
                ImGui::TextColored(ImVec4(0.4f, 0.7f, 1.0f, 1.0f), "Shader");
            }

            // Category
            ImGui::TableSetColumnIndex(2);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + textOffsetY);
            ImGui::Text("%s", res.type == "script" ? res.scriptType.c_str() : res.shaderType.c_str());

            // Author
            ImGui::TableSetColumnIndex(3);
            float cursorY = ImGui::GetCursorPosY();
            ImGui::SetCursorPosY(cursorY + iconOffsetY);
            ImGui::Image(FileSystemGUI::Icon(IconGUI::HUB_ASSET_AUTHOR), iconSize);
            ImGui::SameLine();
            ImGui::SetCursorPosY(cursorY + textOffsetY);
            ImGui::Text("%s", res.author.c_str());

            // Rating
            ImGui::TableSetColumnIndex(4);
            {
                auto starOn = FileSystemGUI::Icon(IconGUI::STAR_ON);
                auto starOff = FileSystemGUI::Icon(IconGUI::STAR_OFF);
                float baseCursorY = ImGui::GetCursorPosY();

                for (int s = 0; s < 5; s++) {
                    if (s > 0) ImGui::SameLine(0, 1);
                    ImGui::SetCursorPosY(baseCursorY + starOffsetY);
                    if (s < (int)res.rating) {
                        ImGui::Image(starOn, starSize);
                    } else {
                        ImGui::Image(starOff, starSize);
                    }
                }
                ImGui::SameLine();
                ImGui::SetCursorPosY(baseCursorY + textOffsetY);
                ImGui::Text("(%d)", res.ratingCount);
            }

            // Created date
            ImGui::TableSetColumnIndex(5);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + textOffsetY);
            if (!res.createdAt.empty()) {
                std::string dateOnly = res.createdAt.length() >= 10 ? res.createdAt.substr(0, 10) : res.createdAt;
                ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "%s", dateOnly.c_str());
                if (ImGui::IsItemHovered() && !res.updatedAt.empty()) {
                    ImGui::SetTooltip("Updated: %s", res.updatedAt.c_str());
                }
            }
        }

        ImGui::EndTable();
    }

    ImGui::PopStyleVar();
}

void GUIAddonResourceHub::performLogin()
{
    if (strlen(username) == 0 || strlen(password) == 0) {
        loginError = "Please enter username and password";
        return;
    }
    
    isLoggingIn = true;
    loginError = "";
    
    if (client->login(username, password)) {
        isLoggedIn = true;
        showLoginWindow = false;
        showBrowserWindow = true;
        isLoggingIn = false;
        
        // Clear password
        std::memset(password, 0, sizeof(password));
        
        // Load initial resources
        loadResources();
    } else {
        loginError = client->getLastError().empty() ? "Could not log in" : client->getLastError();
        isLoggingIn = false;
    }
}

void GUIAddonResourceHub::performLogout()
{
    client->logout();
    isLoggedIn = false;
    showBrowserWindow = false;
    resources.clear();
    clearResourceDetail();
    
    std::memset(username, 0, sizeof(username));
    std::memset(password, 0, sizeof(password));
}

void GUIAddonResourceHub::loadResources()
{
    isLoadingResources = true;
    resources.clear();
    
    const char* typeFilter = "all";
    if (selectedType == 1) typeFilter = "script";
    else if (selectedType == 2) typeFilter = "shader";
    
    cJSON* result = client->getResources(currentPage, 9, searchQuery, typeFilter, "all");
    
    if (result) {
        parseResourcesFromJSON(result);
        
        // Get total pages
        cJSON* totalPagesItem = cJSON_GetObjectItem(result, "totalPages");
        if (totalPagesItem) {
            totalPages = totalPagesItem->valueint;
        }
        
        cJSON_Delete(result);
    } else {
        loginError = client->getLastError();
    }
    
    isLoadingResources = false;
}

void GUIAddonResourceHub::loadResourceDetail(int resourceId) {
    clearResourceDetail();
    
    selectedResourceDetail = client->getResource(resourceId);
    
    if (selectedResourceDetail) {
        showResourceDetail = true;
    }
}

void GUIAddonResourceHub::parseResourcesFromJSON(cJSON* json) {
    cJSON* resourcesArray = cJSON_GetObjectItem(json, "resources");
    
    if (!resourcesArray || !cJSON_IsArray(resourcesArray)) {
        return;
    }
    
    int count = cJSON_GetArraySize(resourcesArray);
    
    for (int i = 0; i < count; i++) {
        cJSON* item = cJSON_GetArrayItem(resourcesArray, i);
        
        ResourceInfo info{};
        info.id = -1;
        
        cJSON* id = cJSON_GetObjectItem(item, "id");
        cJSON* name = cJSON_GetObjectItem(item, "name");
        cJSON* description = cJSON_GetObjectItem(item, "description");
        cJSON* type = cJSON_GetObjectItem(item, "type");
        cJSON* author = cJSON_GetObjectItem(item, "author");
        cJSON* rating = cJSON_GetObjectItem(item, "average_rating");
        cJSON* ratingCount = cJSON_GetObjectItem(item, "rating_count");
        cJSON* scriptType = cJSON_GetObjectItem(item, "script_type");
        cJSON* shaderType = cJSON_GetObjectItem(item, "shader_type");
        cJSON* createdAt = cJSON_GetObjectItem(item, "created_at");
        cJSON* updatedAt = cJSON_GetObjectItem(item, "updated_at");

        if (id && cJSON_IsNumber(id)) info.id = id->valueint;
        if (name && cJSON_IsString(name)) info.name = name->valuestring;
        if (description && cJSON_IsString(description)) info.description = description->valuestring;
        if (type && cJSON_IsString(type)) info.type = type->valuestring;
        if (author && cJSON_IsString(author)) info.author = author->valuestring;
        if (rating && cJSON_IsNumber(rating)) info.rating = rating->valuedouble;
        if (ratingCount && cJSON_IsNumber(ratingCount)) info.ratingCount = ratingCount->valueint;
        if (scriptType && cJSON_IsString(scriptType)) info.scriptType = scriptType->valuestring;
        if (shaderType && cJSON_IsString(shaderType)) info.shaderType = shaderType->valuestring;
        if (createdAt && cJSON_IsString(createdAt)) info.createdAt = createdAt->valuestring;
        if (updatedAt && cJSON_IsString(updatedAt)) info.updatedAt = updatedAt->valuestring;
        
        resources.push_back(info);
    }
}

void GUIAddonResourceHub::clearResourceDetail() {
    if (selectedResourceDetail) {
        cJSON_Delete(selectedResourceDetail);
        selectedResourceDetail = nullptr;
    }
    showResourceDetail = false;
}

void GUIAddonResourceHub::renderResourceDetail() {
    if (!selectedResourceDetail) return;

    ImGui::SetNextWindowSize(ImVec2(700, 600), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.99f);

    if (ImGui::Begin("Resource Details", &showResourceDetail,  ImGuiWindowFlags_NoDocking)) {
        cJSON* name = cJSON_GetObjectItem(selectedResourceDetail, "name");
        cJSON* description = cJSON_GetObjectItem(selectedResourceDetail, "description");
        cJSON* type = cJSON_GetObjectItem(selectedResourceDetail, "type");
        cJSON* author = cJSON_GetObjectItem(selectedResourceDetail, "author");
        cJSON* rating = cJSON_GetObjectItem(selectedResourceDetail, "average_rating");
        cJSON* ratingCount = cJSON_GetObjectItem(selectedResourceDetail, "rating_count");
        cJSON* files = cJSON_GetObjectItem(selectedResourceDetail, "files");
        cJSON* id = cJSON_GetObjectItem(selectedResourceDetail, "id");
        cJSON* createdAt = cJSON_GetObjectItem(selectedResourceDetail, "created_at");
        cJSON* updatedAt = cJSON_GetObjectItem(selectedResourceDetail, "updated_at");

        // Title
        if (name) {
            ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), "%s", name->valuestring);
            ImGui::SameLine();
            ImGui::Text("by");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "<%s>",
                               cJSON_IsString(author) && author->valuestring ? author->valuestring : "?");

        }
        ImGui::Separator();
        ImGui::Spacing();

        // Type and author
        ImGui::Text("Type:");
        ImGui::SameLine();
        if (cJSON_IsString(type) && type->valuestring) {
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "%s", type->valuestring);
        }

        ImGui::Spacing();

        if (rating && ratingCount) {
            float ratingValue = static_cast<float>(rating->valuedouble);
            auto starOn = FileSystemGUI::Icon(IconGUI::STAR_ON);
            auto starOff = FileSystemGUI::Icon(IconGUI::STAR_OFF);

            // Tamaño de las estrellas (ajusta según tus imágenes)
            ImVec2 starSize = ImVec2(16, 16);  // o GUIType::Sizes::ICON_SIZE_MENUS

            // Mostrar estrellas visuales
            for (int i = 0; i < 5; i++) {
                if (i > 0) ImGui::SameLine();

                if (i < (int)ratingValue) {
                    ImGui::Image(starOn, starSize);
                } else {
                    ImGui::Image(starOff, starSize);
                }
            }

            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "(%d ratings)", ratingCount->valueint);
        }

        ImGui::Spacing();

        // Dates
        if (createdAt && cJSON_IsString(createdAt)) {
            ImGui::Text("Created:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.6f, 0.8f, 0.6f, 1.0f), "%s", createdAt->valuestring);
        }
        if (updatedAt && cJSON_IsString(updatedAt)) {
            ImGui::SameLine();
            ImGui::Text("  |  Updated:");
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.6f, 1.0f), "%s", updatedAt->valuestring);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Description
        ImGui::Text("Description:");
        ImGui::Spacing();
        if (cJSON_IsString(description) && description->valuestring) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.9f, 0.9f, 1.0f));
            ImGui::TextWrapped("%s", description->valuestring);
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Separator();

        // Helper lambda para renderizar fila de archivo
        auto renderFileRow = [&](const std::string& fname, int index) {
            ImGui::TableNextRow();

            // Columna: Nombre del archivo
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s", fname.c_str());

            // Columna: Botón de descarga
            ImGui::TableSetColumnIndex(1);

            const int resourceId = id ? id->valueint : -1;
            const std::string buttonId = "##download_" + std::to_string(index);
            const DownloadState state = getDownload(DownloadKey(resourceId, fname));

            if (state.status == DownloadState::DOWNLOADING) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
                ImGui::Button("Downloading...", ImVec2(-FLT_MIN, 0));
                ImGui::PopStyleColor();

            } else if (state.status == DownloadState::DONE) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.7f, 0.0f, 1.0f));
                ImGui::Button("Downloaded", ImVec2(-FLT_MIN, 0));
                ImGui::PopStyleColor();

            } else if (state.status == DownloadState::FAILED) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.0f, 0.0f, 1.0f));
                ImGui::Button(("Error" + buttonId).c_str(), ImVec2(50, 0));
                ImGui::PopStyleColor();

                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", state.error.c_str());
                }

                ImGui::SameLine();
                if (ImGui::SmallButton(("Retry" + buttonId).c_str())) {
                    downloadFile(resourceId, fname);
                }

            } else {
                GUI::ImageButtonNormal(IconGUI::DOWNLOAD_RESOURCE, "Download file", [&, fname, resourceId] {
                    downloadFile(resourceId, fname);
                });
            }
        };

        // Files list with individual download buttons
        bool hasFiles = false;

        // Caso 1: Array de archivos (scripts)
        if (files && cJSON_IsArray(files)) {
            int fileCount = cJSON_GetArraySize(files);
            if (fileCount > 0) {
                hasFiles = true;

                // Download All button
                if (fileCount > 1) {
                    if (downloadingAll) {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
                        ImGui::Button("Downloading...", ImVec2(150, 0));
                        ImGui::PopStyleColor();
                    } else {
                        GUI::ImageButtonNormal(IconGUI::DOWNLOAD_ALL_RESOURCE, "Download ALL", [&] {
                            downloadAllFiles(id->valueint, files);
                        });
                    }
                    ImGui::Spacing();
                }

                ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f, 8.0f));
                if (ImGui::BeginTable("FilesTable", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 200))) {
                    ImGui::TableSetupColumn("Filename", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed);

                    for (int i = 0; i < fileCount; i++) {
                        cJSON* file = cJSON_GetArrayItem(files, i);
                        cJSON* filename = cJSON_GetObjectItem(file, "filename");

                        if (filename) {
                            renderFileRow(filename->valuestring, i);
                        }
                    }

                    ImGui::EndTable();
                }
                ImGui::PopStyleVar();
            }
        }

        if (!hasFiles) {
            ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "No files available");
        } else {
            ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "Saved in: %s", currentDownloadTarget().folder.c_str());
        }

        ImGui::Spacing();

        // ============================================
        // RATING
        // ============================================

        static int userRating = 5;
        ImGui::Text("Rate this resource:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        ImGui::SliderInt("##rating", &userRating, 1, 5, "%d stars");
        ImGui::SameLine();
        GUI::ImageButtonNormal(IconGUI::HUB_ASSET_SUBMIT_RATING, "Submit rating", [&, id] {
            if (id) {
                if (client->rateResource(id->valueint, userRating)) {
                    LOG_MESSAGE("[Hub] Rating submitted");
                    loadResourceDetail(id->valueint);  // Reload to see updated rating
                } else {
                    LOG_ERROR("[Hub] Could not submit the rating: %s", client->getLastError().c_str());
                }
            }
        });

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Close button
        float buttonWidth = 75.0f;
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - buttonWidth - ImGui::GetStyle().WindowPadding.x);

        GUI::ImageButtonNormal(IconGUI::CANCEL, "Close", [&] {
            showResourceDetail = false;
        });
    }
    ImGui::End();
}

// ============================================
// DESCARGAS
// ============================================

std::string GUIAddonResourceHub::DownloadKey(int resourceId, const std::string& filename) {
    return std::to_string(resourceId) + "/" + filename;
}

GUIAddonResourceHub::DownloadState GUIAddonResourceHub::getDownload(const std::string& key) {
    std::lock_guard<std::mutex> lock(downloadsMutex);
    auto it = downloads.find(key);
    return it == downloads.end() ? DownloadState{} : it->second;
}

void GUIAddonResourceHub::setDownload(const std::string& key, DownloadState::Status status, const std::string& error) {
    std::lock_guard<std::mutex> lock(downloadsMutex);
    downloads[key].status = status;
    downloads[key].error = error;
}

// Carpeta y tipo de instalación según el recurso abierto (solo desde el hilo de la GUI)
GUIAddonResourceHub::DownloadTarget GUIAddonResourceHub::currentDownloadTarget() const {
    DownloadTarget target;
    target.folder = Config::get()->DOWNLOADS_FOLDER;

    if (!selectedResourceDetail) return target;

    cJSON* type = cJSON_GetObjectItem(selectedResourceDetail, "type");
    if (!cJSON_IsString(type) || !type->valuestring) return target;

    target.resourceType = type->valuestring;
    if (target.resourceType == "script") {
        target.folder = Config::get()->DOWNLOADS_SCRIPTS_FOLDER;
        cJSON* sub = cJSON_GetObjectItem(selectedResourceDetail, "script_type");
        if (cJSON_IsString(sub) && sub->valuestring) target.subType = sub->valuestring;
    } else if (target.resourceType == "shader") {
        target.folder = Config::get()->DOWNLOADS_SHADERS_FOLDER;
        cJSON* sub = cJSON_GetObjectItem(selectedResourceDetail, "shader_type");
        if (cJSON_IsString(sub) && sub->valuestring) target.subType = sub->valuestring;
    }
    return target;
}

// Los hilos terminados se recogen cuando ya no queda ninguna descarga activa
void GUIAddonResourceHub::reapFinishedThreads() {
    if (activeDownloads > 0) return;
    for (auto& t : downloadThreads) {
        if (t.joinable()) t.join();
    }
    downloadThreads.clear();
}

// El motor solo lista scripts y shaders que tengan su .json: tras descargar un fichero se genera el que falte
void GUIAddonResourceHub::InstallDownloaded(const DownloadTarget& target, const std::string& savedPath) {
    namespace fs = std::filesystem;
    const fs::path saved(savedPath);
    const std::string ext = saved.extension().string();
    const std::string base = saved.stem().string();
    const std::string folder = saved.parent_path().string() + "/";
    const std::string typesPath = folder + base + ".json";

    if (Tools::FileExists(typesPath.c_str())) return;       // no se pisa un .json existente

    if (target.resourceType == "script" && ext == ".lua") {
        const ScriptType type = target.subType == "Global" ? SCRIPT_GLOBAL : SCRIPT_OBJECT;
        cJSON* json = ComponentScripting::CreateEmptyTypesFileJSON(
            base, FilePath::ScriptFile(folder + base + ".lua"), FilePath::TypesFile(typesPath), type
        );
        char* text = cJSON_Print(json);
        Tools::WriteToFile(typesPath, text);
        free(text);
        cJSON_Delete(json);
        LOG_MESSAGE("[Hub] Script '%s' ready: %s", base.c_str(), typesPath.c_str());
        return;
    }

    // Shaders de código: necesitan el par .vs/.fs y un .json con el tipo; los de nodos no se instalan solos
    if (target.resourceType == "shader" && (ext == ".vs" || ext == ".fs")) {
        const std::string vs = folder + base + ".vs";
        const std::string fs = folder + base + ".fs";
        if (!Tools::FileExists(vs.c_str()) || !Tools::FileExists(fs.c_str())) return;   // falta la otra mitad

        std::string type;
        if (target.subType == "CodeMesh3D") type = "Mesh3D";
        else if (target.subType == "CodePostprocessing") type = "Postprocessing";
        else return;

        cJSON* json = cJSON_CreateObject();
        cJSON_AddStringToObject(json, "name", base.c_str());
        cJSON_AddStringToObject(json, "type", type.c_str());
        cJSON_AddStringToObject(json, "vsFile", vs.c_str());
        cJSON_AddStringToObject(json, "fsFile", fs.c_str());
        cJSON_AddStringToObject(json, "typesFile", typesPath.c_str());
        cJSON_AddArrayToObject(json, "types");
        char* text = cJSON_Print(json);
        Tools::WriteToFile(typesPath, text);
        free(text);
        cJSON_Delete(json);
        LOG_MESSAGE("[Hub] Shader '%s' ready: %s", base.c_str(), typesPath.c_str());
    }
}

// Descarga un fichero y lo instala. Corre en un hilo: no toca la GUI ni los cJSON de la ventana.
bool GUIAddonResourceHub::downloadOne(int resourceId, const std::string& filename, const DownloadTarget& target) {
    const std::string key = DownloadKey(resourceId, filename);

    const std::string safeName = ResourceHubClient::sanitizeFileName(filename);
    if (safeName.empty()) {
        setDownload(key, DownloadState::FAILED, "Invalid file name");
        return false;
    }

    // El hub guarda los shaders como .vert/.frag; el motor usa .vs/.fs
    std::string savedName = safeName;
    if (target.resourceType == "shader") {
        const std::filesystem::path p(safeName);
        if (p.extension() == ".vert") savedName = p.stem().string() + ".vs";
        else if (p.extension() == ".frag") savedName = p.stem().string() + ".fs";
    }

    setDownload(key, DownloadState::DOWNLOADING);

    const std::string outputPath = target.folder + savedName;
    if (!client->downloadResourceFile(resourceId, safeName, outputPath)) {
        setDownload(key, DownloadState::FAILED, "Download failed. Check the log for details.");
        return false;
    }

    InstallDownloaded(target, outputPath);
    setDownload(key, DownloadState::DONE);
    return true;
}

void GUIAddonResourceHub::downloadFile(int resourceId, const std::string& filename) {
    reapFinishedThreads();
    client->resetCancel();

    const DownloadTarget target = currentDownloadTarget();
    setDownload(DownloadKey(resourceId, filename), DownloadState::DOWNLOADING);

    activeDownloads++;
    downloadThreads.emplace_back([this, resourceId, filename, target]() {
        downloadOne(resourceId, filename, target);
        activeDownloads--;
    });
}

void GUIAddonResourceHub::downloadAllFiles(int resourceId, cJSON* files) {
    if (!files || !cJSON_IsArray(files)) return;

    // Los nombres se copian aquí: el cJSON del detalle puede liberarse mientras el hilo trabaja
    std::vector<std::string> names;
    const int fileCount = cJSON_GetArraySize(files);
    for (int i = 0; i < fileCount; i++) {
        cJSON* filename = cJSON_GetObjectItem(cJSON_GetArrayItem(files, i), "filename");
        if (cJSON_IsString(filename) && filename->valuestring) names.emplace_back(filename->valuestring);
    }
    if (names.empty()) return;

    reapFinishedThreads();
    client->resetCancel();

    const DownloadTarget target = currentDownloadTarget();
    for (const auto& name : names) {
        setDownload(DownloadKey(resourceId, name), DownloadState::DOWNLOADING);
    }

    downloadingAll = true;
    activeDownloads++;
    downloadThreads.emplace_back([this, resourceId, names, target]() {
        for (const auto& name : names) {
            downloadOne(resourceId, name, target);
        }
        downloadingAll = false;
        activeDownloads--;
        LOG_MESSAGE("[Hub] All downloads finished (%d files)", (int) names.size());
    });
}
