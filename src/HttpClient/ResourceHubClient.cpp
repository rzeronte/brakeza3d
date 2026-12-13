/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/HttpClient/ResourceHubClient.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include "../../include/Misc/Logging.h"

namespace {

// Codificación porcentual (RFC 3986) para valores de query y segmentos de ruta
std::string UrlEncode(const std::string& value)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char) c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

size_t WriteFileCallback(void* ptr, size_t size, size_t nmemb, FILE* stream)
{
    return fwrite(ptr, size, nmemb, stream);
}

constexpr long HTTP_TIMEOUT_SECONDS = 30;      // API (login, listados, valoraciones)
constexpr long UPLOAD_TIMEOUT_SECONDS = 120;   // subida de ficheros
constexpr long DOWNLOAD_TIMEOUT_SECONDS = 120; // descarga de un fichero (el servidor limita a 5 MB)

} // namespace

ResourceHubClient::ResourceHubClient(const std::string& baseUrl)
    : baseUrl(baseUrl), curl(nullptr)
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
    curl = curl_easy_init();
}

ResourceHubClient::~ResourceHubClient()
{
    if (curl) {
        curl_easy_cleanup(curl);
    }
    curl_global_cleanup();
}

size_t ResourceHubClient::WriteCallback(void* contents, size_t size, size_t nmemb, std::string* userp)
{
    const size_t totalSize = size * nmemb;
    userp->append((char*) contents, totalSize);
    return totalSize;
}

int ResourceHubClient::ProgressCallback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    auto* self = static_cast<ResourceHubClient*>(clientp);
    return self->cancelRequested ? 1 : 0;      // distinto de 0 aborta la transferencia
}

void ResourceHubClient::applyCommonOptions(CURL* handle, long timeoutSeconds)
{
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, timeoutSeconds);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);                 // necesario con timeouts en hilos
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "Brakeza3D");

    // El certificado del servidor se verifica siempre
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef CURLSSLOPT_NATIVE_CA
    // Usa el almacén de certificados del sistema (en Windows no hay un fichero de CAs junto al exe)
    curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, (long) CURLSSLOPT_NATIVE_CA);
#endif
}

std::string ResourceHubClient::sanitizeFileName(const std::string& name)
{
    if (name.empty() || name.size() > 200) return "";
    if (name == "." || name == "..") return "";

    for (unsigned char c : name) {
        if (c < 32 || c == 127) return "";                              // control
        if (c == '/' || c == '\\' || c == ':') return "";               // rutas, unidades, streams NTFS
        if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*') return "";
    }
    if (name.find("..") != std::string::npos) return "";
    if (name.front() == ' ' || name.back() == ' ' || name.back() == '.') return "";   // Windows los recorta
    return name;
}

void ResourceHubClient::setErrorFromResponse(const HttpResponse& response)
{
    if (response.statusCode <= 0) {
        lastError = "Cannot reach the Assets Hub (" + response.body + ")";
        return;
    }

    lastError = "Hub error " + std::to_string(response.statusCode);
    if (cJSON* json = cJSON_Parse(response.body.c_str())) {
        cJSON* error = cJSON_GetObjectItem(json, "error");
        cJSON* message = cJSON_GetObjectItem(json, "message");
        if (cJSON_IsString(error) && error->valuestring) {
            lastError = error->valuestring;
        } else if (cJSON_IsString(message) && message->valuestring) {
            lastError = message->valuestring;
        }
        cJSON_Delete(json);
    }
}

