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
#include <utility>
#include <vector>

namespace litehtml {
class document;
}

namespace mac {

class QuickDrawHtmlContainer;

// Complete LiteHTML + QuickJS + TrueType + SVG + WebP + HTML5 Media Web Browser Engine
// rendered via ClassicMac QuickDraw (portable across Linux x64, Windows, m68k, PowerPC & Retro68).
class WebEngine {
public:
    explicit WebEngine(QuickDraw& qd);
    ~WebEngine();

    // Navigation
    void navigate(const std::string& url, bool addToHistory = true);
    void navigatePost(const std::string& url, const std::string& formBody, bool addToHistory = true);
    void navigatePostMultipart(const std::string& url,
                               const std::vector<std::pair<std::string, std::string>>& fields,
                               bool addToHistory = true);
    void loadHtml(const std::string& url, const std::string& html, bool runScripts = true);
    void goBack();
    void goForward();
    void clearHistory();
    void reload();
    void goHome() { navigate("about:home"); }

    // Poll async HTTP fetches, decoded images, and live video frames on the main loop
    bool poll();

    // Wait for any in-flight background image fetches (helpful for headless rendering/tests)
    void waitForImages(int maxMs = 4000);
    int loadedImageCount() const;

    // HTML5 <video>/<audio> controls (desktop playback via ffmpeg when !MACWEB_REAL_MACOS)
    bool playFirstVideo(int waitFrameMs = 4000);
    void stopAllMedia();
    bool hasPlayingMedia() const;
    int mediaElementCount() const;

    // Layout & Rendering into the currently active QuickDraw GrafPort at local rect `viewport`
    void render(const MacRect& viewport, bool drawScrollbar = false);

    // Input interactions (coordinates relative to viewport top-left!)
    bool handleClick(int vx, int vy, const MacRect& viewport, bool hasScrollbar = false);
    bool handleMouseMove(int vx, int vy, const MacRect& viewport, bool hasScrollbar = false);
    const std::string& hoveredUrl() const { return hoveredUrl_; }
    const std::string& hoveredTitle() const { return hoveredTitle_; }
    std::string tooltipAt(int vx, int vy) const;
    bool isOverSelectableText() const { return overSelectableText_; }
    // Resolved CSS cursor at viewport-relative (vx, vy): pointer, text, crosshair, move, not-allowed, wait, grab, default, ...
    std::string cursorAt(int vx, int vy) const;
    // Document Y coordinate of #id or <a name="..."> fragment (-1 if not found)
    int findFragmentY(const std::string& fragment) const;
    bool handleKeyDown(uint8_t ascii, bool shift = false, bool cmd = false);

    // Interactive text selection & copy (click-drag, double-click word select, Cmd+A / Cmd+C)
    bool beginTextSelection(int vx, int vy, const MacRect& viewport, bool hasScrollbar, bool doubleClick = false);
    bool updateTextSelection(int vx, int vy);
    void endTextSelection();
    bool isSelectingText() const;
    bool isDragging() const { return dragActive_; }  // HTML5 drag session in progress
    bool hasTextSelection() const;
    void clearTextSelection();
    void selectAllText();
    std::string selectedText() const;

    // Interactive Find-in-Page (Ctrl+F / Cmd+F)
    int findInPage(const std::string& query);
    bool findNext();
    bool findPrev();
    void clearFind();
    const std::string& findQuery() const { return findQuery_; }
    int findMatchCount() const;
    int findCurrentIndex() const { return findCurrentIdx_; }

    bool hasFocusedInput() const;
    void blurFocusedInput();
    std::string copyFocusedInput() const;
    std::string cutFocusedInput();
    bool pasteIntoFocusedInput(const std::string& text);
    bool handleScrollbarDrag(int globalY);
    bool tickScrollbarHold(int dtMs);
    void endScrollbarDrag();
    bool isDraggingScrollbar() const { return draggingScrollbar_; }
    bool isHoldingScrollbar() const { return sbHoldPart_ != ScrollbarHoldPart::None; }
    void scrollBy(int dy);
    void scrollTo(int y);

    // JavaScript (QuickJS) control & inspection
    void setJsEnabled(bool on) { jsEnabled_ = on; }
    bool jsEnabled() const { return jsEnabled_; }
    // User color-scheme preference: drives @media (prefers-color-scheme), light-dark() and
    // window.matchMedia('(prefers-color-scheme: dark)') (re-lays out the page & notifies MQL listeners).
    void setPrefersDarkMode(bool on);
    bool prefersDarkMode() const { return prefersDark_; }
    std::string evalJsSnippet(const std::string& code, std::string* errorOut = nullptr);
    const std::vector<std::string>& consoleLog() const { return jsConsole_; }

