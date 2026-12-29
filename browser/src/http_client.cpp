#include "http_client.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unordered_map>
#include "macweb_sync.h"

#if defined(MACWEB_REAL_MACOS)
#  include <OpenTransport.h>
#  include <OpenTptInternet.h>
#  if (MACWEB_NETWORK_MODE == MACWEB_NET_MODE_STANDALONE) && defined(MACWEB_HAS_MBEDTLS)
#    include <mbedtls/ssl.h>
#    include <mbedtls/entropy.h>
#    include <mbedtls/ctr_drbg.h>
#  endif
#elif defined(_WIN32)
#  include <windows.h>
#  include <winhttp.h>
#elif defined(__EMSCRIPTEN__)
// Browser WebAssembly sandbox: external cross-origin HTTP sockets are unavailable directly.
#else
#  include <dlfcn.h>
#endif

namespace mac {

namespace {
struct HttpProxyConfig {
    sync::mutex mu;
    std::string proxyUrl = MACWEB_DEFAULT_PROXY_URL;
    bool envChecked = false;
    std::string userAgent = "MacWeb/7.5.5 (Macintosh; PPC; Mac OS 7.5.5) litehtml+QuickJS";

    void ensureEnv() {
        if (envChecked) return;
        envChecked = true;
#if !defined(MACWEB_REAL_MACOS)
        if (const char* envP = std::getenv("MACWEB_PROXY_URL"); envP && *envP) {
            proxyUrl = envP;
        }
#endif
    }
};

static HttpProxyConfig& proxyCfg() {
    static HttpProxyConfig cfg;
    return cfg;
}

struct HttpCacheState {
    sync::mutex mu;
    std::unordered_map<std::string, HttpResponse> entries;
    size_t totalBytes = 0;
    static constexpr size_t kMaxCacheBytes = 48 * 1024 * 1024;
    static constexpr size_t kMaxCacheEntries = 512;
};

static HttpCacheState& httpCache() {
    static HttpCacheState cache;
    return cache;
}
} // namespace

void HttpClient::setProxyUrl(const std::string& proxyUrl) {
    auto& cfg = proxyCfg();
    sync::lock_guard<sync::mutex> lk(cfg.mu);
    cfg.envChecked = true;
    if (!proxyUrl.empty()) cfg.proxyUrl = proxyUrl;
}

std::string HttpClient::proxyUrl() {
    auto& cfg = proxyCfg();
    sync::lock_guard<sync::mutex> lk(cfg.mu);
    cfg.ensureEnv();
    return cfg.proxyUrl;
}

const std::string& HttpClient::userAgent() {
    return proxyCfg().userAgent;
}

void HttpClient::setUserAgent(const std::string& ua) {
    auto& cfg = proxyCfg();
    sync::lock_guard<sync::mutex> lk(cfg.mu);
    if (!ua.empty()) cfg.userAgent = ua;
}

void HttpClient::clearCache() {
    auto& c = httpCache();
    sync::lock_guard<sync::mutex> lk(c.mu);
    c.entries.clear();
    c.totalBytes = 0;
}

HttpResponse HttpClient::getCached(const std::string& url, const std::string& referer, int timeoutSec) {
    {
        auto& c = httpCache();
        sync::lock_guard<sync::mutex> lk(c.mu);
        auto it = c.entries.find(url);
        if (it != c.entries.end()) {
            HttpResponse hit = it->second;
            hit.fromCache = true;
            return hit;
        }
    }
    HttpResponse resp = referer.empty() ? get(url, timeoutSec) : getWithReferer(url, referer, timeoutSec);
    resp.fromCache = false;
    if (resp.ok && resp.body.size() <= 4 * 1024 * 1024) {
        seedCacheEntry(url, resp);
    }
    return resp;
}

void HttpClient::seedCacheEntry(const std::string& url, const HttpResponse& resp) {
    if (url.empty() || resp.body.size() > 4 * 1024 * 1024) return;
    auto& c = httpCache();
    sync::lock_guard<sync::mutex> lk(c.mu);
    auto it = c.entries.find(url);
    if (it != c.entries.end()) {
        if (c.totalBytes >= it->second.body.size()) c.totalBytes -= it->second.body.size();
        c.entries.erase(it);
    }
    if (c.entries.size() >= HttpCacheState::kMaxCacheEntries ||
        c.totalBytes + resp.body.size() > HttpCacheState::kMaxCacheBytes) {
        c.entries.clear();
        c.totalBytes = 0;
    }
    c.totalBytes += resp.body.size();
    c.entries[url] = resp;
}

bool HttpClient::lookupCachedValidators(const std::string& url, std::string& outEtag, std::string& outLastModified) {
    outEtag.clear();
    outLastModified.clear();
    auto& c = httpCache();
    sync::lock_guard<sync::mutex> lk(c.mu);
    auto it = c.entries.find(url);
    if (it == c.entries.end()) return false;
    outEtag = it->second.etag;
    outLastModified = it->second.lastModified;
    return !outEtag.empty() || !outLastModified.empty();
}

HttpResponse HttpClient::resolveNotModified(const std::string& url, const HttpResponse& resp304) {
    if (resp304.statusCode != 304) return resp304;
    auto& c = httpCache();
    sync::lock_guard<sync::mutex> lk(c.mu);
    auto it = c.entries.find(url);
    if (it == c.entries.end()) return resp304;
    if (!resp304.etag.empty()) it->second.etag = resp304.etag;
    if (!resp304.lastModified.empty()) it->second.lastModified = resp304.lastModified;
    HttpResponse merged = it->second;
    merged.statusCode = 304;
    merged.ok = true;
    merged.fromCache = true;
    merged.error.clear();
    return merged;
}

static std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trimWS(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// =========================================================================
// Thread-Safe Cross-Platform HTTP Cookie Jar (Linux, Windows & Classic Mac)
// =========================================================================
namespace {

struct StoredCookie {
    std::string name;
    std::string value;
    std::string domain;   // lowercase, no leading '.'
    std::string path;     // starts with '/'
    bool hostOnly = true;
    bool secure = false;
    bool hasExpiry = false;
    std::time_t expiresAt = 0;
};

struct CookieJarState {
    sync::mutex mu;
    std::vector<StoredCookie> cookies;
};

static CookieJarState& cookieJar() {
    static CookieJarState jar;
    return jar;
}

static bool parseUrlComponents(const std::string& url, std::string& scheme, std::string& host, std::string& path) {
    size_t sep = url.find("://");
    if (sep == std::string::npos) return false;
    scheme = toLowerCopy(url.substr(0, sep));
    size_t hostStart = sep + 3;
    size_t pathStart = url.find('/', hostStart);
    size_t qStart = url.find('?', hostStart);
    size_t hostEnd = std::min(pathStart, qStart);
    std::string hostPort = (hostEnd == std::string::npos) ? url.substr(hostStart) : url.substr(hostStart, hostEnd - hostStart);
    size_t at = hostPort.rfind('@');
    if (at != std::string::npos) hostPort = hostPort.substr(at + 1);
    size_t colon = hostPort.rfind(':');
    host = toLowerCopy((colon == std::string::npos) ? hostPort : hostPort.substr(0, colon));

    if (pathStart == std::string::npos) {
        path = "/";
    } else {
        path = url.substr(pathStart);
        size_t q = path.find_first_of("?#");
        if (q != std::string::npos) path.resize(q);
        if (path.empty() || path[0] != '/') path = "/";
    }
    return !host.empty();
}

static std::string defaultCookiePath(const std::string& reqPath) {
    if (reqPath.empty() || reqPath[0] != '/') return "/";
    size_t lastSlash = reqPath.find_last_of('/');
    if (lastSlash == 0 || lastSlash == std::string::npos) return "/";
    return reqPath.substr(0, lastSlash);
}

static bool domainMatches(const std::string& reqHost, const std::string& cookieDomain, bool hostOnly) {
    if (reqHost == cookieDomain) return true;
    if (hostOnly) return false;
    if (reqHost.size() > cookieDomain.size() &&
        reqHost[reqHost.size() - cookieDomain.size() - 1] == '.' &&
        reqHost.compare(reqHost.size() - cookieDomain.size(), cookieDomain.size(), cookieDomain) == 0) {
        return true;
    }
    return false;
}

static bool pathMatches(const std::string& reqPath, const std::string& cookiePath) {
    if (reqPath == cookiePath) return true;
    if (reqPath.rfind(cookiePath, 0) == 0) {
        if (!cookiePath.empty() && cookiePath.back() == '/') return true;
        if (reqPath.size() > cookiePath.size() && reqPath[cookiePath.size()] == '/') return true;
    }
    return false;
}

static bool parseHttpExpiresPast(const std::string& dateStr, std::time_t& outTime) {
    static const char* kMonths[12] = {"jan","feb","mar","apr","may","jun","jul","aug","sep","oct","nov","dec"};
    std::string low = toLowerCopy(dateStr);
    int day = -1, month = -1, year = -1, hh = 0, mm = 0, ss = 0;

    for (int m = 0; m < 12; ++m) {
        if (low.find(kMonths[m]) != std::string::npos) { month = m; break; }
    }
    if (month < 0) return false;

    for (size_t i = 0; i < low.size(); ) {
        if (std::isdigit(static_cast<unsigned char>(low[i]))) {
            size_t j = i;
            while (j < low.size() && std::isdigit(static_cast<unsigned char>(low[j]))) ++j;
            if (j < low.size() && low[j] == ':') {
                hh = std::atoi(low.substr(i, j - i).c_str());
                size_t k = j + 1;
                while (k < low.size() && std::isdigit(static_cast<unsigned char>(low[k]))) ++k;
                mm = std::atoi(low.substr(j + 1, k - j - 1).c_str());
                if (k < low.size() && low[k] == ':') {
                    size_t l = k + 1;
                    while (l < low.size() && std::isdigit(static_cast<unsigned char>(low[l]))) ++l;
                    ss = std::atoi(low.substr(k + 1, l - k - 1).c_str());
                    i = l;
                    continue;
                }
                i = k;
                continue;
            }
            int v = std::atoi(low.substr(i, j - i).c_str());
            if (day < 0 && v >= 1 && v <= 31) day = v;
            else if (year < 0 && (j - i == 4 || v >= 70)) {
                year = (v < 100) ? (v >= 70 ? 1900 + v : 2000 + v) : v;
            }
            i = j;
        } else {
            ++i;
        }
    }
    if (day < 1 || year < 1970) {
        if (year > 0 && year < 1970) { outTime = 1; return true; }
        return false;
    }

    int y = year - (month < 2 ? 1 : 0);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = static_cast<unsigned>(y - era * 400);
    unsigned doy = (153u * static_cast<unsigned>(month + (month > 1 ? -2 : 10)) + 2u) / 5u + static_cast<unsigned>(day - 1);
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
    int64_t secs = days * 86400 + hh * 3600 + mm * 60 + ss;
    outTime = (secs <= 1) ? static_cast<std::time_t>(1) : static_cast<std::time_t>(secs);
    return true;
}

static std::string normalizeDotSegments(const std::string& pathWithQuery) {
    size_t qPos = pathWithQuery.find_first_of("?#");
    std::string path = (qPos == std::string::npos) ? pathWithQuery : pathWithQuery.substr(0, qPos);
    std::string suffix = (qPos == std::string::npos) ? std::string() : pathWithQuery.substr(qPos);

    if (path.find("/.") == std::string::npos) return pathWithQuery;
    bool trailingSlash = (!path.empty() && path.back() == '/');
    std::vector<std::string> segs;
    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        size_t j = path.find('/', i);
        std::string seg = (j == std::string::npos) ? path.substr(i) : path.substr(i, j - i);
        if (seg == "..") {
            if (!segs.empty()) segs.pop_back();
        } else if (seg != ".") {
            segs.push_back(std::move(seg));
        }
        if (j == std::string::npos) break;
        i = j + 1;
    }
    std::string out = "/";
    for (size_t k = 0; k < segs.size(); ++k) {
        if (k > 0) out.push_back('/');
        out += segs[k];
    }
    if (trailingSlash && out.size() > 1) out.push_back('/');
    return out + suffix;
}

} // namespace

void HttpClient::storeSetCookie(const std::string& requestUrl, const std::string& setCookieHeader) {
    std::string scheme, reqHost, reqPath;
    if (!parseUrlComponents(requestUrl, scheme, reqHost, reqPath)) return;

    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= setCookieHeader.size()) {
        size_t semi = setCookieHeader.find(';', start);
        if (semi == std::string::npos) {
            parts.push_back(trimWS(setCookieHeader.substr(start)));
            break;
        }
        parts.push_back(trimWS(setCookieHeader.substr(start, semi - start)));
        start = semi + 1;
    }
    if (parts.empty()) return;

