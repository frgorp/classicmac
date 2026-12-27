#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mac {

struct HttpResponse {
    bool ok = false;
    int statusCode = 0;
    std::string finalUrl;
    std::string contentType;
    std::vector<uint8_t> body;
    std::string error;

    std::string bodyAsString() const {
        return std::string(reinterpret_cast<const char*>(body.data()), body.size());
    }
};

class HttpClient {
public:
    // Perform an HTTP or HTTPS GET request (native WinHTTP on Windows, dlopen libcurl on Linux)
    static HttpResponse get(const std::string& url, int timeoutSec = 15);

    // Resolve a relative href against a base URL (handles absolute, //proto, /root, relative)
    static std::string resolveUrl(const std::string& baseUrl, const std::string& href);

    // Returns true if URL/Content-Type looks like a Classic Mac downloadable file (.bin/.dsk/.img/.rsrc)
    static bool isMacDownload(const std::string& url, const std::string& contentType);
};

} // namespace mac
