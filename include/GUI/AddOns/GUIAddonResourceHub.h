/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef BRAKEZA3D_GUIADDONRESOURCEHUB_H
#define BRAKEZA3D_GUIADDONRESOURCEHUB_H


#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../Config.h"
#include "../../HttpClient/ResourceHubClient.h"

class GUIAddonResourceHub {
private:
    ResourceHubClient* client;
    
    // Estado de autenticación
    bool isLoggedIn;
    bool showLoginWindow;
    bool showBrowserWindow;
    
    // Formulario de login
    char username[128];
    char password[128];
    std::string loginError;
    bool isLoggingIn;
    
    // Búsqueda y filtros
    char searchQuery[256];
    int selectedType;  // 0=all, 1=script, 2=shader
    int selectedCategory;  // 0=all, 1=local, 2=global, etc
    int currentPage;
    int totalPages;
    
    // Recursos
    struct ResourceInfo {
        int id;
        std::string name;
        std::string description;
        std::string type;
        std::string author;
        float rating;
        int ratingCount;
        std::string scriptType;
        std::string shaderType;
        std::string createdAt;
        std::string updatedAt;
    };
    
    std::vector<ResourceInfo> resources;
    int selectedResourceIndex;
    bool isLoadingResources;
    
    // Detalle de recurso
    cJSON* selectedResourceDetail;
    bool showResourceDetail;


    // Descargas. La clave es "<idRecurso>/<fichero>" (dos recursos pueden tener un fichero con el mismo nombre).
    // Los hilos de descarga escriben el estado y la GUI lo lee: todo acceso pasa por downloadsMutex.
    struct DownloadState {
        enum Status { IDLE, DOWNLOADING, DONE, FAILED } status = IDLE;
        std::string error;
    };

    // A dónde van los ficheros de un recurso y cómo se instalan (se calcula en el hilo de la GUI)
    struct DownloadTarget {
        std::string folder;         // carpeta de destino, con "/" final
        std::string resourceType;   // "script" | "shader"
        std::string subType;        // script_type / shader_type del recurso
    };

    std::map<std::string, DownloadState> downloads;
    std::mutex downloadsMutex;
    std::vector<std::thread> downloadThreads;
    std::atomic<int> activeDownloads{0};
    std::atomic<bool> downloadingAll{false};

    static std::string DownloadKey(int resourceId, const std::string& filename);
    DownloadState getDownload(const std::string& key);
    void setDownload(const std::string& key, DownloadState::Status status, const std::string& error = "");
    DownloadTarget currentDownloadTarget() const;
    void reapFinishedThreads();
    bool downloadOne(int resourceId, const std::string& filename, const DownloadTarget& target);
    static void InstallDownloaded(const DownloadTarget& target, const std::string& savedPath);

    // Métodos privados
    void renderLoginWindow();
    void renderBrowserWindow();
    void renderResourceList();
    void renderResourceDetail();
    void renderSearchFilters();
    
    void performLogin();

    void loadResources();
    void loadResourceDetail(int resourceId);
    void parseResourcesFromJSON(cJSON* json);
    void clearResourceDetail();

public:
    GUIAddonResourceHub();
    ~GUIAddonResourceHub();

    void render();
    void performLogout();
    void showLogin();
    void showBrowser();
    [[nodiscard]] bool isAuthenticated() const { return isLoggedIn; }

    void downloadFile(int resourceId, const std::string& filename);
    void downloadAllFiles(int resourceId, cJSON* files);
};

#endif //BRAKEZA3D_GUIADDONRESOURCEHUB_H