    size_t eq = parts[0].find('=');
    if (eq == std::string::npos || eq == 0) return;

    StoredCookie c;
    c.name = trimWS(parts[0].substr(0, eq));
    c.value = trimWS(parts[0].substr(eq + 1));
    c.domain = reqHost;
    c.path = defaultCookiePath(reqPath);
    c.hostOnly = true;

    std::time_t now = std::time(nullptr);
    bool hasMaxAge = false;

    for (size_t i = 1; i < parts.size(); ++i) {
        const std::string& attr = parts[i];
        if (attr.empty()) continue;
        size_t aeq = attr.find('=');
        std::string ak = toLowerCopy(trimWS(aeq == std::string::npos ? attr : attr.substr(0, aeq)));
        std::string av = (aeq == std::string::npos) ? std::string() : trimWS(attr.substr(aeq + 1));

        if (ak == "domain") {
            if (av.empty()) continue;
            std::string d = toLowerCopy(av);
            while (!d.empty() && d.front() == '.') d.erase(d.begin());
            while (!d.empty() && d.back() == '.') d.pop_back();
            // RFC 6265 §5.3: reject Domain attributes that do not domain-match the request host,
            // or bare single-label TLDs like "com" unless exact host match (e.g. "localhost").
            if (d.empty() || !domainMatches(reqHost, d, false) ||
                (d.find('.') == std::string::npos && d != reqHost)) {
                return;
            }
            c.domain = d;
            c.hostOnly = false;
        } else if (ak == "path" && !av.empty() && av[0] == '/') {
            c.path = av;
        } else if (ak == "secure") {
            c.secure = true;
        } else if (ak == "max-age" && !av.empty()) {
            // RFC 6265 §5.2.2: Max-Age must be optional '-' followed by one or more ASCII digits
            size_t idx = (av[0] == '-') ? 1 : 0;
            bool validDigits = (idx < av.size());
            for (size_t di = idx; di < av.size(); ++di) {
                if (!std::isdigit(static_cast<unsigned char>(av[di]))) { validDigits = false; break; }
            }
            if (validDigits) {
                long long secs = std::strtoll(av.c_str(), nullptr, 10);
                c.hasExpiry = true;
                c.expiresAt = (secs <= 0) ? static_cast<std::time_t>(1) : (now + static_cast<std::time_t>(secs));
                hasMaxAge = true;
            }
        } else if (ak == "expires" && !av.empty() && !hasMaxAge) {
            std::time_t exp = 0;
            if (parseHttpExpiresPast(av, exp)) {
                c.hasExpiry = true;
                c.expiresAt = exp;
            }
        }
    }

    auto& jar = cookieJar();
    sync::lock_guard<sync::mutex> lk(jar.mu);
    jar.cookies.erase(std::remove_if(jar.cookies.begin(), jar.cookies.end(),
        [&](const StoredCookie& existing) {
            return existing.name == c.name && existing.domain == c.domain && existing.path == c.path;
        }), jar.cookies.end());

    if (!c.hasExpiry || c.expiresAt > now) {
        jar.cookies.push_back(std::move(c));
    }
}

std::string HttpClient::cookieHeaderForUrl(const std::string& requestUrl) {
    std::string scheme, reqHost, reqPath;
    if (!parseUrlComponents(requestUrl, scheme, reqHost, reqPath)) return {};

    bool isHttps = (scheme == "https");
    std::time_t now = std::time(nullptr);

    auto& jar = cookieJar();
    sync::lock_guard<sync::mutex> lk(jar.mu);

    jar.cookies.erase(std::remove_if(jar.cookies.begin(), jar.cookies.end(),
        [now](const StoredCookie& c) { return c.hasExpiry && c.expiresAt <= now; }),
        jar.cookies.end());

    std::vector<const StoredCookie*> matched;
    for (const auto& c : jar.cookies) {
        if (c.secure && !isHttps) continue;
        if (!domainMatches(reqHost, c.domain, c.hostOnly)) continue;
        if (!pathMatches(reqPath, c.path)) continue;
        matched.push_back(&c);
    }
    // RFC 6265 §5.4: cookies with longer Path are serialized before shorter Path
    std::stable_sort(matched.begin(), matched.end(), [](const StoredCookie* a, const StoredCookie* b) {
        return a->path.size() > b->path.size();
    });
    std::string out;
    for (const auto* c : matched) {
        if (!out.empty()) out += "; ";
        out += c->name + "=" + c->value;
    }
    return out;
}

