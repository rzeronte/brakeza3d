/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef RESOURCE_HUB_CLIENT_H
#define RESOURCE_HUB_CLIENT_H

#include <atomic>
#include <string>
#include <vector>
#include <map>
#include <utility>
#include <curl/curl.h>
#include "../Misc/cJSON.h"

// Cliente HTTP del Assets Hub (api.brakeza.com). Un cliente se usa desde el hilo de la GUI; las
// descargas (downloadResourceFile) usan su propio handle de curl y pueden lanzarse desde otros hilos.
class ResourceHubClient {
private:
    using FormFiles = std::vector<std::pair<std::string, std::string>>;   // (campo, ruta); un campo puede repetirse

    std::string baseUrl;
    std::string accessToken;
    std::string refreshToken;
    std::string lastError;                  // Último error legible (mensaje del servidor o de red)
    CURL* curl;
    std::atomic<bool> cancelRequested{false};

    static size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* userp);
    static int ProgressCallback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow);

    struct HttpResponse {
        int statusCode = 0;
        std::string body;
    };

    // Opciones comunes: TLS verificado (almacén del sistema), timeouts, redirecciones y User-Agent
    static void applyCommonOptions(CURL* handle, long timeoutSeconds);

    HttpResponse performRequest(const std::string& method, const std::string& endpoint,
                                const std::string& body, bool includeAuth);
    HttpResponse performUpload(const std::string& endpoint,
                               const std::map<std::string, std::string>& fields,
                               const FormFiles& files);

    // Con includeAuth, un 401 se intenta resolver una vez renovando el access token
    HttpResponse makeRequest(const std::string& method, const std::string& endpoint,
                             const std::string& body = "", bool includeAuth = true);
    HttpResponse uploadMultipart(const std::string& endpoint,
                                 const std::map<std::string, std::string>& fields,
                                 const FormFiles& files);

    void setErrorFromResponse(const HttpResponse& response);
    bool storeTokens(const std::string& body, bool requireUser);

public:
    explicit ResourceHubClient(const std::string& baseUrl = "http://localhost:3000");
    ~ResourceHubClient();

    // Autenticación
    bool login(const std::string& username, const std::string& password);
    bool registerUser(const std::string& username, const std::string& email, const std::string& password);
    void logout();
    bool refreshAccessToken();

    // Recursos (el cJSON devuelto lo libera quien lo recibe con cJSON_Delete)
    cJSON* getResources(int page = 1, int limit = 9, const std::string& search = "",
                       const std::string& type = "all", const std::string& category = "all");
    cJSON* getResource(int id);
    cJSON* getMyResources();

    // Upload de recursos
    bool uploadScript(const std::string& name, const std::string& description,
                     const std::string& scriptType, const std::vector<std::string>& luaFiles);
    bool uploadShader(const std::string& name, const std::string& description,
                     const std::string& shaderType, const std::string& vertexFile,
                     const std::string& fragmentFile);

    // Valoraciones
    bool rateResource(int resourceId, int rating);

    // Descarga a disco. filename es el nombre que da el servidor: se rechaza si no es un nombre simple.
    // Escribe en <outputPath>.part y lo renombra al terminar, así nunca queda un fichero a medias.
    bool downloadResourceFile(int resourceId, const std::string& filename, const std::string& outputPath);

    // Aborta las descargas en curso (al cerrar el editor). Las siguientes peticiones vuelven a funcionar.
    void cancelDownloads() { cancelRequested = true; }
    void resetCancel() { cancelRequested = false; }

    // Devuelve un nombre de fichero seguro (sin rutas ni caracteres de control) o "" si no lo es
    static std::string sanitizeFileName(const std::string& name);

    [[nodiscard]] bool isAuthenticated() const { return !accessToken.empty(); }
    [[nodiscard]] const std::string& getLastError() const { return lastError; }
    [[nodiscard]] std::string getAccessToken() const { return accessToken; }
};

#endif // RESOURCE_HUB_CLIENT_H
