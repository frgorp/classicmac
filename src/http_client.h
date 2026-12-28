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
    // Compile-time selected network mode: Mode 1 (Proxy) or Mode 3 (Standalone Direct TLS)
    static constexpr MacWebNetMode networkMode() { return MacWebBuildInfo::kNetworkMode; }

    // Companion proxy URL (used in Mode 1 builds; defaults to MACWEB_DEFAULT_PROXY_URL or MACWEB_PROXY_URL env)
    static void setProxyUrl(const std::string& proxyUrl);
    static std::string proxyUrl();

    // Perform an HTTP or HTTPS GET request using the build-time configured transport
    static HttpResponse get(const std::string& url, int timeoutSec = 15);

    // Resolve a relative href against a base URL (handles absolute, //proto, /root, relative)
    static std::string resolveUrl(const std::string& baseUrl, const std::string& href);

    // Returns true if URL/Content-Type looks like a Classic Mac downloadable file (.bin/.dsk/.img/.rsrc)
    static bool isMacDownload(const std::string& url, const std::string& contentType);
};

} // namespace mac