std::string HttpClient::buildMultipartFormData(
    const std::vector<std::pair<std::string, std::string>>& fields,
    std::string& outBoundary) {
    outBoundary = "----MacWebFormBoundary7MA4YWxkTrZu0gW";
    // Ensure boundary never collides with any field value
    for (int attempt = 0; attempt < 8; ++attempt) {
        bool collides = false;
        for (const auto& kv : fields) {
            if (kv.first.find(outBoundary) != std::string::npos ||
                kv.second.find(outBoundary) != std::string::npos) {
                collides = true;
                break;
            }
        }
        if (!collides) break;
        outBoundary += std::to_string(attempt + 1);
    }
    std::string body;
    for (const auto& kv : fields) {
        if (kv.first.empty()) continue;
        std::string safeName;
        safeName.reserve(kv.first.size());
        for (char ch : kv.first) {
            if (ch == '"' || ch == '\r' || ch == '\n') safeName.push_back('_');
            else safeName.push_back(ch);
        }
        body += "--" + outBoundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"" + safeName + "\"\r\n\r\n";
        body += kv.second + "\r\n";
    }
    body += "--" + outBoundary + "--\r\n";
    return body;
}

void HttpClient::clearCookies() {
    auto& jar = cookieJar();
    sync::lock_guard<sync::mutex> lk(jar.mu);
    jar.cookies.clear();
}

std::vector<HttpClient::CookieInfo> HttpClient::listCookies() {
    auto& jar = cookieJar();
    sync::lock_guard<sync::mutex> lk(jar.mu);
    std::vector<CookieInfo> out;
    std::time_t now = std::time(nullptr);
    for (const auto& c : jar.cookies) {
        if (c.hasExpiry && c.expiresAt <= now) continue;
        CookieInfo ci;
        ci.name = c.name; ci.value = c.value; ci.domain = c.domain; ci.path = c.path;
        ci.secure = c.secure; ci.hostOnly = c.hostOnly; ci.session = !c.hasExpiry;
        ci.expiresAt = c.hasExpiry ? static_cast<long long>(c.expiresAt) : 0;
        out.push_back(std::move(ci));
    }
    return out;
}

static std::string encodeUrlSpaces(const std::string& url) {
    std::string out;
    out.reserve(url.size() + 8);
    for (char c : url) {
        if (c == ' ') out += "%20";
        else out.push_back(c);
    }
    return out;
}

std::string HttpClient::resolveUrl(const std::string& baseUrl, const std::string& rawHref) {
    std::string href = trimWS(rawHref);
    if (href.empty()) return baseUrl;
    if (href.rfind("data:", 0) == 0 || href.rfind("blob:", 0) == 0 ||
        href.rfind("about:", 0) == 0 || href.rfind("javascript:", 0) == 0) {
        return href;
    }
    if (href.rfind("http://", 0) == 0 || href.rfind("https://", 0) == 0) {
        return encodeUrlSpaces(href);
    }
    if (href.rfind("//", 0) == 0) {
        size_t p = baseUrl.find("://");
        std::string scheme = (p != std::string::npos) ? baseUrl.substr(0, p) : "https";
        return encodeUrlSpaces(scheme + ":" + href);
    }
    if (href[0] == '#') {
        size_t hashPos = baseUrl.find('#');
        return (hashPos == std::string::npos ? baseUrl : baseUrl.substr(0, hashPos)) + encodeUrlSpaces(href);
    }

    size_t schemeEnd = baseUrl.find("://");
    if (schemeEnd == std::string::npos) return encodeUrlSpaces(href);
    size_t hostStart = schemeEnd + 3;
    size_t pathStart = baseUrl.find('/', hostStart);
    std::string origin = (pathStart == std::string::npos) ? baseUrl : baseUrl.substr(0, pathStart);

    if (href[0] == '/') {
        return encodeUrlSpaces(origin + normalizeDotSegments(href));
    }
    if (href[0] == '?') {
        size_t q = baseUrl.find('?');
        return encodeUrlSpaces((q == std::string::npos ? baseUrl : baseUrl.substr(0, q)) + href);
    }

    std::string path = (pathStart == std::string::npos) ? "/" : baseUrl.substr(pathStart);
    size_t q = path.find_first_of("?#");
    if (q != std::string::npos) path.resize(q);
    size_t slash = path.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "/" : path.substr(0, slash + 1);
    return encodeUrlSpaces(origin + normalizeDotSegments(dir + href));
}

std::string HttpClient::parseContentDispositionFilename(const std::string& headerValue) {
    if (headerValue.empty()) return {};
    std::string low = toLowerCopy(headerValue);
    size_t pos = low.find("filename=");
    if (pos == std::string::npos) return {};
    pos += 9;
    while (pos < headerValue.size() && std::isspace(static_cast<unsigned char>(headerValue[pos]))) ++pos;
    if (pos >= headerValue.size()) return {};
    std::string fname;
    if (headerValue[pos] == '"' || headerValue[pos] == '\'') {
        char q = headerValue[pos++];
        size_t end = headerValue.find(q, pos);
        fname = (end == std::string::npos) ? headerValue.substr(pos) : headerValue.substr(pos, end - pos);
    } else {
        size_t end = headerValue.find(';', pos);
        fname = (end == std::string::npos) ? headerValue.substr(pos) : headerValue.substr(pos, end - pos);
        while (!fname.empty() && std::isspace(static_cast<unsigned char>(fname.back()))) fname.pop_back();
    }
    size_t sl = fname.find_last_of("/\\");
    if (sl != std::string::npos) fname = fname.substr(sl + 1);
    return fname;
}

bool HttpClient::isMacDownload(const std::string& url, const std::string& contentType,
                               const std::string& suggestedFilename) {
    if (!suggestedFilename.empty()) return true;
    std::string lu = toLowerCopy(url);
    size_t q = lu.find('?');
    if (q != std::string::npos) lu.resize(q);
    static const char* exts[] = {
        ".bin", ".dsk", ".img", ".hfv", ".image", ".rsrc",
        ".sit", ".hqx", ".sea", ".cpt", ".toast", ".iso", ".zip"
    };
    for (const char* e : exts) {
        size_t elen = std::strlen(e);
        if (lu.size() >= elen && lu.compare(lu.size() - elen, elen, e) == 0) return true;
    }
    std::string ct = toLowerCopy(contentType);
    if (ct.find("macbinary") != std::string::npos ||
        ct.find("octet-stream") != std::string::npos ||
        ct.find("stuffit") != std::string::npos ||
        ct.find("binhex") != std::string::npos ||
        ct.find("application/zip") != std::string::npos) {
        return true;
    }
    return false;
}

static void appendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

static bool isValidUtf8Bytes(const uint8_t* data, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t b = data[i];
        if (b < 0x80u) { ++i; continue; }
        size_t need = 0;
        uint32_t minCp = 0;
        uint32_t cp = 0;
        if ((b & 0xE0u) == 0xC0u) { need = 1; cp = b & 0x1Fu; minCp = 0x80u; }
        else if ((b & 0xF0u) == 0xE0u) { need = 2; cp = b & 0x0Fu; minCp = 0x800u; }
        else if ((b & 0xF8u) == 0xF0u) { need = 3; cp = b & 0x07u; minCp = 0x10000u; }
        else return false;
        if (i + need >= len) return false;
        for (size_t k = 1; k <= need; ++k) {
            if ((data[i + k] & 0xC0u) != 0x80u) return false;
            cp = (cp << 6) | (data[i + k] & 0x3Fu);
        }
        if (cp < minCp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
        i += need + 1;
    }
    return true;
}

static std::string extractCharsetToken(const std::string& headerOrMeta) {
    std::string low = toLowerCopy(headerOrMeta);
    size_t pos = low.find("charset");
    if (pos == std::string::npos) return {};
    pos += 7;
    while (pos < low.size() && (std::isspace(static_cast<unsigned char>(low[pos])) || low[pos] == '=' || low[pos] == '"' || low[pos] == '\'')) {
        ++pos;
    }
    size_t end = pos;
    while (end < low.size() && (std::isalnum(static_cast<unsigned char>(low[end])) || low[end] == '-' || low[end] == '_')) {
        ++end;
    }
    return low.substr(pos, end - pos);
}

