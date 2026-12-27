#include "http_client.h"
#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#  include <windows.h>
#  include <winhttp.h>
#else
#  include <dlfcn.h>
#endif

namespace mac {

static std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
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

std::string HttpClient::resolveUrl(const std::string& baseUrl, const std::string& href) {
    if (href.empty()) return baseUrl;
    if (href.rfind("data:", 0) == 0 || href.rfind("about:", 0) == 0) {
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
    if (href[0] == '#') return baseUrl;

    // Extract scheme + host from baseUrl
    size_t schemeEnd = baseUrl.find("://");
    if (schemeEnd == std::string::npos) return encodeUrlSpaces(href);
    size_t hostStart = schemeEnd + 3;
    size_t pathStart = baseUrl.find('/', hostStart);
    std::string origin = (pathStart == std::string::npos) ? baseUrl : baseUrl.substr(0, pathStart);

    if (href[0] == '/') {
        return encodeUrlSpaces(origin + href);
    }
    if (href[0] == '?') {
        size_t q = baseUrl.find('?');
        return encodeUrlSpaces((q == std::string::npos ? baseUrl : baseUrl.substr(0, q)) + href);
    }

    // Relative to directory of baseUrl
    std::string path = (pathStart == std::string::npos) ? "/" : baseUrl.substr(pathStart);
    size_t q = path.find('?');
    if (q != std::string::npos) path.resize(q);
    size_t slash = path.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "/" : path.substr(0, slash + 1);
    return encodeUrlSpaces(origin + dir + href);
}

bool HttpClient::isMacDownload(const std::string& url, const std::string& contentType) {
    std::string lu = toLowerCopy(url);
    size_t q = lu.find('?');
    if (q != std::string::npos) lu.resize(q);
    static const char* exts[] = {".bin", ".dsk", ".img", ".hfv", ".image", ".rsrc"};
    for (const char* e : exts) {
        size_t elen = std::strlen(e);
        if (lu.size() >= elen && lu.compare(lu.size() - elen, elen, e) == 0) return true;
    }
    std::string ct = toLowerCopy(contentType);
    if (ct.find("macbinary") != std::string::npos || ct.find("octet-stream") != std::string::npos) {
        return true;
    }
    return false;
}

#ifdef _WIN32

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

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    HttpResponse res;
    std::string currentUrl = url;
    res.finalUrl = currentUrl;

    HINTERNET hSession = WinHttpOpen(
        L"ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error = "WinHttpOpen failed.";
        return res;
    }

    DWORD ms = static_cast<DWORD>(timeoutSec * 1000);
    WinHttpSetTimeouts(hSession, ms, ms, ms, ms);

    // Follow up to 8 redirects manually as well as via WinHTTP so HTTPS -> HTTP redirects
    // (such as macintoshrepository.org's classic Mac redirect) ALWAYS succeed cleanly on Windows!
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
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", reqPath, nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            res.error = "WinHttpOpenRequest failed.";
            WinHttpCloseHandle(hSession);
            return res;
        }

        // Disable WinHTTP's built-in redirect blocker so we handle all 3xx (including HTTPS->HTTP) cleanly
        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));

        if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD err = GetLastError();
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            res.error = "HTTP request failed (WinHTTP error " + std::to_string(err) + ").";
            return res;
        }

        DWORD statusCode = 0, statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        res.statusCode = static_cast<int>(statusCode);

        // Handle 301 / 302 / 303 / 307 / 308 redirects explicitly (including HTTPS -> HTTP!)
        if (statusCode == 301 || statusCode == 302 || statusCode == 303 || statusCode == 307 || statusCode == 308) {
            wchar_t locBuf[2048] = {};
            DWORD locSize = sizeof(locBuf);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
                                    WINHTTP_HEADER_NAME_BY_INDEX, locBuf, &locSize, WINHTTP_NO_HEADER_INDEX)) {
                std::string loc = wideToUtf8(locBuf);
                WinHttpCloseHandle(hRequest);
                WinHttpCloseHandle(hConnect);
                if (!loc.empty()) {
                    currentUrl = resolveUrl(currentUrl, loc);
                    continue;
                }
            }
        }

        wchar_t ctBuf[256] = {};
        DWORD ctSize = sizeof(ctBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE,
                                WINHTTP_HEADER_NAME_BY_INDEX, ctBuf, &ctSize, WINHTTP_NO_HEADER_INDEX)) {
            res.contentType = wideToUtf8(ctBuf);
        }

        constexpr size_t MAX_BODY = 8 * 1024 * 1024;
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

#else // Linux: self-contained dlopen("libcurl.so.4") — zero dev-header dependency!