ResourceHubClient::HttpResponse ResourceHubClient::performRequest(
    const std::string& method, const std::string& endpoint, const std::string& body, bool includeAuth)
{
    HttpResponse response;
    std::string readBuffer;

    if (!curl) {
        response.statusCode = -1;
        response.body = "CURL not initialized";
        return response;
    }

    curl_easy_reset(curl);      // el handle se reutiliza: sin esto un DELETE o un MIMEPOST anterior se queda pegado
    applyCommonOptions(curl, HTTP_TIMEOUT_SECONDS);
    curl_easy_setopt(curl, CURLOPT_URL, (baseUrl + endpoint).c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &readBuffer);

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    if (includeAuth && !accessToken.empty()) {
        const std::string authHeader = "Authorization: Bearer " + accessToken;
        headers = curl_slist_append(headers, authHeader.c_str());
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    if (method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long) body.size());
        curl_easy_setopt(curl, CURLOPT_COPYPOSTFIELDS, body.c_str());
    } else if (method == "DELETE") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
    } else {
        curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    }

    const CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        response.statusCode = -1;
        response.body = curl_easy_strerror(res);
    } else {
        long httpCode = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
        response.statusCode = (int) httpCode;
        response.body = readBuffer;
    }

    curl_slist_free_all(headers);
    return response;
}

ResourceHubClient::HttpResponse ResourceHubClient::makeRequest(
    const std::string& method, const std::string& endpoint, const std::string& body, bool includeAuth)
{
    HttpResponse response = performRequest(method, endpoint, body, includeAuth);

    // El access token dura 15 minutos: si ha caducado se renueva con el refresh token y se reintenta una vez
    if (response.statusCode == 401 && includeAuth && !refreshToken.empty()) {
        if (refreshAccessToken()) {
            response = performRequest(method, endpoint, body, includeAuth);
        }
    }
    return response;
}

ResourceHubClient::HttpResponse ResourceHubClient::performUpload(
    const std::string& endpoint, const std::map<std::string, std::string>& fields, const FormFiles& files)
{
    HttpResponse response;
    std::string readBuffer;

    if (!curl) {
        response.statusCode = -1;
        response.body = "CURL not initialized";
        return response;
    }

    curl_easy_reset(curl);
    applyCommonOptions(curl, UPLOAD_TIMEOUT_SECONDS);
    curl_easy_setopt(curl, CURLOPT_URL, (baseUrl + endpoint).c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &readBuffer);

    curl_mime* form = curl_mime_init(curl);

    for (const auto& field : fields) {
        curl_mimepart* part = curl_mime_addpart(form);
        curl_mime_name(part, field.first.c_str());
        curl_mime_data(part, field.second.c_str(), CURL_ZERO_TERMINATED);
    }
    for (const auto& file : files) {
        curl_mimepart* part = curl_mime_addpart(form);
        curl_mime_name(part, file.first.c_str());
        curl_mime_filedata(part, file.second.c_str());
    }
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);

    struct curl_slist* headers = nullptr;
    if (!accessToken.empty()) {
        const std::string authHeader = "Authorization: Bearer " + accessToken;
        headers = curl_slist_append(headers, authHeader.c_str());
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    const CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        response.statusCode = -1;
        response.body = curl_easy_strerror(res);
    } else {
        long httpCode = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
        response.statusCode = (int) httpCode;
        response.body = readBuffer;
    }

    curl_mime_free(form);
    curl_slist_free_all(headers);
    return response;
}

ResourceHubClient::HttpResponse ResourceHubClient::uploadMultipart(
    const std::string& endpoint, const std::map<std::string, std::string>& fields, const FormFiles& files)
{
    HttpResponse response = performUpload(endpoint, fields, files);

    if (response.statusCode == 401 && !refreshToken.empty()) {
        if (refreshAccessToken()) {
            response = performUpload(endpoint, fields, files);
        }
    }
    return response;
}

// Lee accessToken/refreshToken de una respuesta de login o registro
bool ResourceHubClient::storeTokens(const std::string& body, bool requireUser)
{
    cJSON* json = cJSON_Parse(body.c_str());
    if (!json) return false;

    cJSON* access = cJSON_GetObjectItem(json, "accessToken");
    cJSON* refresh = cJSON_GetObjectItem(json, "refreshToken");
    cJSON* user = cJSON_GetObjectItem(json, "user");

    const bool ok = cJSON_IsString(access) && access->valuestring &&
                    cJSON_IsString(refresh) && refresh->valuestring &&
                    (!requireUser || user);
    if (ok) {
        accessToken = access->valuestring;
        refreshToken = refresh->valuestring;

        cJSON* name = user ? cJSON_GetObjectItem(user, "username") : nullptr;
        if (cJSON_IsString(name) && name->valuestring) {
            LOG_MESSAGE("[Hub] Logged in as %s", name->valuestring);
        }
    }
    cJSON_Delete(json);
    return ok;
}