std::string HttpClient::decodeHtmlToUtf8(const std::vector<uint8_t>& body, const std::string& contentType) {
    if (body.empty()) return {};
    // Strip UTF-8 BOM if present
    size_t offset = 0;
    if (body.size() >= 3 && body[0] == 0xEF && body[1] == 0xBB && body[2] == 0xBF) {
        offset = 3;
        return std::string(reinterpret_cast<const char*>(body.data() + offset), body.size() - offset);
    }

    std::string cs = extractCharsetToken(contentType);
    if (cs.empty()) {
        size_t scanLen = std::min<size_t>(body.size(), 4096);
        std::string head(reinterpret_cast<const char*>(body.data()), scanLen);
        std::string lhead = toLowerCopy(head);
        size_t mp = 0;
        while ((mp = lhead.find("<meta", mp)) != std::string::npos) {
            size_t gt = lhead.find('>', mp);
            if (gt == std::string::npos) break;
            std::string tag = lhead.substr(mp, gt - mp + 1);
            if (tag.find("charset") != std::string::npos) {
                cs = extractCharsetToken(tag);
                if (!cs.empty()) break;
            }
            mp = gt + 1;
        }
    }

    bool forceWin1252 = (cs == "iso-8859-1" || cs == "iso8859-1" || cs == "iso_8859-1" ||
                         cs == "latin1" || cs == "latin-1" || cs == "l1" ||
                         cs == "windows-1252" || cs == "cp1252" || cs == "x-cp1252" || cs == "ansi");
    bool declaredUtf8 = (cs == "utf-8" || cs == "utf8");

    if (!forceWin1252 && (declaredUtf8 || isValidUtf8Bytes(body.data(), body.size()))) {
        return std::string(reinterpret_cast<const char*>(body.data()), body.size());
    }

    // WHATWG Encoding Standard: ISO-8859-1 / Windows-1252 -> UTF-8 table for 0x80..0x9F
    static constexpr uint16_t kWin1252[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
    };
    std::string out;
    out.reserve(body.size() + body.size() / 8);
    for (uint8_t b : body) {
        if (b < 0x80u) {
            out.push_back(static_cast<char>(b));
        } else if (b < 0xA0u) {
            appendUtf8Codepoint(out, kWin1252[b - 0x80u]);
        } else {
            appendUtf8Codepoint(out, b);
        }
    }
    return out;
}

#if defined(MACWEB_REAL_MACOS)

static HttpResponse macosHttpRequest(const std::string& method, const std::string& url,
                                     const std::string& postBody,
                                     const std::string& referer, int timeoutSec,
                                     const std::string& ifNoneMatch = {},
                                     const std::string& ifModifiedSince = {},
                                     const std::string& contentType = {},
                                     const std::vector<std::pair<std::string, std::string>>& extraHeaders = {}) {
    (void)timeoutSec;
    HttpResponse res;
    std::string currentUrl = url;
    res.finalUrl = currentUrl;
    std::string verb = method.empty() ? "GET" : method;
    bool hasBody = !postBody.empty() || verb == "POST" || verb == "PUT" || verb == "PATCH";

    for (int hop = 0; hop < 6; ++hop) {
        res.finalUrl = currentUrl;
        res.body.clear();
        res.contentType.clear();
        res.etag.clear();
        res.lastModified.clear();
        res.responseHeaders.clear();
        res.statusCode = 0;
        res.ok = false;
        res.error.clear();

#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
        std::string pUrl = HttpClient::proxyUrl();
        std::string connectUrl = pUrl.empty() ? currentUrl : pUrl;
        constexpr bool useTls = false;
#else
        std::string connectUrl = currentUrl;
        bool useTls = (currentUrl.rfind("https://", 0) == 0);
#endif
        size_t schemeEnd = connectUrl.find("://");
        size_t hostStart = (schemeEnd == std::string::npos) ? 0 : schemeEnd + 3;
        size_t pathStart = connectUrl.find('/', hostStart);
        std::string hostPort = (pathStart == std::string::npos)
                                   ? connectUrl.substr(hostStart)
                                   : connectUrl.substr(hostStart, pathStart - hostStart);
        std::string host = hostPort;
        uint16_t port = useTls ? 443 : 80;
        size_t colon = hostPort.rfind(':');
        if (colon != std::string::npos) {
            host = hostPort.substr(0, colon);
            try { port = static_cast<uint16_t>(std::stoi(hostPort.substr(colon + 1))); } catch (...) {}
        }

#if (MACWEB_NETWORK_MODE == MACWEB_NET_MODE_STANDALONE) && !defined(MACWEB_HAS_MBEDTLS)
        if (useTls) {
            res.error = "Mode 3 HTTPS on Classic Mac OS requires building with mbedTLS (-DMACWEB_HAS_MBEDTLS=ON), "
                        "or rebuild for Mode 1 (Proxy) with -DMACWEB_NETWORK_MODE=PROXY.";
            return res;
        }
#endif

        OSStatus err = InitOpenTransport();
        if (err != noErr) {
            res.error = "InitOpenTransport failed (" + std::to_string(err) + ").";
            return res;
        }

        InetSvcRef inetSvc = OTOpenInternetServices(kDefaultInternetServicesPath, 0, &err);
        if (err != noErr || !inetSvc) {
            CloseOpenTransport();
            res.error = "OTOpenInternetServices failed.";
            return res;
        }

        InetHostInfo hinfo{};
        err = OTInetStringToAddress(inetSvc, const_cast<char*>(host.c_str()), &hinfo);
        OTCloseProvider(inetSvc);
        if (err != noErr || hinfo.addrs[0] == 0) {
            CloseOpenTransport();
            res.error = "DNS lookup failed for " + host;
            return res;
        }

        EndpointRef ep = OTOpenEndpoint(OTCreateConfiguration(kTCPName), 0, nullptr, &err);
        if (err != noErr || !ep) {
            CloseOpenTransport();
            res.error = "OTOpenEndpoint(tcp) failed.";
            return res;
        }
        OTSetSynchronous(ep);
        OTSetBlocking(ep);
        OTBind(ep, nullptr, nullptr);

        InetAddress destAddr{};
        OTInitInetAddress(&destAddr, port, hinfo.addrs[0]);
        TCall sndCall{};
        sndCall.addr.buf = reinterpret_cast<UInt8*>(&destAddr);
        sndCall.addr.len = sizeof(destAddr);
        err = OTConnect(ep, &sndCall, nullptr);
        if (err != noErr) {
            OTCloseProvider(ep);
            CloseOpenTransport();
            res.error = "OTConnect failed to " + host + ":" + std::to_string(port);
            return res;
        }

#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
        std::string reqTarget = currentUrl;
#else
        std::string reqTarget = (pathStart == std::string::npos) ? "/" : connectUrl.substr(pathStart);
#endif
        size_t origScheme = currentUrl.find("://");
        size_t origHostS = (origScheme == std::string::npos) ? 0 : origScheme + 3;
        size_t origPathS = currentUrl.find('/', origHostS);
        std::string origHost = (origPathS == std::string::npos)
                                   ? currentUrl.substr(origHostS)
                                   : currentUrl.substr(origHostS, origPathS - origHostS);
        std::string cookieHdr = HttpClient::cookieHeaderForUrl(currentUrl);
        std::string cookieLine = cookieHdr.empty() ? std::string() : ("Cookie: " + cookieHdr + "\r\n");
        std::string refLine = referer.empty() ? std::string() : ("Referer: " + referer + "\r\n");
        std::string condLines;
        if (hop == 0 && !hasBody) {
            if (!ifNoneMatch.empty()) condLines += "If-None-Match: " + ifNoneMatch + "\r\n";
            if (!ifModifiedSince.empty()) condLines += "If-Modified-Since: " + ifModifiedSince + "\r\n";
        }
        bool hasCustomCt = false;
        std::string extraLines;
        if (hop == 0) {
            for (const auto& kv : extraHeaders) {
                if (kv.first.empty()) continue;
                if (toLowerCopy(kv.first) == "content-type") hasCustomCt = true;
                extraLines += kv.first + ": " + kv.second + "\r\n";
            }
        }
        std::string ctLine;
        if (!hasCustomCt && hasBody) {
            ctLine = "Content-Type: " + (contentType.empty() ? std::string("application/x-www-form-urlencoded") : contentType) + "\r\n";
        }
        std::string req = verb + " " + reqTarget + " HTTP/1.0\r\n"
              "Host: " + origHost + "\r\n"
              "User-Agent: " + HttpClient::userAgent() + "\r\n"
              + refLine + cookieLine + condLines + extraLines + ctLine;
        if (hasBody) {
            req += "Content-Length: " + std::to_string(postBody.size()) + "\r\n";
        }
        req += "Connection: close\r\n\r\n";
        if (hasBody) req += postBody;

        std::vector<uint8_t> raw;
#if (MACWEB_NETWORK_MODE == MACWEB_NET_MODE_STANDALONE) && defined(MACWEB_HAS_MBEDTLS)
        if (useTls) {
            mbedtls_ssl_context ssl;
            mbedtls_ssl_config conf;
            mbedtls_entropy_context entropy;
            mbedtls_ctr_drbg_context ctr_drbg;
            mbedtls_ssl_init(&ssl);
            mbedtls_ssl_config_init(&conf);
            mbedtls_entropy_init(&entropy);
            mbedtls_ctr_drbg_init(&ctr_drbg);
            const char* pers = "macweb_ppc_tls";
            mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                  reinterpret_cast<const unsigned char*>(pers), std::strlen(pers));
            mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
            mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_OPTIONAL);
            mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);
            mbedtls_ssl_setup(&ssl, &conf);
            mbedtls_ssl_set_hostname(&ssl, origHost.c_str());

            auto bioSend = [](void* ctx, const unsigned char* buf, size_t len) -> int {
                OTResult r = OTSnd(static_cast<EndpointRef>(ctx), const_cast<unsigned char*>(buf), len, 0);
                return (r < 0) ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : static_cast<int>(r);
            };
            auto bioRecv = [](void* ctx, unsigned char* buf, size_t len) -> int {
                OTFlags flags = 0;
                OTResult r = OTRcv(static_cast<EndpointRef>(ctx), buf, len, &flags);
                if (r == kOTLookErr) return 0;
                return (r < 0) ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : static_cast<int>(r);
            };
            mbedtls_ssl_set_bio(&ssl, ep, bioSend, bioRecv, nullptr);
            if (mbedtls_ssl_handshake(&ssl) == 0) {
                mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(req.data()), req.size());
                unsigned char buf[4096];
                int n = 0;
                while ((n = mbedtls_ssl_read(&ssl, buf, sizeof(buf))) > 0 && raw.size() < 4 * 1024 * 1024) {
                    raw.insert(raw.end(), buf, buf + n);
                }
                mbedtls_ssl_close_notify(&ssl);
            } else {
                res.error = "mbedTLS handshake failed for " + origHost;
            }
            mbedtls_ssl_free(&ssl);
            mbedtls_ssl_config_free(&conf);
            mbedtls_ctr_drbg_free(&ctr_drbg);
            mbedtls_entropy_free(&entropy);
        } else