namespace {

using CURL = void;
using CURLcode = int;
using PFN_curl_easy_init     = CURL* (*)();
using PFN_curl_easy_setopt   = CURLcode (*)(CURL*, int, ...);
using PFN_curl_easy_perform  = CURLcode (*)(CURL*);
using PFN_curl_easy_getinfo  = CURLcode (*)(CURL*, int, ...);
using PFN_curl_easy_cleanup  = void (*)(CURL*);
using PFN_curl_easy_strerror = const char* (*)(CURLcode);

// Standard stable libcurl option / info IDs
static constexpr int CM_CURLOPT_URL            = 10002;
static constexpr int CM_CURLOPT_WRITEDATA      = 10001;
static constexpr int CM_CURLOPT_USERAGENT      = 10018;
static constexpr int CM_CURLOPT_ACCEPT_ENCODING= 10102;
static constexpr int CM_CURLOPT_WRITEFUNCTION  = 20011;
static constexpr int CM_CURLOPT_FOLLOWLOCATION = 52;
static constexpr int CM_CURLOPT_MAXREDIRS      = 68;
static constexpr int CM_CURLOPT_TIMEOUT        = 13;
static constexpr int CM_CURLINFO_RESPONSE_CODE = 0x200002;
static constexpr int CM_CURLINFO_EFFECTIVE_URL = 0x100001;
static constexpr int CM_CURLINFO_CONTENT_TYPE  = 0x100012;

struct DynCurl {
    void* handle = nullptr;
    PFN_curl_easy_init init = nullptr;
    PFN_curl_easy_setopt setopt = nullptr;
    PFN_curl_easy_perform perform = nullptr;
    PFN_curl_easy_getinfo getinfo = nullptr;
    PFN_curl_easy_cleanup cleanup = nullptr;
    PFN_curl_easy_strerror strerror = nullptr;
    bool tried = false;

    bool load() {
        if (tried) return init != nullptr;
        tried = true;
        const char* libs[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
        for (const char* name : libs) {
            handle = dlopen(name, RTLD_LAZY);
            if (handle) break;
        }
        if (!handle) return false;
        init     = reinterpret_cast<PFN_curl_easy_init>(dlsym(handle, "curl_easy_init"));
        setopt   = reinterpret_cast<PFN_curl_easy_setopt>(dlsym(handle, "curl_easy_setopt"));
        perform  = reinterpret_cast<PFN_curl_easy_perform>(dlsym(handle, "curl_easy_perform"));
        getinfo  = reinterpret_cast<PFN_curl_easy_getinfo>(dlsym(handle, "curl_easy_getinfo"));
        cleanup  = reinterpret_cast<PFN_curl_easy_cleanup>(dlsym(handle, "curl_easy_cleanup"));
        strerror = reinterpret_cast<PFN_curl_easy_strerror>(dlsym(handle, "curl_easy_strerror"));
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
    constexpr size_t MAX_BODY = 8 * 1024 * 1024;
    if (body->size() >= MAX_BODY) return 0;
    size_t take = std::min(total, MAX_BODY - body->size());
    body->insert(body->end(), reinterpret_cast<uint8_t*>(ptr), reinterpret_cast<uint8_t*>(ptr) + take);
    return total;
}

} // namespace

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    HttpResponse res;
    res.finalUrl = url;

    if (!gCurl.load()) {
        res.error = "libcurl.so.4 not available on this Linux host.";
        return res;
    }

    CURL* c = gCurl.init();
    if (!c) {
        res.error = "curl_easy_init failed.";
        return res;
    }

    gCurl.setopt(c, CM_CURLOPT_URL, url.c_str());
    gCurl.setopt(c, CM_CURLOPT_USERAGENT, "ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS");
    gCurl.setopt(c, CM_CURLOPT_ACCEPT_ENCODING, ""); // Enable gzip/deflate automatically
    gCurl.setopt(c, CM_CURLOPT_FOLLOWLOCATION, 1L);
    gCurl.setopt(c, CM_CURLOPT_MAXREDIRS, 8L);
    gCurl.setopt(c, CM_CURLOPT_TIMEOUT, static_cast<long>(timeoutSec));
    gCurl.setopt(c, CM_CURLOPT_WRITEFUNCTION, reinterpret_cast<void*>(&curlWriteCB));
    gCurl.setopt(c, CM_CURLOPT_WRITEDATA, &res.body);

    CURLcode rc = gCurl.perform(c);
    if (rc != 0) {
        res.error = gCurl.strerror ? gCurl.strerror(rc) : ("curl error " + std::to_string(rc));
        gCurl.cleanup(c);
        return res;
    }

    long code = 0;
    gCurl.getinfo(c, CM_CURLINFO_RESPONSE_CODE, &code);
    res.statusCode = static_cast<int>(code);

    const char* effUrl = nullptr;
    if (gCurl.getinfo(c, CM_CURLINFO_EFFECTIVE_URL, &effUrl) == 0 && effUrl) {
        res.finalUrl = effUrl;
    }
    const char* ct = nullptr;
    if (gCurl.getinfo(c, CM_CURLINFO_CONTENT_TYPE, &ct) == 0 && ct) {
        res.contentType = ct;
    }

    res.ok = (res.statusCode >= 200 && res.statusCode < 400);
    if (!res.ok) res.error = "HTTP status " + std::to_string(res.statusCode);
    gCurl.cleanup(c);
    return res;
}

#endif

} // namespace mac
