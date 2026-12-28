#pragma once

#include "macweb_config.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mac {

struct HttpResponse {
    bool ok = false;
    bool fromCache = false;
    int statusCode = 0;
    std::string finalUrl;
    std::string contentType;
    std::string suggestedFilename;
    std::string etag;
    std::string lastModified;
    std::unordered_map<std::string, std::string> responseHeaders;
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
    // Conditional HTTP GET using cached ETag (If-None-Match) / Last-Modified (If-Modified-Since);
    // transparently resolves HTTP 304 Not Modified against the cached entry!
    static HttpResponse getConditional(const std::string& url, const std::string& referer = {}, int timeoutSec = 12);
    static void seedCacheEntry(const std::string& url, const HttpResponse& resp);
    static bool lookupCachedValidators(const std::string& url, std::string& outEtag, std::string& outLastModified);
    static HttpResponse resolveNotModified(const std::string& url, const HttpResponse& resp304);
    static void clearCache();
    static HttpResponse post(const std::string& url, const std::string& formBody, int timeoutSec = 25);
    static HttpResponse request(const std::string& method,
                                const std::string& url,
                                const std::string& body = {},
                                const std::string& contentType = {},
                                const std::vector<std::pair<std::string, std::string>>& extraHeaders = {},
                                int timeoutSec = 20);
    static std::string buildMultipartFormData(
        const std::vector<std::pair<std::string, std::string>>& fields,
        std::string& outBoundary);

    // Convert ISO-8859-1 / Windows-1252 / Latin-1 HTML payloads to clean UTF-8
    static std::string decodeHtmlToUtf8(const std::vector<uint8_t>& body, const std::string& contentType = {});

    // Cross-platform session Cookie Jar (RFC 6265 subset)
    static void storeSetCookie(const std::string& requestUrl, const std::string& setCookieHeader);
    static std::string cookieHeaderForUrl(const std::string& requestUrl);
    static void clearCookies();
    // Snapshot of the cookie jar (for the Cookies & Storage inspector)
    struct CookieInfo {
        std::string name, value, domain, path;
        bool secure = false, hostOnly = true, session = true;
        long long expiresAt = 0;  // seconds since epoch (0 for session cookies)
    };
    static std::vector<CookieInfo> listCookies();

    // Resolve a relative href against a base URL (handles absolute, //proto, /root, relative, ../, ./)
    static std::string resolveUrl(const std::string& baseUrl, const std::string& href);

    // Extract filename from a Content-Disposition header if present
    static std::string parseContentDispositionFilename(const std::string& headerValue);

    // Returns true if URL/Content-Type/Content-Disposition looks like a Classic Mac downloadable file
    static bool isMacDownload(const std::string& url, const std::string& contentType,
                              const std::string& suggestedFilename = {});
};

} // namespace mac
