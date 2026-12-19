// Sustituto de <curl/curl.h> para la build web: el navegador no deja abrir sockets HTTP desde wasm con libcurl.
// Solo declara lo que usa ResourceHubClient; curl_easy_init devuelve nullptr y toda petición falla, así que el
// Resource Hub del editor aparece sin conexión. Para tenerlo en la web habría que reescribirlo con emscripten_fetch.
#ifndef BRAKEZA3D_WEB_CURL_STUB_H
#define BRAKEZA3D_WEB_CURL_STUB_H

#include <cstddef>

typedef void CURL;
typedef long long curl_off_t;
struct curl_slist { char *data; curl_slist *next; };
typedef struct curl_mime_s curl_mime;
typedef struct curl_mimepart_s curl_mimepart;

typedef enum { CURLE_OK = 0, CURLE_FAILED_INIT = 2, CURLE_ABORTED_BY_CALLBACK = 42 } CURLcode;
typedef enum {
    CURLOPT_URL, CURLOPT_WRITEFUNCTION, CURLOPT_WRITEDATA, CURLOPT_TIMEOUT, CURLOPT_CONNECTTIMEOUT,
    CURLOPT_FOLLOWLOCATION, CURLOPT_MAXREDIRS, CURLOPT_USERAGENT, CURLOPT_NOSIGNAL, CURLOPT_SSL_VERIFYPEER,
    CURLOPT_SSL_VERIFYHOST, CURLOPT_SSL_OPTIONS, CURLOPT_HTTPHEADER, CURLOPT_HTTPGET, CURLOPT_POST,
    CURLOPT_COPYPOSTFIELDS, CURLOPT_POSTFIELDSIZE, CURLOPT_CUSTOMREQUEST, CURLOPT_MIMEPOST, CURLOPT_FAILONERROR,
    CURLOPT_NOPROGRESS, CURLOPT_XFERINFOFUNCTION, CURLOPT_XFERINFODATA
} CURLoption;
typedef enum { CURLINFO_RESPONSE_CODE } CURLINFO;

#define CURL_GLOBAL_DEFAULT 3
#define CURLSSLOPT_NATIVE_CA (1 << 4)
#define CURL_ZERO_TERMINATED ((size_t) -1)

inline CURLcode curl_global_init(long) { return CURLE_OK; }
inline void curl_global_cleanup() {}
inline CURL *curl_easy_init() { return nullptr; }
inline void curl_easy_cleanup(CURL *) {}
inline void curl_easy_reset(CURL *) {}
template <typename T> inline CURLcode curl_easy_setopt(CURL *, CURLoption, T) { return CURLE_FAILED_INIT; }
inline CURLcode curl_easy_perform(CURL *) { return CURLE_FAILED_INIT; }
template <typename T> inline CURLcode curl_easy_getinfo(CURL *, CURLINFO, T) { return CURLE_FAILED_INIT; }
inline const char *curl_easy_strerror(CURLcode) { return "HTTP not available in the web build"; }
inline curl_slist *curl_slist_append(curl_slist *list, const char *) { return list; }
inline void curl_slist_free_all(curl_slist *) {}
inline curl_mime *curl_mime_init(CURL *) { return nullptr; }
inline curl_mimepart *curl_mime_addpart(curl_mime *) { return nullptr; }
inline CURLcode curl_mime_name(curl_mimepart *, const char *) { return CURLE_FAILED_INIT; }
inline CURLcode curl_mime_data(curl_mimepart *, const char *, size_t) { return CURLE_FAILED_INIT; }
inline CURLcode curl_mime_filedata(curl_mimepart *, const char *) { return CURLE_FAILED_INIT; }
inline void curl_mime_free(curl_mime *) {}

#endif
