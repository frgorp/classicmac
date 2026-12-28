#include "http_client.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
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
#else
#  include <dlfcn.h>
#endif

namespace mac {

namespace {
struct HttpProxyConfig {
    sync::mutex mu;
    std::string proxyUrl = MACWEB_DEFAULT_PROXY_URL;
    bool envChecked = false;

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

#if defined(MACWEB_REAL_MACOS)

// =========================================================================
// PowerPC / 68k Classic Mac OS Open Transport Transport (Mode 1 & Mode 3)
// =========================================================================
// - Mode 1 (Proxy): Connects over plain TCP via Open Transport to the
//   companion proxy (host:port) and issues standard HTTP/1.0 proxy requests.
// - Mode 3 (Standalone TLS): Connects directly to the origin server over
//   Open Transport TCP and wraps the endpoint in mbedTLS (TLS 1.2/1.3) for
//   https:// URLs (when built with -DMACWEB_HAS_MBEDTLS=ON).
static HttpResponse macosHttpRequest(bool isPost, const std::string& url,
                                     const std::string& postBody, int timeoutSec) {
    (void)timeoutSec;
    HttpResponse res;
    res.finalUrl = url;

#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
    std::string pUrl = HttpClient::proxyUrl();
    std::string connectUrl = pUrl.empty() ? url : pUrl;
    constexpr bool useTls = false;
#else
    std::string connectUrl = url;
    bool useTls = (url.rfind("https://", 0) == 0);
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
    std::string reqTarget = url;
#else
    std::string reqTarget = (pathStart == std::string::npos) ? "/" : connectUrl.substr(pathStart);
#endif
    size_t origScheme = url.find("://");
    size_t origHostS = (origScheme == std::string::npos) ? 0 : origScheme + 3;
    size_t origPathS = url.find('/', origHostS);
    std::string origHost = (origPathS == std::string::npos)
                               ? url.substr(origHostS)
                               : url.substr(origHostS, origPathS - origHostS);
    std::string req;
    if (isPost) {
        req = "POST " + reqTarget + " HTTP/1.0\r\n"
              "Host: " + origHost + "\r\n"
              "User-Agent: MacWeb/7.5.5 (Macintosh; PPC; Mac OS 7.5.5) litehtml+QuickJS\r\n"
              "Content-Type: application/x-www-form-urlencoded\r\n"
              "Content-Length: " + std::to_string(postBody.size()) + "\r\n"
              "Connection: close\r\n\r\n" + postBody;
    } else {
        req = "GET " + reqTarget + " HTTP/1.0\r\n"
              "Host: " + origHost + "\r\n"
              "User-Agent: MacWeb/7.5.5 (Macintosh; PPC; Mac OS 7.5.5) litehtml+QuickJS\r\n"
              "Connection: close\r\n\r\n";
    }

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
    if (hdrEnd != std::string::npos) {
        std::string hdrs = rawStr.substr(0, hdrEnd);
        size_t sp1 = hdrs.find(' ');
        if (sp1 != std::string::npos) {
            try { res.statusCode = std::stoi(hdrs.substr(sp1 + 1)); } catch (...) {}
        }
        res.body.assign(raw.begin() + static_cast<ptrdiff_t>(hdrEnd + 4), raw.end());
        res.ok = (res.statusCode >= 200 && res.statusCode < 400);
    } else if (res.error.empty()) {
        res.error = "Malformed HTTP response from " + host;
    }
    return res;
}

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    return macosHttpRequest(false, url, {}, timeoutSec);
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return macosHttpRequest(true, url, formBody, timeoutSec);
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

static HttpResponse winHttpRequest(bool isPost, const std::string& url,
                                   const std::string& postBody, int timeoutSec) {
    HttpResponse res;
    std::string currentUrl = url;
    res.finalUrl = currentUrl;
    bool sendAsPost = isPost;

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
    HINTERNET hSession = WinHttpOpen(
        L"ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS",
        accessType, proxyName, WINHTTP_NO_PROXY_BYPASS, 0);
#else
    HINTERNET hSession = WinHttpOpen(
        L"ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
#endif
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
        const wchar_t* verb = sendAsPost ? L"POST" : L"GET";
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, verb, reqPath, nullptr,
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

        LPCWSTR extraHdrs = sendAsPost ? L"Content-Type: application/x-www-form-urlencoded\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
        DWORD extraLen = sendAsPost ? static_cast<DWORD>(-1L) : 0;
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
                    currentUrl = HttpClient::resolveUrl(currentUrl, loc);
                    if (statusCode == 301 || statusCode == 302 || statusCode == 303) {
                        sendAsPost = false; // Standard Post/Redirect/Get switch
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
        }

        wchar_t cdBuf[512] = {};
        DWORD cdSize = sizeof(cdBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, L"Content-Disposition",
                                cdBuf, &cdSize, WINHTTP_NO_HEADER_INDEX)) {
            res.suggestedFilename = HttpClient::parseContentDispositionFilename(wideToUtf8(cdBuf));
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
    return winHttpRequest(false, url, {}, timeoutSec);
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return winHttpRequest(true, url, formBody, timeoutSec);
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
static constexpr int CM_CURLOPT_PROXY          = 10004;
static constexpr int CM_CURLOPT_WRITEDATA      = 10001;
static constexpr int CM_CURLOPT_POSTFIELDS     = 10015;
static constexpr int CM_CURLOPT_USERAGENT      = 10018;
static constexpr int CM_CURLOPT_HEADERDATA     = 10029;
static constexpr int CM_CURLOPT_ACCEPT_ENCODING= 10102;
static constexpr int CM_CURLOPT_WRITEFUNCTION  = 20011;
static constexpr int CM_CURLOPT_HEADERFUNCTION = 20079;
static constexpr int CM_CURLOPT_POSTFIELDSIZE  = 60;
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
    constexpr size_t MAX_BODY = 32 * 1024 * 1024;
    if (body->size() >= MAX_BODY) return 0;
    size_t take = std::min(total, MAX_BODY - body->size());
    body->insert(body->end(), reinterpret_cast<uint8_t*>(ptr), reinterpret_cast<uint8_t*>(ptr) + take);
    return total;
}

static size_t curlHeaderCB(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* suggested = static_cast<std::string*>(userdata);
    size_t total = size * nmemb;
    std::string line(ptr, total);
    std::string low = toLowerCopy(line);
    if (low.rfind("content-disposition:", 0) == 0) {
        std::string fn = HttpClient::parseContentDispositionFilename(line.substr(20));
        if (!fn.empty()) *suggested = fn;
    }
    return total;
}

} // namespace

static HttpResponse curlHttpRequest(bool isPost, const std::string& url,
                                    const std::string& postBody, int timeoutSec) {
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
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
    std::string pUrl = HttpClient::proxyUrl();
    if (!pUrl.empty()) {
        gCurl.setopt(c, CM_CURLOPT_PROXY, pUrl.c_str());
    }
#endif
    gCurl.setopt(c, CM_CURLOPT_USERAGENT, "ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS");
    gCurl.setopt(c, CM_CURLOPT_ACCEPT_ENCODING, ""); // Enable gzip/deflate automatically
    gCurl.setopt(c, CM_CURLOPT_FOLLOWLOCATION, 1L);
    gCurl.setopt(c, CM_CURLOPT_MAXREDIRS, 8L);
    gCurl.setopt(c, CM_CURLOPT_TIMEOUT, static_cast<long>(timeoutSec));
    gCurl.setopt(c, CM_CURLOPT_WRITEFUNCTION, reinterpret_cast<void*>(&curlWriteCB));
    gCurl.setopt(c, CM_CURLOPT_WRITEDATA, &res.body);
    gCurl.setopt(c, CM_CURLOPT_HEADERFUNCTION, reinterpret_cast<void*>(&curlHeaderCB));
    gCurl.setopt(c, CM_CURLOPT_HEADERDATA, &res.suggestedFilename);
    if (isPost) {
        gCurl.setopt(c, CM_CURLOPT_POSTFIELDS, postBody.c_str());
        gCurl.setopt(c, CM_CURLOPT_POSTFIELDSIZE, static_cast<long>(postBody.size()));
    }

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

HttpResponse HttpClient::get(const std::string& url, int timeoutSec) {
    return curlHttpRequest(false, url, {}, timeoutSec);
}

HttpResponse HttpClient::post(const std::string& url, const std::string& formBody, int timeoutSec) {
    return curlHttpRequest(true, url, formBody, timeoutSec);
}

#endif

} // namespace mac