#endif
        {
            OTSnd(ep, const_cast<char*>(req.data()), req.size(), 0);
            uint8_t buf[4096];
            OTFlags flags = 0;
            OTResult n = 0;
            while ((n = OTRcv(ep, buf, sizeof(buf), &flags)) > 0 && raw.size() < 4 * 1024 * 1024) {
                raw.insert(raw.end(), buf, buf + n);
            }
        }

        OTCloseProvider(ep);
        CloseOpenTransport();

        std::string rawStr(reinterpret_cast<const char*>(raw.data()), raw.size());
        size_t hdrEnd = rawStr.find("\r\n\r\n");
        if (hdrEnd == std::string::npos) {
            if (res.error.empty()) res.error = "Malformed HTTP response from " + host;
            return res;
        }

        std::string hdrs = rawStr.substr(0, hdrEnd);
        size_t sp1 = hdrs.find(' ');
        if (sp1 != std::string::npos) {
            try { res.statusCode = std::stoi(hdrs.substr(sp1 + 1)); } catch (...) {}
        }
        std::string redirectLocation;
        size_t pos = 0;
        while (pos < hdrs.size()) {
            size_t eol = hdrs.find("\r\n", pos);
            std::string line = (eol == std::string::npos) ? hdrs.substr(pos) : hdrs.substr(pos, eol - pos);
            std::string lline = toLowerCopy(line);
            size_t hdrColon = line.find(':');
            if (hdrColon != std::string::npos) {
                std::string hk = toLowerCopy(trimWS(line.substr(0, hdrColon)));
                std::string hv = trimWS(line.substr(hdrColon + 1));
                if (!hk.empty()) res.responseHeaders[hk] = hv;
            }
            if (lline.rfind("set-cookie:", 0) == 0) {
                HttpClient::storeSetCookie(currentUrl, trimWS(line.substr(11)));
            } else if (lline.rfind("content-type:", 0) == 0) {
                res.contentType = trimWS(line.substr(13));
            } else if (lline.rfind("etag:", 0) == 0) {
                res.etag = trimWS(line.substr(5));
            } else if (lline.rfind("last-modified:", 0) == 0) {
                res.lastModified = trimWS(line.substr(14));
            } else if (lline.rfind("location:", 0) == 0) {
                redirectLocation = trimWS(line.substr(9));
            }
            if (eol == std::string::npos) break;
            pos = eol + 2;
        }

        if ((res.statusCode == 301 || res.statusCode == 302 || res.statusCode == 303 ||
             res.statusCode == 307 || res.statusCode == 308) && !redirectLocation.empty()) {
            currentUrl = HttpClient::resolveUrl(currentUrl, redirectLocation);
            if (res.statusCode == 301 || res.statusCode == 302 || res.statusCode == 303) {
                verb = "GET";
                hasBody = false;
            }
            continue;
        }

        res.body.assign(raw.begin() + static_cast<ptrdiff_t>(hdrEnd + 4), raw.end());
        res.ok = (res.statusCode >= 200 && res.statusCode < 400);
        break;
    }
    return res;
}

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    return macosHttpRequest("GET", url, {}, {}, timeoutSec);
}

HttpResponse HttpClient::getWithReferer(const std::string& url, const std::string& referer, int timeoutSec) {
    return macosHttpRequest("GET", url, {}, referer, timeoutSec);
}

HttpResponse HttpClient::getConditional(const std::string& url, const std::string& referer, int timeoutSec) {
    std::string etag, lm;
    lookupCachedValidators(url, etag, lm);
    HttpResponse resp = macosHttpRequest("GET", url, {}, referer, timeoutSec, etag, lm);
    if (resp.statusCode == 304) return resolveNotModified(url, resp);
    if (resp.ok && resp.body.size() <= 4 * 1024 * 1024) seedCacheEntry(url, resp);
    return resp;
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return macosHttpRequest("POST", url, formBody, {}, timeoutSec);
}

HttpResponse HttpClient::request(const std::string& method, const std::string& url,
                                 const std::string& body, const std::string& contentType,
                                 const std::vector<std::pair<std::string, std::string>>& extraHeaders,
                                 int timeoutSec) {
    return macosHttpRequest(method, url, body, {}, timeoutSec, {}, {}, contentType, extraHeaders);
}

#elif defined(_WIN32)

static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

