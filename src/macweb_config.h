#pragma once

#include <string>

// =========================================================================
// MacWeb Build Configuration & Version Identification Macros
// =========================================================================
// Network Mode:
//   Mode 1 (MACWEB_NET_MODE_PROXY      = 1): Thin-client proxy mode.
//       Routes all web traffic via plain HTTP/1.0 through a companion proxy
//       (e.g. WebOne / Macproxy / Raspberry Pi proxy). Zero on-device TLS
//       required; ideal for 68k or low-RAM/early PowerPC Macs.
//   Mode 3 (MACWEB_NET_MODE_STANDALONE = 3): Standalone direct TLS mode.
//       Connects directly to modern HTTPS (TLS 1.2/1.3) servers on-device
//       (WinHTTP on Windows, libcurl on Linux, Open Transport + mbedTLS on PPC).
//
// Widget Framework Backend:
//   MACWEB_WIDGET_TOOLBOX_EMU   = 1 : Emulated Mac OS Control Manager + TextEdit
//   MACWEB_WIDGET_QD_FLAT       = 2 : Minimalist Flat QuickDraw widgets
//   MACWEB_WIDGET_NATIVE_MACOS  = 3 : Real Mac OS Toolbox (PPC / 68k Retro68)

#define MACWEB_NET_MODE_PROXY       1
#define MACWEB_NET_MODE_STANDALONE  3

#ifndef MACWEB_NETWORK_MODE
#  define MACWEB_NETWORK_MODE MACWEB_NET_MODE_STANDALONE
#endif

#ifndef MACWEB_DEFAULT_PROXY_URL
#  define MACWEB_DEFAULT_PROXY_URL "http://127.0.0.1:8080"
#endif

#define MACWEB_WIDGET_TOOLBOX_EMU   1
#define MACWEB_WIDGET_QD_FLAT       2
#define MACWEB_WIDGET_NATIVE_MACOS  3

#ifndef MACWEB_WIDGET_BACKEND
#  if defined(MACWEB_REAL_MACOS)
#    define MACWEB_WIDGET_BACKEND MACWEB_WIDGET_NATIVE_MACOS
#  else
#    define MACWEB_WIDGET_BACKEND MACWEB_WIDGET_TOOLBOX_EMU
#  endif
#endif

#define MACWEB_VERSION_STR "7.5.5"

#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
#  define MACWEB_MODE_NUMBER        1
#  define MACWEB_MODE_SHORT_NAME    "Mode 1 (Proxy)"
#  define MACWEB_MODE_DETAIL_NAME   "Mode 1: Companion Proxy Client (Plain HTTP via Proxy)"
#else
#  define MACWEB_MODE_NUMBER        3
#  define MACWEB_MODE_SHORT_NAME    "Mode 3 (Standalone TLS)"
#  define MACWEB_MODE_DETAIL_NAME   "Mode 3: Standalone Direct HTTPS / On-Device TLS"
#endif

#if MACWEB_WIDGET_BACKEND == MACWEB_WIDGET_NATIVE_MACOS
#  define MACWEB_WIDGET_DEFAULT_NAME "MacToolbox (Native Mac OS)"
#elif MACWEB_WIDGET_BACKEND == MACWEB_WIDGET_QD_FLAT
#  define MACWEB_WIDGET_DEFAULT_NAME "QuickDraw Flat"
#else
#  define MACWEB_WIDGET_DEFAULT_NAME "MacToolbox (Emulated)"
#endif

#if defined(MACWEB_REAL_MACOS)
#  if defined(__POWERPC__) || defined(__ppc__) || defined(__powerpc__)
#    define MACWEB_TARGET_ARCH_STR "PowerPC Classic Mac OS (PEF/CFM)"
#  else
#    define MACWEB_TARGET_ARCH_STR "Motorola 68k Classic Mac OS"
#  endif
#elif defined(_WIN32)
#  define MACWEB_TARGET_ARCH_STR "Windows x64"
#elif defined(__APPLE__)
#  define MACWEB_TARGET_ARCH_STR "macOS"
#else
#  define MACWEB_TARGET_ARCH_STR "Linux x64"
#endif

namespace mac {

enum class MacWebNetMode {
    Proxy      = MACWEB_NET_MODE_PROXY,      // Mode 1
    Standalone = MACWEB_NET_MODE_STANDALONE  // Mode 3
};

enum class MacWebWidgetBackend {
    MacToolboxEmu   = MACWEB_WIDGET_TOOLBOX_EMU,
    QuickDrawFlat   = MACWEB_WIDGET_QD_FLAT,
    NativeMacOS     = MACWEB_WIDGET_NATIVE_MACOS
};

struct MacWebBuildInfo {
    int compiledModeNumber = MACWEB_MODE_NUMBER;
    std::string version = MACWEB_VERSION_STR;
    std::string targetArch = MACWEB_TARGET_ARCH_STR;
    MacWebNetMode activeNetMode =
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
        MacWebNetMode::Proxy;
#else
        MacWebNetMode::Standalone;
#endif
    std::string proxyUrl = MACWEB_DEFAULT_PROXY_URL;
    std::string activeWidgetBackend = MACWEB_WIDGET_DEFAULT_NAME;

    std::string modeShortLabel() const {
        return (activeNetMode == MacWebNetMode::Proxy)
            ? "Mode 1 (Proxy)"
            : "Mode 3 (Standalone TLS)";
    }

    std::string modeDetailLabel() const {
        if (activeNetMode == MacWebNetMode::Proxy) {
            return "Mode 1: Companion Proxy Client (" + proxyUrl + ")";
        }
        return "Mode 3: Standalone Direct HTTPS / On-Device TLS";
    }

    std::string bannerLine() const {
        return "MacWeb " + version + " [" + modeShortLabel() + "] [Widgets: " +
               activeWidgetBackend + "] [Target: " + targetArch + "]";
    }
};

} // namespace mac