// Autenticación

bool ResourceHubClient::login(const std::string& username, const std::string& password)
{
    lastError.clear();

    cJSON* requestJson = cJSON_CreateObject();
    cJSON_AddStringToObject(requestJson, "username", username.c_str());
    cJSON_AddStringToObject(requestJson, "password", password.c_str());
    char* requestBody = cJSON_PrintUnformatted(requestJson);
    cJSON_Delete(requestJson);

    const HttpResponse response = makeRequest("POST", "/api/auth/login", requestBody, false);
    free(requestBody);

    if (response.statusCode == 200) {
        if (storeTokens(response.body, true)) {
            return true;
        }
        lastError = "Unexpected response from the Assets Hub";
        LOG_ERROR("[Hub] Login: could not read the tokens from the response");
        return false;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Login failed (%d): %s", response.statusCode, lastError.c_str());
    return false;
}

bool ResourceHubClient::registerUser(const std::string& username, const std::string& email, const std::string& password)
{
    lastError.clear();

    cJSON* requestJson = cJSON_CreateObject();
    cJSON_AddStringToObject(requestJson, "username", username.c_str());
    cJSON_AddStringToObject(requestJson, "email", email.c_str());
    cJSON_AddStringToObject(requestJson, "password", password.c_str());
    char* requestBody = cJSON_PrintUnformatted(requestJson);
    cJSON_Delete(requestJson);

    const HttpResponse response = makeRequest("POST", "/api/auth/register", requestBody, false);
    free(requestBody);

    if (response.statusCode == 201) {
        // El servidor exige verificar el correo antes de entrar: la respuesta no trae tokens
        if (cJSON* json = cJSON_Parse(response.body.c_str())) {
            cJSON* message = cJSON_GetObjectItem(json, "message");
            lastError = cJSON_IsString(message) && message->valuestring ? message->valuestring : "User registered";
            cJSON_Delete(json);
        }
        LOG_MESSAGE("[Hub] %s", lastError.c_str());
        return true;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Register failed (%d): %s", response.statusCode, lastError.c_str());
    return false;
}

void ResourceHubClient::logout()
{
    if (!refreshToken.empty()) {
        cJSON* requestJson = cJSON_CreateObject();
        cJSON_AddStringToObject(requestJson, "refreshToken", refreshToken.c_str());
        char* requestBody = cJSON_PrintUnformatted(requestJson);
        cJSON_Delete(requestJson);

        // Sin reintento de refresh: se está cerrando la sesión
        performRequest("POST", "/api/auth/logout", requestBody, true);
        free(requestBody);
    }

    accessToken.clear();
    refreshToken.clear();
    LOG_MESSAGE("[Hub] Logged out");
}

bool ResourceHubClient::refreshAccessToken()
{
    if (refreshToken.empty()) {
        return false;
    }

    cJSON* requestJson = cJSON_CreateObject();
    cJSON_AddStringToObject(requestJson, "refreshToken", refreshToken.c_str());
    char* requestBody = cJSON_PrintUnformatted(requestJson);
    cJSON_Delete(requestJson);

    const HttpResponse response = performRequest("POST", "/api/auth/refresh", requestBody, false);
    free(requestBody);

    if (response.statusCode == 200) {
        if (cJSON* json = cJSON_Parse(response.body.c_str())) {
            cJSON* access = cJSON_GetObjectItem(json, "accessToken");
            const bool ok = cJSON_IsString(access) && access->valuestring;
            if (ok) {
                accessToken = access->valuestring;
            }
            cJSON_Delete(json);
            if (ok) return true;
        }
        LOG_ERROR("[Hub] Refresh: unexpected response");
        return false;
    }

    if (response.statusCode == 401 || response.statusCode == 403) {
        // Refresh token caducado o revocado: la sesión ya no sirve
        LOG_WARNING("[Hub] The session expired (refresh %d)", response.statusCode);
        accessToken.clear();
        refreshToken.clear();
    } else {
        // Fallo de red o del servidor: se conserva la sesión para reintentar más tarde
        LOG_WARNING("[Hub] Could not renew the session (%d)", response.statusCode);
    }
    return false;
}

// Recursos

cJSON* ResourceHubClient::getResources(int page, int limit, const std::string& search,
                                       const std::string& type, const std::string& category)
{
    lastError.clear();

    std::ostringstream endpoint;
    endpoint << "/api/resources?page=" << page << "&limit=" << limit;

    if (!search.empty())      endpoint << "&search=" << UrlEncode(search);
    if (type != "all")       endpoint << "&type=" << UrlEncode(type);
    if (category != "all")   endpoint << "&category=" << UrlEncode(category);

    const HttpResponse response = makeRequest("GET", endpoint.str(), "", false);

    if (response.statusCode == 200) {
        if (cJSON* json = cJSON_Parse(response.body.c_str())) {
            return json;
        }
        lastError = "Unexpected response from the Assets Hub";
        LOG_ERROR("[Hub] Resources: invalid JSON");
        return nullptr;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not list resources (%d): %s", response.statusCode, lastError.c_str());
    return nullptr;
}

cJSON* ResourceHubClient::getResource(int id)
{
    lastError.clear();

    const HttpResponse response = makeRequest("GET", "/api/resources/" + std::to_string(id), "", false);

    if (response.statusCode == 200) {
        if (cJSON* json = cJSON_Parse(response.body.c_str())) {
            return json;
        }
        lastError = "Unexpected response from the Assets Hub";
        LOG_ERROR("[Hub] Resource %d: invalid JSON", id);
        return nullptr;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not read resource %d (%d): %s", id, response.statusCode, lastError.c_str());
    return nullptr;
}

cJSON* ResourceHubClient::getMyResources()
{
    lastError.clear();

    const HttpResponse response = makeRequest("GET", "/api/resources/user/me");

    if (response.statusCode == 200) {
        if (cJSON* json = cJSON_Parse(response.body.c_str())) {
            return json;
        }
        lastError = "Unexpected response from the Assets Hub";
        LOG_ERROR("[Hub] My resources: invalid JSON");
        return nullptr;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not read your resources (%d): %s", response.statusCode, lastError.c_str());
    return nullptr;
}

// Upload

bool ResourceHubClient::uploadScript(const std::string& name, const std::string& description,
                                     const std::string& scriptType, const std::vector<std::string>& luaFiles)
{
    lastError.clear();

    if (luaFiles.empty()) {
        lastError = "No files to upload";
        return false;
    }

    std::map<std::string, std::string> fields;
    fields["name"] = name;
    fields["description"] = description;
    fields["scriptType"] = scriptType;

    // El servidor recibe todos los ficheros bajo el mismo campo "files"
    FormFiles files;
    for (const auto& file : luaFiles) {
        files.emplace_back("files", file);
    }

    const HttpResponse response = uploadMultipart("/api/resources/scripts", fields, files);

    if (response.statusCode == 201) {
        LOG_MESSAGE("[Hub] Script '%s' uploaded (%d files)", name.c_str(), (int) luaFiles.size());
        return true;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not upload the script (%d): %s", response.statusCode, lastError.c_str());
    return false;
}

bool ResourceHubClient::uploadShader(const std::string& name, const std::string& description,
                                     const std::string& shaderType, const std::string& vertexFile,
                                     const std::string& fragmentFile)
{
    lastError.clear();

    std::map<std::string, std::string> fields;
    fields["name"] = name;
    fields["description"] = description;
    fields["shaderType"] = shaderType;

    // El servidor solo acepta el campo "files" (con .vert y .frag); no "vertexFile"/"fragmentFile"
    FormFiles files;
    files.emplace_back("files", vertexFile);
    files.emplace_back("files", fragmentFile);

    const HttpResponse response = uploadMultipart("/api/resources/shaders", fields, files);

    if (response.statusCode == 201) {
        LOG_MESSAGE("[Hub] Shader '%s' uploaded", name.c_str());
        return true;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not upload the shader (%d): %s", response.statusCode, lastError.c_str());
    return false;
}

bool ResourceHubClient::rateResource(int resourceId, int rating)
{
    lastError.clear();

    cJSON* requestJson = cJSON_CreateObject();
    cJSON_AddNumberToObject(requestJson, "rating", rating);
    char* requestBody = cJSON_PrintUnformatted(requestJson);
    cJSON_Delete(requestJson);

    const HttpResponse response = makeRequest("POST", "/api/resources/" + std::to_string(resourceId) + "/rate", requestBody);
    free(requestBody);

    if (response.statusCode == 200) {
        return true;
    }

    setErrorFromResponse(response);
    LOG_ERROR("[Hub] Could not rate resource %d (%d): %s", resourceId, response.statusCode, lastError.c_str());
    return false;
}

// Descarga de ficheros

bool ResourceHubClient::downloadResourceFile(int resourceId, const std::string& filename, const std::string& outputPath)
{
    if (sanitizeFileName(filename).empty() || outputPath.empty()) {
        LOG_ERROR("[Hub] Download refused: invalid file name '%s'", filename.c_str());
        return false;
    }

    const std::string url = baseUrl + "/api/resources/" + std::to_string(resourceId) + "/files/" + UrlEncode(filename);
    const std::string partPath = outputPath + ".part";

    std::error_code ec;
    const std::filesystem::path out(outputPath);
    if (out.has_parent_path()) {
        std::filesystem::create_directories(out.parent_path(), ec);
        if (ec) {
            LOG_ERROR("[Hub] Could not create '%s': %s", out.parent_path().string().c_str(), ec.message().c_str());
            return false;
        }
    }

    FILE* outputFile = fopen(partPath.c_str(), "wb");
    if (!outputFile) {
        LOG_ERROR("[Hub] Could not write '%s' (is the folder writable?)", partPath.c_str());
        return false;
    }

    CURL* handle = curl_easy_init();        // handle propio: las descargas corren en otros hilos
    if (!handle) {
        fclose(outputFile);
        std::remove(partPath.c_str());
        return false;
    }

    applyCommonOptions(handle, DOWNLOAD_TIMEOUT_SECONDS);
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, WriteFileCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, outputFile);
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);      // un 404 no se guarda como si fuera el fichero
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
    curl_easy_setopt(handle, CURLOPT_XFERINFODATA, this);

    const CURLcode res = curl_easy_perform(handle);

    long httpCode = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(handle);
    fclose(outputFile);

    if (res != CURLE_OK) {
        if (res == CURLE_ABORTED_BY_CALLBACK) {
            LOG_WARNING("[Hub] Download of '%s' cancelled", filename.c_str());
        } else {
            LOG_ERROR("[Hub] Download of '%s' failed (HTTP %ld): %s", filename.c_str(), httpCode, curl_easy_strerror(res));
        }
        std::remove(partPath.c_str());
        return false;
    }

    const auto size = std::filesystem::file_size(partPath, ec);
    if (ec || size == 0) {
        LOG_ERROR("[Hub] '%s' arrived empty", filename.c_str());
        std::remove(partPath.c_str());
        return false;
    }

    std::filesystem::rename(partPath, outputPath, ec);
    if (ec) {      // en Windows rename no sobrescribe: se retira el destino y se reintenta
        std::filesystem::remove(outputPath, ec);
        std::filesystem::rename(partPath, outputPath, ec);
        if (ec) {
            LOG_ERROR("[Hub] Could not save '%s': %s", outputPath.c_str(), ec.message().c_str());
            std::remove(partPath.c_str());
            return false;
        }
    }

    LOG_MESSAGE("[Hub] Downloaded '%s' (%d bytes) to %s", filename.c_str(), (int) size, outputPath.c_str());
    return true;
}