    // Chrome-style DevTools Console, Network Log, and DOM Inspector APIs
    struct ConsoleEntry {
        enum class Level { Log, Info, Warn, Error, Input, Result };
        Level level = Level::Log;
        std::string text;
    };

    struct NetworkEntry {
        std::string method;
        std::string url;
        std::string contentType;
        std::string error;
        int statusCode = 0;
        size_t bytes = 0;
        int durationMs = 0;
        bool cached = false;
    };

    const std::vector<ConsoleEntry>& consoleEntries() const { return consoleEntries_; }
    void clearConsole();
    std::vector<NetworkEntry> networkEntries() const;
    void clearNetworkLog();
    std::string evalConsole(const std::string& expr);
    std::string domTreeSummary(int maxLines = 160) const;
    const std::string& pageHtml() const { return currentHtml_; }
    static void clearWebStorage();

    // Reader Mode: clean typography-focused article/main extraction for Classic Macs & desktop!
    static std::string extractReaderModeHtml(const std::string& url,
                                             const std::string& html,
                                             const std::string& title = {});
    bool toggleReaderMode();
    bool isReaderMode() const { return readerMode_; }

    // View Page Source (Cmd+U) & Page Info (Cmd+I) HTML generators!
    std::string buildViewSourceHtml() const;

    // Text-Only mode: when off, remote images are not fetched and <img> renders as a bordered [alt] box
    void setLoadImages(bool on);
    bool loadImages() const { return loadImages_; }
    // Netscape bookmark file (importable by every browser) for (title, url) pairs
    static std::string buildBookmarksHtml(const std::vector<std::pair<std::string, std::string>>& bookmarks);
    // Cookies & Storage inspector (cookie jar + localStorage/sessionStorage/IndexedDB of the current origin)
    std::string buildStorageInspectorHtml() const;
    std::string buildPageInfoHtml() const;

    // Pluggable UI Widget Framework Adapter
    void setWidgetFramework(std::unique_ptr<IWidgetFramework> fw);
    void setWidgetBackend(MacWebWidgetBackend kind);
    const IWidgetFramework& widgetFramework() const;

    // Build-time network mode & widget adapter metadata
    MacWebBuildInfo buildInfo() const;

    // State queries
    const std::string& currentUrl() const { return currentUrl_; }
    const std::string& lastPostBody() const { return lastPostBody_; }
    const std::string& lastPostContentType() const { return lastPostContentType_; }
    const std::string& pageTitle() const { return pageTitle_; }
    const std::string& statusText() const { return statusText_; }
    bool isLoading() const { return loading_.load(); }
    bool isFetchingImages() const;
    bool isTransferring() const { return loading_.load() || isFetchingImages(); }
    uint32_t navigationSeq() const { return navigationSeq_.load(); }
    bool canGoBack() const { return historyIdx_ > 0; }
    bool canGoForward() const { return historyIdx_ + 1 < static_cast<int>(history_.size()); }
    int scrollY() const { return scrollY_; }
    int contentHeight() const { return contentHeight_; }

    // Callback invoked when user clicks a downloadable Classic Mac file (.bin/.dsk/.img/.rsrc/.sit)
    std::function<void(const std::string& filename, const std::vector<uint8_t>& data)> onDownloadFile;

    // Optional callback receiving decoded stereo PCM16 audio samples from playing <video>/<audio>
    // (wired by browser/macweb_main.cpp to SDL_QueueAudio without coupling macweb_core to SDL2!)
    std::function<void(const int16_t* samples, size_t sampleCount, int sampleRate, int channels)> onAudioPcm;

private:
    QuickDraw& qd_;
    std::unique_ptr<IWidgetFramework> widgetFw_;
    std::unique_ptr<QuickDrawHtmlContainer> container_;
    std::shared_ptr<litehtml::document> doc_;

    std::string currentUrl_ = "about:home";
    std::string pageTitle_  = "MacWeb 7.5";
    std::string statusText_ = "Ready";
    std::string hoveredUrl_;
    std::string hoveredTitle_;
    int hoveredVpX_ = -1;
    int hoveredVpY_ = -1;
    bool overSelectableText_ = false;
    std::string currentHtml_;
    std::string originalSourceHtml_;
    bool readerMode_ = false;
    std::string preReaderHtml_;
    std::string preReaderTitle_;
    std::vector<std::string> history_;
    int historyIdx_ = -1;

    // Interactive page text selection state (character-exact across rendered text runs)
    bool selectingText_ = false;
    bool selectingInput_ = false;
    bool hasSelection_ = false;
    size_t selAnchorRun_ = 0;
    size_t selAnchorChar_ = 0;
    size_t selFocusRun_ = 0;
    size_t selFocusChar_ = 0;
    int selLastContentW_ = 400;
    int selLastViewportH_ = 400;
    std::string findQuery_;
    int findCurrentIdx_ = -1;
    std::function<void(const std::string&)> onClipboardWrite_;