static HttpResponse winHttpRequest(const std::string& method, const std::string& url,
                                   const std::string& postBody,
                                   const std::string& referer, int timeoutSec,
                                   const std::string& ifNoneMatch = {},
                                   const std::string& ifModifiedSince = {},
                                   const std::string& contentType = {},
                                   const std::vector<std::pair<std::string, std::string>>& extraHeaders = {}) {
    HttpResponse res;
    std::string currentUrl = url;
    res.finalUrl = currentUrl;
    std::string curMethod = method.empty() ? "GET" : method;
    bool sendAsPost = (curMethod == "POST" || curMethod == "PUT" || curMethod == "PATCH");
    std::wstring wUa = utf8ToWide(HttpClient::userAgent());

#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
    std::string pUrl = HttpClient::proxyUrl();
    std::wstring wProxy;
    DWORD accessType = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
    LPCWSTR proxyName = WINHTTP_NO_PROXY_NAME;
    if (!pUrl.empty()) {
        std::string stripped = pUrl;
        size_t sp = stripped.find("://");
        if (sp != std::string::npos) stripped = stripped.substr(sp + 3);
        while (!stripped.empty() && stripped.back() == '/') stripped.pop_back();
        if (!stripped.empty()) {
            wProxy = utf8ToWide(stripped);
            accessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
            proxyName = wProxy.c_str();
        }
    }
    HINTERNET hSession = WinHttpOpen(wUa.c_str(), accessType, proxyName, WINHTTP_NO_PROXY_BYPASS, 0);
#else
    HINTERNET hSession = WinHttpOpen(wUa.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
#endif
    if (!hSession) {
        res.error = "WinHttpOpen failed.";
        return res;
    }

    DWORD ms = static_cast<DWORD>(timeoutSec * 1000);
    WinHttpSetTimeouts(hSession, ms, ms, ms, ms);

    for (int hop = 0; hop < 8; ++hop) {
        res.finalUrl = currentUrl;
        res.body.clear();
        res.contentType.clear();
        res.statusCode = 0;
        res.error.clear();

        std::wstring wurl = utf8ToWide(currentUrl);
        URL_COMPONENTS uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t host[256] = {};
        wchar_t path[2048] = {};
        uc.lpszHostName = host;
        uc.dwHostNameLength = 256;
        uc.lpszUrlPath = path;
        uc.dwUrlPathLength = 2048;

        if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
            res.error = "Invalid URL: " + currentUrl;
            WinHttpCloseHandle(hSession);
            return res;
        }

        HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
        if (!hConnect) {
            res.error = "Failed to connect to host.";
            WinHttpCloseHandle(hSession);
            return res;
        }

        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        const wchar_t* reqPath = (path[0] != 0) ? path : L"/";
        std::wstring wVerb = utf8ToWide(curMethod);
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, wVerb.c_str(), reqPath, nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            res.error = "WinHttpOpenRequest failed.";
            WinHttpCloseHandle(hSession);
            return res;
        }

        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));
        DWORD disableCookies = WINHTTP_DISABLE_COOKIES;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disableCookies, sizeof(disableCookies));
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));

        std::string hdrStr = "Accept-Language: en-US,en;q=0.9\r\n";
        if (!referer.empty()) hdrStr += "Referer: " + referer + "\r\n";
        bool hasCustomCt = false;
        for (const auto& kv : extraHeaders) {
            if (kv.first.empty()) continue;
            if (toLowerCopy(kv.first) == "content-type") hasCustomCt = true;
            hdrStr += kv.first + ": " + kv.second + "\r\n";
        }
        if (sendAsPost && !hasCustomCt) {
            hdrStr += "Content-Type: " + (contentType.empty() ? std::string("application/x-www-form-urlencoded") : contentType) + "\r\n";
        }
        if (!sendAsPost && hop == 0) {
            if (!ifNoneMatch.empty()) hdrStr += "If-None-Match: " + ifNoneMatch + "\r\n";
            if (!ifModifiedSince.empty()) hdrStr += "If-Modified-Since: " + ifModifiedSince + "\r\n";
        }
        std::string cookieHdr = HttpClient::cookieHeaderForUrl(currentUrl);
        if (!cookieHdr.empty()) hdrStr += "Cookie: " + cookieHdr + "\r\n";
        std::wstring wHdrs = utf8ToWide(hdrStr);

        LPCWSTR extraHdrs = wHdrs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : wHdrs.c_str();
        DWORD extraLen = wHdrs.empty() ? 0 : static_cast<DWORD>(wHdrs.size());
        LPVOID optData = (sendAsPost && !postBody.empty()) ? const_cast<char*>(postBody.data()) : WINHTTP_NO_REQUEST_DATA;
        DWORD optLen = sendAsPost ? static_cast<DWORD>(postBody.size()) : 0;

        if (!WinHttpSendRequest(hRequest, extraHdrs, extraLen, optData, optLen, optLen, 0) ||
            !WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD err = GetLastError();
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            res.error = "HTTP request failed (WinHTTP error " + std::to_string(err) + ").";
            return res;
        }

        for (DWORD ckIdx = 0; ; ) {
            wchar_t ckBuf[4096] = {};
            DWORD ckSize = sizeof(ckBuf);
            if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_SET_COOKIE,
                                     WINHTTP_HEADER_NAME_BY_INDEX, ckBuf, &ckSize, &ckIdx)) {
                break;
            }
            HttpClient::storeSetCookie(currentUrl, wideToUtf8(ckBuf));
        }

        DWORD statusCode = 0, statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        res.statusCode = static_cast<int>(statusCode);

        if (statusCode == 301 || statusCode == 302 || statusCode == 303 || statusCode == 307 || statusCode == 308) {
            wchar_t locBuf[2048] = {};
            DWORD locSize = sizeof(locBuf);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
                                    WINHTTP_HEADER_NAME_BY_INDEX, locBuf, &locSize, WINHTTP_NO_HEADER_INDEX)) {
                std::string loc = wideToUtf8(locBuf);
                WinHttpCloseHandle(hRequest);
                WinHttpCloseHandle(hConnect);
                if (!loc.empty()) {
                    currentUrl = HttpClient::resolveUrl(currentUrl, loc);
                    if (statusCode == 301 || statusCode == 302 || statusCode == 303) {
                        sendAsPost = false;
                        curMethod = "GET";
                    }
                    continue;
                }
            }
        }

        wchar_t ctBuf[256] = {};
        DWORD ctSize = sizeof(ctBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE,
                                WINHTTP_HEADER_NAME_BY_INDEX, ctBuf, &ctSize, WINHTTP_NO_HEADER_INDEX)) {
            res.contentType = wideToUtf8(ctBuf);
            res.responseHeaders["content-type"] = res.contentType;
        }

        // Capture all response headers for Fetch API Headers.get()
        DWORD rawHdrSize = 0;
        if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                                 WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER,
                                 &rawHdrSize, WINHTTP_NO_HEADER_INDEX) &&
            rawHdrSize > 0 && rawHdrSize < 65536) {
            std::wstring rawW(rawHdrSize / sizeof(wchar_t) + 1, L'\0');
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                                    WINHTTP_HEADER_NAME_BY_INDEX, rawW.data(),
                                    &rawHdrSize, WINHTTP_NO_HEADER_INDEX)) {
                std::string rawU = wideToUtf8(rawW);
                size_t p = 0;
                while (p < rawU.size()) {
                    size_t eol = rawU.find("\r\n", p);
                    std::string ln = (eol == std::string::npos) ? rawU.substr(p) : rawU.substr(p, eol - p);
                    size_t col = ln.find(':');
                    if (col != std::string::npos) {
                        std::string hk = toLowerCopy(trimWS(ln.substr(0, col)));
                        std::string hv = trimWS(ln.substr(col + 1));
                        if (!hk.empty()) res.responseHeaders[hk] = hv;
                    }
                    if (eol == std::string::npos) break;
                    p = eol + 2;
                }
            }
        }

        wchar_t cdBuf[512] = {};
        DWORD cdSize = sizeof(cdBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, L"Content-Disposition",
                                cdBuf, &cdSize, WINHTTP_NO_HEADER_INDEX)) {
            res.suggestedFilename = HttpClient::parseContentDispositionFilename(wideToUtf8(cdBuf));
        }

        wchar_t etBuf[256] = {};
        DWORD etSize = sizeof(etBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_ETAG,
                                WINHTTP_HEADER_NAME_BY_INDEX, etBuf, &etSize, WINHTTP_NO_HEADER_INDEX)) {
            res.etag = trimWS(wideToUtf8(etBuf));
        }

        wchar_t lmBuf[256] = {};
        DWORD lmSize = sizeof(lmBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LAST_MODIFIED,
                                WINHTTP_HEADER_NAME_BY_INDEX, lmBuf, &lmSize, WINHTTP_NO_HEADER_INDEX)) {
            res.lastModified = trimWS(wideToUtf8(lmBuf));
        }

        constexpr size_t MAX_BODY = 32 * 1024 * 1024;
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0 && res.body.size() < MAX_BODY) {
            size_t chunk = std::min<size_t>(avail, MAX_BODY - res.body.size());
            size_t prev = res.body.size();
            res.body.resize(prev + chunk);
            DWORD readBytes = 0;
            if (!WinHttpReadData(hRequest, res.body.data() + prev, static_cast<DWORD>(chunk), &readBytes)) {
                res.body.resize(prev);
                break;
            }
            res.body.resize(prev + readBytes);
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        break;
    }

    res.ok = (res.statusCode >= 200 && res.statusCode < 300);
    if (!res.ok) res.error = "HTTP status " + std::to_string(res.statusCode);

    WinHttpCloseHandle(hSession);
    return res;
}

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    return winHttpRequest("GET", url, {}, {}, timeoutSec);
}

