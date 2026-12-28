#pragma once

#include "macweb_config.h"
#include <cstdint>
#include <string>
#include <vector>

namespace mac {

struct HttpResponse {
    bool ok = false;
    bool fromCache = false;
    int statusCode = 0;
    std::string finalUrl;
    std::string contentType;
    std::string suggestedFilename;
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

    // Active browser User-Agent string (modern desktop Chrome UA by default on desktop builds)
    static const std::string& userAgent();
    static void setUserAgent(const std::string& ua);

    // Perform an HTTP/HTTPS GET or POST (application/x-www-form-urlencoded) request
    // (automatically retains cookies across navigations & redirects)
    static HttpResponse get(const std::string& url, int timeoutSec = 15);
    static HttpResponse getWithReferer(const std::string& url, const std::string& referer, int timeoutSec = 15);
    static HttpResponse getCached(const std::string& url, const std::string& referer = {}, int timeoutSec = 12);
    static void clearCache();
    static HttpResponse post(const std::string& url, const std::string& formBody, int timeoutSec = 25);

    // Cross-platform session Cookie Jar (RFC 6265 subset)
    static void storeSetCookie(const std::string& requestUrl, const std::string& setCookieHeader);
    static std::string cookieHeaderForUrl(const std::string& requestUrl);
    static void clearCookies();

    // Resolve a relative href against a base URL (handles absolute, //proto, /root, relative, ../, ./)
    static std::string resolveUrl(const std::string& baseUrl, const std::string& href);

    // Extract filename from a Content-Disposition header if present
    static std::string parseContentDispositionFilename(const std::string& headerValue);

    // Returns true if URL/Content-Type/Content-Disposition looks like a Classic Mac downloadable file
    static bool isMacDownload(const std::string& url, const std::string& contentType,
                              const std::string& suggestedFilename = {});
};

} // namespace mac
