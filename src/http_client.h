#pragma once

#include "macweb_config.h"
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
    // Configure Mode 1 (Companion Proxy) vs Mode 3 (Standalone Direct TLS)
    static void setNetworkMode(MacWebNetMode mode, const std::string& proxyUrl = {});
    static MacWebNetMode networkMode();
    static std::string proxyUrl();

    // Perform an HTTP or HTTPS GET request
    // - Mode 3 (Standalone): WinHTTP on Windows, libcurl on Linux, Open Transport + mbedTLS on PPC Mac OS
    // - Mode 1 (Proxy): routes traffic over HTTP through the configured companion proxy
    static HttpResponse get(const std::string& url, int timeoutSec = 15);

    // Resolve a relative href against a base URL (handles absolute, //proto, /root, relative)
    static std::string resolveUrl(const std::string& baseUrl, const std::string& href);

    // Returns true if URL/Content-Type looks like a Classic Mac downloadable file (.bin/.dsk/.img/.rsrc)
    static bool isMacDownload(const std::string& url, const std::string& contentType);
};

} // namespace mac