HttpResponse HttpClient::getWithReferer(const std::string& url, const std::string& referer, int timeoutSec) {
    return winHttpRequest("GET", url, {}, referer, timeoutSec);
}

HttpResponse HttpClient::getConditional(const std::string& url, const std::string& referer, int timeoutSec) {
    std::string etag, lm;
    lookupCachedValidators(url, etag, lm);
    HttpResponse resp = winHttpRequest("GET", url, {}, referer, timeoutSec, etag, lm);
    if (resp.statusCode == 304) return resolveNotModified(url, resp);
    if (resp.ok && resp.body.size() <= 4 * 1024 * 1024) seedCacheEntry(url, resp);
    return resp;
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return winHttpRequest("POST", url, formBody, {}, timeoutSec);
}

HttpResponse HttpClient::request(const std::string& method, const std::string& url,
                                 const std::string& body, const std::string& contentType,
                                 const std::vector<std::pair<std::string, std::string>>& extraHeaders,
                                 int timeoutSec) {
    return winHttpRequest(method, url, body, {}, timeoutSec, {}, {}, contentType, extraHeaders);
}

#elif defined(__EMSCRIPTEN__)

static HttpResponse wasmUnsupportedHttp(const std::string& url) {
    HttpResponse res;
    res.finalUrl = url;
    res.statusCode = 0;
    res.ok = false;
    res.error = "Direct external HTTP requests are blocked by browser CORS in WebAssembly mode. Use built-in about: pages or local HTML files.";
    return res;
}

HttpResponse HttpClient::get(const std::string& url, int /*timeoutSec*/) {
    return wasmUnsupportedHttp(url);
}

HttpResponse HttpClient::getWithReferer(const std::string& url, const std::string& /*referer*/, int /*timeoutSec*/) {
    return wasmUnsupportedHttp(url);
}

HttpResponse HttpClient::getConditional(const std::string& url, const std::string& /*referer*/, int /*timeoutSec*/) {
    return wasmUnsupportedHttp(url);
}

HttpResponse HttpClient::post(const std::string& url, const std::string& /*formBody*/, int /*timeoutSec*/) {
    return wasmUnsupportedHttp(url);
}

HttpResponse HttpClient::request(const std::string& /*method*/, const std::string& url,
                                 const std::string& /*body*/, const std::string& /*contentType*/,
                                 const std::vector<std::pair<std::string, std::string>>& /*extraHeaders*/,
                                 int /*timeoutSec*/) {
    return wasmUnsupportedHttp(url);
}

#else // Linux (x64, m68k, ppc): self-contained dlopen("libcurl.so.4") — zero dev-header dependency!

namespace {

using CURL = void;
using CURLcode = int;
struct curl_slist;
using PFN_curl_easy_init       = CURL* (*)();
using PFN_curl_easy_setopt     = CURLcode (*)(CURL*, int, ...);
using PFN_curl_easy_perform    = CURLcode (*)(CURL*);
using PFN_curl_easy_getinfo    = CURLcode (*)(CURL*, int, ...);
using PFN_curl_easy_cleanup    = void (*)(CURL*);
using PFN_curl_easy_strerror   = const char* (*)(CURLcode);
using PFN_curl_slist_append    = curl_slist* (*)(curl_slist*, const char*);
using PFN_curl_slist_free_all  = void (*)(curl_slist*);
using PFN_curl_global_init     = CURLcode (*)(long);

static constexpr int CM_CURLOPT_URL             = 10002;
static constexpr int CM_CURLOPT_PROXY           = 10004;
static constexpr int CM_CURLOPT_WRITEDATA       = 10001;
static constexpr int CM_CURLOPT_POSTFIELDS      = 10015;
static constexpr int CM_CURLOPT_REFERER         = 10016;
static constexpr int CM_CURLOPT_USERAGENT       = 10018;
static constexpr int CM_CURLOPT_COOKIE          = 10022;
static constexpr int CM_CURLOPT_HTTPHEADER      = 10023;
static constexpr int CM_CURLOPT_HEADERDATA      = 10029;
static constexpr int CM_CURLOPT_CUSTOMREQUEST   = 10036;
static constexpr int CM_CURLOPT_ACCEPT_ENCODING = 10102;
static constexpr int CM_CURLOPT_WRITEFUNCTION   = 20011;
static constexpr int CM_CURLOPT_HEADERFUNCTION  = 20079;
static constexpr int CM_CURLOPT_POSTFIELDSIZE   = 60;
static constexpr int CM_CURLOPT_FOLLOWLOCATION  = 52;
static constexpr int CM_CURLOPT_TIMEOUT         = 13;
static constexpr int CM_CURLOPT_NOSIGNAL        = 99;
static constexpr int CM_CURLINFO_RESPONSE_CODE  = 0x200002;
static constexpr int CM_CURLINFO_CONTENT_TYPE   = 0x100012;

struct DynCurl {
    sync::mutex mu;
    void* handle = nullptr;
    PFN_curl_easy_init init = nullptr;
    PFN_curl_easy_setopt setopt = nullptr;
    PFN_curl_easy_perform perform = nullptr;
    PFN_curl_easy_getinfo getinfo = nullptr;
    PFN_curl_easy_cleanup cleanup = nullptr;
    PFN_curl_easy_strerror strerror = nullptr;
    PFN_curl_slist_append slistAppend = nullptr;
    PFN_curl_slist_free_all slistFree = nullptr;
    bool tried = false;

