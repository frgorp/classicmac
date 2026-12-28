#pragma once

#include "quickdraw.h"
#include "http_client.h"
#include "macweb_config.h"
#include "ui_widget_adapter.h"
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include "macweb_sync.h"
#include <unordered_map>
#include <vector>

namespace litehtml {
class document;
}

namespace mac {

class QuickDrawHtmlContainer;

// Complete LiteHTML + QuickJS Web Browser Engine rendered via ClassicMac QuickDraw.
// Shared cleanly by BOTH:
//   1. The OS-embedded MacWeb 7.5 browser window (MacDesktop), AND
//   2. The native Motorola 68000 MacWeb app via HLE A-line traps ($A8F0-$A8F6)!
class WebEngine {
public:
    explicit WebEngine(QuickDraw& qd);
    ~WebEngine();

    // Navigation
    void navigate(const std::string& url, bool addToHistory = true);
    void navigatePost(const std::string& url, const std::string& formBody, bool addToHistory = true);
    void loadHtml(const std::string& url, const std::string& html, bool runScripts = true);
    void goBack();
    void goForward();
    void reload();
    void goHome() { navigate("about:home"); }

    // Poll async HTTP fetches & decoded images on the main 60Hz loop; returns true if redraw/relayout occurred
    bool poll();

    // Wait for any in-flight background image fetches (helpful for headless rendering/tests)
    void waitForImages(int maxMs = 4000);
    int loadedImageCount() const;

    // Layout & Rendering into the currently active QuickDraw GrafPort at local rect `viewport`
    void render(const MacRect& viewport, bool drawScrollbar = false);

    // Input interactions (coordinates relative to viewport top-left!)
    bool handleClick(int vx, int vy, const MacRect& viewport, bool hasScrollbar = false);
    bool handleKeyDown(uint8_t ascii, bool shift = false, bool cmd = false);
    bool hasFocusedInput() const;
    void blurFocusedInput();
    std::string copyFocusedInput() const;
    std::string cutFocusedInput();
    bool pasteIntoFocusedInput(const std::string& text);
    bool handleScrollbarDrag(int globalY);
    void endScrollbarDrag() { draggingScrollbar_ = false; }
    bool isDraggingScrollbar() const { return draggingScrollbar_; }
    void scrollBy(int dy);
    void scrollTo(int y);

    // JavaScript (QuickJS) control & inspection
    void setJsEnabled(bool on) { jsEnabled_ = on; }
    bool jsEnabled() const { return jsEnabled_; }
    std::string evalJsSnippet(const std::string& code, std::string* errorOut = nullptr);
    const std::vector<std::string>& consoleLog() const { return jsConsole_; }

    // Pluggable UI Widget Framework Adapter (switch between MacToolbox emulation, Flat QD, or custom adapters!)
    void setWidgetFramework(std::unique_ptr<IWidgetFramework> fw);
    void setWidgetBackend(MacWebWidgetBackend kind);
    const IWidgetFramework& widgetFramework() const;

    // Build-time network mode & widget adapter metadata (shown on about:version & about:home)
    MacWebBuildInfo buildInfo() const;

    // State queries
    const std::string& currentUrl() const { return currentUrl_; }
    const std::string& lastPostBody() const { return lastPostBody_; }
    const std::string& pageTitle() const { return pageTitle_; }
    const std::string& statusText() const { return statusText_; }
    bool isLoading() const { return loading_.load(); }
    bool canGoBack() const { return historyIdx_ > 0; }
    bool canGoForward() const { return historyIdx_ + 1 < static_cast<int>(history_.size()); }
    int scrollY() const { return scrollY_; }
    int contentHeight() const { return contentHeight_; }

    // Callback invoked when user clicks a downloadable Classic Mac file (.bin/.dsk/.img/.rsrc)
    std::function<void(const std::string& filename, const std::vector<uint8_t>& data)> onDownloadFile;

private:
    QuickDraw& qd_;
    std::unique_ptr<IWidgetFramework> widgetFw_;
    std::unique_ptr<QuickDrawHtmlContainer> container_;
    std::shared_ptr<litehtml::document> doc_;

    std::string currentUrl_ = "about:home";
    std::string pageTitle_  = "MacWeb 7.5";
    std::string statusText_ = "Ready";
    std::string currentHtml_;
    std::vector<std::string> history_;
    int historyIdx_ = -1;

    int layoutWidth_ = 400;
    int scrollY_ = 0;
    int contentHeight_ = 0;
    bool jsEnabled_ = true;
    std::vector<std::string> jsConsole_;

    // Built-in scrollbar drag state (used by native 68k MacWeb)
    bool draggingScrollbar_ = false;
    int sbGrabOffsetY_ = 0;
    MacRect lastGlobalSbRect_{};
    int lastSbPageH_ = 200;

    // Async HTTP fetch state
    std::atomic<bool> loading_{false};
    sync::mutex fetchMutex_;
    bool fetchReady_ = false;
    std::string fetchRequestedUrl_;
    std::string fetchPostBody_;
    bool fetchIsPost_ = false;
    std::string lastPostBody_;
    HttpResponse fetchResult_;
#if !defined(MACWEB_NO_THREADS)
    std::thread fetchThread_;
#endif

    // Async image fetch & decode state (PNG / JPEG / GIF / BMP via stb_image)
    struct ImageJob {
        std::string url;
        uint64_t generation = 0;
    };
    mutable sync::mutex imgQueueMutex_;
    sync::condition_variable imgQueueCv_;
    std::deque<ImageJob> imgQueue_;
    std::atomic<bool> imgStop_{false};
    std::atomic<uint64_t> pageGen_{1};
    std::atomic<bool> imagesDirty_{false};
    std::atomic<int> imgInFlight_{0};
    int pageQueuedImages_ = 0;
#if !defined(MACWEB_NO_THREADS)
    std::thread imgWorker_;
#else
    void processOneImageJobSync();
#endif

    void startImageWorker();
    void stopImageWorker();
    void enqueueImageFetch(const std::string& resolvedUrl);
    void joinFetchThread();
    std::string executePageScripts(const std::string& html);
    void runElementEventJs(const std::string& code, const std::string& elValue, int selectedIndex);
    void rebuildDocument(int width);

    static std::string builtinHomeHtml(const MacWebBuildInfo& info);
    static std::string builtinVersionHtml(const MacWebBuildInfo& info);
    static std::string builtinJsTestHtml();
    static std::string builtinErrorHtml(const std::string& url, const std::string& err);
};

} // namespace mac