    struct PageJsState;
    std::unique_ptr<PageJsState> pageJs_;

    int layoutWidth_ = 400;
    int scrollY_ = 0;
    int contentHeight_ = 0;
    bool inScrollSnap_ = false;
    void applyScrollSnap();
    std::string pendingFragment_;
    int pendingScrollY_ = -1;
    bool jsEnabled_ = true;
    bool prefersDark_ = false;
    bool loadImages_ = true;
    std::string lastWebUrl_;   // last http(s) page (Cookies & Storage inspector target)

    // HTML5 Drag & Drop pointer session (armed on press over draggable="true", active after 4px)
    bool dragPending_ = false;
    bool dragActive_ = false;
    bool dragDropAllowed_ = false;
    int dragStartX_ = 0, dragStartY_ = 0, dragLastX_ = 0, dragLastY_ = 0;
    std::vector<std::string> dragSrcPath_;
    std::vector<std::string> dragOverPath_;
    bool maybeBeginDrag(int vx, int vy);
    bool dragPointerMove(int vx, int vy);
    bool dragPointerUp();
    std::vector<std::string> dndPathAt(int vx, int vy) const;
    std::string dispatchDnd(const char* phase, const std::vector<std::string>& path, int vx, int vy);
    void syncDndMutations();
    bool jsFallbackActive_ = false;
    std::vector<std::string> jsConsole_;
    std::vector<ConsoleEntry> consoleEntries_;
    mutable sync::mutex netLogMutex_;
    std::vector<NetworkEntry> networkEntries_;

    // Built-in scrollbar drag & hold-to-repeat state
    enum class ScrollbarHoldPart { None, UpArrow, DownArrow, PageUp, PageDown, Thumb };
    bool draggingScrollbar_ = false;
    ScrollbarHoldPart sbHoldPart_ = ScrollbarHoldPart::None;
    int sbGrabOffsetY_ = 0;
    int sbHoldTargetLocalY_ = 0;
    int sbHoldAccumMs_ = 0;
    bool sbHoldPastInitialDelay_ = false;
    MacRect lastGlobalSbRect_{};
    int lastSbPageH_ = 200;

    // Async HTTP fetch state
    std::atomic<bool> loading_{false};
    std::atomic<uint32_t> navigationSeq_{0};
    sync::mutex fetchMutex_;
    bool fetchReady_ = false;
    std::string fetchRequestedUrl_;
    std::string fetchPostBody_;
    std::string fetchPostContentType_;
    bool fetchIsPost_ = false;
    std::string lastPostBody_;
    std::string lastPostContentType_;
    HttpResponse fetchResult_;
    int fetchDurationMs_ = 0;
#if !defined(MACWEB_NO_THREADS)
    std::thread fetchThread_;
#endif

    // Async parallel image/SVG/WebP fetch & decode worker pool
    struct ImageJob {
        std::string url;
        std::string referer;
        uint32_t generation = 0;
    };
    mutable sync::mutex imgQueueMutex_;
    sync::condition_variable imgQueueCv_;
    std::deque<ImageJob> imgQueue_;
    std::atomic<bool> imgStop_{false};
    std::atomic<uint32_t> pageGen_{1};
    std::atomic<bool> imagesDirty_{false};
    std::atomic<int> imgInFlight_{0};
    int pageQueuedImages_ = 0;
#if !defined(MACWEB_NO_THREADS)
    std::vector<std::thread> imgWorkers_;
#else
    void processOneImageJobSync();
#endif

    void startImageWorker();
    void stopImageWorker();
    void enqueueImageFetch(const std::string& resolvedUrl);
    void prefetchStylesheets(const std::string& html, const std::string& baseUrl);
    void joinFetchThread();
    void resetPageJs();
    std::string executePageScripts(const std::string& html);
    bool syncJsDomMutationsToHtml();
    bool dispatchJsElementEvent(const std::string& elId, const std::string& inlineCode,
                                const std::string& eventType, const std::string& elValue = {},
                                int selectedIndex = 0, bool checked = false);
    void runElementEventJs(const std::string& code, const std::string& elValue, int selectedIndex);
    void rebuildDocument(int width);
    void recordConsole(ConsoleEntry::Level level, const std::string& text);
    void recordNetwork(const NetworkEntry& entry);
    void recordNetworkFromResponse(const std::string& method, const std::string& reqUrl,
                                   const HttpResponse& resp, int durationMs);

    static std::string builtinHomeHtml(const MacWebBuildInfo& info);
    static std::string builtinVersionHtml(const MacWebBuildInfo& info);
    static std::string builtinJsTestHtml();
    static std::string builtinErrorHtml(const std::string& url, const std::string& err);
    std::string builtinConsoleHtml() const;
};

} // namespace mac