    bool load() {
        sync::lock_guard<sync::mutex> lk(mu);
        if (tried) return init != nullptr;
        tried = true;
        const char* libs[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
        for (const char* name : libs) {
            handle = dlopen(name, RTLD_LAZY);
            if (handle) break;
        }
        if (!handle) return false;
        auto ginit = reinterpret_cast<PFN_curl_global_init>(dlsym(handle, "curl_global_init"));
        if (ginit) ginit(3L); // CURL_GLOBAL_DEFAULT
        init        = reinterpret_cast<PFN_curl_easy_init>(dlsym(handle, "curl_easy_init"));
        setopt      = reinterpret_cast<PFN_curl_easy_setopt>(dlsym(handle, "curl_easy_setopt"));
        perform     = reinterpret_cast<PFN_curl_easy_perform>(dlsym(handle, "curl_easy_perform"));
        getinfo     = reinterpret_cast<PFN_curl_easy_getinfo>(dlsym(handle, "curl_easy_getinfo"));
        cleanup     = reinterpret_cast<PFN_curl_easy_cleanup>(dlsym(handle, "curl_easy_cleanup"));
        strerror    = reinterpret_cast<PFN_curl_easy_strerror>(dlsym(handle, "curl_easy_strerror"));
        slistAppend = reinterpret_cast<PFN_curl_slist_append>(dlsym(handle, "curl_slist_append"));
        slistFree   = reinterpret_cast<PFN_curl_slist_free_all>(dlsym(handle, "curl_slist_free_all"));
        if (!init || !setopt || !perform || !getinfo || !cleanup) {
            init = nullptr;
            return false;
        }
        return true;
    }
};

static DynCurl gCurl;

static size_t curlWriteCB(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* body = static_cast<std::vector<uint8_t>*>(userdata);
    size_t total = size * nmemb;
    constexpr size_t MAX_BODY = 32 * 1024 * 1024;
    if (body->size() >= MAX_BODY) return 0;
    size_t take = std::min(total, MAX_BODY - body->size());
    body->insert(body->end(), reinterpret_cast<uint8_t*>(ptr), reinterpret_cast<uint8_t*>(ptr) + take);
    return total;
}

struct CurlHeaderState {
    std::string requestUrl;
    std::string suggestedFilename;
    std::string redirectLocation;
    std::string etag;
    std::string lastModified;
    std::unordered_map<std::string, std::string> responseHeaders;
};

static size_t curlHeaderCB(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* st = static_cast<CurlHeaderState*>(userdata);
    size_t total = size * nmemb;
    std::string line(ptr, total);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    std::string low = toLowerCopy(line);
    size_t col = line.find(':');
    if (col != std::string::npos) {
        std::string hk = toLowerCopy(trimWS(line.substr(0, col)));
        std::string hv = trimWS(line.substr(col + 1));
        if (!hk.empty()) st->responseHeaders[hk] = hv;
    }
    if (low.rfind("content-disposition:", 0) == 0) {
        std::string fn = HttpClient::parseContentDispositionFilename(line.substr(20));
        if (!fn.empty()) st->suggestedFilename = fn;
    } else if (low.rfind("set-cookie:", 0) == 0) {
        HttpClient::storeSetCookie(st->requestUrl, trimWS(line.substr(11)));
    } else if (low.rfind("location:", 0) == 0) {
        st->redirectLocation = trimWS(line.substr(9));
    } else if (low.rfind("etag:", 0) == 0) {
        st->etag = trimWS(line.substr(5));
    } else if (low.rfind("last-modified:", 0) == 0) {
        st->lastModified = trimWS(line.substr(14));
    }
    return total;
}

} // namespace

static HttpResponse curlHttpRequest(const std::string& method, const std::string& url,
                                    const std::string& postBody,
                                    const std::string& referer, int timeoutSec,
                                    const std::string& ifNoneMatch = {},
                                    const std::string& ifModifiedSince = {},
                                    const std::string& contentType = {},
                                    const std::vector<std::pair<std::string, std::string>>& extraHeaders = {}) {
    HttpResponse res;
    std::string currentUrl = url;
    res.finalUrl = currentUrl;
    std::string curMethod = method.empty() ? "GET" : method;
    bool sendAsPost = (curMethod == "POST" || curMethod == "PUT" || curMethod == "PATCH");

    if (!gCurl.load()) {
        res.error = "libcurl.so.4 not available on this Linux host.";
        return res;
    }

    std::string ua = HttpClient::userAgent();

    for (int hop = 0; hop < 8; ++hop) {
        res.finalUrl = currentUrl;
        res.body.clear();
        res.contentType.clear();
        res.suggestedFilename.clear();
        res.statusCode = 0;
        res.error.clear();

        CURL* c = gCurl.init();
        if (!c) {
            res.error = "curl_easy_init failed.";
            return res;
        }

        CurlHeaderState hdrState;
        hdrState.requestUrl = currentUrl;

        curl_slist* headers = nullptr;
        if (gCurl.slistAppend) {
            headers = gCurl.slistAppend(headers, "Accept-Language: en-US,en;q=0.9");
            headers = gCurl.slistAppend(headers, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/png,image/svg+xml,*/*;q=0.8");
            bool hasCustomCt = false;
            if (hop == 0) {
                for (const auto& kv : extraHeaders) {
                    if (kv.first.empty()) continue;
                    if (toLowerCopy(kv.first) == "content-type") hasCustomCt = true;
                    std::string line = kv.first + ": " + kv.second;
                    headers = gCurl.slistAppend(headers, line.c_str());
                }
            }
            if (sendAsPost && !hasCustomCt && !contentType.empty()) {
                std::string ctLine = "Content-Type: " + contentType;
                headers = gCurl.slistAppend(headers, ctLine.c_str());
            }
            if (!sendAsPost && hop == 0) {
                if (!ifNoneMatch.empty()) {
                    std::string h = "If-None-Match: " + ifNoneMatch;
                    headers = gCurl.slistAppend(headers, h.c_str());
                }
                if (!ifModifiedSince.empty()) {
                    std::string h = "If-Modified-Since: " + ifModifiedSince;
                    headers = gCurl.slistAppend(headers, h.c_str());
                }
            }
            if (headers) gCurl.setopt(c, CM_CURLOPT_HTTPHEADER, headers);
        }

        gCurl.setopt(c, CM_CURLOPT_URL, currentUrl.c_str());
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
        std::string pUrl = HttpClient::proxyUrl();
        if (!pUrl.empty()) {
            gCurl.setopt(c, CM_CURLOPT_PROXY, pUrl.c_str());
        }
#endif
        gCurl.setopt(c, CM_CURLOPT_USERAGENT, ua.c_str());
        if (!referer.empty()) {
            gCurl.setopt(c, CM_CURLOPT_REFERER, referer.c_str());
        }
        gCurl.setopt(c, CM_CURLOPT_ACCEPT_ENCODING, ""); // Enable gzip/deflate/br/zstd automatically
        gCurl.setopt(c, CM_CURLOPT_FOLLOWLOCATION, 0L);
        gCurl.setopt(c, CM_CURLOPT_TIMEOUT, static_cast<long>(timeoutSec));
        gCurl.setopt(c, CM_CURLOPT_NOSIGNAL, 1L); // Thread-safe timeouts across parallel workers!
        gCurl.setopt(c, CM_CURLOPT_WRITEFUNCTION, reinterpret_cast<void*>(&curlWriteCB));
        gCurl.setopt(c, CM_CURLOPT_WRITEDATA, &res.body);
        gCurl.setopt(c, CM_CURLOPT_HEADERFUNCTION, reinterpret_cast<void*>(&curlHeaderCB));
        gCurl.setopt(c, CM_CURLOPT_HEADERDATA, &hdrState);

        std::string cookieHdr = HttpClient::cookieHeaderForUrl(currentUrl);
        if (!cookieHdr.empty()) {
            gCurl.setopt(c, CM_CURLOPT_COOKIE, cookieHdr.c_str());
        }
        if (sendAsPost) {
            gCurl.setopt(c, CM_CURLOPT_POSTFIELDS, postBody.c_str());
            gCurl.setopt(c, CM_CURLOPT_POSTFIELDSIZE, static_cast<long>(postBody.size()));
            if (curMethod != "POST") {
                gCurl.setopt(c, CM_CURLOPT_CUSTOMREQUEST, curMethod.c_str());
            }
        } else if (curMethod != "GET") {
            gCurl.setopt(c, CM_CURLOPT_CUSTOMREQUEST, curMethod.c_str());
        }

        CURLcode rc = gCurl.perform(c);
        if (rc != 0) {
            res.error = gCurl.strerror ? gCurl.strerror(rc) : ("curl error " + std::to_string(rc));
            if (headers && gCurl.slistFree) gCurl.slistFree(headers);
            gCurl.cleanup(c);
            return res;
        }

        long code = 0;
        gCurl.getinfo(c, CM_CURLINFO_RESPONSE_CODE, &code);
        res.statusCode = static_cast<int>(code);

        const char* ct = nullptr;
        if (gCurl.getinfo(c, CM_CURLINFO_CONTENT_TYPE, &ct) == 0 && ct) {
            res.contentType = ct;
        }
        res.suggestedFilename = hdrState.suggestedFilename;
        res.etag = hdrState.etag;
        res.lastModified = hdrState.lastModified;
        res.responseHeaders = std::move(hdrState.responseHeaders);
        if (headers && gCurl.slistFree) gCurl.slistFree(headers);
        gCurl.cleanup(c);

        if ((res.statusCode == 301 || res.statusCode == 302 || res.statusCode == 303 ||
             res.statusCode == 307 || res.statusCode == 308) && !hdrState.redirectLocation.empty()) {
            currentUrl = HttpClient::resolveUrl(currentUrl, hdrState.redirectLocation);
            if (res.statusCode == 301 || res.statusCode == 302 || res.statusCode == 303) {
                sendAsPost = false;
                curMethod = "GET";
            }
            continue;
        }
        break;
    }

    res.ok = (res.statusCode >= 200 && res.statusCode < 300);
    if (!res.ok) res.error = "HTTP status " + std::to_string(res.statusCode);
    return res;
}

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    return curlHttpRequest("GET", url, {}, {}, timeoutSec);
}

HttpResponse HttpClient::getWithReferer(const std::string& url, const std::string& referer, int timeoutSec) {
    return curlHttpRequest("GET", url, {}, referer, timeoutSec);
}

HttpResponse HttpClient::getConditional(const std::string& url, const std::string& referer, int timeoutSec) {
    std::string etag, lm;
    lookupCachedValidators(url, etag, lm);
    HttpResponse resp = curlHttpRequest("GET", url, {}, referer, timeoutSec, etag, lm);
    if (resp.statusCode == 304) return resolveNotModified(url, resp);
    if (resp.ok && resp.body.size() <= 4 * 1024 * 1024) seedCacheEntry(url, resp);
    return resp;
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return curlHttpRequest("POST", url, formBody, {}, timeoutSec);
}

HttpResponse HttpClient::request(const std::string& method, const std::string& url,
                                 const std::string& body, const std::string& contentType,
                                 const std::vector<std::pair<std::string, std::string>>& extraHeaders,
                                 int timeoutSec) {
    return curlHttpRequest(method, url, body, {}, timeoutSec, {}, {}, contentType, extraHeaders);
}

#endif

} // namespace mac
